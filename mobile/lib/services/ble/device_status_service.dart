/// Reads and subscribes to the read-only status/info characteristics:
/// Device Information, Firmware Version, Lock Status, Door Status,
/// Battery Status, Event Log, and Configuration.
///
/// These characteristics carry bare, unframed structs (no CRC/HMAC/
/// sequence envelope) per `docs/ble_gatt_reference.md` -- "a stale or
/// corrupted read is not a safety issue (the app can just re-read)" -- so,
/// unlike `LockService`, this file never touches `protocol/session.dart`.
library;

import '../../protocol/messages.dart';
import 'ble_errors.dart';
import 'ble_manager.dart';
import 'gatt_characteristic.dart';

/// `EVENT_LOG_CAPACITY` -- upper bound on how many records
/// [DeviceStatusService.readEventLog] will ever request in one page, so a
/// misbehaving peripheral can't cause an unbounded read loop.
const int kEventLogCapacity = 64;

T _decode<T>(List<int> bytes, T Function(List<int>) unpack, String label) {
  try {
    return unpack(bytes);
  } on McuMessageLengthException catch (e) {
    throw BleInvalidPacketException('Malformed $label payload: ${e.message}');
  }
}

class DeviceStatusService {
  DeviceStatusService({required BleManager bleManager}) : _ble = bleManager;

  final BleManager _ble;

  Future<HelloMessage> readDeviceInfo() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.deviceInformation);
    return _decode(bytes, HelloMessage.unpack, 'DeviceInformation');
  }

  Future<FirmwareInfoMessage> readFirmwareInfo() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.firmwareVersion);
    return _decode(bytes, FirmwareInfoMessage.unpack, 'FirmwareVersion');
  }

  Future<LockStatusMessage> readLockStatus() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.lockStatus);
    return _decode(bytes, LockStatusMessage.unpack, 'LockStatus');
  }

  Stream<LockStatusMessage> get lockStatusStream => _ble
      .subscribeToCharacteristic(GattCharacteristicId.lockStatus)
      .map((bytes) => _decode(bytes, LockStatusMessage.unpack, 'LockStatus'));

  Future<DoorStatusMessage> readDoorStatus() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.doorStatus);
    return _decode(bytes, DoorStatusMessage.unpack, 'DoorStatus');
  }

  Stream<DoorStatusMessage> get doorStatusStream => _ble
      .subscribeToCharacteristic(GattCharacteristicId.doorStatus)
      .map((bytes) => _decode(bytes, DoorStatusMessage.unpack, 'DoorStatus'));

  /// Raw battery percent byte (`0xFF` = unknown/mains powered); see
  /// `lib/models/battery_status.dart` for the typed wrapper.
  Future<int> readBatteryPercent() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.batteryStatus);
    if (bytes.isEmpty) {
      throw const BleInvalidPacketException('Empty BatteryStatus payload');
    }
    return bytes[0];
  }

  Stream<int> get batteryPercentStream => _ble
      .subscribeToCharacteristic(GattCharacteristicId.batteryStatus)
      .map((bytes) {
    if (bytes.isEmpty) {
      throw const BleInvalidPacketException('Empty BatteryStatus notification');
    }
    return bytes[0];
  });

  Stream<EventRecordMessage> get eventLogStream => _ble
      .subscribeToCharacteristic(GattCharacteristicId.eventLog)
      .map((bytes) => _decode(bytes, EventRecordMessage.unpack, 'EventLog'));

  /// Pages through the device's event log by issuing sequential reads, per
  /// `docs/ble_gatt_reference.md` ("Client reads sequentially to page
  /// through history").
  ///
  /// TODO(protocol ambiguity, not verifiable without the real firmware):
  /// the GATT reference does not specify how the server signals
  /// "end of log" for sequential reads (a sentinel record? repeating the
  /// last record? a GATT error?). This implementation uses a conservative
  /// heuristic -- stop when two consecutive reads return byte-identical
  /// records, or after [kEventLogCapacity] reads, whichever comes first --
  /// and should be revisited once the nRF52840 event-log read cursor
  /// behavior is finalized.
  Future<List<EventRecordMessage>> readEventLog({int maxRecords = kEventLogCapacity}) async {
    final records = <EventRecordMessage>[];
    List<int>? previousBytes;

    for (var i = 0; i < maxRecords; i++) {
      final bytes = await _ble.readCharacteristic(GattCharacteristicId.eventLog);
      if (previousBytes != null && _bytesEqual(bytes, previousBytes)) {
        break;
      }
      records.add(_decode(bytes, EventRecordMessage.unpack, 'EventLog'));
      previousBytes = bytes;
    }
    return records;
  }

  Future<ConfigurationMessage> readConfiguration() async {
    final bytes = await _ble.readCharacteristic(GattCharacteristicId.configuration);
    return _decode(bytes, ConfigurationMessage.unpack, 'Configuration');
  }

  /// Writes a configuration value. Per `docs/ble_gatt_reference.md` this
  /// "requires an established, authenticated session" -- see the caveat
  /// on [ConfigurationMessage] about how that requirement is (and is not)
  /// reflected in the wire format. Callers are responsible for ensuring
  /// `AuthViewModel`'s session is valid before calling this; this method
  /// does not itself take a session because the payload is not
  /// frame-wrapped.
  Future<void> writeConfiguration(ConfigurationMessage configuration) {
    return _ble.writeCharacteristic(GattCharacteristicId.configuration, configuration.pack());
  }
}

bool _bytesEqual(List<int> a, List<int> b) {
  if (a.length != b.length) return false;
  for (var i = 0; i < a.length; i++) {
    if (a[i] != b[i]) return false;
  }
  return true;
}
