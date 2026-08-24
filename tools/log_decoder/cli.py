#!/usr/bin/env python3
"""Decode a captured stream of MCU protocol frames (or compact event-log
records) into a human-readable log.

Usage:
    python -m tools.log_decoder.cli capture.hex --format hex
    python -m tools.log_decoder.cli capture.bin --format raw
    python -m tools.log_decoder.cli events.hex  --format events
    python -m tools.log_decoder.cli capture.hex --auth-key 6b6579 --json
"""
from __future__ import annotations

import argparse
import json
import sys
from dataclasses import asdict
from pathlib import Path
from typing import List, Optional

if __package__ in (None, ""):
    sys.path.insert(0, str(Path(__file__).resolve().parents[2]))

from tools.log_decoder.decoder import (
    iter_events_from_hex_lines,
    iter_frames_from_hex_lines,
    iter_frames_from_raw_stream,
    render_event_entry,
    render_frame_entry,
)
from tools.protocol_test import mcu_protocol as proto


def _detect_format(path: Path, data: bytes) -> str:
    if path.suffix in (".hex", ".txt", ".log"):
        return "hex"
    # Heuristic: if it decodes as ASCII and looks like hex/whitespace/#, treat as hex text.
    try:
        text = data.decode("ascii")
    except UnicodeDecodeError:
        return "raw"
    sample = "".join(ch for ch in text if not ch.isspace())
    if sample and all(c in "0123456789abcdefABCDEF#" for c in sample[:64]):
        return "hex"
    return "raw"


def _entry_to_json(entry) -> dict:
    d = {}
    for key, value in vars(entry).items():
        if key == "frame" and value is not None:
            d["frame"] = {
                "version": value.version,
                "msg_type": value.msg_type,
                "msg_type_name": value.msg_type_enum.name if value.msg_type_enum else None,
                "flags": value.flags,
                "sequence": value.sequence,
                "payload_hex": value.payload.hex(),
                "authenticated": value.authenticated,
            }
        elif key == "error" and value is not None:
            d["error"] = value.status.name if hasattr(value, "status") else str(value)
        elif key == "record" and value is not None:
            d["record"] = asdict(value)
        else:
            d[key] = value
    return d


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input", help="Path to captured log file, or '-' for stdin (treated as hex text)")
    parser.add_argument("--format", choices=["auto", "raw", "hex", "events"], default="auto")
    parser.add_argument("--auth-key", help="Hex-encoded HMAC key, if frames are authenticated")
    parser.add_argument("--json", action="store_true", help="Emit one JSON object per line instead of text")
    args = parser.parse_args(argv)

    auth_key = bytes.fromhex(args.auth_key) if args.auth_key else None

    if args.input == "-":
        data = sys.stdin.buffer.read()
        fmt = "hex" if args.format == "auto" else args.format
        path = Path("<stdin>")
    else:
        path = Path(args.input)
        data = path.read_bytes()
        fmt = _detect_format(path, data) if args.format == "auto" else args.format

    if fmt == "events":
        entries = list(iter_events_from_hex_lines(data.decode("utf-8", errors="replace")))
        render = render_event_entry
    elif fmt == "hex":
        entries = list(iter_frames_from_hex_lines(data.decode("utf-8", errors="replace"), auth_key=auth_key))
        render = render_frame_entry
    else:
        entries = list(iter_frames_from_raw_stream(data, auth_key=auth_key))
        render = render_frame_entry

    for entry in entries:
        if args.json:
            print(json.dumps(_entry_to_json(entry)))
        else:
            print(render(entry))

    invalid = sum(1 for e in entries if not e.ok)
    print(f"\n{len(entries)} record(s) decoded, {invalid} invalid", file=sys.stderr)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
