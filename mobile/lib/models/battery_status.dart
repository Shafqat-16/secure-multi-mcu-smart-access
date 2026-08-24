/// App-facing battery level model. Wire format per
/// `docs/ble_gatt_reference.md`: a single byte, `0-100` percent, `0xFF`
/// meaning "unknown/mains powered".
library;

class BatteryStatus {
  const BatteryStatus._(this.percent);

  /// `0..100`, or `null` if the device reported `0xFF` (unknown/mains
  /// powered).
  final int? percent;

  factory BatteryStatus.fromByte(int byte) {
    return BatteryStatus._(byte == 0xFF ? null : byte.clamp(0, 100));
  }

  bool get isUnknown => percent == null;

  bool get isLow => percent != null && percent! <= 15;

  String get displayString => isUnknown ? '--' : '$percent%';
}
