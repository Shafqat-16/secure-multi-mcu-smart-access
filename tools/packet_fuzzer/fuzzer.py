#!/usr/bin/env python3
"""Fault-injection fuzzer for mcu_protocol.decode_frame().

This directly validates the project's "malformed MCU packet" fault-
handling requirement: decode_frame() is fed thousands of mutated frames
(bit flips, truncation, corrupted length/sync/CRC/sequence/auth-tag
fields, and pure random noise -- see mutations.py) and must NEVER crash,
hang, or raise anything other than a well-defined McuFrameError carrying
a McuStatus. A hang is structurally impossible here since decode_frame()
is a bounded, loop-free function over a fixed-size buffer, but we still
assert termination implicitly by the campaign completing at all.

Runnable two ways:
  * As a bounded, deterministic pytest case (see test_packet_fuzzer.py) --
    fast enough to run on every test invocation.
  * As a standalone script for a larger exploratory run:
        python -m tools.packet_fuzzer.fuzzer --iterations 50000 --seed 1
"""
from __future__ import annotations

import argparse
import random
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Dict, List, Optional

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.packet_fuzzer.mutations import apply_random_chain
from tools.protocol_test import mcu_protocol as proto

# A small, fixed corpus of validly-encoded seed frames covering a spread
# of message types, flag combinations and payload sizes -- mutations are
# always applied to one of these, never to an empty buffer, so the
# fuzzer spends its budget near "almost valid" frames (the higher-value
# region for finding parser bugs) rather than only on pure noise.
_AUTH_KEY = b"fuzzer-session-key"


def _build_seed_corpus() -> List[bytes]:
    seeds = [
        proto.encode_frame(proto.MsgType.HELLO, 0, 1, proto.HelloMsg(1, 2, 42).pack()),
        proto.encode_frame(
            proto.MsgType.DEVICE_STATUS,
            0,
            2,
            proto.DeviceStatusMsg(50, 1, 0, 0, 1000).pack(),
        ),
        proto.encode_frame(
            proto.MsgType.UNLOCK_COMMAND,
            proto.FrameFlags.AUTHENTICATED | proto.FrameFlags.REQUIRES_ACK,
            3,
            proto.LockCommandMsg(1, 9).pack(),
            auth_key=_AUTH_KEY,
        ),
        proto.encode_frame(
            proto.MsgType.TELEMETRY,
            0,
            4,
            proto.TelemetryMsg(
                [proto.TelemetrySample(i, 1, i * 3) for i in range(8)]
            ).pack(),
        ),
        proto.encode_frame(proto.MsgType.NACK, 0, 5, proto.NackMsg(1, 4).pack()),
        proto.encode_frame(
            proto.MsgType.AUTH_REQUEST,
            0,
            6,
            proto.AuthRequestMsg(1, bytes(range(16))).pack(),
        ),
        proto.encode_frame(proto.MsgType.ACK, proto.FrameFlags.PRIORITY_HIGH, 7, proto.AckMsg(6).pack()),
        b"",  # degenerate seed: empty buffer
        bytes([proto.SYNC0, proto.SYNC1]),  # degenerate seed: sync only
    ]
    return seeds


@dataclass
class FuzzReport:
    iterations: int
    seed: int
    status_counts: Dict[str, int] = field(default_factory=dict)
    accepted_count: int = 0
    crashes: List[str] = field(default_factory=list)

    @property
    def ok(self) -> bool:
        """True iff decode_frame() never misbehaved: no crash means every
        single mutated input was handled by either a clean accept or a
        McuFrameError -- nothing else ever escaped."""
        return not self.crashes

    def summary_line(self) -> str:
        return (
            f"fuzzer: {self.iterations} iterations, seed={self.seed}, "
            f"accepted={self.accepted_count}, rejected={self.iterations - self.accepted_count}, "
            f"crashes={len(self.crashes)}"
        )


def run_campaign(iterations: int, seed: int, max_chain: int = 3) -> FuzzReport:
    """Run `iterations` mutate-then-decode trials with a deterministic RNG.

    Determinism (fixed seed) is essential here, not a nicety: a fuzz
    failure must be exactly reproducible so a bug found by this harness
    can be turned into a permanent regression test, rather than being an
    unreproducible one-off log line.
    """
    rng = random.Random(seed)
    corpus = _build_seed_corpus()
    report = FuzzReport(iterations=iterations, seed=seed)

    for i in range(iterations):
        base = corpus[rng.randrange(len(corpus))]
        mutated = apply_random_chain(base, rng, max_chain=max_chain)

        # Half the time exercise the authenticated decode path (with the
        # matching key, a wrong key, and no key) so auth-tag verification
        # code is under fuzz pressure too, not just the framing/CRC path.
        key_choice = rng.random()
        auth_key: Optional[bytes]
        if key_choice < 0.4:
            auth_key = _AUTH_KEY
        elif key_choice < 0.6:
            auth_key = b"wrong-key-entirely"
        else:
            auth_key = None

        try:
            proto.decode_frame(mutated, auth_key=auth_key)
        except proto.McuFrameError as exc:
            name = exc.status.name
            report.status_counts[name] = report.status_counts.get(name, 0) + 1
        except Exception as exc:  # noqa: BLE001 -- deliberately broad: this IS the assertion
            report.crashes.append(
                f"iteration {i}: base={base.hex()} mutated={mutated.hex()} "
                f"raised {type(exc).__name__}: {exc!r}"
            )
        else:
            report.accepted_count += 1
            report.status_counts["OK"] = report.status_counts.get("OK", 0) + 1

    return report


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--iterations", type=int, default=5000)
    parser.add_argument("--seed", type=int, default=1234)
    parser.add_argument("--max-chain", type=int, default=3, help="max mutators chained per iteration")
    args = parser.parse_args(argv)

    report = run_campaign(args.iterations, args.seed, max_chain=args.max_chain)

    print(report.summary_line())
    for status, count in sorted(report.status_counts.items(), key=lambda kv: -kv[1]):
        print(f"  {status:28s} {count}")

    if not report.ok:
        print(f"\nFOUND {len(report.crashes)} CRASH(ES):", file=sys.stderr)
        for line in report.crashes[:20]:
            print(f"  {line}", file=sys.stderr)
        return 1

    print("\nno crashes: decode_frame() only ever returned cleanly or raised McuFrameError")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
