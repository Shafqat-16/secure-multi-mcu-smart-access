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

/// UI-facing wrapper around a decoded `LockStatusMessage`.
///
/// NOTE: `reason` is carried on the wire as an opaque `uint8_t` --
/// `common/include/mcu_messages.h` documents it only as "enum describing
/// why the state changed" without naming or numbering that enum anywhere
/// in the headers available at the time this was written (it is not yet
/// defined by the nRF52840 firmware side, or lives in a file not present
/// in this checkout). This model therefore surfaces the raw byte rather
/// than inventing meanings for it; screens display it as "reason code N".
/// TODO(nrf52840 team): publish the canonical reason enum in
/// `common/include/` so this can be replaced with a typed mapping.
class LockStatus {
  const LockStatus({required this.state, required this.reasonCode, required this.requestId});

  final LockState? state;
  final int reasonCode;
  final int requestId;

  factory LockStatus.fromMessage(LockStatusMessage message) {
    return LockStatus(
      state: LockState.fromValue(message.state),
      reasonCode: message.reason,
      requestId: message.requestId,
    );
  }
}
