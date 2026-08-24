"""Unit tests for tools/protocol_test/mcu_protocol.py.

These are the frontline defence for the "Python implementation MUST be
kept numerically identical" requirement stated in mcu_protocol.h: every
constant, struct layout and algorithm is checked against either a known
external test vector (the CRC check value) or against the exact
behavioural cases enumerated in the authoritative C tests
(common/tests/test_sequence.c), reproduced here so a regression in
either implementation is caught independently of the other.
"""
from __future__ import annotations

import hmac as hmac_module

import pytest

from tools.protocol_test import mcu_protocol as proto


# ---------------------------------------------------------------------------
# CRC-16/CCITT-FALSE
# ---------------------------------------------------------------------------
def test_crc16_check_value():
    """Standard CRC-16/CCITT-FALSE check value for ASCII '123456789'."""
    assert proto.crc16_ccitt(b"123456789") == 0x29B1


def test_crc16_empty_and_single_byte():
    assert proto.crc16_ccitt(b"") == 0xFFFF
    # Not a magic-known vector, just a determinism/regression pin.
    assert proto.crc16_ccitt(b"\x00") == proto.crc16_ccitt(b"\x00")
    assert proto.crc16_ccitt(b"\x00") != proto.crc16_ccitt(b"\x01")


# ---------------------------------------------------------------------------
# Frame encode/decode round trips, one per message type
# ---------------------------------------------------------------------------
PAYLOAD_SAMPLES = {
    proto.MsgType.HELLO: proto.HelloMsg(1, proto.DeviceRole.ESP32, 0xDEADBEEF),
    proto.MsgType.DEVICE_STATUS: proto.DeviceStatusMsg(87, 5, 1, proto.FaultFlags.LOW_BATTERY, 123456),
    proto.MsgType.AUTH_REQUEST: proto.AuthRequestMsg(42, bytes(range(16))),
    proto.MsgType.AUTH_RESPONSE: proto.AuthResponseMsg(bytes(range(16)), bytes(range(32))),
    proto.MsgType.LOCK_COMMAND: proto.LockCommandMsg(7, 3),
    proto.MsgType.UNLOCK_COMMAND: proto.LockCommandMsg(8, 4),
    proto.MsgType.LOCK_STATUS: proto.LockStatusMsg(2, 0, 7),
    proto.MsgType.DOOR_STATUS: proto.DoorStatusMsg(1),
    proto.MsgType.EVENT: proto.EventMsg(proto.EventType.UNLOCK_SUCCESS, 1000, 7),
    proto.MsgType.CONFIGURATION: proto.ConfigurationMsg(proto.ConfigKey.SESSION_TIMEOUT_MS, 300000),
    proto.MsgType.ACK: proto.AckMsg(42),
    proto.MsgType.NACK: proto.NackMsg(proto.NackReason.CRC, 41),
    proto.MsgType.HEARTBEAT: proto.HeartbeatMsg(999, 88),
    proto.MsgType.ERROR: proto.ErrorMsg(9, 0xCAFEBABE),
    proto.MsgType.FIRMWARE_INFO: proto.FirmwareInfoMsg(1, 2, 3, 424242),
    proto.MsgType.OTA_STATUS: proto.OtaStatusMsg(1, 50, 0),
    proto.MsgType.TELEMETRY: proto.TelemetryMsg(
        [proto.TelemetrySample(1, 1, -5), proto.TelemetrySample(2, 2, 12345)]
    ),
    proto.MsgType.ALERT: proto.AlertMsg(proto.EventType.TAMPER, proto.Priority.HIGH, 5555),
    proto.MsgType.TIME_SYNC: proto.TimeSyncMsg(1_700_000_000),
}


