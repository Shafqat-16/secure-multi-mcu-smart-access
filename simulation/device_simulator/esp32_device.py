"""Python mirror of esp32/safety/lock_sm.c (the authoritative lock/door
state machine) plus a thin command-validation + actuator layer, wrapped
into an `Esp32Device` that the simulation drives over the same UART wire
format used by the real firmware (see protocol_simulator/node_esp32.py).

Faithfully reproduces the safety invariants documented in lock_sm.h:
  1. LOCK is only driven when the door is *positively* confirmed closed
     (DOOR_UNKNOWN counts as "not closed").
  2. Door opening while LOCKED always forces FAULT.
  3. A comms timeout can never produce an implicit UNLOCKED.
  4. Invalid/malformed commands are absorbed without a state change.
  5. A simulated watchdog reset boots into FAULT, not LOCKED.
"""
from __future__ import annotations

from dataclasses import dataclass, field
from enum import IntEnum
from typing import Optional

from simulation.device_simulator.event_log import EventLog
from tools.protocol_test import mcu_protocol as proto


class LockState(IntEnum):
    LOCKED = 0
    UNLOCKING = 1
    UNLOCKED = 2
    LOCKING = 3
    JAMMED = 4
    FAULT = 5


class DoorState(IntEnum):
    UNKNOWN = 0
    CLOSED = 1
    OPEN = 2


class LockEvent(IntEnum):
    CMD_LOCK = 0
    CMD_UNLOCK = 1
    ACTUATOR_CONFIRMED_LOCKED = 2
    ACTUATOR_CONFIRMED_UNLOCKED = 3
    ACTUATOR_TIMEOUT = 4
    ACTUATOR_FAULT = 5
    DOOR_OPENED = 6
    DOOR_CLOSED = 7
    SENSOR_DISAGREEMENT = 8
    COMM_TIMEOUT = 9
    INVALID_COMMAND = 10
    JAM_CLEARED = 11
    FAULT_CLEARED = 12
    BOOT_CONFIRM_LOCKED = 13
    BOOT_CONFIRM_UNLOCKED = 14
    # internal-only, synthesized by handle_event(), never passed in directly
    _INTERNAL_LOCK_BLOCKED_DOOR_OPEN = 100
    _INTERNAL_UNEXPECTED_DOOR_OPEN = 101


ACTUATOR_TIMEOUT_MS = 4000

_TRANSITIONS = {
    (LockState.LOCKED, LockEvent.CMD_UNLOCK): LockState.UNLOCKING,
    (LockState.UNLOCKING, LockEvent.ACTUATOR_CONFIRMED_UNLOCKED): LockState.UNLOCKED,
    (LockState.UNLOCKING, LockEvent.ACTUATOR_TIMEOUT): LockState.FAULT,
    (LockState.UNLOCKING, LockEvent.ACTUATOR_FAULT): LockState.FAULT,
    (LockState.UNLOCKED, LockEvent.CMD_LOCK): LockState.LOCKING,
    (LockState.LOCKING, LockEvent.ACTUATOR_CONFIRMED_LOCKED): LockState.LOCKED,
    (LockState.LOCKING, LockEvent.ACTUATOR_TIMEOUT): LockState.FAULT,
    (LockState.LOCKING, LockEvent.ACTUATOR_FAULT): LockState.FAULT,
    (LockState.UNLOCKED, LockEvent._INTERNAL_LOCK_BLOCKED_DOOR_OPEN): LockState.JAMMED,
    (LockState.LOCKED, LockEvent._INTERNAL_UNEXPECTED_DOOR_OPEN): LockState.FAULT,
    (LockState.LOCKED, LockEvent.SENSOR_DISAGREEMENT): LockState.JAMMED,
    (LockState.UNLOCKED, LockEvent.SENSOR_DISAGREEMENT): LockState.JAMMED,
    (LockState.UNLOCKED, LockEvent.COMM_TIMEOUT): LockState.FAULT,
    (LockState.UNLOCKING, LockEvent.COMM_TIMEOUT): LockState.FAULT,
    (LockState.JAMMED, LockEvent.JAM_CLEARED): LockState.LOCKED,
    (LockState.JAMMED, LockEvent.CMD_UNLOCK): LockState.UNLOCKING,
    (LockState.FAULT, LockEvent.FAULT_CLEARED): LockState.LOCKED,
    (LockState.FAULT, LockEvent.BOOT_CONFIRM_LOCKED): LockState.LOCKED,
    (LockState.FAULT, LockEvent.BOOT_CONFIRM_UNLOCKED): LockState.UNLOCKED,
}


