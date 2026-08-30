import 'package:test/test.dart';

import 'package:mobile/models/lock_state.dart';
import 'package:mobile/models/door_state.dart';
import 'package:mobile/models/battery_status.dart';

void main() {
  group('LockState', () {
    test('fromValue maps every documented wire value', () {
      expect(LockState.fromValue(0), LockState.locked);
      expect(LockState.fromValue(5), LockState.unlocked);
      expect(LockState.fromValue(9), LockState.alarm);
    });

    test('fromValue returns null for an undefined value rather than throwing', () {
      expect(LockState.fromValue(99), isNull);
    });

    test('isTransient is true only for in-flight workflow states', () {
      expect(LockState.locked.isTransient, isFalse);
      expect(LockState.unlocked.isTransient, isFalse);
      expect(LockState.unlocking.isTransient, isTrue);
      expect(LockState.authenticating.isTransient, isTrue);
      expect(LockState.fault.isTransient, isFalse);
    });
  });

  group('DoorState', () {
    test('fromByte never throws on an out-of-range byte', () {
      expect(DoorState.fromByte(200), DoorState.unknown);
    });

    test('fromByte maps unknown/closed/open per lock_door_state_t', () {
      expect(DoorState.fromByte(0), DoorState.unknown);
      expect(DoorState.fromByte(1), DoorState.closed);
      expect(DoorState.fromByte(2), DoorState.open);
    });
  });

  group('BatteryStatus', () {
    test('0xFF means unknown, not 255%', () {
      final status = BatteryStatus.fromByte(0xFF);
      expect(status.isUnknown, isTrue);
      expect(status.displayString, '--');
    });

    test('isLow triggers at or below 15%', () {
      expect(BatteryStatus.fromByte(15).isLow, isTrue);
      expect(BatteryStatus.fromByte(16).isLow, isFalse);
    });

    test('percent is clamped into 0..100', () {
      expect(BatteryStatus.fromByte(150).percent, 100);
    });
  });
}
