/// Dart representations of the payload structs referenced by
/// `docs/ble_gatt_reference.md`, with `pack()`/`unpack()` matching the exact
/// little-endian, unpadded byte layouts in `common/include/mcu_messages.h`
/// / `common/src/mcu_messages.c` byte-for-byte.
///
/// Naming: every wire-level struct here is suffixed `Message` (e.g.
/// [LockStatusMessage]) to keep it visually and namespace-distinct from the
/// higher-level, UI-facing types in `lib/models/` (e.g. `LockState`,
/// `FirmwareInfo`) that are *derived from* these but also carry
/// app-specific concerns (display strings, enums for magic bytes, etc).
/// Service-layer code maps between the two; screens/widgets should never
/// see a `*Message` type directly.
library;

import 'dart:typed_data';

/// Thrown when a byte buffer handed to `unpack()` is shorter than the
/// fixed size the wire struct requires, or when a fixed-length field (e.g.
/// a 16-byte nonce) is given the wrong length on `pack()`.
///
/// Distinct from [FormatException]/[ArgumentError] so callers can catch
/// "this looks like protocol corruption" specifically, matching the spirit
/// of `MCU_ERR_BUFFER_TOO_SMALL` on the firmware side.
class McuMessageLengthException implements Exception {
  const McuMessageLengthException(this.message);

  final String message;

  @override
  String toString() => 'McuMessageLengthException: $message';
}

void _requireLength(List<int> bytes, int expected, String typeName) {
  if (bytes.length < expected) {
    throw McuMessageLengthException(
      '$typeName requires at least $expected bytes, got ${bytes.length}',
    );
  }
}

void _requireExactly(List<int> bytes, int expected, String fieldName) {
  if (bytes.length != expected) {
    throw McuMessageLengthException(
      '$fieldName must be exactly $expected bytes, got ${bytes.length}',
    );
  }
}

int _getU32LE(List<int> b, int o) =>
    (b[o] & 0xFF) | ((b[o + 1] & 0xFF) << 8) | ((b[o + 2] & 0xFF) << 16) | ((b[o + 3] & 0xFF) << 24);

void _putU32LE(Uint8List b, int o, int v) {
  b[o] = v & 0xFF;
  b[o + 1] = (v >> 8) & 0xFF;
  b[o + 2] = (v >> 16) & 0xFF;
  b[o + 3] = (v >> 24) & 0xFF;
}

/// `msg_hello_t` (6 bytes) -- Device Information characteristic
/// (`6e6c0002-...`).
class HelloMessage {
  const HelloMessage({
    required this.protocolVersion,
    required this.deviceRole,
    required this.deviceId,
  });

  static const int wireLength = 6;

  final int protocolVersion;

  /// Raw `mcu_device_role_t` byte (1=nRF52840, 2=ESP32, 3=nRF9160,
  /// 4=mobile app). See `lib/models/device_info.dart` for the typed enum.
  final int deviceRole;
  final int deviceId;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out[0] = protocolVersion & 0xFF;
    out[1] = deviceRole & 0xFF;
    _putU32LE(out, 2, deviceId);
    return out;
  }

  factory HelloMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'HelloMessage');
    return HelloMessage(
      protocolVersion: bytes[0],
      deviceRole: bytes[1],
      deviceId: _getU32LE(bytes, 2),
    );
  }
}

/// `msg_firmware_info_t` (7 bytes) -- Firmware Version characteristic
/// (`6e6c0003-...`).
class FirmwareInfoMessage {
  const FirmwareInfoMessage({
    required this.major,
    required this.minor,
    required this.patch,
    required this.buildId,
  });

  static const int wireLength = 7;

  final int major;
  final int minor;
  final int patch;
  final int buildId;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out[0] = major & 0xFF;
    out[1] = minor & 0xFF;
    out[2] = patch & 0xFF;
    _putU32LE(out, 3, buildId);
    return out;
  }

  factory FirmwareInfoMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'FirmwareInfoMessage');
    return FirmwareInfoMessage(
      major: bytes[0],
      minor: bytes[1],
      patch: bytes[2],
      buildId: _getU32LE(bytes, 3),
    );
  }
}

