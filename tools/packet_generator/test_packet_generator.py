"""Tests for tools/packet_generator/: the spec-driven frame builder, the
CLI wrapper, and the canonical test-vector generator."""
from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import pytest

from tools.packet_generator.generator import SpecError, build_frame
from tools.packet_generator.generate_test_vectors import build_vectors
from tools.protocol_test import mcu_protocol as proto


def test_build_frame_valid_hello():
    spec = {
        "msg_type": "HELLO",
        "sequence": 3,
        "fields": {"protocol_version": 1, "device_role": 2, "device_id": 99},
    }
    frame = build_frame(spec)
    decoded = proto.decode_frame(frame)
    assert decoded.msg_type == proto.MsgType.HELLO
    hello = proto.HelloMsg.unpack(decoded.payload)
    assert hello == proto.HelloMsg(1, 2, 99)


def test_build_frame_authenticated_round_trip():
    key_hex = b"a-test-key".hex()
    spec = {
        "msg_type": "UNLOCK_COMMAND",
        "sequence": 10,
        "flags": ["AUTHENTICATED"],
        "fields": {"request_id": 1, "actor_id": 2},
        "auth_key_hex": key_hex,
    }
    frame = build_frame(spec)
    decoded = proto.decode_frame(frame, auth_key=bytes.fromhex(key_hex))
    assert decoded.authenticated


def test_build_frame_raw_payload_bypasses_dataclass():
    spec = {"msg_type": "HELLO", "raw_payload_hex": "aabbccddeeff"}
    frame = build_frame(spec)
    decoded = proto.decode_frame(frame)
    assert decoded.payload == bytes.fromhex("aabbccddeeff")


def test_build_frame_missing_field_raises_spec_error():
    with pytest.raises(SpecError):
        build_frame({"msg_type": "HELLO", "fields": {"protocol_version": 1}})


@pytest.mark.parametrize(
    "malformation,checker",
    [
        ({"corrupt_sync": True}, lambda f: f[0] != proto.SYNC0),
        ({"corrupt_crc": True}, None),
        ({"bad_version": 250}, lambda f: f[2] == 250),
        ({"truncate_to": 4}, lambda f: len(f) == 4),
        ({"payload_len_override": 200}, lambda f: f[7] == 200),
    ],
)
def test_malformations_applied(malformation, checker):
    spec = {
        "msg_type": "HEARTBEAT",
        "fields": {"uptime_seconds": 1, "free_resource_percent": 2},
        "malformations": malformation,
    }
    frame = build_frame(spec)
    if checker:
        assert checker(frame)
    # And critically: decode_frame() must reject it cleanly, never raise
    # anything other than McuFrameError.
    with pytest.raises(proto.McuFrameError):
        proto.decode_frame(frame)


def test_corrupt_auth_tag_requires_authenticated_flag():
    spec = {
        "msg_type": "HEARTBEAT",
        "fields": {"uptime_seconds": 1, "free_resource_percent": 2},
        "malformations": {"corrupt_auth_tag": True},
    }
    with pytest.raises(SpecError):
        build_frame(spec)


def test_telemetry_shorthand_samples():
    spec = {
        "msg_type": "TELEMETRY",
        "fields": {"samples": ["1:2:3", "4:5:-6"]},
    }
    frame = build_frame(spec)
    decoded = proto.decode_frame(frame)
    telemetry = proto.TelemetryMsg.unpack(decoded.payload)
    assert telemetry.samples == [proto.TelemetrySample(1, 2, 3), proto.TelemetrySample(4, 5, -6)]


# ---------------------------------------------------------------------------
# generate_test_vectors.py
# ---------------------------------------------------------------------------
def test_generated_vectors_all_decode_or_are_intentionally_malformed():
    vectors = build_vectors()
    assert len(vectors) > 0
    seen_names = set()
    for vector in vectors:
        assert vector["name"] not in seen_names, "vector names must be unique"
        seen_names.add(vector["name"])

        frame = bytes.fromhex(vector["expected_hex"])
        auth_key = bytes.fromhex(vector["auth_key_hex"]) if vector.get("auth_key_hex") else None

        if "malformed" in vector["name"]:
            with pytest.raises(proto.McuFrameError):
                proto.decode_frame(frame, auth_key=auth_key)
        else:
            decoded = proto.decode_frame(frame, auth_key=auth_key)
            assert decoded.msg_type == proto.MsgType[vector["msg_type"]]


def test_generate_test_vectors_script_writes_valid_json(tmp_path):
    out_file = tmp_path / "vectors.json"
    script = Path(__file__).parent / "generate_test_vectors.py"
    repo_root = Path(__file__).resolve().parents[2]
    result = subprocess.run(
        [sys.executable, str(script), "-o", str(out_file)],
        cwd=repo_root,
        capture_output=True,
        text=True,
        check=True,
    )
    assert out_file.exists()
    data = json.loads(out_file.read_text())
    assert len(data["vectors"]) > 0
    assert "wrote" in result.stdout


# ---------------------------------------------------------------------------
# CLI smoke tests (invoked as a subprocess to also exercise argparse wiring)
# ---------------------------------------------------------------------------
def _run_cli(*args, cwd):
    return subprocess.run(
        [sys.executable, "-m", "tools.packet_generator.cli", *args],
        cwd=cwd,
        capture_output=True,
        text=True,
    )


def test_cli_build_prints_hex():
    repo_root = Path(__file__).resolve().parents[2]
    result = _run_cli(
        "build",
        "--msg-type",
        "HELLO",
        "--field",
        "protocol_version=1",
        "--field",
        "device_role=2",
        "--field",
        "device_id=0x2A",
        cwd=repo_root,
    )
    assert result.returncode == 0, result.stderr
    frame_bytes = bytes.fromhex(result.stdout.strip())
    decoded = proto.decode_frame(frame_bytes)
    assert decoded.msg_type == proto.MsgType.HELLO


def test_cli_from_json(tmp_path):
    repo_root = Path(__file__).resolve().parents[2]
    vectors_file = tmp_path / "v.json"
    vectors_file.write_text(
        json.dumps(
            {
                "vectors": [
                    {
                        "name": "v1",
                        "msg_type": "TIME_SYNC",
                        "fields": {"epoch_seconds": 1},
                    }
                ]
            }
        )
    )
    result = _run_cli("from-json", str(vectors_file), cwd=repo_root)
    assert result.returncode == 0, result.stderr
    assert result.stdout.startswith("v1:")