@dataclass
class LockSM:
    log: EventLog
    booted_after_watchdog_reset: bool = False
    state: LockState = field(init=False)
    door_position: DoorState = field(default=DoorState.UNKNOWN, init=False)
    state_entered_ms: int = field(default=0, init=False)
    pending_request_id: int = field(default=0, init=False)

    def __post_init__(self) -> None:
        self.state = LockState.FAULT if self.booted_after_watchdog_reset else LockState.LOCKED
        if self.booted_after_watchdog_reset:
            self.log.push(proto.EventType.WATCHDOG_RESET, 0, 0)

    def handle_event(self, evt: LockEvent, now_ms: int, request_id: int = 0) -> proto.McuStatus:
        effective = evt

        if evt == LockEvent.DOOR_OPENED:
            if self.door_position == DoorState.OPEN:
                return proto.McuStatus.OK
            self.door_position = DoorState.OPEN
            self.log.push(proto.EventType.DOOR_OPEN, now_ms, int(self.state))
            if self.state != LockState.LOCKED:
                return proto.McuStatus.OK
            effective = LockEvent._INTERNAL_UNEXPECTED_DOOR_OPEN
        elif evt == LockEvent.DOOR_CLOSED:
            if self.door_position == DoorState.CLOSED:
                return proto.McuStatus.OK
            self.door_position = DoorState.CLOSED
            self.log.push(proto.EventType.DOOR_CLOSED, now_ms, int(self.state))
            return proto.McuStatus.OK
        elif evt == LockEvent.CMD_LOCK:
            if self.door_position != DoorState.CLOSED:
                effective = LockEvent._INTERNAL_LOCK_BLOCKED_DOOR_OPEN

        next_state = _TRANSITIONS.get((self.state, effective))
        if next_state is None:
            if evt == LockEvent.COMM_TIMEOUT:
                self.log.push(proto.EventType.COMMUNICATION_FAILURE, now_ms, int(self.state))
                return proto.McuStatus.OK
            if evt == LockEvent.INVALID_COMMAND:
                self.log.push(proto.EventType.MALFORMED_PACKET, now_ms, int(self.state))
                return proto.McuStatus.OK
            return proto.McuStatus.ERR_STATE_TRANSITION

        old_state = self.state
        self.state = next_state
        self.state_entered_ms = now_ms
        if request_id:
            self.pending_request_id = request_id

        if effective == LockEvent.ACTUATOR_CONFIRMED_LOCKED:
            self.log.push(proto.EventType.LOCK_SUCCESS, now_ms, self.pending_request_id)
        elif effective == LockEvent.ACTUATOR_CONFIRMED_UNLOCKED:
            self.log.push(proto.EventType.UNLOCK_SUCCESS, now_ms, self.pending_request_id)
        elif effective in (LockEvent.ACTUATOR_TIMEOUT, LockEvent.ACTUATOR_FAULT):
            self.log.push(proto.EventType.MOTOR_FAULT, now_ms, int(old_state))
            if old_state == LockState.UNLOCKING:
                self.log.push(proto.EventType.UNLOCK_DENIED, now_ms, self.pending_request_id)
            elif old_state == LockState.LOCKING:
                self.log.push(proto.EventType.LOCK_DENIED, now_ms, self.pending_request_id)
        elif effective == LockEvent._INTERNAL_LOCK_BLOCKED_DOOR_OPEN:
            self.log.push(proto.EventType.LOCK_DENIED, now_ms, self.pending_request_id)
        elif effective == LockEvent.SENSOR_DISAGREEMENT:
            self.log.push(proto.EventType.MOTOR_FAULT, now_ms, int(old_state))

        return proto.McuStatus.OK

    def tick(self, now_ms: int) -> None:
        if self.state not in (LockState.LOCKING, LockState.UNLOCKING):
            return
        if now_ms - self.state_entered_ms >= ACTUATOR_TIMEOUT_MS:
            self.handle_event(LockEvent.ACTUATOR_TIMEOUT, now_ms, 0)


@dataclass
class ActuatorFaultInjection:
    """Fault modes an operator/test can arm for the next commanded motion."""
    stuck: bool = False        # motor never reports completion -> relies on lock_sm_tick timeout
    hard_fault: bool = False   # motor reports a hard fault immediately


