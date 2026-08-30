"""Canonical Python implementation of the MCU binary framed protocol.

This module is the single source of truth, on the Python side, for the
wire format defined in ``common/include/mcu_protocol.h``,
``common/include/mcu_messages.h`` and ``common/include/mcu_sequence.h``.
Every numeric constant, struct layout and algorithm here is a deliberate
mirror of that C code -- see the docstring on each section for the
corresponding C file/function so a reviewer can diff behaviour by hand.

Why re-implement this in Python at all, rather than binding to the C via
ctypes/cffi? Two reasons specific to this project:

1. The host simulation (``simulation/``) needs to run with zero C
   toolchain dependency so it can be exercised in plain CI/dev
   environments and so fault injection can mutate raw bytes without
   needing a native extension boundary.
2. A from-scratch Python reimplementation, cross-checked against known
   test vectors (see ``tests/test_mcu_protocol.py`` and
   ``tools/packet_generator/generate_test_vectors.py``), is itself a form
   of independent verification of the C implementation -- if the two
   ever disagree, that is a bug worth finding.

Only the Python standard library is used: ``struct`` for little-endian
packing, ``hmac``/``hashlib`` for HMAC-SHA256 (never hand-rolled, per
project policy).
"""
from __future__ import annotations

import hmac
import hashlib
import struct
from dataclasses import dataclass, field
from enum import IntEnum
from typing import Optional, Sequence

# ---------------------------------------------------------------------------
# Global protocol limits (mirrors common/include/mcu_types.h)
# ---------------------------------------------------------------------------
SYNC0 = 0x5A
SYNC1 = 0xA5
PROTOCOL_VERSION = 1

MAX_PAYLOAD_LEN = 128
MAX_FRAME_LEN = 160
AUTH_TAG_LEN = 8
HEADER_LEN = 10  # sync(2) + version(1) + type(1) + flags(1) + seq(2) + len(1) + crc(2)

SESSION_NONCE_LEN = 16
SESSION_KEY_LEN = 32
SESSION_TIMEOUT_MS = 300_000
AUTH_MAX_FAILED_ATTEMPTS = 5
AUTH_LOCKOUT_DURATION_MS = 30_000
AUTH_LOCKOUT_MAX_DURATION_MS = 900_000

EVENT_LOG_CAPACITY = 64

MCU_PROTO_MAX_RETRIES = 3
MCU_PROTO_ACK_TIMEOUT_MS = 250
MCU_PROTO_RETRY_BACKOFF_MS = 100


# ---------------------------------------------------------------------------
# Frame flags (bitmask), mirrors MCU_FLAG_* in mcu_protocol.h
# ---------------------------------------------------------------------------
class FrameFlags(IntEnum):
    AUTHENTICATED = 1 << 0
    RETRANSMIT = 1 << 1
    REQUIRES_ACK = 1 << 2
    FRAGMENT = 1 << 3
    PRIORITY_HIGH = 1 << 4


# ---------------------------------------------------------------------------
# mcu_status_t (common/include/mcu_types.h) -- negative values match the C
# enum exactly so log output / error codes are directly comparable.
# ---------------------------------------------------------------------------
class McuStatus(IntEnum):
    OK = 0
    ERR_INVALID_ARG = -1
    ERR_BUFFER_TOO_SMALL = -2
    ERR_BUFFER_OVERFLOW = -3
    ERR_CRC_MISMATCH = -4
    ERR_AUTH_TAG_MISMATCH = -5
    ERR_BAD_SYNC = -6
    ERR_BAD_VERSION = -7
    ERR_UNKNOWN_MSG_TYPE = -8
    ERR_SEQUENCE_OLD = -9
    ERR_SEQUENCE_DUPLICATE = -10
    ERR_SEQUENCE_GAP = -11
    ERR_SESSION_NOT_READY = -12
    ERR_SESSION_EXPIRED = -13
    ERR_AUTH_FAILED = -14
    ERR_AUTH_LOCKED_OUT = -15
    ERR_NOT_AUTHORIZED = -16
    ERR_TIMEOUT = -17
    ERR_RETRY_EXHAUSTED = -18
    ERR_STATE_TRANSITION = -19
    ERR_QUEUE_FULL = -20
    ERR_QUEUE_EMPTY = -21
    ERR_HARDWARE_FAULT = -22
    ERR_NOT_IMPLEMENTED = -23
    ERR_STORAGE_CORRUPT = -24


