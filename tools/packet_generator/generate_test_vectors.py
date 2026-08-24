#!/usr/bin/env python3
"""Emit a JSON file of canonical (message_type, fields, expected_hex)
test vectors, one per wire message type plus a couple of authenticated
and malformed variants.

Why this exists: the project spec requires the C and Python protocol
implementations to be numerically identical. This script is the
Python-side half of that cross-check -- it writes out, in a
toolchain-neutral JSON format, exactly what bytes *this* implementation
produces for a fixed set of inputs. A C-side test (not part of this
deliverable, but straightforward to add under common/tests/) can load
the same JSON and assert mcu_frame_encode() produces byte-identical
output, and vice versa for decode.

Each vector's "fields"/"flags"/"auth_key_hex" keys are deliberately in
the same shape tools/packet_generator/cli.py's `from-json` command
consumes, so this file is simultaneously a golden-output fixture *and*
a runnable packet_generator input.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List

# Allow `python tools/packet_generator/generate_test_vectors.py` to work
# directly (not just `python -m tools.packet_generator...`) by ensuring
# the repo root -- which contains the top-level `tools` package -- is on
# sys.path even when this file is executed as a loose script.
if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.packet_generator.generator import build_frame
from tools.protocol_test import mcu_protocol as proto

DEFAULT_OUTPUT = Path(__file__).parent / "test_vectors.json"

# A fixed, non-secret key used only to make authenticated vectors
# deterministic and reproducible across runs/languages.
CANONICAL_AUTH_KEY_HEX = b"multi-mcu-test-vector-key".hex()

CANONICAL_NONCE_A = bytes(range(16)).hex()
CANONICAL_NONCE_B = bytes(range(16, 32)).hex()
CANONICAL_PROOF = bytes(range(32)).hex()

# One representative, fully-specified payload per message type.
CANONICAL_FIELDS: Dict[str, Dict[str, Any]] = {
    "HELLO": {"protocol_version": 1, "device_role": 2, "device_id": 0x00000042},
    "DEVICE_STATUS": {
        "battery_percent": 88,
        "lock_state": 0,
        "door_state": 1,
        "fault_flags": 0,
        "uptime_seconds": 3600,
    },
    "AUTH_REQUEST": {"credential_id": 7, "nonce": CANONICAL_NONCE_A},
    "AUTH_RESPONSE": {"nonce_echo": CANONICAL_NONCE_B, "proof": CANONICAL_PROOF},
    "LOCK_COMMAND": {"request_id": 100, "actor_id": 1},
    "UNLOCK_COMMAND": {"request_id": 101, "actor_id": 1},
    "LOCK_STATUS": {"state": 0, "reason": 0, "request_id": 100},
    "DOOR_STATUS": {"door_state": 1},
    "EVENT": {"event_type": int(proto.EventType.UNLOCK_SUCCESS), "timestamp": 1_700_000_000, "metadata": 1},
    "CONFIGURATION": {"key": int(proto.ConfigKey.SESSION_TIMEOUT_MS), "value": 300_000},
    "ACK": {"acked_seq": 5},
    "NACK": {"reason": int(proto.NackReason.CRC), "rejected_seq": 5},
    "HEARTBEAT": {"uptime_seconds": 42, "free_resource_percent": 75},
    "ERROR": {"error_code": 4, "context": 0xABCDEF01},
    "FIRMWARE_INFO": {"major": 1, "minor": 2, "patch": 3, "build_id": 999},
    "OTA_STATUS": {"state": 2, "progress_percent": 50, "last_error": 0},
    "TELEMETRY": {"samples": ["1000:1:23", "1001:2:-5"]},
    "ALERT": {"event_type": int(proto.EventType.TAMPER), "priority": int(proto.Priority.HIGH), "timestamp": 1234},
    "TIME_SYNC": {"epoch_seconds": 1_700_000_000},
}


def build_vectors() -> List[Dict[str, Any]]:
    vectors: List[Dict[str, Any]] = []

    for msg_name, fields in CANONICAL_FIELDS.items():
        base_spec = {
            "name": f"{msg_name.lower()}_unauthenticated",
            "msg_type": msg_name,
            "sequence": 1,
            "flags": [],
            "fields": fields,
        }
        vectors.append({**base_spec, "expected_hex": build_frame(base_spec).hex()})

        auth_spec = {
            "name": f"{msg_name.lower()}_authenticated",
            "msg_type": msg_name,
            "sequence": 2,
            "flags": ["AUTHENTICATED", "REQUIRES_ACK"],
            "fields": fields,
            "auth_key_hex": CANONICAL_AUTH_KEY_HEX,
        }
        vectors.append({**auth_spec, "expected_hex": build_frame(auth_spec).hex()})

    # A handful of canonical *malformed* vectors: still useful as C-side
    # cross-check fixtures for "does your decoder reject this the same
    # way mine does", even though "expected_hex" here is just the
    # malformed bytes themselves (there is no successful decode).
    malformed_specs = [
        {
            "name": "malformed_bad_sync",
            "msg_type": "HEARTBEAT",
            "fields": CANONICAL_FIELDS["HEARTBEAT"],
            "malformations": {"corrupt_sync": True},
        },
        {
            "name": "malformed_bad_crc",
            "msg_type": "HEARTBEAT",
            "fields": CANONICAL_FIELDS["HEARTBEAT"],
            "malformations": {"corrupt_crc": True},
        },
        {
            "name": "malformed_bad_version",
            "msg_type": "HEARTBEAT",
            "fields": CANONICAL_FIELDS["HEARTBEAT"],
            "malformations": {"bad_version": 99},
        },
        {
            "name": "malformed_truncated",
            "msg_type": "HEARTBEAT",
            "fields": CANONICAL_FIELDS["HEARTBEAT"],
            "malformations": {"truncate_to": 6},
        },
        {
            "name": "malformed_bad_auth_tag",
            "msg_type": "HEARTBEAT",
            "fields": CANONICAL_FIELDS["HEARTBEAT"],
            "flags": ["AUTHENTICATED"],
            "auth_key_hex": CANONICAL_AUTH_KEY_HEX,
            "malformations": {"corrupt_auth_tag": True},
        },
    ]
    for spec in malformed_specs:
        vectors.append({**spec, "expected_hex": build_frame(spec).hex()})

    return vectors


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("-o", "--output", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args(argv)

    vectors = build_vectors()
    args.output.write_text(json.dumps({"vectors": vectors}, indent=2) + "\n")
    print(f"wrote {len(vectors)} vectors to {args.output}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