/// `msg_lock_status_t` (6 bytes) -- Lock Status characteristic
/// (`6e6c0004-...`). `state` is an `access_control_state_t` byte, see
/// `lib/models/lock_state.dart`.
class LockStatusMessage {
  const LockStatusMessage({
    required this.state,
    required this.reason,
    required this.requestId,
  });

  static const int wireLength = 6;

  final int state;
  final int reason;

  /// Echoes the triggering command's `request_id`, or 0 if the transition
  /// was spontaneous (e.g. an auto re-lock timeout).
  final int requestId;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out[0] = state & 0xFF;
    out[1] = reason & 0xFF;
    _putU32LE(out, 2, requestId);
    return out;
  }

  factory LockStatusMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'LockStatusMessage');
    return LockStatusMessage(
      state: bytes[0],
      reason: bytes[1],
      requestId: _getU32LE(bytes, 2),
    );
  }
}

/// `msg_door_status_t` (1 byte) -- Door Status characteristic
/// (`6e6c0005-...`).
class DoorStatusMessage {
  const DoorStatusMessage({required this.doorState});

  static const int wireLength = 1;

  final int doorState;

  Uint8List pack() => Uint8List.fromList([doorState & 0xFF]);

  factory DoorStatusMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'DoorStatusMessage');
    return DoorStatusMessage(doorState: bytes[0]);
  }
}

/// `msg_auth_request_t` (20 bytes) -- Authentication characteristic
/// (`6e6c0007-...`), step 1 of the 3-way handshake.
class AuthRequestMessage {
  AuthRequestMessage({required this.credentialId, required Uint8List nonce})
      : nonce = Uint8List.fromList(nonce) {
    _requireExactly(nonce, nonceLength, 'AuthRequestMessage.nonce');
  }

  static const int nonceLength = 16; // SESSION_NONCE_LEN
  static const int wireLength = 4 + nonceLength;

  final int credentialId;
  final Uint8List nonce;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    _putU32LE(out, 0, credentialId);
    out.setRange(4, 4 + nonceLength, nonce);
    return out;
  }

  factory AuthRequestMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'AuthRequestMessage');
    return AuthRequestMessage(
      credentialId: _getU32LE(bytes, 0),
      nonce: Uint8List.fromList(bytes.sublist(4, 4 + nonceLength)),
    );
  }
}

/// `msg_auth_response_t` (48 bytes).
///
/// Reused as-is for BOTH the Challenge characteristic (`6e6c0008-...`,
/// device->app, step 2: `nonce` = device_nonce, `proof` = device_proof)
/// and the Authentication Response characteristic (`6e6c0009-...`,
/// app->device, step 3: `nonce` = the app's own nonce echoed back, `proof`
/// = the app's proof) -- the wire layout is identical in both directions,
/// only the semantics of the two fields differ. See
/// `lib/protocol/session.dart` for which is which.
class AuthResponseMessage {
  AuthResponseMessage({required Uint8List nonce, required Uint8List proof})
      : nonce = Uint8List.fromList(nonce),
        proof = Uint8List.fromList(proof) {
    _requireExactly(this.nonce, nonceLength, 'AuthResponseMessage.nonce');
    _requireExactly(this.proof, proofLength, 'AuthResponseMessage.proof');
  }

  static const int nonceLength = 16; // SESSION_NONCE_LEN
  static const int proofLength = 32; // SHA256_TAG_LEN_IN_AUTH
  static const int wireLength = nonceLength + proofLength;

  final Uint8List nonce;
  final Uint8List proof;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out.setRange(0, nonceLength, nonce);
    out.setRange(nonceLength, wireLength, proof);
    return out;
  }

  factory AuthResponseMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'AuthResponseMessage');
    return AuthResponseMessage(
      nonce: Uint8List.fromList(bytes.sublist(0, nonceLength)),
      proof: Uint8List.fromList(bytes.sublist(nonceLength, wireLength)),
    );
  }
}

