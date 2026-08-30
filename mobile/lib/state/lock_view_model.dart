/// Current lock/door/battery state plus the lock()/unlock() actions,
/// backed by [LockService] (writes) and [DeviceStatusService]
/// (reads/notifications).
library;

import 'dart:async';

import 'package:flutter/foundation.dart';

import '../models/battery_status.dart';
import '../models/door_state.dart';
import '../models/lock_state.dart';
import '../protocol/messages.dart';
import '../protocol/session.dart';
import '../services/ble/ble_errors.dart';
import '../services/ble/device_status_service.dart';
import '../services/ble/lock_service.dart';

class LockViewModel extends ChangeNotifier {
  LockViewModel({
    required LockService lockService,
    required DeviceStatusService statusService,
    required AppAuthSession? Function() sessionProvider,
  })  : _lockService = lockService,
        _statusService = statusService,
        _sessionProvider = sessionProvider {
    _lockStatusSub = _statusService.lockStatusStream.listen(_onLockStatus, onError: _onStreamError);
    _doorStatusSub = _statusService.doorStatusStream.listen(_onDoorStatus, onError: _onStreamError);
    _batterySub = _statusService.batteryPercentStream.listen(_onBattery, onError: _onStreamError);
  }

  final LockService _lockService;
  final DeviceStatusService _statusService;
  final AppAuthSession? Function() _sessionProvider;

  StreamSubscription<LockStatusMessage>? _lockStatusSub;
  StreamSubscription<DoorStatusMessage>? _doorStatusSub;
  StreamSubscription<int>? _batterySub;

  LockStatus? _lockStatus;
  LockStatus? get lockStatus => _lockStatus;

  DoorState? _doorState;
  DoorState? get doorState => _doorState;

  BatteryStatus? _batteryStatus;
  BatteryStatus? get batteryStatus => _batteryStatus;

  /// True while a lock()/unlock() write is in flight -- screens should
  /// disable the action buttons while this is true.
  bool _pending = false;
  bool get isPending => _pending;

  String? _error;
  String? get error => _error;

  int _requestIdCounter = 1;
  int _nextRequestId() => _requestIdCounter++;

  /// Performs the initial reads for all three status characteristics.
  /// Call once after a session is established; subsequent updates arrive
  /// via the notification streams.
  Future<void> refreshInitialStatus() async {
    try {
      final status = await _statusService.readLockStatus();
      final door = await _statusService.readDoorStatus();
      final battery = await _statusService.readBatteryPercent();
      _lockStatus = LockStatus.fromMessage(status);
      _doorState = DoorState.fromByte(door.doorState);
      _batteryStatus = BatteryStatus.fromByte(battery);
      _error = null;
    } catch (e) {
      _error = _describeError(e);
    } finally {
      notifyListeners();
    }
  }

  /// [actorId] is the opaque `uint8_t` credential/user identifier attached
  /// to this command (`msg_lock_command_t.actor_id`); callers typically
  /// pass the low byte of the authenticated session's `credential_id`.
  Future<void> lock({required int actorId}) => _sendCommand(unlock: false, actorId: actorId);

  Future<void> unlock({required int actorId}) => _sendCommand(unlock: true, actorId: actorId);

  Future<void> _sendCommand({required bool unlock, required int actorId}) async {
    final session = _sessionProvider();
    if (session == null || !session.isValid()) {
      _error = 'No authenticated session -- please re-authenticate before sending a command.';
      notifyListeners();
      return;
    }

    _pending = true;
    _error = null;
    notifyListeners();

    final requestId = _nextRequestId();
    try {
      if (unlock) {
        await _lockService.unlock(session: session, requestId: requestId, actorId: actorId);
      } else {
        await _lockService.lock(session: session, requestId: requestId, actorId: actorId);
      }
      // A successful write only means the firmware accepted the command;
      // the actual LOCKED/UNLOCKED transition arrives asynchronously via
      // _onLockStatus below.
    } on LockCommandException catch (e) {
      _error = e.message;
    } finally {
      _pending = false;
      notifyListeners();
    }
  }

  void _onLockStatus(LockStatusMessage message) {
    _lockStatus = LockStatus.fromMessage(message);
    notifyListeners();
  }

  void _onDoorStatus(DoorStatusMessage message) {
    _doorState = DoorState.fromByte(message.doorState);
    notifyListeners();
  }

  void _onBattery(int percent) {
    _batteryStatus = BatteryStatus.fromByte(percent);
    notifyListeners();
  }

  void _onStreamError(Object error, StackTrace stackTrace) {
    _error = _describeError(error);
    notifyListeners();
  }

  String _describeError(Object error) {
    return error is BleException ? error.message : error.toString();
  }

  @override
  void dispose() {
    unawaited(_lockStatusSub?.cancel());
    unawaited(_doorStatusSub?.cancel());
    unawaited(_batterySub?.cancel());
    super.dispose();
  }
}