class McuFrameError(Exception):
    """Raised by decode_frame()/encode_frame() on any protocol violation.

    Always carries a well-defined McuStatus so callers (and, critically,
    the fuzzer in tools/packet_fuzzer/) can rely on catching this single
    exception type and reading `.status` rather than parsing exception
    text. Subclasses below exist purely for readability at call sites;
    they add no new fields/behaviour.
    """

    def __init__(self, status: McuStatus, message: Optional[str] = None):
        self.status = status
        super().__init__(message or status.name)


class BadSyncError(McuFrameError):
    def __init__(self):
        super().__init__(McuStatus.ERR_BAD_SYNC, "bad sync bytes")


class BadVersionError(McuFrameError):
    def __init__(self, version: int):
        super().__init__(McuStatus.ERR_BAD_VERSION, f"unsupported version {version}")


class CrcMismatchError(McuFrameError):
    def __init__(self):
        super().__init__(McuStatus.ERR_CRC_MISMATCH, "header CRC mismatch")


class AuthTagMismatchError(McuFrameError):
    def __init__(self):
        super().__init__(McuStatus.ERR_AUTH_TAG_MISMATCH, "HMAC auth tag mismatch")


class UnknownMsgTypeError(McuFrameError):
    def __init__(self, value: int):
        super().__init__(McuStatus.ERR_UNKNOWN_MSG_TYPE, f"unknown message type 0x{value:02X}")


class TruncatedFrameError(McuFrameError):
    def __init__(self, need: int, have: int):
        super().__init__(
            McuStatus.ERR_BUFFER_TOO_SMALL, f"truncated frame: need {need} bytes, have {have}"
        )


class BufferOverflowError(McuFrameError):
    def __init__(self, payload_len: int):
        super().__init__(
            McuStatus.ERR_BUFFER_OVERFLOW, f"payload_len {payload_len} exceeds MAX_PAYLOAD_LEN"
        )


class InvalidArgError(McuFrameError):
    def __init__(self, message: str):
        super().__init__(McuStatus.ERR_INVALID_ARG, message)


# ---------------------------------------------------------------------------
# Message types (mirrors mcu_msg_type_t)
# ---------------------------------------------------------------------------
class MsgType(IntEnum):
    HELLO = 0x01
    DEVICE_STATUS = 0x02
    AUTH_REQUEST = 0x03
    AUTH_RESPONSE = 0x04
    LOCK_COMMAND = 0x05
    UNLOCK_COMMAND = 0x06
    LOCK_STATUS = 0x07
    DOOR_STATUS = 0x08
    EVENT = 0x09
    CONFIGURATION = 0x0A
    ACK = 0x0B
    NACK = 0x0C
    HEARTBEAT = 0x0D
    ERROR = 0x0E
    FIRMWARE_INFO = 0x0F
    OTA_STATUS = 0x10
    TELEMETRY = 0x11
    ALERT = 0x12
    TIME_SYNC = 0x13


def msg_type_is_valid(value: int) -> bool:
    """Mirrors mcu_msg_type_is_valid(): membership test, not a bounds check."""
    return value in set(MsgType)


# ---------------------------------------------------------------------------
# NACK reason codes (mirrors mcu_nack_reason_t)
# ---------------------------------------------------------------------------
class NackReason(IntEnum):
    CRC = 0x01
    AUTH_TAG = 0x02
    SEQUENCE = 0x03
    UNKNOWN_TYPE = 0x04
    BAD_PAYLOAD = 0x05
    NOT_AUTHORIZED = 0x06
    BUSY = 0x07
    SESSION_EXPIRED = 0x08
    INTERNAL_FAULT = 0x09


# ---------------------------------------------------------------------------
# Device roles (mirrors mcu_device_role_t, carried in MSG_HELLO)
# ---------------------------------------------------------------------------
class DeviceRole(IntEnum):
    NRF52840 = 1
    ESP32 = 2
    NRF9160 = 3
    MOBILE_APP = 4


# ---------------------------------------------------------------------------
# Fault flags (mirrors mcu_fault_flags_t, carried in MSG_DEVICE_STATUS)
# ---------------------------------------------------------------------------
class FaultFlags(IntEnum):
    NONE = 0
    MOTOR = 1 << 0
    SENSOR_MISMATCH = 1 << 1
    COMM_LINK = 1 << 2
    LOW_BATTERY = 1 << 3
    TAMPER = 1 << 4
    WATCHDOG_RESET = 1 << 5
    STORAGE_CORRUPT = 1 << 6


