/**
 * @file mcu_types.h
 * @brief Common fixed-width types, limits and enumerations shared by every
 *        MCU target (nRF52840, ESP32, nRF9160), the host simulator and the
 *        Python tooling.
 *
 * This header intentionally contains no dynamic allocation, no platform
 * headers and no floating point requirements so that it can be compiled
 * unmodified on any of the three MCU toolchains as well as with a plain
 * host gcc for unit testing.
 */
#ifndef MCU_TYPES_H
#define MCU_TYPES_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------
 * Global protocol limits
 *
 * These bounds are enforced by every encoder/decoder in the project. They
 * exist to guarantee static allocation is possible on the most constrained
 * target (nRF52840 with a shared BLE ATT_MTU as low as 23 bytes, and a
 * UART link to the ESP32 that must not require large heap buffers).
 * ------------------------------------------------------------------------ */

/** Maximum payload carried inside a single MCU_LINK frame (bytes). */
#define MCU_PROTO_MAX_PAYLOAD_LEN      128u

/** Total maximum frame size on the wire (header + payload + integrity). */
#define MCU_PROTO_MAX_FRAME_LEN        160u

/** Current wire protocol version. Bump on any incompatible field change. */
#define MCU_PROTO_VERSION              1u

/** Frame synchronization byte pair (little endian on the wire: 0x5A 0xA5). */
#define MCU_PROTO_SYNC_0               0x5Au
#define MCU_PROTO_SYNC_1               0xA5u

/** Size in bytes of the truncated HMAC-SHA256 integrity tag appended to
 *  every authenticated frame (see docs/security_architecture.md). */
#define MCU_PROTO_AUTH_TAG_LEN         8u

/** Size of the fixed protocol header, in bytes, before the payload. */
#define MCU_PROTO_HEADER_LEN           10u

/** Maximum number of in-flight (unacknowledged) frames tracked per link. */
#define MCU_PROTO_MAX_INFLIGHT         4u

/** Bounded retry policy shared by all reliable links. */
#define MCU_PROTO_MAX_RETRIES          3u
#define MCU_PROTO_ACK_TIMEOUT_MS       250u
#define MCU_PROTO_RETRY_BACKOFF_MS     100u

/** BLE GATT related limits. */
#define BLE_MAX_ATT_MTU                247u
#define BLE_DEFAULT_ATT_MTU             23u
#define BLE_MAX_CHAR_PAYLOAD           244u /* MTU - 3 byte ATT header */

/** Session / security limits. */
#define SESSION_NONCE_LEN               16u
#define SESSION_KEY_LEN                 32u
#define SESSION_TIMEOUT_MS           300000u /* 5 minutes */
#define AUTH_MAX_FAILED_ATTEMPTS          5u
#define AUTH_LOCKOUT_DURATION_MS      30000u /* 30 seconds, doubles per escalation */
#define AUTH_LOCKOUT_MAX_DURATION_MS 900000u /* 15 minute ceiling */

/** Event log ring buffer capacity (entries), per device. */
#define EVENT_LOG_CAPACITY               64u

/* ------------------------------------------------------------------------
 * Error codes shared across all modules.
 * ------------------------------------------------------------------------ */
typedef enum mcu_status {
    MCU_OK                       = 0,
    MCU_ERR_INVALID_ARG          = -1,
    MCU_ERR_BUFFER_TOO_SMALL     = -2,
    MCU_ERR_BUFFER_OVERFLOW      = -3,
    MCU_ERR_CRC_MISMATCH         = -4,
    MCU_ERR_AUTH_TAG_MISMATCH    = -5,
    MCU_ERR_BAD_SYNC             = -6,
    MCU_ERR_BAD_VERSION          = -7,
    MCU_ERR_UNKNOWN_MSG_TYPE     = -8,
    MCU_ERR_SEQUENCE_OLD         = -9,
    MCU_ERR_SEQUENCE_DUPLICATE   = -10,
    MCU_ERR_SEQUENCE_GAP         = -11,
    MCU_ERR_SESSION_NOT_READY    = -12,
    MCU_ERR_SESSION_EXPIRED      = -13,
    MCU_ERR_AUTH_FAILED          = -14,
    MCU_ERR_AUTH_LOCKED_OUT      = -15,
    MCU_ERR_NOT_AUTHORIZED       = -16,
    MCU_ERR_TIMEOUT              = -17,
    MCU_ERR_RETRY_EXHAUSTED      = -18,
    MCU_ERR_STATE_TRANSITION     = -19,
    MCU_ERR_QUEUE_FULL           = -20,
    MCU_ERR_QUEUE_EMPTY          = -21,
    MCU_ERR_HARDWARE_FAULT       = -22,
    MCU_ERR_NOT_IMPLEMENTED      = -23,
    MCU_ERR_STORAGE_CORRUPT      = -24,
} mcu_status_t;

/** Human readable status string (host tools / logging only). */
const char *mcu_status_to_string(mcu_status_t status);

#ifdef __cplusplus
}
#endif

#endif /* MCU_TYPES_H */
