import 'dart:async';

import 'package:flutter/foundation.dart';

import '../models/access_event.dart';
import '../services/ble/ble_errors.dart';
import '../services/ble/device_status_service.dart';

/// Access history: an initial page load via [refresh], then live
/// appends from the Event Log characteristic's notifications. Bounded
/// client-side to [_maxRetained] entries (mirrors the firmware's own
/// EVENT_LOG_CAPACITY ring-buffer eviction -- there is no point
/// retaining more history in the app than the device itself keeps).
class HistoryViewModel extends ChangeNotifier {
  HistoryViewModel({required DeviceStatusService statusService})
      : _statusService = statusService {
    _eventSub = _statusService.eventLogStream.listen(_onLiveEvent, onError: _onStreamError);
  }

  static const int _maxRetained = 64;

  final DeviceStatusService _statusService;
  late final StreamSubscription<dynamic> _eventSub;

  final List<AccessEvent> _events = [];
  bool _isBusy = false;
  String? _error;

  List<AccessEvent> get events => List.unmodifiable(_events);
  bool get isBusy => _isBusy;
  String? get error => _error;

  Future<void> refresh() async {
    _isBusy = true;
    _error = null;
    notifyListeners();
    try {
      final records = await _statusService.readEventLog();
      _events
        ..clear()
        ..addAll(records.map(AccessEvent.fromMessage));
      _trim();
    } on BleException catch (e) {
      _error = e.message;
    } catch (e) {
      _error = e.toString();
    } finally {
      _isBusy = false;
      notifyListeners();
    }
  }

  void _onLiveEvent(dynamic message) {
    _events.add(AccessEvent.fromMessage(message));
    _trim();
    notifyListeners();
  }

  void _trim() {
    while (_events.length > _maxRetained) {
      _events.removeAt(0);
    }
  }

  void _onStreamError(Object e) {
    _error = e is BleException ? e.message : e.toString();
    notifyListeners();
  }

  @override
  void dispose() {
    _eventSub.cancel();
    super.dispose();
  }
}
