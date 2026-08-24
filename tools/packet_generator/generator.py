"""Core frame-building logic shared by the packet_generator CLI and
generate_test_vectors.py.

The public entry point is `build_frame(spec)`, which takes a plain-dict
"frame spec" (the same shape whether it came from argparse flags or a
JSON test-vector file) and returns the raw wire bytes. Separating this
from argparse means generate_test_vectors.py can call it directly without
shelling out to the CLI, and the CLI itself stays a thin translation
layer from flags to a spec dict.

Frame spec shape (all keys except msg_type are optional):
    {
        "msg_type": "HELLO" | 1,             # enum name or int value
        "fields": {"device_id": 42, ...},    # payload dataclass field values
        "sequence": 0,
        "flags": ["AUTHENTICATED", "REQUIRES_ACK"] | 5,
        "auth_key_hex": "6b6579" | None,
        "raw_payload_hex": "aabb" | None,    # bypasses payload dataclass entirely
        "malformations": {
            "corrupt_sync": bool,
            "corrupt_crc": bool,
            "corrupt_auth_tag": bool,
            "bad_version": int,
            "payload_len_override": int,     # rewrite the on-wire length byte only
            "truncate_to": int,
        },
    }
"""
from __future__ import annotations

import dataclasses
from typing import Any, Dict

from tools.protocol_test import mcu_protocol as proto


class SpecError(ValueError):
    """Raised for a malformed frame spec (a tooling-usage error, distinct
    from the wire-level errors mcu_protocol.py raises)."""


def _resolve_msg_type(value: Any) -> int:
    if isinstance(value, str):
        try:
            return int(proto.MsgType[value.upper()])
        except KeyError as exc:
            raise SpecError(f"unknown message type name {value!r}") from exc
    return int(value)


def _resolve_flags(value: Any) -> int:
    if value is None:
        return 0
    if isinstance(value, int):
        return value
    total = 0
    for name in value:
        try:
            total |= int(proto.FrameFlags[name.upper()])
        except KeyError as exc:
            raise SpecError(f"unknown flag name {name!r}") from exc
    return total


def _coerce_scalar(value: Any, type_str: str) -> Any:
    if type_str == "int":
        return int(value, 0) if isinstance(value, str) else int(value)
    if type_str == "bytes":
        return bytes.fromhex(value) if isinstance(value, str) else bytes(value)
    raise SpecError(f"don't know how to coerce field of type {type_str!r}")


def _build_telemetry_samples(raw_samples) -> list:
    samples = []
    for s in raw_samples:
        if isinstance(s, dict):
            samples.append(
                proto.TelemetrySample(int(s["timestamp"]), int(s["sample_type"]), int(s["value"]))
            )
        else:
            # Accept "timestamp:sample_type:value" shorthand from the CLI.
            ts, stype, val = s.split(":")
            samples.append(proto.TelemetrySample(int(ts), int(stype), int(val)))
    return samples


def build_payload(msg_type: int, fields: Dict[str, Any]) -> bytes:
    """Build the packed payload bytes for `msg_type` from a fields dict."""
    try:
        cls = proto.PAYLOAD_CLASS_BY_MSG_TYPE[proto.MsgType(msg_type)]
    except ValueError as exc:
        raise SpecError(f"unknown message type 0x{msg_type:02X}, cannot build a typed payload") from exc

    kwargs: Dict[str, Any] = {}
    for f in dataclasses.fields(cls):
        if f.name not in fields:
            raise SpecError(f"{cls.__name__} requires field {f.name!r}")
        raw = fields[f.name]
        if "Sequence" in f.type or "List" in f.type:
            kwargs[f.name] = _build_telemetry_samples(raw)
        else:
            kwargs[f.name] = _coerce_scalar(raw, f.type)
    return cls(**kwargs).pack()


def build_frame(spec: Dict[str, Any]) -> bytes:
    """Build one frame (bytes) from a frame spec, applying any requested
    malformations *after* a structurally valid frame has been encoded.

    Malformations are applied post-encode rather than by e.g. lying to
    encode_frame about payload length, because that mirrors how real
    corruption happens on the wire (bit flips in transit) rather than
    conflating "the sender built a bad frame" with "the frame was
    damaged in transit" -- both are useful test cases but they are
    different faults.
    """
    msg_type = _resolve_msg_type(spec["msg_type"])
    flags = _resolve_flags(spec.get("flags"))
    sequence = int(spec.get("sequence", 0))
    auth_key_hex = spec.get("auth_key_hex")
    auth_key = bytes.fromhex(auth_key_hex) if auth_key_hex else None

    if spec.get("raw_payload_hex") is not None:
        payload = bytes.fromhex(spec["raw_payload_hex"])
    else:
        payload = build_payload(msg_type, spec.get("fields", {}))

    frame = bytearray(proto.encode_frame(msg_type, flags, sequence, payload, auth_key=auth_key))

    mal = spec.get("malformations") or {}
    if mal.get("bad_version") is not None:
        frame[2] = int(mal["bad_version"]) & 0xFF
    if mal.get("payload_len_override") is not None:
        frame[7] = int(mal["payload_len_override"]) & 0xFF
    if mal.get("corrupt_sync"):
        frame[0] ^= 0xFF
    if mal.get("corrupt_crc"):
        frame[8] ^= 0xFF
    if mal.get("corrupt_auth_tag"):
        if not (flags & proto.FrameFlags.AUTHENTICATED):
            raise SpecError("corrupt_auth_tag requested but frame is not authenticated")
        frame[-1] ^= 0xFF
    if mal.get("truncate_to") is not None:
        frame = frame[: int(mal["truncate_to"])]

    return bytes(frame)
