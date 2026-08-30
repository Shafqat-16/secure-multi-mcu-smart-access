"""Unit tests for session.py, focused on the mutual-handshake math and the
authenticated-frame enforcement gap that was found and fixed while wiring
up the end-to-end scenarios (see test_decode_command_rejects_unauthenticated_frame)."""
from __future__ import annotations

import pytest

from simulation.device_simulator.credential_store import CredentialStore
from simulation.device_simulator.crypto import compute_proof, derive_session_key
from simulation.device_simulator.session import SessionContext, SessionError, SessionState
from tools.protocol_test import mcu_protocol as proto

PAIRING_KEY = bytes(range(32))
CREDENTIAL_ID = 7


def _make_store() -> CredentialStore:
    store = CredentialStore()
    store.add(CREDENTIAL_ID, PAIRING_KEY)
    return store


def _complete_handshake(ctx: SessionContext, store: CredentialStore, now_ms: int = 0) -> bytes:
    peer_nonce = b"\x11" * proto.SESSION_NONCE_LEN
    device_nonce, device_proof = ctx.begin_auth(store, CREDENTIAL_ID, peer_nonce, now_ms)
    session_key = derive_session_key(peer_nonce, device_nonce, PAIRING_KEY)
    assert compute_proof(session_key, peer_nonce, device_nonce) == device_proof
    peer_proof = compute_proof(session_key, device_nonce, peer_nonce)
    status = ctx.complete_auth(now_ms, peer_nonce, peer_proof)
    assert status == proto.McuStatus.OK
    return session_key


def test_full_handshake_establishes_matching_session_key():
    ctx = SessionContext()
    store = _make_store()
    session_key = _complete_handshake(ctx, store)
    assert ctx.state == SessionState.ESTABLISHED
    assert ctx.session_key == session_key


def test_wrong_pairing_key_never_establishes():
    ctx = SessionContext()
    store = _make_store()
    peer_nonce = b"\x22" * proto.SESSION_NONCE_LEN
    device_nonce, _device_proof = ctx.begin_auth(store, CREDENTIAL_ID, peer_nonce, 0)
    wrong_key = derive_session_key(peer_nonce, device_nonce, b"\xff" * 32)
    bad_proof = compute_proof(wrong_key, device_nonce, peer_nonce)
    status = ctx.complete_auth(0, peer_nonce, bad_proof)
    assert status == proto.McuStatus.ERR_AUTH_FAILED
    assert ctx.state == SessionState.IDLE


def test_decode_command_rejects_unauthenticated_frame():
    """Regression test: decode_command() must not trust a frame whose own
    FLAGS byte clears AUTHENTICATED, even though decode_frame() itself
    happily returns such a frame without checking any tag at all."""
    ctx = SessionContext()
    store = _make_store()
    _complete_handshake(ctx, store)

    payload = proto.LockCommandMsg(request_id=1, actor_id=1).pack()
    unauthenticated_frame = proto.encode_frame(proto.MsgType.UNLOCK_COMMAND, 0, 0, payload)

    with pytest.raises(SessionError) as exc_info:
        ctx.decode_command(0, unauthenticated_frame)
    assert exc_info.value.status == proto.McuStatus.ERR_AUTH_TAG_MISMATCH


def test_decode_command_accepts_properly_authenticated_frame():
    ctx = SessionContext()
    store = _make_store()
    _complete_handshake(ctx, store)

    frame_bytes = ctx.encode_command(proto.MsgType.HEARTBEAT, b"")
    decoded = ctx.decode_command(0, frame_bytes)
    assert decoded.authenticated


def test_replay_of_authenticated_frame_rejected():
    ctx = SessionContext()
    store = _make_store()
    _complete_handshake(ctx, store)

    frame_bytes = ctx.encode_command(proto.MsgType.HEARTBEAT, b"")
    ctx.decode_command(0, frame_bytes)
    with pytest.raises(SessionError) as exc_info:
        ctx.decode_command(0, frame_bytes)
    assert exc_info.value.status == proto.McuStatus.ERR_SEQUENCE_DUPLICATE
