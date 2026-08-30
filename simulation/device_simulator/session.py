"""Python mirror of nrf52840/security/session.h: mutual challenge/response
authentication, per-session key derivation, replay protection and
authenticated command framing, from the nRF52840 (responder) side.

Authentication flow (matches session.h's docstring precisely):

    1. Peer -> Device : MSG_AUTH_REQUEST  { credential_id, peer_nonce }
    2. Device -> Peer : MSG_AUTH_RESPONSE { device_nonce,
                                            HMAC(session_key, peer_nonce||device_nonce) }
    3. Peer -> Device : MSG_AUTH_RESPONSE { peer_nonce (echoed),
                                            HMAC(session_key, device_nonce||peer_nonce) }

Both proofs are computed over the *same pair* of nonces but in opposite
byte order, so a naive reflection of the device's own step-2 message
back at it can never satisfy step 3 -- this is why the two `compute_proof`
calls below swap argument order rather than sharing one helper call.

session_key is derived fresh per attempt via HKDF-SHA256 over both
nonces (see crypto.py), so a leaked session key from one session never
exposes the long-lived pairing key or any other session.
"""
from __future__ import annotations

import hashlib
import hmac as hmac_module
from dataclasses import dataclass, field
from enum import IntEnum
from typing import Callable

from simulation.device_simulator.credential_store import CredentialStore
from simulation.device_simulator.crypto import compute_proof, derive_session_key
from tools.protocol_test import mcu_protocol as proto

RandomFn = Callable[[int], bytes]


class SessionState(IntEnum):
    IDLE = 0
    CHALLENGE_ISSUED = 1
    ESTABLISHED = 2
    EXPIRED = 3


class SessionError(proto.McuFrameError):
    """Session-layer failures use the same McuStatus enum + exception
    shape as the frame layer, so callers can handle both uniformly."""


def _default_random(n: int) -> bytes:
    import os

    return os.urandom(n)


def _synthetic_key(credential_id: int) -> bytes:
    """Used when credential_id is unknown/revoked, so the exchange still
    proceeds structurally (same code path, same timing) and credential
    existence cannot be inferred from an early exit -- session
    completion will unconditionally fail for it regardless, exactly as
    session.h documents for session_begin_auth()."""
    return hashlib.sha256(b"synthetic-credential-key" + credential_id.to_bytes(4, "little")).digest()


