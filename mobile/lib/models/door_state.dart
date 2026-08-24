/// App-facing door position model, carried on the wire as the single byte
/// of `msg_door_status_t` (Door Status characteristic, `6e6c0005-...`).
///
/// NOTE: `common/include/mcu_messages.h` references a `lock_door_state_t`
/// enum ("mirrors ESP32 door sensor via nRF52840<->ESP32 link") but no
/// header in this checkout defines it yet -- it presumably lives in
/// `esp32/` code being developed concurrently. The byte values below
/// (`closed=0`, `open=1`, `unknown=0xFF`) are this app's provisional,
/// conservative guess (0/1 is the obvious binary-sensor encoding and 0xFF
/// mirrors the "unknown" sentinel already used by Battery Status in the
/// same document); ANY other byte value decodes to [DoorState.unknown]
/// rather than throwing, so the app degrades gracefully instead of
/// crashing if the real enum differs once published.
/// TODO: confirm the canonical `lock_door_state_t` values against
/// `esp32/`/`common/` once available and correct this mapping if needed.
library;

enum DoorState {
  closed(0),
  open(1),
  unknown(0xFF);

  const DoorState(this.value);

  final int value;

  static DoorState fromByte(int byte) {
    return switch (byte) {
      0 => DoorState.closed,
      1 => DoorState.open,
      _ => DoorState.unknown,
    };
  }

  String get displayName => switch (this) {
        DoorState.closed => 'Closed',
        DoorState.open => 'Open',
        DoorState.unknown => 'Unknown',
      };
}