@pytest.mark.parametrize("msg_type", list(PAYLOAD_SAMPLES.keys()), ids=lambda m: m.name)
def test_payload_round_trip_unauthenticated(msg_type):
    sample = PAYLOAD_SAMPLES[msg_type]
    payload_bytes = sample.pack()
    frame = proto.encode_frame(msg_type, 0, sequence=1, payload=payload_bytes)
    decoded = proto.decode_frame(frame)

    assert decoded.msg_type == msg_type
    assert decoded.sequence == 1
    assert decoded.flags == 0
    assert not decoded.authenticated
    assert decoded.payload == payload_bytes

    round_tripped = proto.decode_payload(msg_type, decoded.payload)
    assert round_tripped == sample


@pytest.mark.parametrize("msg_type", list(PAYLOAD_SAMPLES.keys()), ids=lambda m: m.name)
def test_payload_round_trip_authenticated(msg_type):
    key = b"pairing-key-0123456789"
    sample = PAYLOAD_SAMPLES[msg_type]
    payload_bytes = sample.pack()
    flags = proto.FrameFlags.AUTHENTICATED | proto.FrameFlags.REQUIRES_ACK
    frame = proto.encode_frame(msg_type, flags, sequence=257, payload=payload_bytes, auth_key=key)

    # Wire size must include the 8-byte auth tag.
    assert len(frame) == proto.HEADER_LEN + len(payload_bytes) + proto.AUTH_TAG_LEN

    decoded = proto.decode_frame(frame, auth_key=key)
    assert decoded.authenticated
    assert len(decoded.auth_tag) == proto.AUTH_TAG_LEN
    assert proto.decode_payload(msg_type, decoded.payload) == sample


def test_frame_layout_matches_spec_byte_offsets():
    """Pin the exact byte layout, independent of the encode/decode helpers,
    so a future refactor of encode_frame() can't silently drift the wire
    format without a test noticing."""
    payload = b"\xAA\xBB\xCC"
    frame = proto.encode_frame(proto.MsgType.HEARTBEAT.value if False else proto.MsgType.EVENT, 0, 0x1234, payload)
    assert frame[0] == 0x5A
    assert frame[1] == 0xA5
    assert frame[2] == 1  # version
    assert frame[3] == proto.MsgType.EVENT
    assert frame[4] == 0  # flags
    assert frame[5:7] == (0x1234).to_bytes(2, "little")
    assert frame[7] == len(payload)
    header_crc = int.from_bytes(frame[8:10], "little")
    assert header_crc == proto.crc16_ccitt(frame[:8])
    assert frame[10:] == payload


def test_wire_size_helper():
    assert proto.frame_wire_size(5, authenticated=False) == 15
    assert proto.frame_wire_size(5, authenticated=True) == 23


# ---------------------------------------------------------------------------
# Malformed / adversarial frame rejection
# ---------------------------------------------------------------------------
def _valid_frame(payload=b"\x01\x02", flags=0, key=None):
    if flags & proto.FrameFlags.AUTHENTICATED:
        return proto.encode_frame(proto.MsgType.DOOR_STATUS, flags, 1, b"\x01", auth_key=key)
    return proto.encode_frame(proto.MsgType.DOOR_STATUS, flags, 1, payload)


def test_decode_rejects_short_buffer():
    with pytest.raises(proto.TruncatedFrameError) as exc:
        proto.decode_frame(b"\x5a\xa5\x01")
    assert exc.value.status == proto.McuStatus.ERR_BUFFER_TOO_SMALL


def test_decode_rejects_bad_sync():
    frame = bytearray(_valid_frame())
    frame[0] = 0x00
    with pytest.raises(proto.BadSyncError) as exc:
        proto.decode_frame(bytes(frame))
    assert exc.value.status == proto.McuStatus.ERR_BAD_SYNC


def test_decode_rejects_bad_version():
    frame = bytearray(_valid_frame())
    frame[2] = 99
    # Recompute nothing: version is checked before CRC in our decoder? No --
    # spec order is sync -> version -> crc, so a stale CRC is fine here,
    # this must fail on version specifically.
    with pytest.raises(proto.BadVersionError) as exc:
        proto.decode_frame(bytes(frame))
    assert exc.value.status == proto.McuStatus.ERR_BAD_VERSION


