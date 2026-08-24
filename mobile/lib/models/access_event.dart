/// App-facing event-log entry, derived from `protocol/messages.dart`'s
/// `EventRecordMessage` (Event Log characteristic, `6e6c000c-...`).
///
/// Mirrors `event_type_t` in `common/include/event_log.h` byte-for-byte.
library;

import '../protocol/messages.dart';

enum AccessEventType {
  unlockSuccess(0x01),
  unlockDenied(0x02),
  lockSuccess(0x03),
  lockDenied(0x04),
  authFailure(0x05),
  authLockout(0x06),
  doorOpen(0x07),
  doorClosed(0x08),
  tamper(0x09),
  motorFault(0x0A),
  communicationFailure(0x0B),
  cellularFailure(0x0C),
  lowBattery(0x0D),
  firmwareUpdate(0x0E),
  watchdogReset(0x0F),
  sessionEstablished(0x10),
  sessionExpired(0x11),
  replayRejected(0x12),
  malformedPacket(0x13),
  cloudFailure(0x14);

  const AccessEventType(this.value);

  final int value;

  static AccessEventType? fromValue(int value) {
    for (final type in AccessEventType.values) {
      if (type.value == value) return type;
    }
    return null;
  }

  String get displayName => switch (this) {
        AccessEventType.unlockSuccess => 'Unlocked',
        AccessEventType.unlockDenied => 'Unlock denied',
        AccessEventType.lockSuccess => 'Locked',
        AccessEventType.lockDenied => 'Lock denied',
        AccessEventType.authFailure => 'Authentication failed',
        AccessEventType.authLockout => 'Authentication lockout',
        AccessEventType.doorOpen => 'Door opened',
        AccessEventType.doorClosed => 'Door closed',
        AccessEventType.tamper => 'Tamper detected',
        AccessEventType.motorFault => 'Motor fault',
        AccessEventType.communicationFailure => 'Inter-MCU link failure',
        AccessEventType.cellularFailure => 'Cellular link failure',
        AccessEventType.lowBattery => 'Low battery',
        AccessEventType.firmwareUpdate => 'Firmware updated',
        AccessEventType.watchdogReset => 'Watchdog reset',
        AccessEventType.sessionEstablished => 'Session established',
        AccessEventType.sessionExpired => 'Session expired',
        AccessEventType.replayRejected => 'Replay attempt rejected',
        AccessEventType.malformedPacket => 'Malformed packet rejected',
        AccessEventType.cloudFailure => 'Cloud connectivity failure',
      };

  /// Whether this event type represents a security-relevant condition
  /// worth visually emphasizing in the history list (as opposed to
  /// routine operational events).
  bool get isSecurityRelevant => switch (this) {
        AccessEventType.unlockDenied ||
        AccessEventType.lockDenied ||
        AccessEventType.authFailure ||
        AccessEventType.authLockout ||
        AccessEventType.tamper ||
        AccessEventType.replayRejected ||
        AccessEventType.malformedPacket =>
          true,
        _ => false,
      };
}

/// UI-facing wrapper around a decoded `EventRecordMessage`.
class AccessEvent {
  const AccessEvent({required this.type, required this.rawTimestamp, required this.metadata});

  final AccessEventType? type;

  /// Seconds since device boot (nRF52840/ESP32) or epoch (nRF9160) --
  /// `common/include/event_log.h` does not disambiguate per-record which
  /// clock base a given entry used, so this is intentionally NOT converted
  /// to a wall-clock [DateTime]. Until the firmware/gateway exposes a
  /// `MSG_TIME_SYNC`-anchored reference the app can use to rebase this
  /// value, screens should display it as a relative "device time" value
  /// rather than implying it is an absolute date.
  final int rawTimestamp;

  /// Event-specific payload (e.g. the correlating `request_id`, or an
  /// error code) -- interpretation depends on [type].
  final int metadata;

  factory AccessEvent.fromMessage(EventRecordMessage message) {
    return AccessEvent(
      type: AccessEventType.fromValue(message.eventType),
      rawTimestamp: message.timestamp,
      metadata: message.metadata,
    );
  }

  String get displayName => type?.displayName ?? 'Unknown event (0x??)';
}