/// `msg_lock_command_t` (5 bytes). Used as the payload inside an
/// authenticated [McuFrame] carried by BOTH the Lock Command
/// (`6e6c000a-...`, `MSG_LOCK_COMMAND`) and Unlock Command
/// (`6e6c000b-...`, `MSG_UNLOCK_COMMAND`) characteristics -- the firmware
/// distinguishes lock vs. unlock purely by the frame's `msg_type`, not by
/// this payload's shape.
class LockCommandMessage {
  const LockCommandMessage({required this.requestId, required this.actorId});

  static const int wireLength = 5;

  /// Correlates this command with its eventual [LockStatusMessage] /
  /// event-log entry.
  final int requestId;

  /// Opaque credential/user identifier attributed to this action.
  final int actorId;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    _putU32LE(out, 0, requestId);
    out[4] = actorId & 0xFF;
    return out;
  }

  factory LockCommandMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'LockCommandMessage');
    return LockCommandMessage(requestId: _getU32LE(bytes, 0), actorId: bytes[4]);
  }
}

/// `event_record_t` / `msg_event_t` (9 bytes) -- one record per
/// read/notify of the Event Log characteristic (`6e6c000c-...`).
class EventRecordMessage {
  const EventRecordMessage({
    required this.eventType,
    required this.timestamp,
    required this.metadata,
  });

  static const int wireLength = 9;

  /// Raw `event_type_t` byte, see `lib/models/access_event.dart`.
  final int eventType;

  /// Seconds since boot (nRF52840/ESP32) or epoch (nRF9160) -- the
  /// firmware header does not disambiguate per-record, so the mobile app
  /// treats this as device-relative time; see the caveat in
  /// `lib/models/access_event.dart`.
  final int timestamp;
  final int metadata;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out[0] = eventType & 0xFF;
    _putU32LE(out, 1, timestamp);
    _putU32LE(out, 5, metadata);
    return out;
  }

  factory EventRecordMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'EventRecordMessage');
    return EventRecordMessage(
      eventType: bytes[0],
      timestamp: _getU32LE(bytes, 1),
      metadata: _getU32LE(bytes, 5),
    );
  }
}

/// `mcu_config_key_t` -- the single-byte `key` field of
/// [ConfigurationMessage].
enum McuConfigKey {
  authMaxAttempts(1),
  lockoutDurationMs(2),
  sessionTimeoutMs(3),
  actuatorTimeoutMs(4),
  heartbeatPeriodMs(5),
  telemetryBatchPeriodS(6);

  const McuConfigKey(this.value);

  final int value;

  static McuConfigKey? fromValue(int value) {
    for (final key in McuConfigKey.values) {
      if (key.value == value) return key;
    }
    return null;
  }
}

/// `msg_configuration_t` (5 bytes) -- Configuration characteristic
/// (`6e6c000d-...`).
///
/// NOTE ON A DOCUMENTATION AMBIGUITY: `docs/ble_gatt_reference.md`'s
/// per-characteristic table lists this characteristic's payload as the
/// raw 5-byte `msg_configuration_t` struct (max length 5B), but the
/// "Payload format & error handling" prose paragraph in the same document
/// states that "Lock/Unlock/Configuration ride inside a full authenticated
/// `mcu_frame_t`". Those two statements are mutually inconsistent: a
/// framed 5-byte payload would be `10 (header) + 5 (payload) + 8 (tag) =
/// 23` bytes, not 5. This implementation follows the table (the more
/// specific, byte-exact source) and sends/receives a bare unframed
/// struct; the "requires an established, authenticated session" rule is
/// therefore assumed to be enforced by the firmware at the GATT
/// write-permission level rather than via per-write HMAC/sequence
/// framing. This should be confirmed against the nRF52840 firmware's
/// actual `configuration` characteristic handler and the doc corrected
/// accordingly.
class ConfigurationMessage {
  const ConfigurationMessage({required this.key, required this.value});

  static const int wireLength = 5;

  final int key;
  final int value;

  Uint8List pack() {
    final out = Uint8List(wireLength);
    out[0] = key & 0xFF;
    _putU32LE(out, 1, value);
    return out;
  }

  factory ConfigurationMessage.unpack(List<int> bytes) {
    _requireLength(bytes, wireLength, 'ConfigurationMessage');
    return ConfigurationMessage(key: bytes[0], value: _getU32LE(bytes, 1));
  }
}
