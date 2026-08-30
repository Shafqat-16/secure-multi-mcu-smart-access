import 'package:flutter/foundation.dart';

import '../models/device_info.dart';
import '../models/firmware_info.dart';
import '../services/ble/ble_errors.dart';
import '../services/ble/device_status_service.dart';

/// Read-once (well-known to be static per boot) device identity and
/// firmware version, for the Device Information / Firmware Information
/// screens. Deliberately separate from [LockViewModel]: these values
/// don't change while connected, so there's no notification stream to
/// subscribe to, only an explicit [refresh].
class DeviceDetailsViewModel extends ChangeNotifier {
  DeviceDetailsViewModel({required DeviceStatusService statusService})
      : _statusService = statusService;

  final DeviceStatusService _statusService;

  DeviceInfo? _deviceInfo;
  FirmwareInfo? _firmwareInfo;
  bool _isBusy = false;
  String? _error;

  DeviceInfo? get deviceInfo => _deviceInfo;
  FirmwareInfo? get firmwareInfo => _firmwareInfo;
  bool get isBusy => _isBusy;
  String? get error => _error;

  Future<void> refresh() async {
    _isBusy = true;
    _error = null;
    notifyListeners();
    try {
      final hello = await _statusService.readDeviceInfo();
      final firmware = await _statusService.readFirmwareInfo();
      _deviceInfo = DeviceInfo.fromMessage(hello);
      _firmwareInfo = FirmwareInfo.fromMessage(firmware);
    } on BleException catch (e) {
      _error = e.message;
    } catch (e) {
      _error = e.toString();
    } finally {
      _isBusy = false;
      notifyListeners();
    }
  }
}