def test_decode_rejects_corrupted_header_crc():
    frame = bytearray(_valid_frame())
    frame[8] ^= 0xFF
    with pytest.raises(proto.CrcMismatchError) as exc:
        proto.decode_frame(bytes(frame))
    assert exc.value.status == proto.McuStatus.ERR_CRC_MISMATCH


def test_decode_rejects_corrupted_payload_via_no_crc_coverage():
    """Header CRC does not cover the payload (by design, mirroring the C
    struct) -- but AUTH_TAG does. Confirms payload-only corruption is
    caught when authenticated, and NOT caught by header CRC alone."""
    key = b"key"
    frame = bytearray(proto.encode_frame(proto.MsgType.DOOR_STATUS, 0, 1, b"\x01"))
    frame[10] ^= 0xFF  # corrupt payload byte
    # Header CRC alone doesn't cover payload -> decodes "successfully"
    # (this is expected/documented protocol behaviour, not a bug).
    decoded = proto.decode_frame(bytes(frame))
    assert decoded.payload == b"\xfe"  # 0x01 ^ 0xFF, corruption passed through undetected

    auth_frame = bytearray(
        proto.encode_frame(proto.MsgType.DOOR_STATUS, proto.FrameFlags.AUTHENTICATED, 1, b"\x01", auth_key=key)
    )
    auth_frame[10] ^= 0xFF
    with pytest.raises(proto.AuthTagMismatchError):
        proto.decode_frame(bytes(auth_frame), auth_key=key)


def test_decode_rejects_unknown_msg_type():
    frame = bytearray(_valid_frame())
    frame[3] = 0x7F  # not in MsgType
    # header CRC covers msg_type byte, must recompute.
    frame[8:10] = proto.crc16_ccitt(bytes(frame[:8])).to_bytes(2, "little")
    with pytest.raises(proto.UnknownMsgTypeError) as exc:
        proto.decode_frame(bytes(frame))
    assert exc.value.status == proto.McuStatus.ERR_UNKNOWN_MSG_TYPE


def test_decode_rejects_truncated_payload():
    frame = _valid_frame()
    with pytest.raises(proto.TruncatedFrameError):
        proto.decode_frame(frame[:-1])


def test_decode_rejects_missing_auth_key_when_authenticated_flag_set():
    frame = proto.encode_frame(
        proto.MsgType.DOOR_STATUS, proto.FrameFlags.AUTHENTICATED, 1, b"\x01", auth_key=b"key"
    )
    with pytest.raises(proto.AuthTagMismatchError):
        proto.decode_frame(frame)  # no auth_key supplied


def test_decode_rejects_wrong_auth_key():
    frame = proto.encode_frame(
        proto.MsgType.DOOR_STATUS, proto.FrameFlags.AUTHENTICATED, 1, b"\x01", auth_key=b"right-key"
    )
    with pytest.raises(proto.AuthTagMismatchError) as exc:
        proto.decode_frame(frame, auth_key=b"wrong-key")
    assert exc.value.status == proto.McuStatus.ERR_AUTH_TAG_MISMATCH


def test_encode_rejects_oversized_payload():
    with pytest.raises(proto.InvalidArgError):
        proto.encode_frame(proto.MsgType.TELEMETRY, 0, 1, b"\x00" * 200)


def test_encode_rejects_authenticated_without_key():
    with pytest.raises(proto.InvalidArgError):
        proto.encode_frame(proto.MsgType.DOOR_STATUS, proto.FrameFlags.AUTHENTICATED, 1, b"\x01")


def test_telemetry_rejects_too_many_samples():
    too_many = [proto.TelemetrySample(i, 1, i) for i in range(proto.TELEMETRY_MAX_SAMPLES + 1)]
    with pytest.raises(proto.InvalidArgError):
        proto.TelemetryMsg(too_many).pack()


