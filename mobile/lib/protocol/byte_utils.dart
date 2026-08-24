/// Small little-endian integer packing helpers shared by [McuFrame] and the
/// message codecs in `messages.dart`.
///
/// These mirror the `put_u16le`/`get_u16le`/`put_u32`/`get_u32` static
/// helpers in `common/src/mcu_protocol.c` and `common/src/mcu_messages.c`
/// byte-for-byte, so the wire representation produced here is identical to
/// what the nRF52840 firmware encodes/decodes.
library;

import 'dart:typed_data';

/// Writes [value] as an unsigned 16-bit little-endian integer starting at
/// [offset] in [buffer].
void putU16LE(Uint8List buffer, int offset, int value) {
  buffer[offset] = value & 0xFF;
  buffer[offset + 1] = (value >> 8) & 0xFF;
}

/// Reads an unsigned 16-bit little-endian integer starting at [offset].
int getU16LE(List<int> buffer, int offset) {
  return (buffer[offset] & 0xFF) | ((buffer[offset + 1] & 0xFF) << 8);
}

/// Writes [value] as an unsigned 32-bit little-endian integer starting at
/// [offset] in [buffer].
void putU32LE(Uint8List buffer, int offset, int value) {
  buffer[offset] = value & 0xFF;
  buffer[offset + 1] = (value >> 8) & 0xFF;
  buffer[offset + 2] = (value >> 16) & 0xFF;
  buffer[offset + 3] = (value >> 24) & 0xFF;
}

/// Reads an unsigned 32-bit little-endian integer starting at [offset].
///
/// Returned as a Dart `int` (64-bit on the VM), so the full unsigned u32
/// range is representable without overflow.
int getU32LE(List<int> buffer, int offset) {
  return (buffer[offset] & 0xFF) |
      ((buffer[offset + 1] & 0xFF) << 8) |
      ((buffer[offset + 2] & 0xFF) << 16) |
      ((buffer[offset + 3] & 0xFF) << 24);
}
