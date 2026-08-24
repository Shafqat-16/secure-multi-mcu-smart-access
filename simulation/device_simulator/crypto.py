"""Session-key derivation and proof primitives for the mutual
challenge/response authentication flow described in
nrf52840/security/session.h.

Deliberately built only on hashlib/hmac (stdlib) -- HKDF-SHA256 (RFC
5869) is implemented here from its two documented primitives
(HMAC-extract, HMAC-expand) rather than hand-rolling any hashing, per
project policy. This is "real" HKDF, not a simplification: it will
produce the same output as any other RFC 5869-compliant implementation
given the same salt/ikm/info/length.
"""
from __future__ import annotations

import hashlib
import hmac

SHA256_DIGEST_LEN = 32
SESSION_INFO = b"mcu-session-v1"


def hkdf_sha256(salt: bytes, ikm: bytes, info: bytes, length: int) -> bytes:
    """RFC 5869 HKDF-SHA256: Extract-then-Expand.

    `salt` may be empty (RFC 5869 says to use a zero-filled hash-length
    block in that case; hmac.new handles the empty-key case by hashing
    ikm with a zero key internally, which is exactly that behaviour).
    """
    prk = hmac.new(salt, ikm, hashlib.sha256).digest()

    okm = b""
    t = b""
    counter = 1
    while len(okm) < length:
        t = hmac.new(prk, t + info + bytes([counter]), hashlib.sha256).digest()
        okm += t
        counter += 1
    return okm[:length]


def derive_session_key(nonce_a: bytes, nonce_b: bytes, pairing_key: bytes) -> bytes:
    """Session key = HKDF-SHA256(salt=nonce_a||nonce_b, ikm=pairing_key,
    info="mcu-session-v1", 32 bytes). Fresh per authentication attempt --
    a leaked session key never exposes the long-lived pairing key or any
    other session (see session.h's module docstring for the full
    rationale)."""
    return hkdf_sha256(salt=nonce_a + nonce_b, ikm=pairing_key, info=SESSION_INFO, length=SHA256_DIGEST_LEN)


def compute_proof(session_key: bytes, first: bytes, second: bytes) -> bytes:
    """HMAC-SHA256(session_key, first || second), full 32-byte digest
    (msg_auth_response_t's `proof` field is NOT truncated, unlike the
    frame-level AUTH_TAG)."""
    return hmac.new(session_key, first + second, hashlib.sha256).digest()


def constant_time_equal(a: bytes, b: bytes) -> bool:
    return hmac.compare_digest(a, b)
