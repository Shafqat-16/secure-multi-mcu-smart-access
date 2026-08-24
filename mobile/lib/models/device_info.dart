/// App-facing device identity model, derived from a
/// `protocol/messages.dart`'s `HelloMessage` (Device Information
/// characteristic).
library;

import '../protocol/messages.dart';

/// `mcu_device_role_t`.
enum DeviceRole {
  nrf52840(1),
  esp32(2),
  nrf9160(3),
  mobileApp(4);

  const DeviceRole(this.value);

  final int value;

  static DeviceRole? fromValue(int value) {
    for (final role in DeviceRole.values) {
      if (role.value == value) return role;
    }
    return null;
  }

  String get displayName => switch (this) {
        DeviceRole.nrf52840 => 'nRF52840 (Access Controller)',
        DeviceRole.esp32 => 'ESP32 (Lock Actuator)',
        DeviceRole.nrf9160 => 'nRF9160 (Cellular Gateway)',
        DeviceRole.mobileApp => 'Mobile App',
      };
}

/// Immutable, UI-facing view of a connected device's identity.
class DeviceInfo {
  const DeviceInfo({
    required this.protocolVersion,
    required this.role,
    required this.deviceId,
  });

  final int protocolVersion;
  final DeviceRole? role;
  final int deviceId;

  factory DeviceInfo.fromMessage(HelloMessage message) {
    return DeviceInfo(
      protocolVersion: message.protocolVersion,
      role: DeviceRole.fromValue(message.deviceRole),
      deviceId: message.deviceId,
    );
  }

  /// Hex-formatted device id, e.g. `0x0001A2B3`, for display on the Device
  /// Information / Diagnostics screens.
  String get deviceIdHex => '0x${deviceId.toRadixString(16).padLeft(8, '0').toUpperCase()}';
}
