/// Thin, testable wrapper over `package:flutter_reactive_ble`.
///
/// [BleManager] is an abstract interface; [ReactiveBleManager] is the only
/// implementation that touches the plugin. Every other layer of the app
/// (services, ViewModels, screens, tests) depends on [BleManager] only, so
/// tests can supply a hand-written fake with no plugin/platform channel
/// involved at all -- see `test/services/fake_ble_manager.dart`.
///
/// No file outside `lib/services/ble/` should import
/// `package:flutter_reactive_ble` directly.
library;

import 'dart:async';

import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';

import 'ble_device.dart';
import 'ble_errors.dart';
import 'gatt_characteristic.dart';
import 'gatt_service.dart';

const Duration kDefaultConnectTimeout = Duration(seconds: 15);
const Duration kDefaultGattTimeout = Duration(seconds: 8);

/// Low-level BLE link lifecycle, independent of the app's higher-level
/// authentication state (see `lib/models/connection_state.dart`'s
/// `BleConnectionState`, which layers auth on top of this).
enum BleLinkState { connecting, connected, disconnecting, disconnected }

abstract class BleManager {
  /// Scans for peripherals advertising the Secure Access Service. The
  /// returned stream stays open (emitting each discovered device) until
  /// the caller cancels their subscription.
  Stream<DiscoveredBleDevice> scanForDevices();

  /// Connects to [deviceId], completing once [BleLinkState.connected] is
  /// reached or throwing [BleConnectionFailedException] /
  /// [BleTimeoutException] otherwise.
  Future<void> connect(String deviceId, {Duration timeout = kDefaultConnectTimeout});

  /// Tears down the current connection, if any. Safe to call when already
  /// disconnected.
  Future<void> disconnect();

  /// Requests an ATT MTU of at least [mtu] bytes. Per
  /// `docs/ble_gatt_reference.md`, callers should request >= 64B (185B
  /// preferred) immediately after connecting so the 48-byte Challenge/
  /// Authentication Response payloads and command frames fit in a single
  /// write/notification.
  Future<int> requestMtu(int mtu);

  Future<List<int>> readCharacteristic(GattCharacteristicId id);

  /// Writes [value] with a write-with-response GATT operation (so a
  /// firmware-side rejection, e.g. of an unauthenticated Lock Command,
  /// surfaces as a thrown [BleGattErrorException] rather than being
  /// silently dropped).
  Future<void> writeCharacteristic(GattCharacteristicId id, List<int> value);

  /// Subscribes to notifications for [id]. The returned stream stays open
  /// until the caller cancels their subscription or the device
  /// disconnects.
  Stream<List<int>> subscribeToCharacteristic(GattCharacteristicId id);

  /// Low-level connection lifecycle events for the currently-targeted
  /// device.
  Stream<BleLinkState> get linkState;

  /// The platform BLE id of the currently connected device, or `null`.
  String? get connectedDeviceId;

  void dispose();
}

class ReactiveBleManager implements BleManager {
  ReactiveBleManager({FlutterReactiveBle? ble}) : _ble = ble ?? FlutterReactiveBle();

  final FlutterReactiveBle _ble;

  StreamSubscription<ConnectionStateUpdate>? _connectionSub;
  final StreamController<BleLinkState> _linkStateController = StreamController.broadcast();

  String? _connectedDeviceId;

  @override
  String? get connectedDeviceId => _connectedDeviceId;

  @override
  Stream<BleLinkState> get linkState => _linkStateController.stream;

  @override
  Stream<DiscoveredBleDevice> scanForDevices() {
    return _ble
        .scanForDevices(
          withServices: [Uuid.parse(SecureAccessService.uuid)],
          scanMode: ScanMode.lowLatency,
        )
        .map((device) => DiscoveredBleDevice(id: device.id, name: device.name, rssi: device.rssi))
        .handleError((Object error, StackTrace stackTrace) {
      throw BleScanFailedException('BLE scan failed: $error');
    });
  }

