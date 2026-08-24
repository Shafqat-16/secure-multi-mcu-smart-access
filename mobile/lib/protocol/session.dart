/// App-side mutual challenge/response authentication and per-session
/// state, mirroring the three-message flow documented in
/// `nrf52840/security/session.h` and `docs/ble_gatt_reference.md`:
///
/// ```text
/// 1. App -> Device : write Authentication char:   { credential_id, app_nonce }
/// 2. Device -> App : notify Challenge char:        { device_nonce, device_proof }
///                     device_proof = HMAC(session_key, app_nonce || device_nonce)
/// 3. App -> Device : write AuthenticationResponse: { app_nonce (echo), app_proof }
///                     app_proof   = HMAC(session_key, device_nonce || app_nonce)
/// ```
///
/// `session_key = HKDF-SHA256(salt = app_nonce || device_nonce,
/// ikm = pairing_key, info = "mcu-session-v1")`.
///
/// This file is pure Dart with no BLE/Flutter imports: it only transforms
/// byte arrays, so it is fully unit-testable by constructing both the
/// "app" and a hand-rolled "device" side (using the same [deriveSessionKey]
/// / [computeHmacSha256] helpers exported here) in a test and asserting
/// they agree -- see `test/protocol/session_test.dart`.
///
/// SECURITY NOTE: if the device's proof in step 2 does not verify, this
/// throws [DeviceProofInvalidException] rather than returning an error
/// code that could be accidentally ignored. Callers MUST NOT proceed to
/// step 3 (or trust the peer in any way) when that exception is thrown --
/// per the project brief, a device that fails this check may not be the
/// genuine paired lock.
library;

import 'dart:convert';
import 'dart:math';
import 'dart:typed_data';

import 'package:crypto/crypto.dart';

import 'hkdf.dart';
import 'mcu_frame.dart';
import 'messages.dart';
import 'sequence.dart';

/// `SESSION_NONCE_LEN`.
const int kSessionNonceLength = 16;

/// `SESSION_KEY_LEN`.
const int kSessionKeyLength = 32;

/// `SESSION_TIMEOUT_MS` (5 minutes).
const Duration kSessionTimeout = Duration(milliseconds: 300000);

/// Domain-separation string mixed into the HKDF `info` parameter, per
/// `nrf52840/security/session.h`.
const String _hkdfInfo = 'mcu-session-v1';

/// Generates a fresh cryptographically-suitable nonce using [random] (pass
/// `Random.secure()` in production; a seeded `Random` is fine in tests
/// that need determinism).
Uint8List generateNonce(Random random, {int length = kSessionNonceLength}) {
  final bytes = Uint8List(length);
  for (var i = 0; i < length; i++) {
    bytes[i] = random.nextInt(256);
  }
  return bytes;
}

/// Derives the per-session key: `HKDF-SHA256(salt = appNonce||deviceNonce,
/// ikm = pairingKey, info = "mcu-session-v1")`.
///
/// Exposed at top level (not just used internally by [AppAuthSession]) so
/// tests can independently play the "device" role and confirm both sides
/// derive an identical key from the same two nonces and pairing key.
Uint8List deriveSessionKey({
  required List<int> appNonce,
  required List<int> deviceNonce,
  required List<int> pairingKey,
}) {
  final salt = Uint8List.fromList([...appNonce, ...deviceNonce]);
  return hkdfSha256(
    salt: salt,
    ikm: pairingKey,
    info: utf8.encode(_hkdfInfo),
    length: kSessionKeyLength,
  );
}

/// `HMAC-SHA256(key, message)`, full 32-byte digest. Exposed at top level
/// for the same reason as [deriveSessionKey]: it lets a test construct the
/// "device" side's proofs using the exact same primitive the app uses.
Uint8List computeHmacSha256(List<int> key, List<int> message) {
  return Uint8List.fromList(Hmac(sha256, key).convert(message).bytes);
}

bool _constantTimeEquals(List<int> a, List<int> b) {
  if (a.length != b.length) return false;
  var diff = 0;
  for (var i = 0; i < a.length; i++) {
    diff |= a[i] ^ b[i];
  }
  return diff == 0;
}

/// Where an [AppAuthSession] is in the 3-step handshake.
enum SessionPhase {
  /// No handshake in progress; a new [AppAuthSession.createAuthRequest]
  /// call is required.
  idle,

  /// Step 1 sent, awaiting the device's Challenge notification.
  requestSent,

  /// Step 2 verified and step 3 computed; the session key is live and
  /// [AppAuthSession.buildAuthenticatedFrame] may be used, subject to
  /// [AppAuthSession.isValid].
  established,

  /// [kSessionTimeout] has elapsed since establishment; a new handshake is
  /// required before further commands can be sent.
  expired,
}

/// Base type for every error [AppAuthSession] can raise.
sealed class SessionException implements Exception {
  const SessionException(this.message);

  final String message;

  @override
  String toString() => '$runtimeType: $message';
}

/// A handshake method was called out of order (e.g. [AppAuthSession.
/// processChallenge] before [AppAuthSession.createAuthRequest]).
final class SessionStateException extends SessionException {
  const SessionStateException(super.message);
}

/// The device's step-2 proof did not match. Per the security model this is
/// treated as "this may not be the genuine paired lock" -- callers must
/// abort the connection/handshake, not retry silently.
final class DeviceProofInvalidException extends SessionException {
  const DeviceProofInvalidException(super.message);
}

/// A caller tried to build an authenticated command frame without a live,
/// established session.
final class SessionNotEstablishedException extends SessionException {
  const SessionNotEstablishedException(super.message);
}

/// The app-side attempted to use a session past [kSessionTimeout].
final class SessionExpiredException extends SessionException {
  const SessionExpiredException(super.message);
}

