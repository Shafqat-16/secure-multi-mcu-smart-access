/// App-facing lock state, mirroring `access_control_state_t` in
/// `nrf52840/access_control/access_control_sm.h` (the authoritative
/// access-control state machine) and carried on the wire as the `state`
/// byte of `msg_lock_status_t` (Lock Status characteristic,
/// `6e6c0004-...`).
library;

import '../protocol/messages.dart';

/// Mirrors `access_control_state_t` byte-for-byte (`AC_STATE_*` = 0..9).
enum LockState {
  locked(0),
  unlockRequested(1),
  authenticating(2),
  authorized(3),
  unlocking(4),
  unlocked(5),
  lockRequested(6),
  locking(7),
  fault(8),
  alarm(9);

  const LockState(this.value);

  final int value;

  static LockState? fromValue(int value) {
    for (final state in LockState.values) {
      if (state.value == value) return state;
    }
    return null;
  }

  /// Whether the lock is in a transient, in-progress state where Lock/
  /// Unlock actions should be disabled in the UI.
  bool get isTransient => switch (this) {
        LockState.unlockRequested ||
        LockState.authenticating ||
        LockState.unlocking ||
        LockState.lockRequested ||
        LockState.locking =>
          true,
        _ => false,
      };

  String get displayName => switch (this) {
        LockState.locked => 'Locked',
        LockState.unlockRequested => 'Unlock requested',
        LockState.authenticating => 'Authenticating',
        LockState.authorized => 'Authorized',
        LockState.unlocking => 'Unlocking',
        LockState.unlocked => 'Unlocked',
        LockState.lockRequested => 'Lock requested',
        LockState.locking => 'Locking',
        LockState.fault => 'Fault',
        LockState.alarm => 'Alarm',
      };
}

/// Mirrors `actuator_result_t` in `common/include/mcu_messages.h`. That
/// enum's canonical role is the ESP32 -> nRF52840 link (see the doc
/// comment on `msg_lock_status_t` in that header), but the nRF52840
/// forwards it verbatim into the `reason` byte of every BLE Lock Status
/// notification that originates from an ESP32 actuator report
/// (`device_app.c:handle_lock_status_from_esp32`); the other notification
/// path (an immediate acknowledgement of a BLE-originated command, before
/// the ESP32 has responded) sends `0`, which coincides with `success`
/// here -- so this mapping is valid for every value this characteristic
/// actually carries, not a guess.
enum LockStatusReason {
  success(0),
  timeout(1),
  fault(2),
  jammed(3),
  rejected(4);

  const LockStatusReason(this.value);

  final int value;

  static LockStatusReason? fromValue(int value) {
    for (final reason in LockStatusReason.values) {
      if (reason.value == value) return reason;
    }
    return null;
  }

  String get displayName => switch (this) {
        LockStatusReason.success => 'OK',
        LockStatusReason.timeout => 'Actuator timeout',
        LockStatusReason.fault => 'Actuator fault',
        LockStatusReason.jammed => 'Jammed',
        LockStatusReason.rejected => 'Rejected',
      };
}

/// UI-facing wrapper around a decoded `LockStatusMessage`.
class LockStatus {
  const LockStatus({required this.state, required this.reason, required this.requestId});

  final LockState? state;
  final LockStatusReason? reason;
  final int requestId;

  factory LockStatus.fromMessage(LockStatusMessage message) {
    return LockStatus(
      state: LockState.fromValue(message.state),
      reason: LockStatusReason.fromValue(message.reason),
      requestId: message.requestId,
    );
  }
}
