"""Core decoding logic for tools/log_decoder/.

Two independent things get decoded here, because they are two different
wire concepts that happen to share this tool:

1. Captured MCU_PROTOCOL frames (full 10+N(+8) byte frames, as sniffed
   off a UART line or logged by the simulator's transport objects).
2. Compact 9-byte event_record_t entries (as read out of a device's
   event_log_t ring buffer, e.g. via a debug dump command) -- these have
   no sync/CRC/framing at all, just back-to-back fixed-size records.

Input framing conventions supported (see cli.py --format):
  * "raw"    : a raw binary blob containing one or more frames back to
               back, possibly with noise between them (e.g. a genuine
               logic-analyzer capture). Decoded by scanning for
               SYNC0/SYNC1 and resynchronizing byte-by-byte on failure,
               exactly like a real UART framer would.
  * "hex"    : a text file, one already-delimited frame per line, as
               `[timestamp] <hex bytes>`; lines starting with '#' or
               blank lines are ignored. This is the format the
               simulation's own transport/event logging uses (see
               simulation/protocol_simulator/), since it is trivially
               diffable and greppable.
  * "events" : a text file, one 9-byte event_record_t per line as
               `[timestamp] <18 hex chars>`.
"""
from __future__ import annotations

from dataclasses import dataclass
from typing import Iterator, List, Optional

from tools.protocol_test import mcu_protocol as proto


@dataclass
class FrameLogEntry:
    """One decoded (or failed-to-decode) frame, with enough context to
    render a human-readable log line or a JSON record."""

    offset: int
    line_no: Optional[int]
    timestamp: Optional[int]
    ok: bool
    frame: Optional[proto.DecodedFrame]
    error: Optional[proto.McuFrameError]
    raw_hex: str


@dataclass
class EventLogEntry:
    line_no: int
    timestamp_capture: Optional[int]
    ok: bool
    record: Optional[proto.EventRecord]
    error: Optional[Exception]
    raw_hex: str


def flag_names(flags: int) -> List[str]:
    return [f.name for f in proto.FrameFlags if flags & f]


def _decode_one_frame_entry(
    raw: bytes, *, offset: int, line_no: Optional[int], timestamp: Optional[int], auth_key: Optional[bytes]
) -> FrameLogEntry:
    try:
        frame = proto.decode_frame(raw, auth_key=auth_key)
        return FrameLogEntry(offset, line_no, timestamp, True, frame, None, raw.hex())
    except proto.McuFrameError as exc:
        return FrameLogEntry(offset, line_no, timestamp, False, None, exc, raw.hex())


def iter_frames_from_raw_stream(
    data: bytes, auth_key: Optional[bytes] = None
) -> Iterator[FrameLogEntry]:
    """Scan a raw byte stream for frames, resyncing on failure.

    Mirrors how a real streaming UART framer behaves: look for the next
    SYNC0/SYNC1 pair, attempt a decode there, and on failure advance by a
    single byte and keep scanning rather than giving up on the whole
    capture. On success, skip past the exact number of bytes the frame
    consumed (computed from its own header) so back-to-back frames with
    no gap are handled correctly.
    """
    offset = 0
    n = len(data)
    while offset < n:
        if offset + 1 < n and data[offset] == proto.SYNC0 and data[offset + 1] == proto.SYNC1:
            entry = _decode_one_frame_entry(data[offset:], offset=offset, line_no=None, timestamp=None, auth_key=auth_key)
            yield entry
            if entry.ok:
                consumed = proto.frame_wire_size(len(entry.frame.payload), entry.frame.authenticated)
                offset += max(consumed, 1)
                continue
        offset += 1


def _split_timestamp_and_hex(line: str) -> tuple[Optional[int], str]:
    parts = line.split(None, 1)
    if len(parts) == 2 and parts[0].isdigit():
        return int(parts[0]), parts[1].replace(" ", "")
    return None, line.replace(" ", "")


def iter_frames_from_hex_lines(text: str, auth_key: Optional[bytes] = None) -> Iterator[FrameLogEntry]:
    for line_no, raw_line in enumerate(text.splitlines(), start=1):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        timestamp, hex_part = _split_timestamp_and_hex(line)
        try:
            raw = bytes.fromhex(hex_part)
        except ValueError as exc:
            yield FrameLogEntry(0, line_no, timestamp, False, None, proto.InvalidArgError(str(exc)), hex_part)
            continue
        yield _decode_one_frame_entry(raw, offset=0, line_no=line_no, timestamp=timestamp, auth_key=auth_key)


def iter_events_from_hex_lines(text: str) -> Iterator[EventLogEntry]:
    for line_no, raw_line in enumerate(text.splitlines(), start=1):
        line = raw_line.strip()
        if not line or line.startswith("#"):
            continue
        timestamp, hex_part = _split_timestamp_and_hex(line)
        try:
            raw = bytes.fromhex(hex_part)
            record = proto.EventRecord.unpack(raw)
            yield EventLogEntry(line_no, timestamp, True, record, None, hex_part)
        except (ValueError, proto.McuFrameError) as exc:
            yield EventLogEntry(line_no, timestamp, False, None, exc, hex_part)


# ---------------------------------------------------------------------------
# Human-readable rendering
# ---------------------------------------------------------------------------
def render_frame_entry(entry: FrameLogEntry) -> str:
    where = f"line {entry.line_no}" if entry.line_no is not None else f"offset {entry.offset}"
    ts = f" t={entry.timestamp}" if entry.timestamp is not None else ""

    if not entry.ok:
        status = entry.error.status.name if entry.error else "UNKNOWN_ERROR"
        return f"[{where}]{ts} INVALID  {status:24s} raw={entry.raw_hex}"

    frame = entry.frame
    type_name = frame.msg_type_enum.name if frame.msg_type_enum else f"0x{frame.msg_type:02X}"
    flags_str = "|".join(flag_names(frame.flags)) or "-"

    payload_str = _render_payload(frame)
    return (
        f"[{where}]{ts} VALID    seq={frame.sequence:5d} type={type_name:16s} "
        f"flags={flags_str:24s} {payload_str}"
    )


def _render_payload(frame: proto.DecodedFrame) -> str:
    if frame.msg_type_enum is None:
        return f"payload(raw)={frame.payload.hex()}"
    try:
        decoded = proto.decode_payload(frame.msg_type, frame.payload)
    except proto.McuFrameError as exc:
        return f"payload=<undecodable: {exc.status.name}> raw={frame.payload.hex()}"
    fields = ", ".join(f"{k}={v.hex() if isinstance(v, (bytes, bytearray)) else v}" for k, v in vars(decoded).items())
    return f"{decoded.__class__.__name__}({fields})"


def render_event_entry(entry: EventLogEntry) -> str:
    if not entry.ok:
        return f"[line {entry.line_no}] INVALID event record: {entry.error} raw={entry.raw_hex}"
    record = entry.record
    try:
        name = proto.EventType(record.type).name
    except ValueError:
        name = f"UNKNOWN(0x{record.type:02X})"
    return f"[line {entry.line_no}] {name:24s} timestamp={record.timestamp:10d} metadata={record.metadata}"
