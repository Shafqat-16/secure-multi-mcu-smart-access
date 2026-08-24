/// Encode/decode for the shared `mcu_frame_t` wire format.
///
/// Mirrors `common/include/mcu_protocol.h` / `common/src/mcu_protocol.c`
/// exactly:
///
/// ```text
/// Offset  Size  Field
/// 0       1     SYNC0            (0x5A)
/// 1       1     SYNC1            (0xA5)
/// 2       1     VERSION
/// 3       1     MESSAGE_TYPE
/// 4       1     FLAGS
/// 5       2     SEQUENCE_NUMBER  (u16 LE, wraps)
/// 7       1     PAYLOAD_LENGTH   (0..kMcuMaxPayloadLen)
/// 8       2     HEADER_CRC16     (CRC-16/CCITT-FALSE over bytes [0..7])
/// 10      N     PAYLOAD          (N = PAYLOAD_LENGTH)
/// 10+N    8     AUTH_TAG         (HMAC-SHA256 truncated to 8 bytes,
///                                 present only when kMcuFlagAuthenticated
///                                 is set; computed over bytes [0..10+N))
/// ```
///
/// Only the two Write characteristics that carry full authenticated
/// frames (Lock Command, Unlock Command) use this type on the mobile
/// side -- see `docs/ble_gatt_reference.md`.
library;

import 'dart:typed_data';

import 'package:crypto/crypto.dart';

import 'byte_utils.dart';
import 'crc16.dart';

/// Frame synchronization bytes (`MCU_PROTO_SYNC_0`, `MCU_PROTO_SYNC_1`).
const int kMcuSync0 = 0x5A;
const int kMcuSync1 = 0xA5;

/// Current wire protocol version (`MCU_PROTO_VERSION`).
const int kMcuProtocolVersion = 1;

/// Size of the fixed header in bytes, before the payload
/// (`MCU_PROTO_HEADER_LEN`).
const int kMcuHeaderLen = 10;

/// Maximum payload carried inside a single frame
/// (`MCU_PROTO_MAX_PAYLOAD_LEN`).
const int kMcuMaxPayloadLen = 128;

/// Total maximum frame size on the wire (`MCU_PROTO_MAX_FRAME_LEN`).
const int kMcuMaxFrameLen = 160;

/// Size in bytes of the truncated HMAC-SHA256 integrity tag
/// (`MCU_PROTO_AUTH_TAG_LEN`).
const int kMcuAuthTagLen = 8;

/// Frame flag bits (`FLAGS` field), mirroring the `MCU_FLAG_*` defines.
abstract final class McuFlags {
  static const int authenticated = 1 << 0;
  static const int retransmit = 1 << 1;
  static const int requiresAck = 1 << 2;
  static const int fragment = 1 << 3;
  static const int priorityHigh = 1 << 4;
}

/// Message type identifiers (`mcu_msg_type_t`).
///
/// The full enum from `common/include/mcu_protocol.h` is reproduced here
/// (not just the subset the app actively sends) so that any payload the
/// app reads off the wire -- including ones only other MCUs originate --
/// can still be named correctly for diagnostics/logging.
enum McuMsgType {
  hello(0x01),
  deviceStatus(0x02),
  authRequest(0x03),
  authResponse(0x04),
  lockCommand(0x05),
  unlockCommand(0x06),
  lockStatus(0x07),
  doorStatus(0x08),
  event(0x09),
  configuration(0x0A),
  ack(0x0B),
  nack(0x0C),
  heartbeat(0x0D),
  error(0x0E),
  firmwareInfo(0x0F),
  otaStatus(0x10),
  telemetry(0x11),
  alert(0x12),
  timeSync(0x13);

  const McuMsgType(this.value);

  /// The single wire byte identifying this message type.
  final int value;

  /// Looks up a [McuMsgType] by its wire byte value, or returns `null` if
  /// [value] is not a recognized message type (mirrors
  /// `mcu_msg_type_is_valid()`).
  static McuMsgType? fromValue(int value) {
    for (final type in McuMsgType.values) {
      if (type.value == value) return type;
    }
    return null;
  }
}

/// Base type for every error [McuFrame.decode] or [McuFrame.encode] can
/// raise. Named distinctly (rather than a generic `Exception('...')`) so
/// callers -- in particular the session/auth layer, which must react very
/// differently to a corrupt frame versus a failed auth tag -- can catch
/// exactly the failure they care about.
sealed class McuFrameException implements Exception {
  const McuFrameException(this.message);

  final String message;

  @override
  String toString() => '$runtimeType: $message';
}

/// Fewer bytes were supplied than the minimum possible frame size.
final class McuFrameTooShortException extends McuFrameException {
  const McuFrameTooShortException(super.message);
}

