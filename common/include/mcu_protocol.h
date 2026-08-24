/**
 * @file mcu_protocol.h
 * @brief Binary framed protocol shared between nRF52840 <-> ESP32 (UART)
 *        and ESP32/nRF52840 <-> nRF9160 (UART gateway link).
 *
 * See docs/communication_protocol.md for the authoritative wire-format
 * specification. This header is the single source of truth for message
 * type identifiers and the frame layout; the Python implementation in
 * tools/protocol_test/mcu_protocol.py MUST be kept numerically identical.
 *
 * Wire format (all multi-byte integers little-endian):
 *
 *   Offset  Size  Field
 *   0       1     SYNC0            (0x5A)
 *   1       1     SYNC1            (0xA5)
 *   2       1     VERSION
 *   3       1     MESSAGE_TYPE
 *   4       1     FLAGS
 *   5       2     SEQUENCE_NUMBER  (u16, wraps)
 *   7       1     PAYLOAD_LENGTH   (0..MCU_PROTO_MAX_PAYLOAD_LEN)
 *   8       2     HEADER_CRC16     (CRC-16/CCITT-FALSE over bytes [0..7])
 *   10      N     PAYLOAD          (N = PAYLOAD_LENGTH)
 *   10+N    8     AUTH_TAG         (HMAC-SHA256 truncated to 8 bytes,
 *                                   present only when FLAG_AUTHENTICATED
 *                                   is set; computed over bytes [0..10+N))
 *
 * Total frame length = MCU_PROTO_HEADER_LEN + N (+ MCU_PROTO_AUTH_TAG_LEN
 * if authenticated).
 */
#ifndef MCU_PROTOCOL_H
#define MCU_PROTOCOL_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------------
 * Message types
 * ------------------------------------------------------------------------ */
typedef enum mcu_msg_type {
    MSG_HELLO               = 0x01, /**< Link/session bring-up handshake. */
    MSG_DEVICE_STATUS       = 0x02, /**< Periodic device status report. */
    MSG_AUTH_REQUEST        = 0x03, /**< Challenge request / nonce exchange. */
    MSG_AUTH_RESPONSE       = 0x04, /**< Challenge response / auth result. */
    MSG_LOCK_COMMAND        = 0x05, /**< Authenticated request to lock. */
    MSG_UNLOCK_COMMAND      = 0x06, /**< Authenticated request to unlock. */
    MSG_LOCK_STATUS         = 0x07, /**< Lock actuator state report. */
    MSG_DOOR_STATUS         = 0x08, /**< Door position sensor report. */
    MSG_EVENT               = 0x09, /**< Security/operational event record. */
    MSG_CONFIGURATION       = 0x0A, /**< Runtime configuration read/write. */
    MSG_ACK                 = 0x0B, /**< Positive acknowledgement. */
    MSG_NACK                = 0x0C, /**< Negative acknowledgement + reason. */
    MSG_HEARTBEAT           = 0x0D, /**< Liveness / watchdog-feed message. */
    MSG_ERROR               = 0x0E, /**< Asynchronous error report. */
    MSG_FIRMWARE_INFO       = 0x0F, /**< Firmware version / build info. */
    MSG_OTA_STATUS          = 0x10, /**< OTA state-machine status report. */
    MSG_TELEMETRY           = 0x11, /**< Batched telemetry (nRF9160 uplink). */
    MSG_ALERT               = 0x12, /**< High-priority security alert. */
    MSG_TIME_SYNC           = 0x13, /**< Network time distribution. */
} mcu_msg_type_t;

/** Returns true if a numeric value corresponds to a known message type. */
bool mcu_msg_type_is_valid(uint8_t value);

/* ------------------------------------------------------------------------
 * Frame flags (bitmask, FLAGS field)
 * ------------------------------------------------------------------------ */
