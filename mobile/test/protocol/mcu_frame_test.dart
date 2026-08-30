import 'dart:typed_data';

import 'package:test/test.dart';

import 'package:mobile/protocol/crc16.dart';
import 'package:mobile/protocol/mcu_frame.dart';

void main() {
  group('crc16Ccitt', () {
    test('matches the CRC-16/CCITT-FALSE catalogue check value', () {
      // Standard check value for ASCII "123456789" -- same vector used by
      // common/tests/test_crc16.c and tools/protocol_test/mcu_protocol.py,
      // so all three implementations are cross-verified against it.
      expect(crc16Ccitt('123456789'.codeUnits), 0x29B1);
    });
  });

  group('McuFrame', () {
    test('round-trips an unauthenticated frame', () {
      final frame = McuFrame(
        msgType: McuMsgType.heartbeat,
        sequence: 42,
        payload: Uint8List.fromList('PING'.codeUnits),
      );
      final wire = frame.encode();
      final decoded = McuFrame.decode(wire);

      expect(decoded.msgType, McuMsgType.heartbeat);
      expect(decoded.sequence, 42);
      expect(decoded.payload, Uint8List.fromList('PING'.codeUnits));
      expect(decoded.isAuthenticated, isFalse);
    });

    test('round-trips an authenticated frame with a valid tag', () {
      final key = Uint8List.fromList(List.generate(32, (i) => i));
      final frame = McuFrame(
        msgType: McuMsgType.unlockCommand,
        sequence: 7,
        flags: McuFlags.authenticated,
        payload: Uint8List.fromList([1, 2, 3, 4, 5]),
      );
      final wire = frame.encode(authKey: key);
      final decoded = McuFrame.decode(wire, authKey: key);

      expect(decoded.isAuthenticated, isTrue);
      expect(decoded.payload, frame.payload);
    });

    test('rejects a frame whose header CRC does not match (corruption)', () {
      final frame = McuFrame(msgType: McuMsgType.hello, sequence: 0, payload: Uint8List(0));
      final wire = frame.encode();
      wire[3] ^= 0xFF; // corrupt msg_type after the CRC was computed

      expect(() => McuFrame.decode(wire), throwsA(isA<Exception>()));
    });

    test('encode() refuses to build an AUTHENTICATED frame without a key', () {
      final frame = McuFrame(
        msgType: McuMsgType.lockCommand,
        sequence: 0,
        flags: McuFlags.authenticated,
        payload: Uint8List(0),
      );
      expect(() => frame.encode(), throwsA(isA<McuFrameAuthKeyRequiredException>()));
    });
  });
}
