/// App-facing door position model, carried on the wire as the single byte
/// of `msg_door_status_t` (Door Status characteristic, `6e6c0005-...`).
///
/// Mirrors `lock_door_state_t` in `esp32/safety/lock_sm.h` exactly --
/// the nRF52840 forwards the ESP32's door-sensor reading byte-for-byte
/// (see `esp32/communication/esp32_comm.c`'s `lock_sm_get_door_position()`
/// call and `nrf52840/src/device_app.c`'s `MSG_DOOR_STATUS` handling),
/// so this is not a guess: `unknown=0` (no confirmed reading yet, e.g.
/// since boot -- deliberately NOT the same bit pattern as a "closed"
/// reading, since absence of a CLOSED reading must never be treated as
/// proof of anything, matching the firmware's own fail-safe LOCK-command
/// guard), `closed=1`, `open=2`.
library;

enum DoorState {
  unknown(0),
  closed(1),
  open(2);

  const DoorState(this.value);

  final int value;

  /// Any byte outside the three defined values decodes to [DoorState.unknown]
  /// rather than throwing, so the app degrades gracefully instead of
  /// crashing on an unexpected firmware value.
  static DoorState fromByte(int byte) {
    return switch (byte) {
      1 => DoorState.closed,
      2 => DoorState.open,
      _ => DoorState.unknown,
    };
  }

  String get displayName => switch (this) {
        DoorState.closed => 'Closed',
        DoorState.open => 'Open',
        DoorState.unknown => 'Unknown',
      };
}