#define MCU_FLAG_AUTHENTICATED   (1u << 0) /**< AUTH_TAG present. */
#define MCU_FLAG_RETRANSMIT      (1u << 1) /**< Set on retried frames. */
#define MCU_FLAG_REQUIRES_ACK    (1u << 2) /**< Sender expects MSG_ACK/NACK. */
#define MCU_FLAG_FRAGMENT        (1u << 3) /**< Reserved: multi-frame payload. */
#define MCU_FLAG_PRIORITY_HIGH   (1u << 4) /**< Scheduling hint (nRF9160 batcher). */

/* ------------------------------------------------------------------------
 * NACK reason codes (carried as the single payload byte of MSG_NACK)
 * ------------------------------------------------------------------------ */
typedef enum mcu_nack_reason {
    NACK_REASON_CRC              = 0x01,
    NACK_REASON_AUTH_TAG         = 0x02,
    NACK_REASON_SEQUENCE         = 0x03,
    NACK_REASON_UNKNOWN_TYPE     = 0x04,
    NACK_REASON_BAD_PAYLOAD      = 0x05,
    NACK_REASON_NOT_AUTHORIZED   = 0x06,
    NACK_REASON_BUSY             = 0x07,
    NACK_REASON_SESSION_EXPIRED  = 0x08,
    NACK_REASON_INTERNAL_FAULT   = 0x09,
} mcu_nack_reason_t;

/* ------------------------------------------------------------------------
 * Frame header (decoded, in-memory representation)
 * ------------------------------------------------------------------------ */
typedef struct mcu_frame_header {
    uint8_t  version;
    uint8_t  msg_type;
    uint8_t  flags;
    uint16_t sequence;
    uint8_t  payload_len;
} mcu_frame_header_t;

/** Decoded frame: header plus a view into caller-owned payload storage. */
typedef struct mcu_frame {
    mcu_frame_header_t header;
    uint8_t  payload[MCU_PROTO_MAX_PAYLOAD_LEN];
    uint8_t  auth_tag[MCU_PROTO_AUTH_TAG_LEN];
} mcu_frame_t;

/* ------------------------------------------------------------------------
 * Encoding / decoding
 * ------------------------------------------------------------------------ */

/**
 * @brief Encode a frame into a caller-supplied wire buffer.
 *
 * @param frame       Frame to encode (payload/payload_len/auth_tag as applicable).
 * @param auth_key    HMAC key, required iff MCU_FLAG_AUTHENTICATED is set in
 *                    frame->header.flags. May be NULL otherwise.
 * @param auth_key_len Length of auth_key in bytes.
 * @param out_buf     Destination buffer.
 * @param out_buf_cap Capacity of out_buf.
 * @param out_len     Receives the number of bytes written.
 * @return MCU_OK on success, negative mcu_status_t on error.
 */
mcu_status_t mcu_frame_encode(const mcu_frame_t *frame,
                               const uint8_t *auth_key, size_t auth_key_len,
                               uint8_t *out_buf, size_t out_buf_cap,
                               size_t *out_len);

/**
 * @brief Decode and validate a single frame from a wire buffer.
 *
 * Performs sync-byte, version, header-CRC, length-bound and (if the
 * FLAG_AUTHENTICATED bit is set) HMAC authentication-tag verification.
 * Does NOT perform sequence-number validation; see mcu_sequence.h.
 *
 * @param in_buf      Source buffer containing exactly one candidate frame.
 * @param in_len      Number of valid bytes in in_buf.
 * @param auth_key    HMAC key used to verify AUTH_TAG when present.
 * @param auth_key_len Length of auth_key in bytes.
 * @param out_frame   Receives the decoded frame.
 * @return MCU_OK on success, negative mcu_status_t describing the failure.
 */
mcu_status_t mcu_frame_decode(const uint8_t *in_buf, size_t in_len,
                               const uint8_t *auth_key, size_t auth_key_len,
                               mcu_frame_t *out_frame);

/**
 * @brief Compute the number of bytes mcu_frame_encode() would produce.
 */
size_t mcu_frame_wire_size(uint8_t payload_len, bool authenticated);

#ifdef __cplusplus
}
#endif

#endif /* MCU_PROTOCOL_H */
