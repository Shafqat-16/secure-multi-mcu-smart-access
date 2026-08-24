"""Tests for tools/memory_report/.

These deliberately exercise the real gcc probe path (skipping if gcc is
genuinely unavailable) rather than mocking it out, because the entire
point of this tool is that its numbers are real compiler output.
"""
from __future__ import annotations

import shutil

import pytest

from tools.memory_report.report import (
    PROBE_STRUCTS,
    WIRE_SIZE_TABLE,
    build_and_run_probe,
    generate_report,
    render_markdown,
)

pytestmark = pytest.mark.skipif(shutil.which("gcc") is None, reason="gcc not available on this host")


def test_build_and_run_probe_returns_a_size_for_every_struct():
    sizes = build_and_run_probe()
    for s in PROBE_STRUCTS:
        assert s.label in sizes, f"missing sizeof() result for {s.label}"
        assert sizes[s.label] > 0


def test_probed_sizes_are_at_least_the_wire_size_where_comparable():
    """In-memory struct size must never be *smaller* than what actually
    goes on the wire -- that would indicate a payload field was dropped
    from the struct definition."""
    sizes = build_and_run_probe()
    assert sizes["msg_hello_t"] >= 6  # HELLO wire size
    assert sizes["msg_auth_request_t"] >= 20  # AUTH_REQUEST wire size
    assert sizes["msg_auth_response_t"] >= 48  # AUTH_RESPONSE wire size
    assert sizes["event_record_t"] >= 9  # event_record_t wire size


def test_mcu_frame_t_is_large_enough_for_max_frame():
    """mcu_frame_t must be able to hold a maximum-size payload plus the
    full auth tag -- undersizing this would be a buffer overflow waiting
    to happen on the real MCU targets."""
    sizes = build_and_run_probe()
    assert sizes["mcu_frame_t"] >= 128 + 8  # MAX_PAYLOAD_LEN + AUTH_TAG_LEN


def test_render_markdown_includes_both_sections():
    sizes = build_and_run_probe()
    markdown = render_markdown(sizes, None)
    assert "## Wire sizes" in markdown
    assert "## In-memory `sizeof()`" in markdown
    assert "mcu_frame_t" in markdown
    for name, _ in WIRE_SIZE_TABLE:
        assert name in markdown


def test_render_markdown_labels_missing_gcc_honestly():
    markdown = render_markdown(None, "gcc not found on PATH")
    assert "NOT independently verified" in markdown
    assert "gcc not found on PATH" in markdown


def test_generate_report_end_to_end():
    report = generate_report()
    assert "# Memory / Wire-Size Report" in report
    assert len(report) > 500
