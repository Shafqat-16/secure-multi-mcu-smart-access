/// Encrypted-at-rest storage for per-device pairing keys and their
/// non-secret metadata.
///
/// The pairing key is the long-lived, out-of-band-provisioned secret
/// (`pairing_key` / `CREDENTIAL_KEY_LEN` = 32 bytes on the firmware side)
/// that every session key is ultimately derived from -- see
/// `nrf52840/security/session.h` and `lib/protocol/session.dart`. It is
/// established during a one-time pairing flow (see `PairingScreen`): the
/// project brief is explicit that this must be a real key exchange (e.g.
/// scanned from a QR code or tapped via NFC that the installer generates
/// when provisioning the lock), not a magic "it just works" pairing with
/// no shared secret -- that would defeat the whole security model.
///
/// Backed by `flutter_secure_storage` (Keychain on iOS; an
/// EncryptedSharedPreferences-backed keystore entry on Android), keyed by
/// the device's BLE id so a phone can hold pairing material for multiple
/// locks.
library;

import 'dart:convert';
import 'dart:typed_data';

import 'package:flutter_secure_storage/flutter_secure_storage.dart';

import '../models/paired_device.dart';

class SecurePairingStore {
  SecurePairingStore({FlutterSecureStorage? storage})
      : _storage = storage ?? const FlutterSecureStorage();

  final FlutterSecureStorage _storage;

  static String _keyKey(String bleDeviceId) => 'pairing_key.$bleDeviceId';
  static String _metaKey(String bleDeviceId) => 'pairing_meta.$bleDeviceId';
  static const String _knownDevicesKey = 'paired_device_ids';

  /// Persists the pairing key and metadata for [device]. Overwrites any
  /// existing entry for the same [PairedDevice.bleDeviceId].
  Future<void> savePairing(PairedDevice device, Uint8List pairingKey) async {
    await _storage.write(key: _keyKey(device.bleDeviceId), value: base64Encode(pairingKey));
    await _storage.write(
      key: _metaKey(device.bleDeviceId),
      value: jsonEncode({
        'displayName': device.displayName,
        'credentialId': device.credentialId,
        'pairedAt': device.pairedAt.toIso8601String(),
      }),
    );
    final known = await _knownDeviceIds();
    if (!known.contains(device.bleDeviceId)) {
      known.add(device.bleDeviceId);
      await _storage.write(key: _knownDevicesKey, value: jsonEncode(known));
    }
  }

  Future<Uint8List?> readPairingKey(String bleDeviceId) async {
    final encoded = await _storage.read(key: _keyKey(bleDeviceId));
    if (encoded == null) return null;
    return base64Decode(encoded);
  }

  Future<PairedDevice?> readPairedDevice(String bleDeviceId) async {
    final json = await _storage.read(key: _metaKey(bleDeviceId));
    if (json == null) return null;
    final map = jsonDecode(json) as Map<String, dynamic>;
    return PairedDevice(
      bleDeviceId: bleDeviceId,
      displayName: map['displayName'] as String,
      credentialId: map['credentialId'] as int,
      pairedAt: DateTime.parse(map['pairedAt'] as String),
    );
  }

  Future<List<PairedDevice>> listPairedDevices() async {
    final ids = await _knownDeviceIds();
    final devices = <PairedDevice>[];
    for (final id in ids) {
      final device = await readPairedDevice(id);
      if (device != null) devices.add(device);
    }
    return devices;
  }

  Future<void> forgetDevice(String bleDeviceId) async {
    await _storage.delete(key: _keyKey(bleDeviceId));
    await _storage.delete(key: _metaKey(bleDeviceId));
    final known = await _knownDeviceIds();
    known.remove(bleDeviceId);
    await _storage.write(key: _knownDevicesKey, value: jsonEncode(known));
  }

  Future<List<String>> _knownDeviceIds() async {
    final json = await _storage.read(key: _knownDevicesKey);
    if (json == null) return <String>[];
    return (jsonDecode(json) as List<dynamic>).cast<String>();
  }
}