/// Drives the app's side of the 3-step mutual challenge/response
/// handshake and, once established, builds authenticated Lock/Unlock
/// command frames.
///
/// One instance corresponds to one authentication attempt / one live BLE
/// session; construct a new instance (or call [reset]) after a disconnect
/// or session expiry, mirroring `session_reset()` on the firmware side.
class AppAuthSession {
  AppAuthSession({required List<int> pairingKey, this.sessionTimeout = kSessionTimeout})
      : _pairingKey = Uint8List.fromList(pairingKey);

  final Uint8List _pairingKey;
  final Duration sessionTimeout;

  SessionPhase _phase = SessionPhase.idle;
  int? _credentialId;
  Uint8List? _appNonce;
  Uint8List? _deviceNonce;
  Uint8List? _sessionKey;
  DateTime? _establishedAt;
  McuSequenceGenerator _seq = McuSequenceGenerator();

  SessionPhase get phase => _phase;
  int? get credentialId => _credentialId;
  DateTime? get establishedAt => _establishedAt;

  /// The next sequence number [buildAuthenticatedFrame] would assign,
  /// without consuming it. Exposed for the Diagnostics screen. `null` if
  /// no session has ever been established.
  int? get nextSequencePeek => _sessionKey == null ? null : _seq.peek;

  /// Step 1: builds the `AuthRequestMessage` to write to the Authentication
  /// characteristic, generating a fresh app nonce (or using [nonce] if the
  /// caller supplies one, e.g. from a test).
  AuthRequestMessage createAuthRequest({
    required int credentialId,
    Uint8List? nonce,
    Random? random,
  }) {
    if (_phase != SessionPhase.idle) {
      throw SessionStateException(
        'createAuthRequest() called in phase $_phase (expected idle); call reset() first',
      );
    }
    final appNonce = nonce ?? generateNonce(random ?? Random.secure());
    _appNonce = appNonce;
    _credentialId = credentialId;
    _phase = SessionPhase.requestSent;
    return AuthRequestMessage(credentialId: credentialId, nonce: appNonce);
  }

  /// Step 2 -> 3: verifies the device's [challenge] (received from the
  /// Challenge characteristic notification) and, if valid, derives the
  /// session key and returns the `AuthResponseMessage` to write to the
  /// Authentication Response characteristic.
  ///
  /// Throws [DeviceProofInvalidException] -- and resets to [SessionPhase.
  /// idle] -- if the device's proof does not verify. Callers must treat
  /// that as fatal for this connection attempt.
  AuthResponseMessage processChallenge(AuthResponseMessage challenge) {
    if (_phase != SessionPhase.requestSent) {
      throw SessionStateException(
        'processChallenge() called in phase $_phase (expected requestSent)',
      );
    }
    final appNonce = _appNonce!;
    final deviceNonce = challenge.nonce;

    final sessionKey = deriveSessionKey(
      appNonce: appNonce,
      deviceNonce: deviceNonce,
      pairingKey: _pairingKey,
    );
    final expectedDeviceProof = computeHmacSha256(sessionKey, [...appNonce, ...deviceNonce]);

    if (!_constantTimeEquals(expectedDeviceProof, challenge.proof)) {
      reset();
      throw const DeviceProofInvalidException(
        'Device challenge proof did not verify -- this device may not be '
        'the genuine paired lock. Aborting authentication.',
      );
    }

    _sessionKey = sessionKey;
    _deviceNonce = deviceNonce;
    _seq = McuSequenceGenerator();
    _establishedAt = DateTime.now();
    _phase = SessionPhase.established;

    final ownProof = computeHmacSha256(sessionKey, [...deviceNonce, ...appNonce]);
    return AuthResponseMessage(nonce: appNonce, proof: ownProof);
  }

  /// Whether the session is currently [SessionPhase.established] and has
  /// not yet exceeded [sessionTimeout]. Also lazily flips the phase to
  /// [SessionPhase.expired] as a side effect when the timeout has elapsed,
  /// mirroring `session_check_timeout()`.
  bool isValid({DateTime? now}) {
    if (_phase != SessionPhase.established) return false;
    final elapsed = (now ?? DateTime.now()).difference(_establishedAt!);
    if (elapsed >= sessionTimeout) {
      _phase = SessionPhase.expired;
      return false;
    }
    return true;
  }

  /// Builds and encodes an authenticated command frame (e.g. Lock Command
  /// / Unlock Command) using the established session key and the next
  /// sequence number.
  ///
  /// Throws [SessionNotEstablishedException] if [isValid] is false --
  /// callers (see `lib/services/ble/lock_service.dart`) should surface
  /// this as "re-authenticate" rather than attempting the GATT write,
  /// since the firmware would reject it as a no-op anyway per
  /// `docs/ble_gatt_reference.md`.
  Uint8List buildAuthenticatedFrame({
    required McuMsgType msgType,
    required List<int> payload,
  }) {
    if (!isValid()) {
      throw SessionNotEstablishedException(
        'cannot build authenticated frame: session phase is $_phase',
      );
    }
    final frame = McuFrame(
      msgType: msgType,
      sequence: _seq.next(),
      payload: Uint8List.fromList(payload),
      flags: McuFlags.authenticated,
    );
    return frame.encode(authKey: _sessionKey);
  }

  /// Drops back to [SessionPhase.idle] and clears all derived secrets,
  /// mirroring `session_reset()` (called on BLE disconnect on the
  /// firmware side; the app should do the same).
  void reset() {
    _phase = SessionPhase.idle;
    _credentialId = null;
    _appNonce = null;
    _deviceNonce = null;
    _sessionKey = null;
    _establishedAt = null;
    _seq = McuSequenceGenerator();
  }
}
