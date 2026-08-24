/// CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no input/output reflection,
/// no XOR-out).
///
/// This is a bit-exact Dart port of `crc16_ccitt()` in
/// `common/src/crc16.c`, which is the algorithm the nRF52840 firmware uses
/// to protect the frame header (see `common/include/mcu_protocol.h`). Both
/// implementations must stay in lock-step; if you change one, change (or at
/// least re-verify against) the other.
///
/// Verified against the standard CRC-16/CCITT-FALSE check value: encoding
/// the ASCII bytes of "123456789" must produce `0x29B1` (see
/// `test/protocol/crc16_test.dart`).
library;

/// Computes the CRC-16/CCITT-FALSE checksum of [data].
int crc16Ccitt(List<int> data) {
  var crc = 0xFFFF;

  for (final byte in data) {
    crc ^= (byte & 0xFF) << 8;
    for (var bit = 0; bit < 8; bit++) {
      if ((crc & 0x8000) != 0) {
        crc = ((crc << 1) ^ 0x1021) & 0xFFFF;
      } else {
        crc = (crc << 1) & 0xFFFF;
      }
    }
  }

  return crc & 0xFFFF;
}