@dataclass
class SessionContext:
    random_fn: RandomFn = field(default=_default_random)
    state: SessionState = SessionState.IDLE
    credential_id: int = 0
    credential_valid: bool = False
    pairing_key: bytes = b""
    session_key: bytes = b""
    device_nonce: bytes = b""
    peer_nonce: bytes = b""
    established_at_ms: int = 0
    rx_seq: proto.SequenceTracker = field(default_factory=proto.SequenceTracker)
    tx_seq: proto.SequenceGenerator = field(default_factory=proto.SequenceGenerator)

    def reset(self) -> None:
        """Explicitly drop back to IDLE, e.g. on BLE disconnect."""
        self.state = SessionState.IDLE
        self.credential_id = 0
        self.credential_valid = False
        self.pairing_key = b""
        self.session_key = b""
        self.device_nonce = b""
        self.peer_nonce = b""
        self.established_at_ms = 0
        self.rx_seq = proto.SequenceTracker()
        self.tx_seq = proto.SequenceGenerator()

    def begin_auth(
        self, store: CredentialStore, credential_id: int, peer_nonce: bytes, now_ms: int
    ) -> tuple[bytes, bytes]:
        """Step 1->2: process an inbound AUTH_REQUEST, return (device_nonce, device_proof)."""
        cred = store.find(credential_id)
        self.credential_valid = cred is not None and store.is_authorized(credential_id)
        pairing_key = cred.pairing_key if cred is not None else _synthetic_key(credential_id)

        self.credential_id = credential_id
        self.pairing_key = pairing_key
        self.peer_nonce = peer_nonce
        self.device_nonce = self.random_fn(proto.SESSION_NONCE_LEN)
        self.session_key = derive_session_key(peer_nonce, self.device_nonce, pairing_key)
        device_proof = compute_proof(self.session_key, self.peer_nonce, self.device_nonce)

        self.state = SessionState.CHALLENGE_ISSUED
        return self.device_nonce, device_proof

    def complete_auth(self, now_ms: int, peer_nonce_echo: bytes, proof: bytes) -> proto.McuStatus:
        """Step 3: verify the peer's return proof and, if valid, establish
        the session. Unconditionally fails for an unknown/revoked
        credential regardless of whether the arithmetic happens to check
        out, per session.h's documented contract."""
        if self.state != SessionState.CHALLENGE_ISSUED:
            return proto.McuStatus.ERR_SESSION_NOT_READY

        if not self.credential_valid:
            self.reset()
            return proto.McuStatus.ERR_NOT_AUTHORIZED

        expected = compute_proof(self.session_key, self.device_nonce, self.peer_nonce)
        echo_ok = hmac_module.compare_digest(peer_nonce_echo, self.peer_nonce)
        proof_ok = hmac_module.compare_digest(proof, expected)
        if not (echo_ok and proof_ok):
            self.reset()
            return proto.McuStatus.ERR_AUTH_FAILED

        self.state = SessionState.ESTABLISHED
        self.established_at_ms = now_ms
        self.rx_seq = proto.SequenceTracker()
        self.tx_seq = proto.SequenceGenerator()
        return proto.McuStatus.OK

    def is_valid(self, now_ms: int) -> bool:
        return self.state == SessionState.ESTABLISHED and (now_ms - self.established_at_ms) < proto.SESSION_TIMEOUT_MS

    def check_timeout(self, now_ms: int) -> None:
        if self.state == SessionState.ESTABLISHED and not self.is_valid(now_ms):
            self.state = SessionState.EXPIRED

    def encode_command(self, msg_type: proto.MsgType, payload: bytes, extra_flags: int = 0) -> bytes:
        if self.state != SessionState.ESTABLISHED:
            raise SessionError(proto.McuStatus.ERR_SESSION_NOT_READY, "session not established")
        flags = proto.FrameFlags.AUTHENTICATED | proto.FrameFlags.REQUIRES_ACK | extra_flags
        seq = self.tx_seq.next()
        return proto.encode_frame(msg_type, flags, seq, payload, auth_key=self.session_key)

    def decode_command(self, now_ms: int, raw: bytes) -> proto.DecodedFrame:
        """Decode + fully validate an inbound authenticated frame: session
        must be ESTABLISHED and unexpired, HMAC tag must verify, and the
        sequence number must pass replay-window validation."""
        self.check_timeout(now_ms)
        if self.state != SessionState.ESTABLISHED:
            raise SessionError(proto.McuStatus.ERR_SESSION_NOT_READY, "session not established")

        frame = proto.decode_frame(raw, auth_key=self.session_key)  # raises McuFrameError on bad CRC/tag/etc.
        if not frame.authenticated:
            # decode_frame() only verifies the HMAC tag when the frame's
            # own FLAGS byte claims AUTHENTICATED; a frame that simply
            # clears that bit sails through with no tag check at all.
            # Since every command on an established session MUST be
            # authenticated, a cleared bit is itself a forgery attempt
            # and must be rejected here, not silently trusted.
            raise SessionError(proto.McuStatus.ERR_AUTH_TAG_MISMATCH, "command frame missing AUTHENTICATED flag")

        result = self.rx_seq.validate(frame.sequence)
        if result == proto.SeqResult.REJECT_DUPLICATE:
            raise SessionError(proto.McuStatus.ERR_SEQUENCE_DUPLICATE, "duplicate/replayed sequence")
        if result == proto.SeqResult.REJECT_TOO_OLD:
            raise SessionError(proto.McuStatus.ERR_SEQUENCE_OLD, "sequence number too old")

        return frame
