/// Issues authenticated Lock/Unlock commands using an established
/// [AppAuthSession], per `docs/ble_gatt_reference.md`.
///
/// A successful call here only means the GATT write was accepted (the
/// firmware's ATT-level "ACK") -- the actual state transition
/// (`AC_STATE_UNLOCKING` -> `AC_STATE_UNLOCKED`, etc.) arrives
/// asynchronously via the Lock Status notification, which
/// `DeviceStatusService` exposes separately. `LockViewModel` is
/// responsible for correlating the two.
library;

import 'dart:async';

import '../../protocol/mcu_frame.dart';
import '../../protocol/messages.dart';
import '../../protocol/session.dart';
import 'ble_errors.dart';
import 'ble_manager.dart';
import 'gatt_characteristic.dart';

const Duration kLockCommandTimeout = Duration(seconds: 8);

sealed class LockCommandException implements Exception {
  const LockCommandException(this.message);

  final String message;

  @override
  String toString() => '$runtimeType: $message';
}

/// No established, unexpired session -- re-authenticate before retrying.
final class LockCommandNoSessionException extends LockCommandException {
  const LockCommandNoSessionException(super.message);
}

/// The GATT write was not acknowledged within [kLockCommandTimeout].
final class LockCommandTimeoutException extends LockCommandException {
  const LockCommandTimeoutException(super.message);
}

/// The firmware rejected the write at the ATT level (bad session, replay,
/// integrity failure, or the access-control state machine refused the
/// transition from its current state) -- see
/// `docs/ble_gatt_reference.md` "Payload format & error handling".
final class LockCommandRejectedException extends LockCommandException {
  const LockCommandRejectedException(super.message);
}

class LockService {
  LockService({required BleManager bleManager}) : _ble = bleManager;

  final BleManager _ble;

  Future<void> lock({
    required AppAuthSession session,
    required int requestId,
    required int actorId,
  }) {
    return _sendCommand(
      session: session,
      characteristic: GattCharacteristicId.lockCommand,
      msgType: McuMsgType.lockCommand,
      requestId: requestId,
      actorId: actorId,
    );
  }

  Future<void> unlock({
    required AppAuthSession session,
    required int requestId,
    required int actorId,
  }) {
    return _sendCommand(
      session: session,
      characteristic: GattCharacteristicId.unlockCommand,
      msgType: McuMsgType.unlockCommand,
      requestId: requestId,
      actorId: actorId,
    );
  }

  Future<void> _sendCommand({
    required AppAuthSession session,
    required GattCharacteristicId characteristic,
    required McuMsgType msgType,
    required int requestId,
    required int actorId,
  }) async {
    final payload = LockCommandMessage(requestId: requestId, actorId: actorId).pack();

    final List<int> frameBytes;
    try {
      frameBytes = session.buildAuthenticatedFrame(msgType: msgType, payload: payload);
    } on SessionNotEstablishedException catch (e) {
      throw LockCommandNoSessionException(e.message);
    }

    try {
      await _ble.writeCharacteristic(characteristic, frameBytes).timeout(kLockCommandTimeout);
    } on TimeoutException {
      throw LockCommandTimeoutException('${characteristic.name} write not acknowledged in time');
    } on BleException catch (e) {
      throw LockCommandRejectedException('${characteristic.name} write rejected: ${e.message}');
    }
  }
}
