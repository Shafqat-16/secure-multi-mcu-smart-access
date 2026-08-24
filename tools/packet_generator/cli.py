#!/usr/bin/env python3
"""CLI for building valid or intentionally-malformed MCU protocol frames.

Two independent invocation styles, matching the two ways test vectors
tend to be authored in this project:

  1. One-off frame from flags, e.g. for manual UART testing:
       python -m tools.packet_generator.cli build --msg-type HELLO \\
           --field protocol_version=1 --field device_role=2 \\
           --field device_id=0xDEADBEEF --sequence 7

  2. Batch mode from a JSON test-vector file (see generate_test_vectors.py
     for the canonical generator of such files), useful for feeding many
     frames to the C test suite or to the fuzzer's seed corpus:
       python -m tools.packet_generator.cli from-json vectors.json

Both print space-separated hex bytes to stdout, one frame per line
(batch mode) prefixed with the vector's name if present.
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.packet_generator.generator import SpecError, build_frame


def _parse_field_args(pairs: List[str]) -> Dict[str, Any]:
    fields: Dict[str, Any] = {}
    for pair in pairs:
        if "=" not in pair:
            raise SystemExit(f"--field expects KEY=VALUE, got {pair!r}")
        key, value = pair.split("=", 1)
        fields[key] = value
    return fields


def _spec_from_args(args: argparse.Namespace) -> Dict[str, Any]:
    spec: Dict[str, Any] = {
        "msg_type": args.msg_type,
        "sequence": args.sequence,
        "flags": args.flags or [],
        "fields": _parse_field_args(args.field or []),
    }
    if args.telemetry_sample:
        spec["fields"]["samples"] = args.telemetry_sample
    if args.raw_payload_hex:
        spec["raw_payload_hex"] = args.raw_payload_hex
    if args.auth_key:
        spec["auth_key_hex"] = args.auth_key.encode().hex() if not _looks_like_hex(args.auth_key) else args.auth_key

    malformations = {}
    if args.corrupt_sync:
        malformations["corrupt_sync"] = True
    if args.corrupt_crc:
        malformations["corrupt_crc"] = True
    if args.corrupt_auth_tag:
        malformations["corrupt_auth_tag"] = True
    if args.bad_version is not None:
        malformations["bad_version"] = args.bad_version
    if args.payload_len_override is not None:
        malformations["payload_len_override"] = args.payload_len_override
    if args.truncate_to is not None:
        malformations["truncate_to"] = args.truncate_to
    if malformations:
        spec["malformations"] = malformations
    return spec


def _looks_like_hex(s: str) -> bool:
    if len(s) % 2 != 0:
        return False
    try:
        bytes.fromhex(s)
        return True
    except ValueError:
        return False


def _emit(name: str, frame: bytes, out) -> None:
    hex_str = frame.hex(" ")
    if name:
        print(f"{name}: {hex_str}", file=out)
    else:
        print(hex_str, file=out)


def cmd_build(args: argparse.Namespace) -> int:
    spec = _spec_from_args(args)
    try:
        frame = build_frame(spec)
    except SpecError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    if args.out_file:
        Path(args.out_file).write_bytes(frame)
    _emit("", frame, sys.stdout)
    return 0


def cmd_from_json(args: argparse.Namespace) -> int:
    data = json.loads(Path(args.json_file).read_text())
    vectors = data if isinstance(data, list) else data.get("vectors", [])
    if not vectors:
        print("error: no vectors found in JSON file", file=sys.stderr)
        return 1
    status = 0
    for vector in vectors:
        name = vector.get("name", "")
        try:
            frame = build_frame(vector)
        except SpecError as exc:
            print(f"{name}: ERROR: {exc}", file=sys.stderr)
            status = 1
            continue
        _emit(name, frame, sys.stdout)
    return status


def build_arg_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)

    build_p = sub.add_parser("build", help="Build a single frame from CLI flags")
    build_p.add_argument("--msg-type", required=True, help="Message type name (e.g. HELLO) or int value")
    build_p.add_argument("--sequence", type=int, default=0)
    build_p.add_argument(
        "--flags", nargs="*", default=None, help="Flag names, e.g. AUTHENTICATED REQUIRES_ACK"
    )
    build_p.add_argument(
        "--field",
        action="append",
        help="Payload field KEY=VALUE (repeatable); ints accept 0x hex, bytes fields take a hex string",
    )
    build_p.add_argument(
        "--telemetry-sample",
        action="append",
        help="For TELEMETRY only: 'timestamp:sample_type:value' (repeatable)",
    )
    build_p.add_argument("--raw-payload-hex", help="Bypass the payload dataclass; supply raw payload hex directly")
    build_p.add_argument("--auth-key", help="HMAC key: hex string, or plain text (auto-detected)")
    build_p.add_argument("--corrupt-sync", action="store_true", help="Flip bits in SYNC0 after encoding")
    build_p.add_argument("--corrupt-crc", action="store_true", help="Flip bits in HEADER_CRC after encoding")
    build_p.add_argument(
        "--corrupt-auth-tag", action="store_true", help="Flip bits in the trailing AUTH_TAG (requires AUTHENTICATED)"
    )
    build_p.add_argument("--bad-version", type=int, help="Overwrite the VERSION byte")
    build_p.add_argument("--payload-len-override", type=int, help="Overwrite the on-wire PAYLOAD_LENGTH byte only")
    build_p.add_argument("--truncate-to", type=int, help="Truncate the final encoded frame to N bytes")
    build_p.add_argument("--out-file", help="Also write the raw frame bytes to this file")
    build_p.set_defaults(func=cmd_build)

    json_p = sub.add_parser("from-json", help="Build every frame described in a JSON test-vector file")
    json_p.add_argument("json_file")
    json_p.set_defaults(func=cmd_from_json)

    return parser


def main(argv: List[str] | None = None) -> int:
    parser = build_arg_parser()
    args = parser.parse_args(argv)
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