@dataclass
class Esp32Device:
    """Combines LockSM with command validation and an injectable actuator,
    modeling the ESP32's communication + safety layers together (the
    simulator does not need the ESP32's UART-framing/HAL detail, only its
    externally observable command-validation and safety behavior)."""

    log: EventLog = field(default_factory=EventLog)
    booted_after_watchdog_reset: bool = False
    sm: LockSM = field(init=False)
    fault: ActuatorFaultInjection = field(default_factory=ActuatorFaultInjection)
    link_key: bytes = field(default=b"")  # set to match Nrf52840Device.esp32_link_key by the harness
    rx_seq: proto.SequenceTracker = field(default_factory=proto.SequenceTracker)
    tx_seq: proto.SequenceGenerator = field(default_factory=proto.SequenceGenerator)

    def __post_init__(self) -> None:
        self.sm = LockSM(self.log, self.booted_after_watchdog_reset)

    def _reject(self, seq_or_none: Optional[int], reason: proto.NackReason) -> bytes:
        nack = proto.NackMsg(reason=int(reason), rejected_seq=seq_or_none or 0)
        return proto.encode_frame(
            proto.MsgType.NACK, proto.FrameFlags.AUTHENTICATED, self.tx_seq.next(), nack.pack(), auth_key=self.link_key
        )

    def handle_uart_frame(self, raw: bytes, now_ms: int) -> Optional[bytes]:
        """Processes one inbound frame from the nRF52840 link. Returns the
        frame to send back (ACK/NACK, or a status update), or None if the
        frame was not addressed to a command this device acts on.

        Mirrors command_validator.c: integrity/sequence already verified
        by decode_frame() below; a redundant/out-of-context command is
        still rejected with NACK even though it "parses" fine -- the
        device never blindly executes just because a frame was well-formed.
        """
        try:
            frame = proto.decode_frame(raw, auth_key=self.link_key)
        except proto.McuFrameError:
            self.sm.handle_event(LockEvent.INVALID_COMMAND, now_ms)
            return None

        seq_result = self.rx_seq.validate(frame.sequence)
        if seq_result != proto.SeqResult.ACCEPT_NEW:
            return None  # duplicate/old: silently drop, exactly like the real link's dedup

        if frame.msg_type not in (proto.MsgType.LOCK_COMMAND, proto.MsgType.UNLOCK_COMMAND):
            return None

        cmd = proto.LockCommandMsg.unpack(frame.payload)
        is_unlock = frame.msg_type == proto.MsgType.UNLOCK_COMMAND

        if is_unlock and self.sm.state in (LockState.UNLOCKED, LockState.UNLOCKING):
            return self._reject(frame.sequence, proto.NackReason.BUSY)
        if (not is_unlock) and self.sm.state in (LockState.LOCKED, LockState.LOCKING):
            return self._reject(frame.sequence, proto.NackReason.BUSY)

        evt = LockEvent.CMD_UNLOCK if is_unlock else LockEvent.CMD_LOCK
        rc = self.sm.handle_event(evt, now_ms, cmd.request_id)
        if rc != proto.McuStatus.OK:
            # Not a legal transition from the current state at all (e.g. a
            # command arriving while FAULT/JAMMED with no recovery path for
            # it) -- reject explicitly rather than reporting a status that
            # implies the command did something.
            return self._reject(frame.sequence, proto.NackReason.BUSY)
        self._drive_actuator(now_ms, cmd.request_id, is_unlock)
        return self._status_frame(cmd.request_id)

    def _drive_actuator(self, now_ms: int, request_id: int, is_unlock: bool) -> None:
        """Simulates the actuator's outcome for the motion just commanded
        (if the command was actually accepted -- a door-blocked LOCK never
        reaches LOCKING, so there's nothing to drive)."""
        if is_unlock and self.sm.state != LockState.UNLOCKING:
            return
        if (not is_unlock) and self.sm.state != LockState.LOCKING:
            return

        if self.fault.hard_fault:
            self.fault.hard_fault = False
            self.sm.handle_event(LockEvent.ACTUATOR_FAULT, now_ms, request_id)
        elif self.fault.stuck:
            pass  # left in motion; a later tick() past ACTUATOR_TIMEOUT_MS resolves it
        else:
            confirm = LockEvent.ACTUATOR_CONFIRMED_UNLOCKED if is_unlock else LockEvent.ACTUATOR_CONFIRMED_LOCKED
            self.sm.handle_event(confirm, now_ms, request_id)

    def _status_frame(self, request_id: int) -> bytes:
        if self.sm.state in (LockState.LOCKED, LockState.UNLOCKED):
            reason = proto.ActuatorResult.SUCCESS
        elif self.sm.state == LockState.FAULT:
            reason = proto.ActuatorResult.TIMEOUT
        elif self.sm.state == LockState.JAMMED:
            reason = proto.ActuatorResult.JAMMED
        else:
            reason = proto.ActuatorResult.REJECTED
        status = proto.LockStatusMsg(state=int(self.sm.state), reason=int(reason), request_id=request_id)
        return proto.encode_frame(
            proto.MsgType.LOCK_STATUS, proto.FrameFlags.AUTHENTICATED, self.tx_seq.next(), status.pack(),
            auth_key=self.link_key,
        )

    def door_open(self, now_ms: int) -> None:
        self.sm.handle_event(LockEvent.DOOR_OPENED, now_ms)

    def door_closed(self, now_ms: int) -> None:
        self.sm.handle_event(LockEvent.DOOR_CLOSED, now_ms)

    def tick(self, now_ms: int) -> Optional[bytes]:
        old_state = self.sm.state
        self.sm.tick(now_ms)
        if self.sm.state != old_state:
            return self._status_frame(self.sm.pending_request_id)
        return None