  @override
  Future<void> connect(String deviceId, {Duration timeout = kDefaultConnectTimeout}) {
    final completer = Completer<void>();

    unawaited(_connectionSub?.cancel());
    _connectedDeviceId = null;

    _connectionSub = _ble
        .connectToDevice(id: deviceId, connectionTimeout: timeout)
        .listen(
      (update) {
        final linkState = switch (update.connectionState) {
          DeviceConnectionState.connecting => BleLinkState.connecting,
          DeviceConnectionState.connected => BleLinkState.connected,
          DeviceConnectionState.disconnecting => BleLinkState.disconnecting,
          DeviceConnectionState.disconnected => BleLinkState.disconnected,
        };
        _linkStateController.add(linkState);

        if (update.connectionState == DeviceConnectionState.connected) {
          _connectedDeviceId = deviceId;
          if (!completer.isCompleted) completer.complete();
        } else if (update.connectionState == DeviceConnectionState.disconnected) {
          _connectedDeviceId = null;
          if (!completer.isCompleted) {
            completer.completeError(
              BleConnectionFailedException(
                'Disconnected before connection completed (failure: ${update.failure})',
              ),
            );
          }
        }
      },
      onError: (Object error, StackTrace stackTrace) {
        if (!completer.isCompleted) {
          completer.completeError(BleConnectionFailedException('Connection error: $error'));
        }
      },
    );

    return completer.future.timeout(
      timeout,
      onTimeout: () {
        unawaited(_connectionSub?.cancel());
        throw BleTimeoutException('Timed out connecting to $deviceId after $timeout');
      },
    );
  }

  @override
  Future<void> disconnect() async {
    await _connectionSub?.cancel();
    _connectionSub = null;
    _connectedDeviceId = null;
    _linkStateController.add(BleLinkState.disconnected);
  }

  @override
  Future<int> requestMtu(int mtu) async {
    _requireConnected();
    try {
      return await _ble.requestMtu(deviceId: _connectedDeviceId!, mtu: mtu);
    } catch (e) {
      throw BleGattErrorException('MTU request failed: $e');
    }
  }

  QualifiedCharacteristic _qualify(GattCharacteristicId id) {
    _requireConnected();
    return QualifiedCharacteristic(
      characteristicId: Uuid.parse(id.uuid),
      serviceId: Uuid.parse(SecureAccessService.uuid),
      deviceId: _connectedDeviceId!,
    );
  }

  void _requireConnected() {
    if (_connectedDeviceId == null) {
      throw const BleNotConnectedException('No connected device');
    }
  }

  @override
  Future<List<int>> readCharacteristic(GattCharacteristicId id) async {
    final characteristic = _qualify(id);
    try {
      return await _ble.readCharacteristic(characteristic).timeout(kDefaultGattTimeout);
    } on TimeoutException {
      throw BleTimeoutException('Timed out reading ${id.name}');
    } catch (e) {
      // See the TODO on BleGattErrorException: the plugin's exact
      // exception hierarchy for GATT failures is not verified against an
      // installed SDK in this environment, so it is caught broadly here.
      throw BleGattErrorException('Failed to read ${id.name}: $e');
    }
  }

  @override
  Future<void> writeCharacteristic(GattCharacteristicId id, List<int> value) async {
    final characteristic = _qualify(id);
    try {
      await _ble
          .writeCharacteristicWithResponse(characteristic, value: value)
          .timeout(kDefaultGattTimeout);
    } on TimeoutException {
      throw BleTimeoutException('Timed out writing ${id.name}');
    } catch (e) {
      throw BleGattErrorException('Failed to write ${id.name}: $e');
    }
  }

  @override
  Stream<List<int>> subscribeToCharacteristic(GattCharacteristicId id) {
    final characteristic = _qualify(id);
    return _ble.subscribeToCharacteristic(characteristic).handleError((
      Object error,
      StackTrace stackTrace,
    ) {
      throw BleGattErrorException('Notification stream error on ${id.name}: $error');
    });
  }

  @override
  void dispose() {
    unawaited(_connectionSub?.cancel());
    unawaited(_linkStateController.close());
  }
}