# ---------------------------------------------------------------------------
# Priority (mirrors mcu_priority_t, carried in MSG_ALERT)
# ---------------------------------------------------------------------------
class Priority(IntEnum):
    LOW = 0
    MEDIUM = 1
    HIGH = 2


# ---------------------------------------------------------------------------
# Configuration keys (mirrors mcu_config_key_t, carried in MSG_CONFIGURATION)
# ---------------------------------------------------------------------------
class ConfigKey(IntEnum):
    AUTH_MAX_ATTEMPTS = 1
    LOCKOUT_DURATION_MS = 2
    SESSION_TIMEOUT_MS = 3
    ACTUATOR_TIMEOUT_MS = 4
    HEARTBEAT_PERIOD_MS = 5
    TELEMETRY_BATCH_PERIOD_S = 6


class ActuatorResult(IntEnum):
    """Mirrors actuator_result_t in common/include/mcu_messages.h: carried
    in msg_lock_status_t.reason on the ESP32 -> nRF52840 link only (the
    `state` field there carries whichever state space the sender owns and
    is not cross-MCU meaningful; `reason` is the stable contract)."""

    SUCCESS = 0
    TIMEOUT = 1
    FAULT = 2
    JAMMED = 3
    REJECTED = 4


# ---------------------------------------------------------------------------
# Event types (mirrors event_type_t in common/include/event_log.h). Lives
# here rather than a separate module because msg_event_t's `event_type`
# field and the event log's `type` field are wire-identical.
# ---------------------------------------------------------------------------
class EventType(IntEnum):
    UNLOCK_SUCCESS = 0x01
    UNLOCK_DENIED = 0x02
    LOCK_SUCCESS = 0x03
    LOCK_DENIED = 0x04
    AUTH_FAILURE = 0x05
    AUTH_LOCKOUT = 0x06
    DOOR_OPEN = 0x07
    DOOR_CLOSED = 0x08
    TAMPER = 0x09
    MOTOR_FAULT = 0x0A
    COMMUNICATION_FAILURE = 0x0B
    CELLULAR_FAILURE = 0x0C
    LOW_BATTERY = 0x0D
    FIRMWARE_UPDATE = 0x0E
    WATCHDOG_RESET = 0x0F
    SESSION_ESTABLISHED = 0x10
    SESSION_EXPIRED = 0x11
    REPLAY_REJECTED = 0x12
    MALFORMED_PACKET = 0x13
    CLOUD_FAILURE = 0x14