# ---------------------------------------------------------------------------
# Sequence tracker: reproduces the authoritative behavioural cases from
# common/tests/test_sequence.c so both implementations stay in lock-step.
# ---------------------------------------------------------------------------
def test_sequence_first_packet_accepted():
    t = proto.SequenceTracker()
    assert t.validate(0) == proto.SeqResult.ACCEPT_NEW


def test_sequence_in_order_accepted():
    t = proto.SequenceTracker()
    t.validate(10)
    assert t.validate(11) == proto.SeqResult.ACCEPT_NEW
    assert t.validate(12) == proto.SeqResult.ACCEPT_NEW


def test_sequence_duplicate_rejected():
    t = proto.SequenceTracker()
    t.validate(5)
    assert t.validate(5) == proto.SeqResult.REJECT_DUPLICATE


def test_sequence_old_packet_rejected():
    t = proto.SequenceTracker()
    t.validate(100)
    assert t.validate(100 - proto.SEQ_WINDOW_SIZE) == proto.SeqResult.REJECT_TOO_OLD


def test_sequence_reordered_within_window_accepted_once():
    t = proto.SequenceTracker()
    t.validate(20)
    t.validate(22)  # 21 skipped (in flight, reordered)
    assert t.validate(21) == proto.SeqResult.ACCEPT_NEW  # arrives late, still in window
    assert t.validate(21) == proto.SeqResult.REJECT_DUPLICATE  # replayed


def test_sequence_wraparound_u16():
    t = proto.SequenceTracker()
    t.validate(65534)
    assert t.validate(65535) == proto.SeqResult.ACCEPT_NEW
    assert t.validate(0) == proto.SeqResult.ACCEPT_NEW  # wraps
    assert t.validate(1) == proto.SeqResult.ACCEPT_NEW
    assert t.validate(65535) == proto.SeqResult.REJECT_DUPLICATE  # replay after wrap


def test_sequence_generator_wraps():
    gen = proto.SequenceGenerator(65534)
    assert gen.next() == 65534
    assert gen.next() == 65535
    assert gen.next() == 0  # wraps to 0


def test_replay_end_to_end_through_decode_and_tracker():
    """A realistic replay-attack scenario: capture a valid authenticated
    frame, deliver it twice, and confirm the second delivery is caught by
    SequenceTracker even though decode_frame() itself has no notion of
    sequence state (by design -- see mcu_protocol.h's decode contract)."""
    key = b"session-key"
    frame = proto.encode_frame(
        proto.MsgType.UNLOCK_COMMAND,
        proto.FrameFlags.AUTHENTICATED,
        5,
        proto.LockCommandMsg(1, 9).pack(),
        auth_key=key,
    )
    tracker = proto.SequenceTracker()

    first = proto.decode_frame(frame, auth_key=key)
    assert tracker.validate(first.sequence) == proto.SeqResult.ACCEPT_NEW

    replayed = proto.decode_frame(frame, auth_key=key)  # attacker resends identical bytes
    assert tracker.validate(replayed.sequence) == proto.SeqResult.REJECT_DUPLICATE


def test_event_record_round_trip():
    rec = proto.EventRecord(proto.EventType.TAMPER, 12345, 0)
    packed = rec.pack()
    assert len(packed) == 9
    assert proto.EventRecord.unpack(packed) == rec


def test_hmac_uses_stdlib_not_hand_rolled():
    """Sanity check that compute_auth_tag is a straightforward truncation
    of hmac.new(...).digest(), i.e. we didn't accidentally reimplement
    SHA256 by hand somewhere."""
    key, data = b"k", b"some bytes to authenticate"
    expected = hmac_module.new(key, data, "sha256").digest()[:8]
    assert proto.compute_auth_tag(key, data) == expected
