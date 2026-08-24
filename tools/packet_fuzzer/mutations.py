"""Composable frame mutators for the packet fuzzer.

Each mutator is a small, independent callable `(data: bytes, rng:
random.Random) -> bytes` that applies exactly one kind of corruption.
Keeping them as a flat list of single-purpose functions (rather than one
big if/elif dispatcher) means new fault modes can be added without
touching existing ones, and the fuzz engine can freely compose multiple
mutators per iteration to reach deeper, more realistic corruption states
(e.g. "truncated AND sequence-tampered", mirroring what an unreliable
UART link can actually do to a frame in one hop).

Every mutator must be total: it must return *some* bytes object for
*any* input bytes (including empty), because the fuzzer intentionally
feeds already-mutated (possibly degenerate) output back through further
mutators/decode_frame(). A mutator that raises on edge-case input would
itself be a bug in the test harness, not a finding about mcu_protocol.py.
"""
from __future__ import annotations

import random
from typing import Callable, List

Mutator = Callable[[bytes, random.Random], bytes]


def bit_flip(data: bytes, rng: random.Random) -> bytes:
    """Flip 1-3 random bits anywhere in the frame."""
    if not data:
        return data
    out = bytearray(data)
    for _ in range(rng.randint(1, 3)):
        idx = rng.randrange(len(out))
        bit = 1 << rng.randrange(8)
        out[idx] ^= bit
    return bytes(out)


def byte_corrupt(data: bytes, rng: random.Random) -> bytes:
    """Overwrite a random byte with a random value."""
    if not data:
        return data
    out = bytearray(data)
    out[rng.randrange(len(out))] = rng.randrange(256)
    return bytes(out)


def truncate(data: bytes, rng: random.Random) -> bytes:
    """Cut the frame short, anywhere from 0 bytes to len-1 bytes."""
    if not data:
        return data
    cut = rng.randrange(len(data))
    return data[:cut]


def extend_garbage(data: bytes, rng: random.Random) -> bytes:
    """Append trailing junk bytes (simulates a framer that over-read)."""
    extra = bytes(rng.randrange(256) for _ in range(rng.randint(1, 16)))
    return data + extra


def corrupt_sync_bytes(data: bytes, rng: random.Random) -> bytes:
    """Corrupt SYNC0 and/or SYNC1 (offsets 0-1)."""
    if len(data) < 2:
        return data
    out = bytearray(data)
    if rng.random() < 0.5:
        out[0] ^= 0xFF
    else:
        out[1] ^= 0xFF
    return bytes(out)


def corrupt_length_field(data: bytes, rng: random.Random) -> bytes:
    """Randomize the PAYLOAD_LENGTH byte (offset 7) without touching the
    actual payload bytes present -- a classic "lied about its own size"
    malformed frame."""
    if len(data) < 8:
        return data
    out = bytearray(data)
    out[7] = rng.randrange(256)
    return bytes(out)


def corrupt_header_crc(data: bytes, rng: random.Random) -> bytes:
    """Randomize the HEADER_CRC16 field (offset 8-9)."""
    if len(data) < 10:
        return data
    out = bytearray(data)
    out[8] = rng.randrange(256)
    out[9] = rng.randrange(256)
    return bytes(out)


def tamper_sequence(data: bytes, rng: random.Random) -> bytes:
    """Randomize the SEQUENCE field (offset 5-6) -- note this alone does
    NOT invalidate header CRC coverage... wait, it does: CRC covers bytes
    [0:8), which includes the sequence field, so this mutator alone will
    almost always also trip a CRC mismatch. That's intentional: it
    exercises the "attacker tampers with sequence in transit" path and
    confirms the header CRC (not sequence validation) is what catches it
    at the frame layer -- sequence-level replay is a separate concern
    handled by SequenceTracker, not decode_frame()."""
    if len(data) < 7:
        return data
    out = bytearray(data)
    out[5] = rng.randrange(256)
    out[6] = rng.randrange(256)
    return bytes(out)


def corrupt_auth_tag(data: bytes, rng: random.Random) -> bytes:
    """Flip a bit somewhere in the trailing 8 bytes, on the assumption
    the frame is authenticated (harmless no-op shape-wise if it's short;
    decode_frame() will reject it for some other reason instead)."""
    if len(data) < 8:
        return data
    out = bytearray(data)
    idx = len(out) - 1 - rng.randrange(min(8, len(out)))
    out[idx] ^= 1 << rng.randrange(8)
    return bytes(out)


def corrupt_msg_type(data: bytes, rng: random.Random) -> bytes:
    """Overwrite the MESSAGE_TYPE byte (offset 3) with an out-of-range value."""
    if len(data) < 4:
        return data
    out = bytearray(data)
    out[3] = rng.choice([0x00, 0x7F, 0xFE, 0xFF])
    return bytes(out)


def corrupt_version(data: bytes, rng: random.Random) -> bytes:
    """Overwrite the VERSION byte (offset 2)."""
    if len(data) < 3:
        return data
    out = bytearray(data)
    out[2] = rng.choice([0, 2, 99, 255])
    return bytes(out)


def random_bytes(data: bytes, rng: random.Random) -> bytes:
    """Ignore `data` entirely and return a completely random buffer --
    the "line noise with no valid structure at all" case."""
    length = rng.randint(0, 200)
    return bytes(rng.randrange(256) for _ in range(length))


ALL_MUTATORS: List[Mutator] = [
    bit_flip,
    byte_corrupt,
    truncate,
    extend_garbage,
    corrupt_sync_bytes,
    corrupt_length_field,
    corrupt_header_crc,
    tamper_sequence,
    corrupt_auth_tag,
    corrupt_msg_type,
    corrupt_version,
    random_bytes,
]


def apply_random_chain(data: bytes, rng: random.Random, max_chain: int = 3) -> bytes:
    """Apply between 1 and `max_chain` randomly chosen mutators in sequence."""
    mutated = data
    for _ in range(rng.randint(1, max_chain)):
        mutator = rng.choice(ALL_MUTATORS)
        mutated = mutator(mutated, rng)
    return mutated
