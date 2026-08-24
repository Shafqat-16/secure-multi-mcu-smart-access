/// Plugin-agnostic view of a BLE scan result / connected device, so that
/// `flutter_reactive_ble`'s `DiscoveredDevice` type never leaks past
/// `ble_manager.dart`.
library;

class DiscoveredBleDevice {
  const DiscoveredBleDevice({required this.id, required this.name, required this.rssi});

  /// Platform-level BLE identifier (MAC address on Android, a
  /// platform-scoped UUID on iOS).
  final String id;

  /// Advertised local name; may be empty if the peripheral did not
  /// advertise one.
  final String name;

  /// Received signal strength, in dBm, from the scan result that produced
  /// this instance.
  final int rssi;
}
