/// Typed errors surfaced by [BleManager], translated from whatever
/// `flutter_reactive_ble` throws/emits so the rest of the app (services,
/// ViewModels, screens) never has to import or pattern-match on plugin
/// exception types directly.
library;

sealed class BleException implements Exception {
  const BleException(this.message);

  final String message;

  @override
  String toString() => '$runtimeType: $message';
}

/// Scanning could not start (e.g. Bluetooth is off, or location services
/// are disabled/denied on Android, which the OS requires for BLE scans).
final class BleScanFailedException extends BleException {
  const BleScanFailedException(super.message);
}

/// `connect()` did not reach the connected state before its timeout, or
/// the underlying plugin reported a connection failure.
final class BleConnectionFailedException extends BleException {
  const BleConnectionFailedException(super.message);
}

/// The device disconnected (expectedly or not) while an operation other
/// than an explicit `disconnect()` call was in flight.
final class BleDisconnectedException extends BleException {
  const BleDisconnectedException(super.message);
}

/// GATT service/characteristic discovery failed, or the Secure Access
/// Service / one of its characteristics was not found on the connected
/// peripheral.
final class BleServiceDiscoveryException extends BleException {
  const BleServiceDiscoveryException(super.message);
}

/// A GATT read/write/subscribe operation was attempted while not
/// connected.
final class BleNotConnectedException extends BleException {
  const BleNotConnectedException(super.message);
}

/// The GATT server returned an error response to a read/write (e.g. the
/// firmware rejected an unauthenticated Lock/Unlock write, or a
/// permission/MTU issue). [gattErrorCode] carries the platform-reported
/// ATT error code when the plugin exposes one.
///
/// TODO(hardware-dependent, cannot verify without a physical nRF52840 +
/// real Android/iOS BLE stack): `flutter_reactive_ble`'s exact
/// `GenericFailure`/`WriteCharacteristicFailure` subtype-to-ATT-error-code
/// mapping differs slightly between Android and iOS and was not verified
/// against a running stack in this environment. `ble_manager.dart` passes
/// through whatever numeric code (if any) the plugin provides; treat
/// [gattErrorCode] as best-effort diagnostic information, not a
/// guaranteed-accurate `mcu_status_t`/ATT code.
final class BleGattErrorException extends BleException {
  const BleGattErrorException(super.message, {this.gattErrorCode});

  final int? gattErrorCode;
}

/// An operation did not complete within its allotted timeout.
final class BleTimeoutException extends BleException {
  const BleTimeoutException(super.message);
}

/// A read or notification returned a byte payload that doesn't match the
/// expected fixed length for that characteristic (see
/// `gatt_characteristic.dart`), or otherwise failed to decode.
final class BleInvalidPacketException extends BleException {
  const BleInvalidPacketException(super.message);
}
