"""Python mirror of nrf52840/src/device_app.c: wires the BLE-facing
handshake/command handling to the security session, the access-control
state machine, and the outbound link to the simulated ESP32.

This is the simulator's "hub" node: MobileApp calls into it directly
(the mobile<->nRF52840 hop is modeled as reliable method calls, matching
the design note in docs/testing_strategy.md -- BLE's ATT layer already
retries at the link level, so the interesting fault surface for *this*
project is the custom UART protocol, not GATT itself); its link to
Esp32Device goes over a real `Transport` carrying encoded byte frames,
so packet loss/duplication/corruption/replay fault injection on that hop
is genuine wire-level fault injection, not a shortcut.

Design note -- why the access-control lockout counter lives on the
unlock-command path, not the BLE pairing handshake: authenticating a
BLE session (proving you hold *a* valid pairing key) and authorizing a
specific unlock (the access-control workflow) are different operations.
`submit_unlock()` below is what feeds `AcEvent.AUTH_FAILURE` into the
access-control state machine -- via `session.decode_command()` failing
because no session is established, an unknown/wrong session key was
used, or the credential was revoked mid-session -- exactly mirroring
`nrf52840/ble/ble_command_handler.c`'s real C behavior. A failed
`authenticate_step2()` (bad handshake proof) does NOT by itself touch
`self.ac`; only a subsequent unlock attempt without a valid session
does. See `docs/security_architecture.md`'s lockout section and
`simulation/scenarios/test_end_to_end.py::test_auth_lockout_after_repeated_failures`
for how this is exercised.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from typing import Callable, Optional

from simulation.device_simulator.access_control_sm import AccessControlSM, AcEvent, AcState
from simulation.device_simulator.credential_store import CredentialStore
from simulation.device_simulator.event_log import EventLog
from simulation.device_simulator.session import SessionContext, SessionError
from tools.protocol_test import mcu_protocol as proto

SendFn = Callable[[bytes], None]


class Nrf52840AuthError(Exception):
    """Raised back to the caller (MobileApp) when a BLE-facing operation
    is rejected -- mirrors the mcu_status_t a real GATT write response
    would carry, without pretending to be an actual ATT error code."""

    def __init__(self, status: proto.McuStatus, message: str = ""):
        super().__init__(message or status.name)
        self.status = status


DEFAULT_ESP32_LINK_KEY = bytes(range(32))  # manufacturing-provisioned in a real deployment


@dataclass
class Nrf52840Device:
    credentials: CredentialStore = field(default_factory=CredentialStore)
    log: EventLog = field(default_factory=EventLog)
    session: SessionContext = field(default_factory=SessionContext)
    ac: AccessControlSM = field(init=False)
    send_to_esp32: Optional[SendFn] = None
    esp32_link_key: bytes = field(default=DEFAULT_ESP32_LINK_KEY)
    esp32_tx_seq: proto.SequenceGenerator = field(default_factory=proto.SequenceGenerator)
    esp32_rx_seq: proto.SequenceTracker = field(default_factory=proto.SequenceTracker)
    battery_percent: int = 0xFF
    door_state: int = 0
    pending_request_id: int = 0
    connected: bool = True  # BLE link state; fault injection can flip this

    def __post_init__(self) -> None:
        self.ac = AccessControlSM(log=self.log)

    # ---- BLE-facing operations (mirrors ble_auth_handler.c / ble_command_handler.c) ----

    def require_connected(self) -> None:
        if not self.connected:
            raise Nrf52840AuthError(proto.McuStatus.ERR_TIMEOUT, "BLE link disconnected")

    def authenticate_step1(self, credential_id: int, peer_nonce: bytes, now_ms: int) -> tuple[bytes, bytes]:
        """AUTH_REQUEST handler: returns (device_nonce, device_proof) to
        deliver via the Challenge characteristic notification."""
        self.require_connected()
        return self.session.begin_auth(self.credentials, credential_id, peer_nonce, now_ms)

    def authenticate_step2(self, peer_nonce_echo: bytes, proof: bytes, now_ms: int) -> None:
        """AUTH_RESPONSE handler (peer -> device leg)."""
        self.require_connected()
        status = self.session.complete_auth(now_ms, peer_nonce_echo, proof)
        if status != proto.McuStatus.OK:
            raise Nrf52840AuthError(status, "authentication failed")
        self.log.push(proto.EventType.SESSION_ESTABLISHED, now_ms, self.session.credential_id)

    def _validate_and_unpack_command(self, raw: bytes, expected: proto.MsgType, now_ms: int) -> proto.LockCommandMsg:
        try:
            frame = self.session.decode_command(now_ms, raw)
        except SessionError as exc:
            raise Nrf52840AuthError(exc.status, str(exc)) from exc
        if frame.msg_type != int(expected):
            raise Nrf52840AuthError(proto.McuStatus.ERR_UNKNOWN_MSG_TYPE, "unexpected message type")
        if not self.credentials.is_authorized(self.session.credential_id):
            raise Nrf52840AuthError(proto.McuStatus.ERR_NOT_AUTHORIZED, "credential revoked mid-session")
        return proto.LockCommandMsg.unpack(frame.payload)

    def submit_unlock(self, raw_authenticated_frame: bytes, now_ms: int) -> None:
        self.require_connected()
        rc = self.ac.handle_event(AcEvent.UNLOCK_REQUEST, now_ms, 0)
        if rc != proto.McuStatus.OK:
            raise Nrf52840AuthError(rc, "unlock rejected (locked out or busy)")
        self.ac.handle_event(AcEvent.AUTH_START, now_ms, 0)

        try:
            cmd = self._validate_and_unpack_command(raw_authenticated_frame, proto.MsgType.UNLOCK_COMMAND, now_ms)
        except Nrf52840AuthError:
            self.ac.handle_event(AcEvent.AUTH_FAILURE, now_ms, 0)
            raise

        self.ac.handle_event(AcEvent.AUTH_SUCCESS, now_ms, cmd.request_id)
        self.ac.handle_event(AcEvent.ACTUATOR_CMD_SENT, now_ms, cmd.request_id)
        self.pending_request_id = cmd.request_id
        self._forward_to_esp32(proto.MsgType.UNLOCK_COMMAND, cmd)

    def submit_lock(self, raw_authenticated_frame: bytes, now_ms: int) -> None:
        self.require_connected()
        cmd = self._validate_and_unpack_command(raw_authenticated_frame, proto.MsgType.LOCK_COMMAND, now_ms)
        rc = self.ac.handle_event(AcEvent.LOCK_REQUEST, now_ms, cmd.request_id)
        if rc != proto.McuStatus.OK:
            raise Nrf52840AuthError(rc, "already locked or busy")
        self.ac.handle_event(AcEvent.ACTUATOR_CMD_SENT, now_ms, cmd.request_id)
        self.pending_request_id = cmd.request_id
        self._forward_to_esp32(proto.MsgType.LOCK_COMMAND, cmd)

    def _forward_to_esp32(self, msg_type: proto.MsgType, cmd: proto.LockCommandMsg) -> None:
        if self.send_to_esp32 is None:
            return
        seq = self.esp32_tx_seq.next()
        frame = proto.encode_frame(
            msg_type, proto.FrameFlags.AUTHENTICATED, seq, cmd.pack(), auth_key=self.esp32_link_key
        )
        self.send_to_esp32(frame)

    # ---- ESP32-facing operations ----

    def on_esp32_frame(self, raw: bytes, now_ms: int) -> None:
        try:
            frame = proto.decode_frame(raw, auth_key=self.esp32_link_key)
        except proto.McuFrameError:
            self.log.push(proto.EventType.MALFORMED_PACKET, now_ms, 0)
            return

        seq_result = self.esp32_rx_seq.validate(frame.sequence)
        if seq_result != proto.SeqResult.ACCEPT_NEW:
            if seq_result == proto.SeqResult.REJECT_DUPLICATE:
                self.log.push(proto.EventType.REPLAY_REJECTED, now_ms, frame.sequence)
            return

        if frame.msg_type == int(proto.MsgType.LOCK_STATUS):
            status = proto.LockStatusMsg.unpack(frame.payload)
            self._on_lock_status(status, now_ms)
        elif frame.msg_type == int(proto.MsgType.DOOR_STATUS):
            door = proto.DoorStatusMsg.unpack(frame.payload)
            self.door_state = door.door_state
        elif frame.msg_type == int(proto.MsgType.DEVICE_STATUS):
            status = proto.DeviceStatusMsg.unpack(frame.payload)
            self.battery_percent = status.battery_percent

    def _on_lock_status(self, status: proto.LockStatusMsg, now_ms: int) -> None:
        was_unlocking = self.ac.state == AcState.UNLOCKING
        was_locking = self.ac.state == AcState.LOCKING
        try:
            result = proto.ActuatorResult(status.reason)
        except ValueError:
            result = None

        if result == proto.ActuatorResult.SUCCESS:
            if was_unlocking:
                self.ac.handle_event(AcEvent.ACTUATOR_UNLOCKED, now_ms, status.request_id)
            elif was_locking:
                self.ac.handle_event(AcEvent.ACTUATOR_LOCKED, now_ms, status.request_id)
        elif result == proto.ActuatorResult.TIMEOUT:
            self.ac.handle_event(AcEvent.ACTUATOR_TIMEOUT, now_ms, status.request_id)
        else:
            self.ac.handle_event(AcEvent.ACTUATOR_FAULT, now_ms, status.request_id)

    def on_esp32_comm_failure(self, now_ms: int) -> None:
        """Called when the ESP32 link's retry budget is exhausted (see
        Transport-driven scenarios). Mirrors device_app_tick()'s handling
        of MCU_ERR_RETRY_EXHAUSTED: never let a dead link imply success."""
        self.log.push(proto.EventType.COMMUNICATION_FAILURE, now_ms, 0)
        if self.ac.state in (AcState.UNLOCKING, AcState.LOCKING):
            self.ac.handle_event(AcEvent.ACTUATOR_TIMEOUT, now_ms, self.pending_request_id)

    def tick(self, now_ms: int) -> None:
        self.ac.tick(now_ms)
        self.session.check_timeout(now_ms)
