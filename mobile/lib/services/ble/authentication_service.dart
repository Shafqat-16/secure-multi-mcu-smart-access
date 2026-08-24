/// Drives the full 3-step mutual challenge/response handshake
/// (`protocol/session.dart`) against a connected device via [BleManager],
/// per `docs/ble_gatt_reference.md`.
library;

import 'dart:async';
import 'dart:math';

import '../../protocol/messages.dart';
import '../../protocol/session.dart';
import 'ble_errors.dart';
import 'ble_manager.dart';
import 'gatt_characteristic.dart';

/// Timeout for the whole 3-step exchange (write + wait for notify + write).
const Duration kAuthenticationTimeout = Duration(seconds: 10);

/// The MTU the app requests immediately after connecting, before starting
/// authentication, so the 48-byte Challenge/Authentication Response
/// payloads fit in a single write/notification without app-level
/// reassembly (see `docs/ble_gatt_reference.md` "MTU").
const int kPreferredMtu = 185;
const int kMinimumUsableMtu = 64;

sealed class AuthenticationServiceException implements Exception {
  const AuthenticationServiceException(this.message);

  final String message;

  @override
  String toString() => '$runtimeType: $message';
}

/// The device did not send a Challenge notification before
/// [kAuthenticationTimeout] elapsed.
final class ChallengeTimeoutException extends AuthenticationServiceException {
  const ChallengeTimeoutException(super.message);
}

/// The device's proof failed to verify. Wraps [DeviceProofInvalidException]
/// so callers of this service only need to depend on this file's
/// exception types, not `protocol/session.dart`'s.
final class AuthenticationRejectedException extends AuthenticationServiceException {
  const AuthenticationRejectedException(super.message);
}

class AuthenticationService {
  AuthenticationService({required BleManager bleManager, Random? random})
      : _ble = bleManager,
        _random = random ?? Random.secure();

  final BleManager _ble;
  final Random _random;

  /// Requests a larger MTU (best-effort -- if the peer refuses, the
  /// firmware falls back to `MCU_FLAG_FRAGMENT` reassembly per the GATT
  /// reference doc, which this app does not yet implement; see README).
  Future<void> negotiateMtu() async {
    try {
      await _ble.requestMtu(kPreferredMtu);
    } on BleException {
      // Best-effort: proceed with whatever MTU is already in effect.
      // If it's below kMinimumUsableMtu the Challenge read below will
      // simply fail with a length mismatch, which surfaces clearly.
    }
  }

  /// Runs the full handshake: write Authentication -> await Challenge
  /// notification -> verify device proof -> write Authentication
  /// Response. Returns the now-[SessionPhase.established] [session].
  ///
  /// Throws [AuthenticationRejectedException] if the device's proof does
  /// not verify (per the security model, this must be treated as fatal --
  /// the caller should disconnect rather than retry against the same
  /// device without user re-confirmation). Throws [ChallengeTimeoutException]
  /// if no Challenge notification arrives in time.
  Future<AppAuthSession> authenticate({
    required List<int> pairingKey,
    required int credentialId,
  }) async {
    final session = AppAuthSession(pairingKey: pairingKey);

    // Subscribe before writing the request to avoid a race where the
    // device notifies before our subscription is active.
    final challengeStream = _ble.subscribeToCharacteristic(GattCharacteristicId.challenge);
    final challengeFuture = challengeStream.first;

    final request = session.createAuthRequest(credentialId: credentialId, random: _random);
    await _ble.writeCharacteristic(GattCharacteristicId.authentication, request.pack());

    final List<int> challengeBytes;
    try {
      challengeBytes = await challengeFuture.timeout(kAuthenticationTimeout);
    } on TimeoutException {
      session.reset();
      throw const ChallengeTimeoutException(
        'Device did not send a Challenge notification in time',
      );
    }

    final challenge = AuthResponseMessage.unpack(challengeBytes);

    final AuthResponseMessage response;
    try {
      response = session.processChallenge(challenge);
    } on DeviceProofInvalidException catch (e) {
      throw AuthenticationRejectedException(e.message);
    }

    await _ble.writeCharacteristic(GattCharacteristicId.authenticationResponse, response.pack());
    return session;
  }
}
