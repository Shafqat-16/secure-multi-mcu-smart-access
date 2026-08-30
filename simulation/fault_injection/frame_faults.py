"""Per-frame fault-injection modes attached to a Transport's fault chain.

Each fault is a small, independent class implementing the same
`apply(frame, rng) -> list[bytes]` contract -- deliberately not one
big if/elif dispatcher, so new fault modes compose freely and each one
is independently unit-testable. The list return type is what lets a
single fault mode express loss (empty list), a clean pass-through
(one-item list) or duplication (multi-item list) uniformly.

Faults are seeded via the `rng` passed in at call time (owned by the
Transport, itself seeded at construction) so an entire fault-injection
campaign is exactly reproducible from one top-level seed.
"""
from __future__ import annotations

import random
from dataclasses import dataclass, field
from typing import List, Optional, Protocol

from tools.protocol_test import mcu_protocol as proto


class FrameFault(Protocol):
    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]: ...


@dataclass
class PacketLossFault:
    """Drops the frame outright with probability `probability`."""

    probability: float = 0.1

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        return [] if rng.random() < self.probability else [frame]


@dataclass
class DuplicationFault:
    """Delivers the frame twice (back to back) with probability `probability`,
    exercising the receiver's sequence-based deduplication."""

    probability: float = 0.1

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        return [frame, frame] if rng.random() < self.probability else [frame]


@dataclass
class CorruptionFault:
    """Flips `bit_flips` random bits somewhere in the frame with
    probability `probability` -- a stand-in for UART line noise / BLE
    interference. Corruption after the header CRC was computed is
    exactly what decode_frame()'s CRC/HMAC checks exist to catch."""

    probability: float = 0.1
    bit_flips: int = 1

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        if rng.random() >= self.probability or not frame:
            return [frame]
        out = bytearray(frame)
        for _ in range(self.bit_flips):
            idx = rng.randrange(len(out))
            out[idx] ^= 1 << rng.randrange(8)
        return [bytes(out)]


@dataclass
class InvalidAuthFault:
    """Flips a bit inside the trailing AUTH_TAG of an authenticated frame
    with probability `probability`, simulating "invalid authentication"
    (e.g. a stale/wrong session key) without touching anything else about
    the frame -- header CRC still passes, only the HMAC tag is wrong."""

    probability: float = 0.1

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        if rng.random() >= self.probability or len(frame) < proto.HEADER_LEN:
            return [frame]
        flags = frame[4]
        # A frame genuinely carrying an auth tag is at least a full header
        # plus AUTH_TAG_LEN bytes long; anything shorter that merely has
        # the AUTHENTICATED bit set (e.g. truncated/malformed) has no real
        # tag region to corrupt, so leave it alone rather than flipping a
        # bit inside the header or payload by mistake.
        if not (flags & proto.FrameFlags.AUTHENTICATED) or len(frame) < proto.HEADER_LEN + proto.AUTH_TAG_LEN:
            return [frame]
        out = bytearray(frame)
        idx = len(out) - 1 - rng.randrange(proto.AUTH_TAG_LEN)
        out[idx] ^= 1 << rng.randrange(8)
        return [bytes(out)]


@dataclass
class ReorderFault:
    """Holds back the current frame with probability `probability` and
    releases it on the *next* apply() call, after whatever frame comes
    next -- a deterministic, stateful way to express "these two frames
    were delivered out of order" without needing timestamped delivery
    scheduling."""

    probability: float = 0.1
    _held: Optional[bytes] = field(default=None, init=False, repr=False)

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        result: List[bytes] = []
        if self._held is not None:
            result.append(self._held)
            self._held = None

        if rng.random() < self.probability:
            self._held = frame
            return result  # frame held back; may be empty this round
        result.append(frame)
        return result


@dataclass
class ReplayFault:
    """Remembers frames it has seen and, with probability `probability`,
    re-injects a previously-seen frame alongside the current one --
    simulating an attacker (or a buggy retransmit path) resending an old
    captured frame verbatim. Exercises SequenceTracker/session replay
    rejection downstream."""

    probability: float = 0.1
    history_limit: int = 16
    _history: List[bytes] = field(default_factory=list, init=False, repr=False)

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        out = [frame]
        if self._history and rng.random() < self.probability:
            out.append(rng.choice(self._history))
        self._history.append(frame)
        if len(self._history) > self.history_limit:
            self._history.pop(0)
        return out


@dataclass
class FaultChain:
    """Composes a list of FrameFault instances, applying them in order.
    Each stage may turn one frame into zero, one, or many frames; later
    stages see every frame the earlier stages produced, so faults
    compose naturally (e.g. Duplication then Corruption can corrupt only
    one of the two duplicates)."""

    faults: List[FrameFault] = field(default_factory=list)

    def apply(self, frame: bytes, rng: random.Random) -> List[bytes]:
        frames = [frame]
        for fault in self.faults:
            next_frames: List[bytes] = []
            for f in frames:
                next_frames.extend(fault.apply(f, rng))
            frames = next_frames
        return frames
