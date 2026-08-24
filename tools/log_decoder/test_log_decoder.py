"""Tests for tools/log_decoder/."""
from __future__ import annotations

import subprocess
import sys
from pathlib import Path

from tools.log_decoder.decoder import (
    iter_events_from_hex_lines,
    iter_frames_from_hex_lines,
    iter_frames_from_raw_stream,
    render_event_entry,
    render_frame_entry,
)
from tools.protocol_test import mcu_protocol as proto


def _valid_frame(seq=1):
    return proto.encode_frame(proto.MsgType.HEARTBEAT, 0, seq, proto.HeartbeatMsg(100, 50).pack())


def test_iter_frames_from_raw_stream_finds_back_to_back_frames():
    f1 = _valid_frame(1)
    f2 = _valid_frame(2)
    stream = b"\x00\x00\x00" + f1 + b"\x00garbage\x00" + f2
    entries = list(iter_frames_from_raw_stream(stream))
    ok_entries = [e for e in entries if e.ok]
    assert len(ok_entries) == 2
    assert ok_entries[0].frame.sequence == 1
    assert ok_entries[1].frame.sequence == 2


def test_iter_frames_from_raw_stream_resyncs_after_corruption():
    good_a = _valid_frame(5)
    corrupted = bytearray(_valid_frame(6))
    corrupted[8] ^= 0xFF  # break header CRC
    good_b = _valid_frame(7)
    stream = good_a + bytes(corrupted) + good_b
    entries = list(iter_frames_from_raw_stream(stream))
    ok_seqs = [e.frame.sequence for e in entries if e.ok]
    assert ok_seqs.count(5) == 1
    assert ok_seqs.count(7) == 1  # recovered via resync despite the corrupted middle frame
    assert 6 not in ok_seqs  # the corrupted frame itself is unrecoverable, as expected
    assert any(not e.ok for e in entries)


def test_iter_frames_from_hex_lines_with_timestamps_and_comments():
    text = "\n".join(
        [
            "# a comment",
            "",
            f"1000 {_valid_frame(1).hex()}",
            f"2000 {_valid_frame(2).hex()}",
        ]
    )
    entries = list(iter_frames_from_hex_lines(text))
    assert len(entries) == 2
    assert entries[0].timestamp == 1000
    assert entries[0].frame.sequence == 1
    assert entries[1].timestamp == 2000


def test_iter_frames_from_hex_lines_reports_bad_hex():
    entries = list(iter_frames_from_hex_lines("not-hex-at-all"))
    assert len(entries) == 1
    assert not entries[0].ok


def test_render_frame_entry_valid_and_invalid():
    entries = list(iter_frames_from_hex_lines(_valid_frame(1).hex()))
    line = render_frame_entry(entries[0])
    assert "VALID" in line
    assert "HEARTBEAT" in line
    assert "seq=" in line

    corrupted = bytearray(_valid_frame(1))
    corrupted[0] = 0
    bad_entries = list(iter_frames_from_hex_lines(bytes(corrupted).hex()))
    bad_line = render_frame_entry(bad_entries[0])
    assert "INVALID" in bad_line
    assert "ERR_BAD_SYNC" in bad_line


def test_authenticated_frame_needs_key_to_decode_cleanly():
    key = b"log-decoder-key"
    frame = proto.encode_frame(
        proto.MsgType.LOCK_COMMAND, proto.FrameFlags.AUTHENTICATED, 1, proto.LockCommandMsg(1, 1).pack(), auth_key=key
    )
    without_key = list(iter_frames_from_hex_lines(frame.hex()))[0]
    assert not without_key.ok

    with_key = list(iter_frames_from_hex_lines(frame.hex(), auth_key=key))[0]
    assert with_key.ok


def test_iter_events_from_hex_lines():
    rec = proto.EventRecord(proto.EventType.TAMPER, 555, 0)
    text = f"10 {rec.pack().hex()}\nnotvalidhex\n"
    entries = list(iter_events_from_hex_lines(text))
    assert len(entries) == 2
    assert entries[0].ok
    assert entries[0].record == rec
    assert "TAMPER" in render_event_entry(entries[0])
    assert not entries[1].ok
    assert "INVALID" in render_event_entry(entries[1])


# ---------------------------------------------------------------------------
# CLI smoke test
# ---------------------------------------------------------------------------
def test_cli_decodes_hex_file(tmp_path):
    repo_root = Path(__file__).resolve().parents[2]
    hex_file = tmp_path / "capture.hex"
    hex_file.write_text(_valid_frame(1).hex() + "\n")

    result = subprocess.run(
        [sys.executable, "-m", "tools.log_decoder.cli", str(hex_file), "--format", "hex"],
        cwd=repo_root,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 0, result.stderr
    assert "VALID" in result.stdout
    assert "HEARTBEAT" in result.stdout
    assert "1 record(s) decoded, 0 invalid" in result.stderr


def test_cli_json_output(tmp_path):
    repo_root = Path(__file__).resolve().parents[2]
    hex_file = tmp_path / "capture.hex"
    hex_file.write_text(_valid_frame(3).hex() + "\n")

    result = subprocess.run(
        [sys.executable, "-m", "tools.log_decoder.cli", str(hex_file), "--format", "hex", "--json"],
        cwd=repo_root,
        capture_output=True,
        text=True,
    )
    assert result.returncode == 0, result.stderr
    import json

    obj = json.loads(result.stdout.strip().splitlines()[0])
    assert obj["ok"] is True
    assert obj["frame"]["msg_type_name"] == "HEARTBEAT"
