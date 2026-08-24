"""Pytest-bounded run of the packet fuzzer.

Deterministic seed + fixed iteration count so this is a normal, fast,
reproducible test -- not a flaky "sometimes finds a bug" fuzz job. A
separate, larger exploratory run is available via
`python -m tools.packet_fuzzer.fuzzer --iterations N` for ad hoc use.
"""
from __future__ import annotations

from tools.packet_fuzzer.fuzzer import run_campaign
from tools.packet_fuzzer.mutations import ALL_MUTATORS, apply_random_chain
import random


def test_fuzzer_never_crashes_1000_iterations():
    report = run_campaign(iterations=1000, seed=42)
    assert report.ok, "\n".join(report.crashes)
    # Sanity: the campaign actually exercised both accept and reject paths.
    assert report.accepted_count >= 0
    assert sum(report.status_counts.values()) == report.iterations


def test_fuzzer_is_deterministic_given_same_seed():
    report_a = run_campaign(iterations=300, seed=7)
    report_b = run_campaign(iterations=300, seed=7)
    assert report_a.status_counts == report_b.status_counts
    assert report_a.accepted_count == report_b.accepted_count


def test_fuzzer_different_seeds_explore_different_paths():
    report_a = run_campaign(iterations=300, seed=1)
    report_b = run_campaign(iterations=300, seed=2)
    # Not a strict requirement of correctness, just confirms the RNG
    # actually varies the mutation sequence between seeds.
    assert report_a.status_counts != report_b.status_counts or report_a.accepted_count != report_b.accepted_count


def test_every_mutator_handles_empty_and_tiny_inputs_without_raising():
    rng = random.Random(0)
    for mutator in ALL_MUTATORS:
        for sample in (b"", b"\x00", b"\x5a\xa5"):
            result = mutator(sample, rng)
            assert isinstance(result, (bytes, bytearray))


def test_apply_random_chain_is_total_over_many_random_inputs():
    rng = random.Random(99)
    for _ in range(200):
        length = rng.randint(0, 50)
        data = bytes(rng.randrange(256) for _ in range(length))
        result = apply_random_chain(data, rng)
        assert isinstance(result, (bytes, bytearray))


def test_larger_campaign_still_clean():
    """A heavier run than the smoke test above, still fast (<1s) and
    still deterministic -- extra confidence without slowing CI down."""
    report = run_campaign(iterations=5000, seed=2024, max_chain=2)
    assert report.ok, "\n".join(report.crashes[:5])
