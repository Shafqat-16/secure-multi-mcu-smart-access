/// A device the app has completed the one-time pairing flow with.
///
/// The pairing key itself is never held in this model -- it lives only in
/// `flutter_secure_storage` behind `SecurePairingStore`
/// (`lib/services/secure_pairing_store.dart`), keyed by [bleDeviceId]. This
/// type is the non-secret metadata shown in Settings / Device Discovery
/// (e.g. to label a previously-paired device found again during a scan).
library;

class PairedDevice {
  const PairedDevice({
    required this.bleDeviceId,
    required this.displayName,
    required this.credentialId,
    required this.pairedAt,
  });

  /// Platform-level BLE identifier (MAC address on Android, a
  /// platform-scoped UUID on iOS) as surfaced by `flutter_reactive_ble`.
  final String bleDeviceId;

  final String displayName;

  /// The `credential_id` this phone was provisioned with for this device,
  /// sent as-is in every `AuthRequestMessage`.
  final int credentialId;

  final DateTime pairedAt;

  PairedDevice copyWith({String? displayName}) {
    return PairedDevice(
      bleDeviceId: bleDeviceId,
      displayName: displayName ?? this.displayName,
      credentialId: credentialId,
      pairedAt: pairedAt,
    );
  }
}
