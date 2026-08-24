#include "mcu_protocol.h"
#include "crc16.h"
#include "sha256.h"
#include <string.h>

bool mcu_msg_type_is_valid(uint8_t value)
{
    switch (value) {
    case MSG_HELLO:
    case MSG_DEVICE_STATUS:
    case MSG_AUTH_REQUEST:
    case MSG_AUTH_RESPONSE:
    case MSG_LOCK_COMMAND:
    case MSG_UNLOCK_COMMAND:
    case MSG_LOCK_STATUS:
    case MSG_DOOR_STATUS:
    case MSG_EVENT:
    case MSG_CONFIGURATION:
    case MSG_ACK:
    case MSG_NACK:
    case MSG_HEARTBEAT:
    case MSG_ERROR:
    case MSG_FIRMWARE_INFO:
    case MSG_OTA_STATUS:
    case MSG_TELEMETRY:
    case MSG_ALERT:
    case MSG_TIME_SYNC:
        return true;
    default:
        return false;
    }
}

size_t mcu_frame_wire_size(uint8_t payload_len, bool authenticated)
{
    return MCU_PROTO_HEADER_LEN + (size_t)payload_len + (authenticated ? MCU_PROTO_AUTH_TAG_LEN : 0u);
}

static void put_u16le(uint8_t *buf, uint16_t v)
{
    buf[0] = (uint8_t)(v & 0xFFu);
    buf[1] = (uint8_t)((v >> 8) & 0xFFu);
}

static uint16_t get_u16le(const uint8_t *buf)
{
    return (uint16_t)((uint16_t)buf[0] | ((uint16_t)buf[1] << 8));
}

mcu_status_t mcu_frame_encode(const mcu_frame_t *frame,
                               const uint8_t *auth_key, size_t auth_key_len,
                               uint8_t *out_buf, size_t out_buf_cap,
                               size_t *out_len)
{
    if (frame == NULL || out_buf == NULL || out_len == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (frame->header.payload_len > MCU_PROTO_MAX_PAYLOAD_LEN) {
        return MCU_ERR_INVALID_ARG;
    }
    bool authenticated = (frame->header.flags & MCU_FLAG_AUTHENTICATED) != 0u;
    if (authenticated && (auth_key == NULL || auth_key_len == 0)) {
        return MCU_ERR_INVALID_ARG;
    }

    size_t wire_len = mcu_frame_wire_size(frame->header.payload_len, authenticated);
    if (wire_len > out_buf_cap || wire_len > MCU_PROTO_MAX_FRAME_LEN) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }

    out_buf[0] = MCU_PROTO_SYNC_0;
    out_buf[1] = MCU_PROTO_SYNC_1;
    out_buf[2] = frame->header.version;
    out_buf[3] = frame->header.msg_type;
    out_buf[4] = frame->header.flags;
    put_u16le(&out_buf[5], frame->header.sequence);
    out_buf[7] = frame->header.payload_len;

    uint16_t header_crc = crc16_ccitt(out_buf, MCU_PROTO_HEADER_LEN - 2u);
    put_u16le(&out_buf[8], header_crc);

    if (frame->header.payload_len > 0) {
        memcpy(&out_buf[MCU_PROTO_HEADER_LEN], frame->payload, frame->header.payload_len);
    }

    if (authenticated) {
        size_t signed_len = MCU_PROTO_HEADER_LEN + frame->header.payload_len;
        uint8_t full_mac[SHA256_DIGEST_LEN];
        hmac_sha256(auth_key, auth_key_len, out_buf, signed_len, full_mac);
        memcpy(&out_buf[signed_len], full_mac, MCU_PROTO_AUTH_TAG_LEN);
    }

    *out_len = wire_len;
    return MCU_OK;
}

mcu_status_t mcu_frame_decode(const uint8_t *in_buf, size_t in_len,
                               const uint8_t *auth_key, size_t auth_key_len,
                               mcu_frame_t *out_frame)
{
    if (in_buf == NULL || out_frame == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (in_len < MCU_PROTO_HEADER_LEN) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    if (in_buf[0] != MCU_PROTO_SYNC_0 || in_buf[1] != MCU_PROTO_SYNC_1) {
        return MCU_ERR_BAD_SYNC;
    }
    if (in_buf[2] != MCU_PROTO_VERSION) {
        return MCU_ERR_BAD_VERSION;
    }

    uint16_t header_crc_rx = get_u16le(&in_buf[8]);
    uint16_t header_crc_calc = crc16_ccitt(in_buf, MCU_PROTO_HEADER_LEN - 2u);
    if (header_crc_rx != header_crc_calc) {
        return MCU_ERR_CRC_MISMATCH;
    }

    uint8_t payload_len = in_buf[7];
    if (payload_len > MCU_PROTO_MAX_PAYLOAD_LEN) {
        return MCU_ERR_BUFFER_OVERFLOW;
    }

    uint8_t msg_type = in_buf[3];
    if (!mcu_msg_type_is_valid(msg_type)) {
        return MCU_ERR_UNKNOWN_MSG_TYPE;
    }

    uint8_t flags = in_buf[4];
    bool authenticated = (flags & MCU_FLAG_AUTHENTICATED) != 0u;
    size_t wire_len = mcu_frame_wire_size(payload_len, authenticated);
    if (in_len < wire_len) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }

    if (authenticated) {
        if (auth_key == NULL || auth_key_len == 0) {
            return MCU_ERR_AUTH_TAG_MISMATCH;
        }
        size_t signed_len = MCU_PROTO_HEADER_LEN + payload_len;
        uint8_t full_mac[SHA256_DIGEST_LEN];
        hmac_sha256(auth_key, auth_key_len, in_buf, signed_len, full_mac);

        /* Constant-time comparison of the truncated tag. */
        uint8_t diff = 0;
        for (size_t i = 0; i < MCU_PROTO_AUTH_TAG_LEN; i++) {
            diff |= (uint8_t)(full_mac[i] ^ in_buf[signed_len + i]);
        }
        if (diff != 0) {
            return MCU_ERR_AUTH_TAG_MISMATCH;
        }
        memcpy(out_frame->auth_tag, &in_buf[signed_len], MCU_PROTO_AUTH_TAG_LEN);
    } else {
        memset(out_frame->auth_tag, 0, MCU_PROTO_AUTH_TAG_LEN);
    }

    out_frame->header.version = in_buf[2];
    out_frame->header.msg_type = msg_type;
    out_frame->header.flags = flags;
    out_frame->header.sequence = get_u16le(&in_buf[5]);
    out_frame->header.payload_len = payload_len;
    memset(out_frame->payload, 0, sizeof(out_frame->payload));
    if (payload_len > 0) {
        memcpy(out_frame->payload, &in_buf[MCU_PROTO_HEADER_LEN], payload_len);
    }

    return MCU_OK;
}
