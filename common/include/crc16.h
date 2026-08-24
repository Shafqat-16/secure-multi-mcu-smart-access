/**
 * @file crc16.h
 * @brief CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no reflect, no xorout).
 *
 * Used to protect the frame header from bit-errors/UART corruption
 * independently of the (optional) HMAC authentication tag, so that
 * unauthenticated links (e.g. early HELLO handshake) still get integrity
 * checking cheaply.
 */
#ifndef CRC16_H
#define CRC16_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

uint16_t crc16_ccitt(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* CRC16_H */