/// The two leading sync bytes did not match `0x5A 0xA5`
/// (`MCU_ERR_BAD_SYNC`).
final class McuFrameBadSyncException extends McuFrameException {
  const McuFrameBadSyncException(super.message);
}

/// The `VERSION` byte did not match [kMcuProtocolVersion]
/// (`MCU_ERR_BAD_VERSION`).
final class McuFrameBadVersionException extends McuFrameException {
  const McuFrameBadVersionException(super.message);
}

/// The header CRC-16 did not match (`MCU_ERR_CRC_MISMATCH`).
final class McuFrameCrcMismatchException extends McuFrameException {
  const McuFrameCrcMismatchException(super.message);
}

/// `PAYLOAD_LENGTH` exceeded [kMcuMaxPayloadLen]
/// (`MCU_ERR_BUFFER_OVERFLOW`).
final class McuFramePayloadTooLargeException extends McuFrameException {
  const McuFramePayloadTooLargeException(super.message);
}

/// `MESSAGE_TYPE` was not a recognized [McuMsgType]
/// (`MCU_ERR_UNKNOWN_MSG_TYPE`).
final class McuFrameUnknownMsgTypeException extends McuFrameException {
  const McuFrameUnknownMsgTypeException(super.message);
}

/// The buffer was shorter than `PAYLOAD_LENGTH` (and, if authenticated,
/// the trailing 8-byte tag) declared it should be.
final class McuFrameTruncatedException extends McuFrameException {
  const McuFrameTruncatedException(super.message);
}

/// The frame's `AUTHENTICATED` flag was set but no HMAC key was supplied
/// to verify (or produce) the tag.
final class McuFrameAuthKeyRequiredException extends McuFrameException {
  const McuFrameAuthKeyRequiredException(super.message);
}

/// The truncated HMAC-SHA256 tag did not match
/// (`MCU_ERR_AUTH_TAG_MISMATCH`). This is the "do not trust this frame"
/// case -- callers must treat it exactly like an authentication failure.
final class McuFrameAuthTagMismatchException extends McuFrameException {
  const McuFrameAuthTagMismatchException(super.message);
}

/// A fully decoded (or about-to-be-encoded) `mcu_frame_t`.
///
/// Immutable value type: build one with the constructor to encode it, or
/// obtain one from [McuFrame.decode] after validating bytes read off the
/// wire.
class McuFrame {
  const McuFrame({
    required this.msgType,
    required this.sequence,
    required this.payload,
    this.flags = 0,
    this.version = kMcuProtocolVersion,
    this.authTag,
  });

  final int version;
  final McuMsgType msgType;
  final int flags;
  final int sequence;
  final Uint8List payload;

  /// The verified (on decode) or computed (on encode) 8-byte truncated
  /// HMAC tag. Always `null` when [isAuthenticated] is `false`.
  final Uint8List? authTag;

  bool get isAuthenticated => (flags & McuFlags.authenticated) != 0;

  /// Encodes this frame to its wire representation.
  ///
  /// [authKey] is required and must be non-empty iff [isAuthenticated] is
  /// `true` -- it is the current session key (`session_key`), used exactly
  /// as `mcu_frame_encode()` uses `auth_key` on the firmware side: HMAC-
  /// SHA256 over bytes `[0, header_len + payload_len)`, truncated to the
  /// first [kMcuAuthTagLen] bytes.
  Uint8List encode({List<int>? authKey}) {
    if (payload.length > kMcuMaxPayloadLen) {
      throw McuFramePayloadTooLargeException(
        'payload length ${payload.length} exceeds $kMcuMaxPayloadLen',
      );
    }
    if (isAuthenticated && (authKey == null || authKey.isEmpty)) {
      throw const McuFrameAuthKeyRequiredException(
        'AUTHENTICATED flag is set but no authKey was supplied to encode()',
      );
    }

    final wireLen = kMcuHeaderLen + payload.length + (isAuthenticated ? kMcuAuthTagLen : 0);
    if (wireLen > kMcuMaxFrameLen) {
      throw McuFramePayloadTooLargeException(
        'encoded frame length $wireLen exceeds $kMcuMaxFrameLen',
      );
    }

    final buffer = Uint8List(wireLen);
    buffer[0] = kMcuSync0;
    buffer[1] = kMcuSync1;
    buffer[2] = version;
    buffer[3] = msgType.value;
    buffer[4] = flags;
    putU16LE(buffer, 5, sequence);
    buffer[7] = payload.length;

    final headerCrc = crc16Ccitt(buffer.sublist(0, kMcuHeaderLen - 2));
    putU16LE(buffer, 8, headerCrc);

    if (payload.isNotEmpty) {
      buffer.setRange(kMcuHeaderLen, kMcuHeaderLen + payload.length, payload);
    }

    if (isAuthenticated) {
      final signedLen = kMcuHeaderLen + payload.length;
      final fullMac = Hmac(sha256, authKey!).convert(buffer.sublist(0, signedLen)).bytes;
      buffer.setRange(signedLen, signedLen + kMcuAuthTagLen, fullMac.sublist(0, kMcuAuthTagLen));
    }

    return buffer;
  }

