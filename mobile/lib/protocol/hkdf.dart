/// HKDF-SHA256 (RFC 5869), implemented on top of `package:crypto`'s HMAC
/// primitive since that package does not ship HKDF directly.
///
/// Used exactly once in this app: deriving the per-session key in
/// `session.dart` step 2 of the mutual challenge/response handshake,
/// `session_key = HKDF-SHA256(salt=app_nonce||device_nonce,
/// ikm=pairing_key, info="mcu-session-v1")`.
library;

import 'dart:typed_data';

import 'package:crypto/crypto.dart';

const int _hashLen = 32; // SHA-256 digest length.

/// Derives `length` bytes of key material from `ikm` (input keying
/// material, here the long-lived pairing key) using `salt` (here the
/// concatenation of both nonces, which is what makes each derived session
/// key unique per authentication attempt) and an `info` context string
/// (domain separation).
///
/// Implements the standard two-stage construction:
///   1. Extract: `PRK = HMAC-SHA256(key: salt, message: ikm)`
///   2. Expand:  `T(0) = ""`, `T(i) = HMAC-SHA256(key: PRK, message: T(i-1)
///      || info || i)` for `i = 1..ceil(length / 32)`; output is
///      `T(1) || T(2) || ... ` truncated to `length` bytes.
Uint8List hkdfSha256({
  required List<int> salt,
  required List<int> ikm,
  required List<int> info,
  int length = 32,
}) {
  // Extract.
  final prk = Hmac(sha256, salt).convert(ikm).bytes;

  // Expand.
  final blocks = (length / _hashLen).ceil();
  final output = BytesBuilder(copy: false);
  var previous = const <int>[];
  for (var i = 1; i <= blocks; i++) {
    final hmac = Hmac(sha256, prk);
    final input = <int>[...previous, ...info, i & 0xFF];
    previous = hmac.convert(input).bytes;
    output.add(previous);
  }

  final okm = output.toBytes();
  return Uint8List.fromList(okm.sublist(0, length));
}