# ---------------------------------------------------------------------------
# CRC-16/CCITT-FALSE (mirrors common/src/crc16.c exactly: poly=0x1021,
# init=0xFFFF, no input/output reflection, xorout=0, MSB-first).
# ---------------------------------------------------------------------------
def crc16_ccitt(data: bytes) -> int:
    """CRC-16/CCITT-FALSE. Check value for b"123456789" must be 0x29B1."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def _hmac_sha256(key: bytes, data: bytes) -> bytes:
    """Full 32-byte HMAC-SHA256. Uses hashlib/hmac only -- never hand-rolled."""
    return hmac.new(key, data, hashlib.sha256).digest()


def compute_auth_tag(key: bytes, signed_bytes: bytes) -> bytes:
    """The 8-byte truncated HMAC-SHA256 appended to authenticated frames."""
    return _hmac_sha256(key, signed_bytes)[:AUTH_TAG_LEN]


# ---------------------------------------------------------------------------
# Decoded frame representation
# ---------------------------------------------------------------------------
@dataclass
class DecodedFrame:
    version: int
    msg_type: int
    flags: int
    sequence: int
    payload: bytes
    auth_tag: bytes = b""

    @property
    def authenticated(self) -> bool:
        return bool(self.flags & FrameFlags.AUTHENTICATED)

    @property
    def msg_type_enum(self) -> Optional[MsgType]:
        try:
            return MsgType(self.msg_type)
        except ValueError:
            return None


# ---------------------------------------------------------------------------
# Encode / decode (mirrors mcu_frame_encode / mcu_frame_decode)
# ---------------------------------------------------------------------------
def encode_frame(
    msg_type: int,
    flags: int,
    sequence: int,
    payload: bytes,
    auth_key: Optional[bytes] = None,
) -> bytes:
    """Encode one frame. Mirrors mcu_frame_encode() field-for-field.

    Raises InvalidArgError if payload is too long or AUTHENTICATED is set
    without a usable auth_key -- these mirror MCU_ERR_INVALID_ARG returns
    in the C encoder (programmer errors, not wire-corruption cases).
    """
    if len(payload) > MAX_PAYLOAD_LEN:
        raise InvalidArgError(f"payload length {len(payload)} exceeds MAX_PAYLOAD_LEN")
    authenticated = bool(flags & FrameFlags.AUTHENTICATED)
    if authenticated and not auth_key:
        raise InvalidArgError("AUTHENTICATED flag set but no auth_key supplied")

    wire_len = HEADER_LEN + len(payload) + (AUTH_TAG_LEN if authenticated else 0)
    if wire_len > MAX_FRAME_LEN:
        raise InvalidArgError(f"encoded frame length {wire_len} exceeds MAX_FRAME_LEN")

    header = bytearray(HEADER_LEN)
    header[0] = SYNC0
    header[1] = SYNC1
    header[2] = PROTOCOL_VERSION
    header[3] = msg_type & 0xFF
    header[4] = flags & 0xFF
    struct.pack_into("<H", header, 5, sequence & 0xFFFF)
    header[7] = len(payload)
    header_crc = crc16_ccitt(bytes(header[: HEADER_LEN - 2]))
    struct.pack_into("<H", header, 8, header_crc)

    out = bytearray(header)
    out += payload

    if authenticated:
        tag = compute_auth_tag(auth_key, bytes(out))
        out += tag

    return bytes(out)


def decode_frame(data: bytes, auth_key: Optional[bytes] = None) -> DecodedFrame:
    """Decode and fully validate one candidate frame.

    Mirrors mcu_frame_decode()'s exact check ordering so the two
    implementations reject malformed input for the *same* reason, not
    merely "some" reason: sync -> version -> header CRC -> payload length
    bound -> known message type -> total length -> auth tag.

    Raises a McuFrameError subclass (see above) on any failure; never
    raises anything else for malformed input -- this contract is what
    tools/packet_fuzzer/ exercises.
    """
    if len(data) < HEADER_LEN:
        raise TruncatedFrameError(HEADER_LEN, len(data))

    if data[0] != SYNC0 or data[1] != SYNC1:
        raise BadSyncError()

    version = data[2]
    if version != PROTOCOL_VERSION:
        raise BadVersionError(version)

    header_crc_rx = struct.unpack_from("<H", data, 8)[0]
    header_crc_calc = crc16_ccitt(data[: HEADER_LEN - 2])
    if header_crc_rx != header_crc_calc:
        raise CrcMismatchError()

    payload_len = data[7]
    if payload_len > MAX_PAYLOAD_LEN:
        raise BufferOverflowError(payload_len)

    msg_type = data[3]
    if not msg_type_is_valid(msg_type):
        raise UnknownMsgTypeError(msg_type)

    flags = data[4]
    authenticated = bool(flags & FrameFlags.AUTHENTICATED)
    wire_len = HEADER_LEN + payload_len + (AUTH_TAG_LEN if authenticated else 0)
    if len(data) < wire_len:
        raise TruncatedFrameError(wire_len, len(data))

    sequence = struct.unpack_from("<H", data, 5)[0]
    payload = bytes(data[HEADER_LEN : HEADER_LEN + payload_len])

    auth_tag = b""
    if authenticated:
        if not auth_key:
            raise AuthTagMismatchError()
        signed_len = HEADER_LEN + payload_len
        expected = compute_auth_tag(auth_key, data[:signed_len])
        received = bytes(data[signed_len : signed_len + AUTH_TAG_LEN])
        if not hmac.compare_digest(expected, received):
            raise AuthTagMismatchError()
        auth_tag = received

    return DecodedFrame(
        version=version,
        msg_type=msg_type,
        flags=flags,
        sequence=sequence,
        payload=payload,
        auth_tag=auth_tag,
    )


def frame_wire_size(payload_len: int, authenticated: bool) -> int:
    """Mirrors mcu_frame_wire_size()."""
    return HEADER_LEN + payload_len + (AUTH_TAG_LEN if authenticated else 0)


# ---------------------------------------------------------------------------
# Sequence tracker / generator (mirrors common/src/mcu_sequence.c exactly,
# including the "first packet always accepted" bootstrap behaviour and the
# u16-wraparound-safe signed-delta comparison -- see common/tests/
# test_sequence.c for the authoritative behavioural test cases this
# mirrors, reproduced as test_sequence_tracker_matches_c_semantics below).
# ---------------------------------------------------------------------------
class SeqResult(IntEnum):
    ACCEPT_NEW = 0
    REJECT_DUPLICATE = 1
    REJECT_TOO_OLD = 2


SEQ_WINDOW_SIZE = 32  # bits; must stay <= 64 (bitmap width)


class SequenceTracker:
    """Sliding-window replay/duplicate detector for inbound sequence numbers.

    A plain "must be strictly increasing" check would reject legitimately
    reordered frames (e.g. two in-flight retransmits racing each other),
    forcing spurious retries. The bitmap-window scheme (same idea as
    IPsec anti-replay) tolerates bounded reordering while still rejecting
    true duplicates and stale/replayed frames -- and correctly survives
    u16 sequence wraparound via signed 16-bit delta arithmetic.
    """

    def __init__(self) -> None:
        self.initialized = False
        self.highest_seen = 0
        self.window_bitmap = 0

    def reset(self) -> None:
        self.__init__()  # noqa: PLC2801 -- intentional reuse of __init__ for reset semantics

    @staticmethod
    def _signed_delta(seq: int, highest_seen: int) -> int:
        diff = (seq - highest_seen) & 0xFFFF
        return diff - 0x10000 if diff >= 0x8000 else diff

    def validate(self, seq: int) -> SeqResult:
        """Validate + (if accepted) record `seq`. Mirrors mcu_sequence_validate()."""
        if not self.initialized:
            self.initialized = True
            self.highest_seen = seq
            self.window_bitmap = 1
            return SeqResult.ACCEPT_NEW

        delta = self._signed_delta(seq, self.highest_seen)

        if delta > 0:
            self.window_bitmap = 0 if delta >= 64 else (self.window_bitmap << delta) & 0xFFFFFFFFFFFFFFFF
            self.window_bitmap |= 1
            self.highest_seen = seq
            return SeqResult.ACCEPT_NEW

        if delta == 0:
            return SeqResult.REJECT_DUPLICATE

        offset = -delta
        if offset >= SEQ_WINDOW_SIZE:
            return SeqResult.REJECT_TOO_OLD

        bit = 1 << offset
        if self.window_bitmap & bit:
            return SeqResult.REJECT_DUPLICATE
        self.window_bitmap |= bit
        return SeqResult.ACCEPT_NEW


class SequenceGenerator:
    """Monotonic per-link tx sequence counter, wraps 65535 -> 0."""

    def __init__(self, start: int = 0) -> None:
        self.next_seq = start & 0xFFFF

    def next(self) -> int:
        value = self.next_seq
        self.next_seq = (self.next_seq + 1) & 0xFFFF
        return value


# ---------------------------------------------------------------------------
# Payload dataclasses + pack/unpack (mirrors common/src/mcu_messages.c).
#
# Each class knows its own fixed wire size (or, for TELEMETRY, its sizing
# rule) and exposes .pack() -> bytes / classmethod .unpack(bytes) -> Self,
# raising InvalidArgError/TruncatedFrameError analogous to the C
# mcu_pack_*/mcu_unpack_* helpers returning a negative mcu_status_t.
# ---------------------------------------------------------------------------
def _require_len(data: bytes, n: int, what: str) -> None:
    if len(data) < n:
        raise TruncatedFrameError(n, len(data))


@dataclass
class HelloMsg:
    protocol_version: int
    device_role: int
    device_id: int
    WIRE_SIZE = 6

    def pack(self) -> bytes:
        return struct.pack("<BBI", self.protocol_version, self.device_role, self.device_id)

    @classmethod
    def unpack(cls, data: bytes) -> "HelloMsg":
        _require_len(data, cls.WIRE_SIZE, "HELLO")
        version, role, device_id = struct.unpack_from("<BBI", data)
        return cls(version, role, device_id)


@dataclass
class DeviceStatusMsg:
    battery_percent: int
    lock_state: int
    door_state: int
    fault_flags: int
    uptime_seconds: int
    WIRE_SIZE = 8

    def pack(self) -> bytes:
        return struct.pack(
            "<BBBBI",
            self.battery_percent,
            self.lock_state,
            self.door_state,
            self.fault_flags,
            self.uptime_seconds,
        )

    @classmethod
    def unpack(cls, data: bytes) -> "DeviceStatusMsg":
        _require_len(data, cls.WIRE_SIZE, "DEVICE_STATUS")
        battery, lock_state, door_state, faults, uptime = struct.unpack_from("<BBBBI", data)
        return cls(battery, lock_state, door_state, faults, uptime)


@dataclass
class AuthRequestMsg:
    credential_id: int
    nonce: bytes  # SESSION_NONCE_LEN bytes
    WIRE_SIZE = 4 + SESSION_NONCE_LEN

    def pack(self) -> bytes:
        if len(self.nonce) != SESSION_NONCE_LEN:
            raise InvalidArgError(f"nonce must be {SESSION_NONCE_LEN} bytes")
        return struct.pack("<I", self.credential_id) + self.nonce

    @classmethod
    def unpack(cls, data: bytes) -> "AuthRequestMsg":
        _require_len(data, cls.WIRE_SIZE, "AUTH_REQUEST")
        credential_id = struct.unpack_from("<I", data)[0]
        nonce = bytes(data[4 : 4 + SESSION_NONCE_LEN])
        return cls(credential_id, nonce)


@dataclass
class AuthResponseMsg:
    nonce_echo: bytes  # SESSION_NONCE_LEN bytes
    proof: bytes  # 32 bytes, full HMAC-SHA256 (NOT truncated)
    WIRE_SIZE = SESSION_NONCE_LEN + 32

    def pack(self) -> bytes:
        if len(self.nonce_echo) != SESSION_NONCE_LEN or len(self.proof) != 32:
            raise InvalidArgError("nonce_echo/proof have wrong length")
        return self.nonce_echo + self.proof

    @classmethod
    def unpack(cls, data: bytes) -> "AuthResponseMsg":
        _require_len(data, cls.WIRE_SIZE, "AUTH_RESPONSE")
        nonce_echo = bytes(data[:SESSION_NONCE_LEN])
        proof = bytes(data[SESSION_NONCE_LEN : SESSION_NONCE_LEN + 32])
        return cls(nonce_echo, proof)


@dataclass
class LockCommandMsg:
    """Shared layout for both MSG_LOCK_COMMAND and MSG_UNLOCK_COMMAND."""

    request_id: int
    actor_id: int
    WIRE_SIZE = 5

    def pack(self) -> bytes:
        return struct.pack("<IB", self.request_id, self.actor_id)

    @classmethod
    def unpack(cls, data: bytes) -> "LockCommandMsg":
        _require_len(data, cls.WIRE_SIZE, "LOCK/UNLOCK_COMMAND")
        request_id, actor_id = struct.unpack_from("<IB", data)
        return cls(request_id, actor_id)


# Alias for readability at call sites that only ever send UNLOCK_COMMAND.
UnlockCommandMsg = LockCommandMsg


@dataclass
class LockStatusMsg:
    state: int
    reason: int
    request_id: int
    WIRE_SIZE = 6

    def pack(self) -> bytes:
        return struct.pack("<BBI", self.state, self.reason, self.request_id)

    @classmethod
    def unpack(cls, data: bytes) -> "LockStatusMsg":
        _require_len(data, cls.WIRE_SIZE, "LOCK_STATUS")
        state, reason, request_id = struct.unpack_from("<BBI", data)
        return cls(state, reason, request_id)


@dataclass
class DoorStatusMsg:
    door_state: int
    WIRE_SIZE = 1

    def pack(self) -> bytes:
        return struct.pack("<B", self.door_state)

    @classmethod
    def unpack(cls, data: bytes) -> "DoorStatusMsg":
        _require_len(data, cls.WIRE_SIZE, "DOOR_STATUS")
        return cls(data[0])


@dataclass
class EventMsg:
    event_type: int
    timestamp: int
    metadata: int
    WIRE_SIZE = 9

    def pack(self) -> bytes:
        return struct.pack("<BII", self.event_type, self.timestamp, self.metadata)

    @classmethod
    def unpack(cls, data: bytes) -> "EventMsg":
        _require_len(data, cls.WIRE_SIZE, "EVENT")
        event_type, timestamp, metadata = struct.unpack_from("<BII", data)
        return cls(event_type, timestamp, metadata)


@dataclass
class ConfigurationMsg:
    key: int
    value: int
    WIRE_SIZE = 5

    def pack(self) -> bytes:
        return struct.pack("<BI", self.key, self.value)

    @classmethod
    def unpack(cls, data: bytes) -> "ConfigurationMsg":
        _require_len(data, cls.WIRE_SIZE, "CONFIGURATION")
        key, value = struct.unpack_from("<BI", data)
        return cls(key, value)


@dataclass
class NackMsg:
    reason: int
    rejected_seq: int
    WIRE_SIZE = 3

    def pack(self) -> bytes:
        return struct.pack("<BH", self.reason, self.rejected_seq)

    @classmethod
    def unpack(cls, data: bytes) -> "NackMsg":
        _require_len(data, cls.WIRE_SIZE, "NACK")
        reason, rejected_seq = struct.unpack_from("<BH", data)
        return cls(reason, rejected_seq)


@dataclass
class AckMsg:
    acked_seq: int
    WIRE_SIZE = 2

    def pack(self) -> bytes:
        return struct.pack("<H", self.acked_seq)

    @classmethod
    def unpack(cls, data: bytes) -> "AckMsg":
        _require_len(data, cls.WIRE_SIZE, "ACK")
        return cls(struct.unpack_from("<H", data)[0])


@dataclass
class HeartbeatMsg:
    uptime_seconds: int
    free_resource_percent: int
    WIRE_SIZE = 5

    def pack(self) -> bytes:
        return struct.pack("<IB", self.uptime_seconds, self.free_resource_percent)

    @classmethod
    def unpack(cls, data: bytes) -> "HeartbeatMsg":
        _require_len(data, cls.WIRE_SIZE, "HEARTBEAT")
        uptime, free_pct = struct.unpack_from("<IB", data)
        return cls(uptime, free_pct)


@dataclass
class ErrorMsg:
    error_code: int
    context: int
    WIRE_SIZE = 5

    def pack(self) -> bytes:
        return struct.pack("<BI", self.error_code, self.context)

    @classmethod
    def unpack(cls, data: bytes) -> "ErrorMsg":
        _require_len(data, cls.WIRE_SIZE, "ERROR")
        error_code, context = struct.unpack_from("<BI", data)
        return cls(error_code, context)


@dataclass
class FirmwareInfoMsg:
    major: int
    minor: int
    patch: int
    build_id: int
    WIRE_SIZE = 7

    def pack(self) -> bytes:
        return struct.pack("<BBBI", self.major, self.minor, self.patch, self.build_id)

    @classmethod
    def unpack(cls, data: bytes) -> "FirmwareInfoMsg":
        _require_len(data, cls.WIRE_SIZE, "FIRMWARE_INFO")
        major, minor, patch, build_id = struct.unpack_from("<BBBI", data)
        return cls(major, minor, patch, build_id)


@dataclass
class OtaStatusMsg:
    state: int
    progress_percent: int
    last_error: int
    WIRE_SIZE = 3

    def pack(self) -> bytes:
        return struct.pack("<BBB", self.state, self.progress_percent, self.last_error)

    @classmethod
    def unpack(cls, data: bytes) -> "OtaStatusMsg":
        _require_len(data, cls.WIRE_SIZE, "OTA_STATUS")
        state, progress, last_error = struct.unpack_from("<BBB", data)
        return cls(state, progress, last_error)


TELEMETRY_MAX_SAMPLES = 8


@dataclass
class TelemetrySample:
    timestamp: int
    sample_type: int
    value: int  # signed i32
    WIRE_SIZE = 9

    def pack(self) -> bytes:
        return struct.pack("<IBi", self.timestamp, self.sample_type, self.value)

    @classmethod
    def unpack(cls, data: bytes) -> "TelemetrySample":
        _require_len(data, cls.WIRE_SIZE, "telemetry sample")
        timestamp, sample_type, value = struct.unpack_from("<IBi", data)
        return cls(timestamp, sample_type, value)


@dataclass
class TelemetryMsg:
    samples: Sequence[TelemetrySample] = field(default_factory=list)

    def pack(self) -> bytes:
        if len(self.samples) > TELEMETRY_MAX_SAMPLES:
            raise InvalidArgError(f"telemetry count {len(self.samples)} exceeds max {TELEMETRY_MAX_SAMPLES}")
        out = bytearray([len(self.samples)])
        for sample in self.samples:
            out += sample.pack()
        return bytes(out)

    @classmethod
    def unpack(cls, data: bytes) -> "TelemetryMsg":
        _require_len(data, 1, "TELEMETRY")
        count = data[0]
        if count > TELEMETRY_MAX_SAMPLES:
            raise InvalidArgError(f"telemetry count {count} exceeds max {TELEMETRY_MAX_SAMPLES}")
        total = 1 + count * TelemetrySample.WIRE_SIZE
        _require_len(data, total, "TELEMETRY")
        samples = [
            TelemetrySample.unpack(data[1 + i * 9 : 1 + i * 9 + 9]) for i in range(count)
        ]
        return cls(samples)


@dataclass
class AlertMsg:
    event_type: int
    priority: int
    timestamp: int
    WIRE_SIZE = 6

    def pack(self) -> bytes:
        return struct.pack("<BBI", self.event_type, self.priority, self.timestamp)

    @classmethod
    def unpack(cls, data: bytes) -> "AlertMsg":
        _require_len(data, cls.WIRE_SIZE, "ALERT")
        event_type, priority, timestamp = struct.unpack_from("<BBI", data)
        return cls(event_type, priority, timestamp)


@dataclass
class TimeSyncMsg:
    epoch_seconds: int
    WIRE_SIZE = 4

    def pack(self) -> bytes:
        return struct.pack("<I", self.epoch_seconds)

    @classmethod
    def unpack(cls, data: bytes) -> "TimeSyncMsg":
        _require_len(data, cls.WIRE_SIZE, "TIME_SYNC")
        return cls(struct.unpack_from("<I", data)[0])


# Registry: msg type -> payload dataclass, so generic tooling (log_decoder,
# packet_generator, the fuzzer) can decode/encode payloads without a big
# if/elif chain. LOCK_COMMAND and UNLOCK_COMMAND intentionally share a class.
PAYLOAD_CLASS_BY_MSG_TYPE = {
    MsgType.HELLO: HelloMsg,
    MsgType.DEVICE_STATUS: DeviceStatusMsg,
    MsgType.AUTH_REQUEST: AuthRequestMsg,
    MsgType.AUTH_RESPONSE: AuthResponseMsg,
    MsgType.LOCK_COMMAND: LockCommandMsg,
    MsgType.UNLOCK_COMMAND: LockCommandMsg,
    MsgType.LOCK_STATUS: LockStatusMsg,
    MsgType.DOOR_STATUS: DoorStatusMsg,
    MsgType.EVENT: EventMsg,
    MsgType.CONFIGURATION: ConfigurationMsg,
    MsgType.ACK: AckMsg,
    MsgType.NACK: NackMsg,
    MsgType.HEARTBEAT: HeartbeatMsg,
    MsgType.ERROR: ErrorMsg,
    MsgType.FIRMWARE_INFO: FirmwareInfoMsg,
    MsgType.OTA_STATUS: OtaStatusMsg,
    MsgType.TELEMETRY: TelemetryMsg,
    MsgType.ALERT: AlertMsg,
    MsgType.TIME_SYNC: TimeSyncMsg,
}


def decode_payload(msg_type: int, payload: bytes):
    """Decode `payload` using the dataclass registered for `msg_type`.

    Raises UnknownMsgTypeError if msg_type isn't in the registry (should
    only happen for values decode_frame() would already have rejected).
    """
    try:
        cls = PAYLOAD_CLASS_BY_MSG_TYPE[MsgType(msg_type)]
    except ValueError as exc:
        raise UnknownMsgTypeError(msg_type) from exc
    return cls.unpack(payload)


# ---------------------------------------------------------------------------
# 9-byte compact event record (mirrors event_record_t in event_log.h --
# wire-identical to msg_event_t's payload). Kept here since log_decoder
# needs to parse raw event-log dumps independent of a full frame.
# ---------------------------------------------------------------------------
@dataclass
class EventRecord:
    type: int
    timestamp: int
    metadata: int
    WIRE_SIZE = 9

    def pack(self) -> bytes:
        return struct.pack("<BII", self.type, self.timestamp, self.metadata)

    @classmethod
    def unpack(cls, data: bytes) -> "EventRecord":
        _require_len(data, cls.WIRE_SIZE, "event_record_t")
        t, ts, meta = struct.unpack_from("<BII", data)
        return cls(t, ts, meta)