  /// Decodes and fully validates a single candidate frame from [bytes].
  ///
  /// Performs sync-byte, version, header-CRC, length-bound and (if
  /// `AUTHENTICATED` is set) HMAC tag verification -- mirroring
  /// `mcu_frame_decode()` exactly. Does NOT perform sequence-number replay
  /// validation (that is the caller's responsibility, same as on the
  /// firmware side where it lives in `mcu_sequence.h`, not here).
  ///
  /// [authKey] must be supplied whenever the frame turns out to be
  /// authenticated; if it is `null`/empty in that case this throws
  /// [McuFrameAuthKeyRequiredException] rather than silently accepting an
  /// unverified frame.
  factory McuFrame.decode(List<int> bytes, {List<int>? authKey}) {
    if (bytes.length < kMcuHeaderLen) {
      throw McuFrameTooShortException(
        'frame is ${bytes.length} bytes, need at least $kMcuHeaderLen',
      );
    }
    if (bytes[0] != kMcuSync0 || bytes[1] != kMcuSync1) {
      throw McuFrameBadSyncException(
        'expected sync bytes 0x${kMcuSync0.toRadixString(16)} '
        '0x${kMcuSync1.toRadixString(16)}, got '
        '0x${bytes[0].toRadixString(16)} 0x${bytes[1].toRadixString(16)}',
      );
    }
    final version = bytes[2];
    if (version != kMcuProtocolVersion) {
      throw McuFrameBadVersionException(
        'expected protocol version $kMcuProtocolVersion, got $version',
      );
    }

    final headerCrcRx = getU16LE(bytes, 8);
    final headerCrcCalc = crc16Ccitt(bytes.sublist(0, kMcuHeaderLen - 2));
    if (headerCrcRx != headerCrcCalc) {
      throw McuFrameCrcMismatchException(
        'header CRC mismatch: received 0x${headerCrcRx.toRadixString(16)}, '
        'computed 0x${headerCrcCalc.toRadixString(16)}',
      );
    }

    final payloadLen = bytes[7];
    if (payloadLen > kMcuMaxPayloadLen) {
      throw McuFramePayloadTooLargeException(
        'declared payload length $payloadLen exceeds $kMcuMaxPayloadLen',
      );
    }

    final msgTypeByte = bytes[3];
    final msgType = McuMsgType.fromValue(msgTypeByte);
    if (msgType == null) {
      throw McuFrameUnknownMsgTypeException(
        'unknown message type byte 0x${msgTypeByte.toRadixString(16)}',
      );
    }

    final flags = bytes[4];
    final authenticated = (flags & McuFlags.authenticated) != 0;
    final wireLen = kMcuHeaderLen + payloadLen + (authenticated ? kMcuAuthTagLen : 0);
    if (bytes.length < wireLen) {
      throw McuFrameTruncatedException(
        'frame declares $wireLen wire bytes but only ${bytes.length} were supplied',
      );
    }

    Uint8List? authTag;
    if (authenticated) {
      if (authKey == null || authKey.isEmpty) {
        throw const McuFrameAuthKeyRequiredException(
          'AUTHENTICATED flag is set but no authKey was supplied to decode()',
        );
      }
      final signedLen = kMcuHeaderLen + payloadLen;
      final fullMac = Hmac(sha256, authKey).convert(bytes.sublist(0, signedLen)).bytes;
      final receivedTag = bytes.sublist(signedLen, signedLen + kMcuAuthTagLen);

      var diff = 0;
      for (var i = 0; i < kMcuAuthTagLen; i++) {
        diff |= fullMac[i] ^ receivedTag[i];
      }
      if (diff != 0) {
        throw const McuFrameAuthTagMismatchException(
          'HMAC tag verification failed -- frame rejected',
        );
      }
      authTag = Uint8List.fromList(receivedTag);
    }

    final sequence = getU16LE(bytes, 5);
    final payload = Uint8List.fromList(bytes.sublist(kMcuHeaderLen, kMcuHeaderLen + payloadLen));

    return McuFrame(
      version: version,
      msgType: msgType,
      flags: flags,
      sequence: sequence,
      payload: payload,
      authTag: authTag,
    );
  }
}
