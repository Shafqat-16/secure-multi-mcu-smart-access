/// Outbound sequence-number generator for authenticated frames sent by the
/// app, mirroring `mcu_sequence_generator_t` / `mcu_sequence_generator_next()`
/// in `common/include/mcu_sequence.h`: a simple monotonically increasing
/// `u16` counter that wraps `65535 -> 0`.
///
/// The mobile app only ever plays the "generator" role (it originates Lock
/// Command / Unlock Command frames); it never needs the firmware's
/// receive-side sliding-window replay tracker (`mcu_sequence_tracker_t`),
/// since it does not accept authenticated frames from the device -- status
/// notifications (Lock/Door/Battery/Event) are unframed, unauthenticated
/// reads/notifies per `docs/ble_gatt_reference.md`.
library;

/// A per-session, monotonically increasing sequence counter for outbound
/// authenticated frames. A fresh instance should be created each time a new
/// session is established (see `session.dart`), since the firmware's replay
/// window is likewise reset at session establishment.
class McuSequenceGenerator {
  McuSequenceGenerator([int start = 0]) : _next = start & 0xFFFF;

  int _next;

  /// Returns the next sequence number and advances the counter, wrapping
  /// from 65535 back to 0.
  int next() {
    final value = _next;
    _next = (_next + 1) & 0xFFFF;
    return value;
  }

  /// The value [next] would return without consuming it. Exposed for
  /// diagnostics screens.
  int get peek => _next;
}
