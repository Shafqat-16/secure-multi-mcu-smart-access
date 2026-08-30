"""Simulated mobile app: the peer side of the 3-way handshake and the
BLE-facing Lock/Unlock command flow, driving a real Nrf52840Device
instance the same way the Flutter app's protocol/session.dart layer
would drive a real BLE peripheral (see mobile/lib/protocol/session.dart).
"""
from __future__ import annotations

import hmac
import os
from dataclasses import dataclass, field
from typing import Callable, Optional

from simulation.device_simulator.crypto import compute_proof, derive_session_key
from simulation.device_simulator.nrf52840_device import Nrf52840AuthError, Nrf52840Device
from tools.protocol_test import mcu_protocol as proto

RandomFn = Callable[[int], bytes]


class MobileAuthResult:
    def __init__(self, ok: bool, error: Optional[Nrf52840AuthError] = None):
        self.ok = ok
        self.error = error


@dataclass
class MobileApp:
    device: Nrf52840Device
    random_fn: RandomFn = field(default=os.urandom)
    session_key: bytes = b""
    established: bool = False
    tx_seq: proto.SequenceGenerator = field(default_factory=proto.SequenceGenerator)
    last_lock_status: Optional[proto.LockStatusMsg] = None

    def authenticate(self, credential_id: int, now_ms: int) -> MobileAuthResult:
        """Runs the full 3-message handshake against self.device. Verifies
        the device's proof independently before revealing the app's own
        proof (a rogue/unpaired device that doesn't know the pairing key
        cannot produce a valid step-2 proof, so the app aborts before
        step 3 rather than trusting an unverified peer)."""
        peer_nonce = self.random_fn(proto.SESSION_NONCE_LEN)
        try:
            device_nonce, device_proof = self.device.authenticate_step1(credential_id, peer_nonce, now_ms)
        except Nrf52840AuthError as exc:
            return MobileAuthResult(False, exc)

        cred = self.device.credentials.find(credential_id)
        if cred is None:
            # We don't have the pairing key ourselves in this branch (an
            # attacker probing with an unknown id) -- there is nothing to
            # verify against, so treat the exchange as failed rather than
            # continuing with a proof we cannot construct correctly.
            return MobileAuthResult(False, Nrf52840AuthError(proto.McuStatus.ERR_NOT_AUTHORIZED, "unknown credential"))

        candidate_key = derive_session_key(peer_nonce, device_nonce, cred.pairing_key)
        expected_device_proof = compute_proof(candidate_key, peer_nonce, device_nonce)
        if not hmac.compare_digest(expected_device_proof, device_proof):
            return MobileAuthResult(False, Nrf52840AuthError(proto.McuStatus.ERR_AUTH_FAILED, "device proof invalid"))

        own_proof = compute_proof(candidate_key, device_nonce, peer_nonce)
        try:
            self.device.authenticate_step2(peer_nonce, own_proof, now_ms)
        except Nrf52840AuthError as exc:
            return MobileAuthResult(False, exc)

        self.session_key = candidate_key
        self.tx_seq = proto.SequenceGenerator()
        self.established = True
        return MobileAuthResult(True)

    def _encode_command(self, msg_type: proto.MsgType, request_id: int, actor_id: int = 1) -> bytes:
        payload = proto.LockCommandMsg(request_id=request_id, actor_id=actor_id).pack()
        flags = proto.FrameFlags.AUTHENTICATED | proto.FrameFlags.REQUIRES_ACK
        return proto.encode_frame(msg_type, flags, self.tx_seq.next(), payload, auth_key=self.session_key)

    def unlock(self, now_ms: int, request_id: int = 1) -> None:
        if not self.established:
            raise Nrf52840AuthError(proto.McuStatus.ERR_SESSION_NOT_READY, "not authenticated")
        self.device.submit_unlock(self._encode_command(proto.MsgType.UNLOCK_COMMAND, request_id), now_ms)

    def lock(self, now_ms: int, request_id: int = 2) -> None:
        if not self.established:
            raise Nrf52840AuthError(proto.McuStatus.ERR_SESSION_NOT_READY, "not authenticated")
        self.device.submit_lock(self._encode_command(proto.MsgType.LOCK_COMMAND, request_id), now_ms)

    def read_status(self) -> dict:
        return {
            "lock_state": self.device.ac.state,
            "door_state": self.device.door_state,
            "battery_percent": self.device.battery_percent,
            "connected": self.device.connected,
        }
