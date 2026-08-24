/// Owns BLE scan/connect/disconnect and the resulting [BleConnectionState].
/// Deliberately knows nothing about authentication -- see
/// `lib/models/connection_state.dart` for why that split exists.
library;

import 'dart:async';

import 'package:flutter/foundation.dart';

import '../models/connection_state.dart';
import '../services/ble/ble_device.dart';
import '../services/ble/ble_errors.dart';
import '../services/ble/ble_manager.dart';

class DeviceConnectionViewModel extends ChangeNotifier {
  DeviceConnectionViewModel({required BleManager bleManager}) : _ble = bleManager {
    _linkStateSub = _ble.linkState.listen(_onLinkStateChanged);
  }

  final BleManager _ble;
  StreamSubscription<BleLinkState>? _linkStateSub;
  StreamSubscription<DiscoveredBleDevice>? _scanSub;

  BleConnectionState _connectionState = BleConnectionState.disconnected;
  BleConnectionState get connectionState => _connectionState;

  final Map<String, DiscoveredBleDevice> _discovered = <String, DiscoveredBleDevice>{};
  List<DiscoveredBleDevice> get discoveredDevices => List.unmodifiable(_discovered.values);

  String? _connectedDeviceId;
  String? get connectedDeviceId => _connectedDeviceId;

  String? _lastError;
  String? get lastError => _lastError;

  /// The [BleManager] this ViewModel wraps -- exposed so sibling
  /// ViewModels/services that need to act on the same connection (e.g.
  /// `AuthViewModel`) can be constructed from the same instance rather
  /// than each opening a separate connection.
  BleManager get bleManager => _ble;

  void startScan() {
    _discovered.clear();
    _lastError = null;
    _setState(BleConnectionState.scanning);

    unawaited(_scanSub?.cancel());
    _scanSub = _ble.scanForDevices().listen(
      (device) {
        _discovered[device.id] = device;
        notifyListeners();
      },
      onError: (Object error, StackTrace stackTrace) {
        _lastError = error is BleException ? error.message : error.toString();
        _setState(BleConnectionState.disconnected);
      },
    );
  }

  Future<void> stopScan() async {
    await _scanSub?.cancel();
    _scanSub = null;
    if (_connectionState == BleConnectionState.scanning) {
      _setState(BleConnectionState.disconnected);
    }
  }

  Future<void> connect(String deviceId) async {
    await stopScan();
    _lastError = null;
    _setState(BleConnectionState.connecting);
    try {
      await _ble.connect(deviceId);
      _connectedDeviceId = deviceId;
      _setState(BleConnectionState.connected);
    } on BleException catch (e) {
      _lastError = e.message;
      _connectedDeviceId = null;
      _setState(BleConnectionState.disconnected);
      rethrow;
    }
  }

  Future<void> disconnect() async {
    _setState(BleConnectionState.disconnecting);
    await _ble.disconnect();
    _connectedDeviceId = null;
    _setState(BleConnectionState.disconnected);
  }

  void _onLinkStateChanged(BleLinkState linkState) {
    if (linkState == BleLinkState.disconnected && _connectionState != BleConnectionState.disconnected) {
      // An unexpected disconnect (device out of range, powered off, etc.)
      // -- reflect it even though we didn't initiate it.
      _connectedDeviceId = null;
      _setState(BleConnectionState.disconnected);
    }
  }

  void _setState(BleConnectionState state) {
    _connectionState = state;
    notifyListeners();
  }

  @override
  void dispose() {
    unawaited(_scanSub?.cancel());
    unawaited(_linkStateSub?.cancel());
    super.dispose();
  }
}
