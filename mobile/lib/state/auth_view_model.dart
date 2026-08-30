/// Drives the pairing and (re-)authentication flows, exposing
/// [AppAuthSession] to the rest of the app once established.
library;

import 'dart:typed_data';

import 'package:flutter/foundation.dart';

import '../models/paired_device.dart';
import '../protocol/session.dart';
import '../services/ble/authentication_service.dart';
import '../services/ble/ble_errors.dart';
import '../services/secure_pairing_store.dart';

class AuthViewModel extends ChangeNotifier {
  AuthViewModel({
    required AuthenticationService authenticationService,
    required SecurePairingStore pairingStore,
  })  : _authService = authenticationService,
        _pairingStore = pairingStore;

  final AuthenticationService _authService;
  final SecurePairingStore _pairingStore;

  SessionPhase _phase = SessionPhase.idle;
  SessionPhase get phase => _phase;

  AppAuthSession? _session;

  /// The live, established session -- `null` until [authenticate]/[pair]
  /// succeeds. Consumed by `LockViewModel` to build authenticated command
  /// frames and by `DiagnosticsViewModel` for raw session/sequence state.
  AppAuthSession? get session => _session;

  bool get isAuthenticated => _session?.isValid() ?? false;

  bool _busy = false;
  bool get isBusy => _busy;

  String? _error;
  String? get error => _error;

  /// Runs the one-time pairing flow: persists [pairingKey] for [device] in
  /// secure storage, then immediately authenticates with it.
  Future<void> pair({required PairedDevice device, required Uint8List pairingKey}) async {
    await _pairingStore.savePairing(device, pairingKey);
    await authenticate(bleDeviceId: device.bleDeviceId, credentialId: device.credentialId);
  }

  /// Re-runs the 3-step handshake against an already-paired device, e.g.
  /// after a reconnect once the previous session expired
  /// ([SessionPhase.expired]) or was reset by a disconnect.
  Future<void> authenticate({required String bleDeviceId, required int credentialId}) async {
    _error = null;
    _busy = true;
    notifyListeners();

    try {
      final pairingKey = await _pairingStore.readPairingKey(bleDeviceId);
      if (pairingKey == null) {
        throw StateError(
          'No stored pairing key for device $bleDeviceId -- pair before authenticating.',
        );
      }
      await _authService.negotiateMtu();
      final session = await _authService.authenticate(
        pairingKey: pairingKey,
        credentialId: credentialId,
      );
      _session = session;
      _phase = session.phase;
    } catch (e) {
      _error = _describeError(e);
      _phase = SessionPhase.idle;
      _session = null;
    } finally {
      _busy = false;
      notifyListeners();
    }
  }

  /// Drops the current session (e.g. on BLE disconnect); a fresh
  /// [authenticate] call is required afterwards.
  void reset() {
    _session?.reset();
    _session = null;
    _phase = SessionPhase.idle;
    _error = null;
    notifyListeners();
  }

  String _describeError(Object error) {
    return switch (error) {
      AuthenticationServiceException e => e.message,
      BleException e => e.message,
      _ => error.toString(),
    };
  }
}
