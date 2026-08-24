#include "mcu_messages.h"
#include <string.h>

static void put_u16(uint8_t *b, uint16_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static void put_u32(uint8_t *b, uint32_t v) {
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24);
}
static void put_i32(uint8_t *b, int32_t v) { put_u32(b, (uint32_t)v); }
static uint16_t get_u16(const uint8_t *b) { return (uint16_t)(b[0] | ((uint16_t)b[1] << 8)); }
static uint32_t get_u32(const uint8_t *b) {
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}
static int32_t get_i32(const uint8_t *b) { return (int32_t)get_u32(b); }

/* ---- HELLO (6 bytes) ---- */
int mcu_pack_hello(const msg_hello_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->protocol_version;
    out[1] = m->device_role;
    put_u32(&out[2], m->device_id);
    return 6;
}
int mcu_unpack_hello(const uint8_t *in, size_t len, msg_hello_t *out)
{
    if (!in || !out || len < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out->protocol_version = in[0];
    out->device_role = in[1];
    out->device_id = get_u32(&in[2]);
    return 6;
}

/* ---- DEVICE_STATUS (8 bytes) ---- */
int mcu_pack_device_status(const msg_device_status_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 8) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->battery_percent;
    out[1] = m->lock_state;
    out[2] = m->door_state;
    out[3] = m->fault_flags;
    put_u32(&out[4], m->uptime_seconds);
    return 8;
}
int mcu_unpack_device_status(const uint8_t *in, size_t len, msg_device_status_t *out)
{
    if (!in || !out || len < 8) return MCU_ERR_BUFFER_TOO_SMALL;
    out->battery_percent = in[0];
    out->lock_state = in[1];
    out->door_state = in[2];
    out->fault_flags = in[3];
    out->uptime_seconds = get_u32(&in[4]);
    return 8;
}

/* ---- AUTH_REQUEST (4 + 16 = 20 bytes) ---- */
int mcu_pack_auth_request(const msg_auth_request_t *m, uint8_t *out, size_t cap)
{
    size_t total = 4u + SESSION_NONCE_LEN;
    if (!m || !out || cap < total) return MCU_ERR_BUFFER_TOO_SMALL;
    put_u32(&out[0], m->credential_id);
    memcpy(&out[4], m->nonce, SESSION_NONCE_LEN);
    return (int)total;
}
int mcu_unpack_auth_request(const uint8_t *in, size_t len, msg_auth_request_t *out)
{
    size_t total = 4u + SESSION_NONCE_LEN;
    if (!in || !out || len < total) return MCU_ERR_BUFFER_TOO_SMALL;
    out->credential_id = get_u32(&in[0]);
    memcpy(out->nonce, &in[4], SESSION_NONCE_LEN);
    return (int)total;
}

/* ---- AUTH_RESPONSE (48 bytes) ---- */
int mcu_pack_auth_response(const msg_auth_response_t *m, uint8_t *out, size_t cap)
{
    size_t total = SESSION_NONCE_LEN + SHA256_TAG_LEN_IN_AUTH;
    if (!m || !out || cap < total) return MCU_ERR_BUFFER_TOO_SMALL;
    memcpy(out, m->nonce_echo, SESSION_NONCE_LEN);
    memcpy(out + SESSION_NONCE_LEN, m->proof, SHA256_TAG_LEN_IN_AUTH);
    return (int)total;
}
int mcu_unpack_auth_response(const uint8_t *in, size_t len, msg_auth_response_t *out)
{
    size_t total = SESSION_NONCE_LEN + SHA256_TAG_LEN_IN_AUTH;
    if (!in || !out || len < total) return MCU_ERR_BUFFER_TOO_SMALL;
    memcpy(out->nonce_echo, in, SESSION_NONCE_LEN);
    memcpy(out->proof, in + SESSION_NONCE_LEN, SHA256_TAG_LEN_IN_AUTH);
    return (int)total;
}

/* ---- LOCK_COMMAND (5 bytes) ---- */
int mcu_pack_lock_command(const msg_lock_command_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    put_u32(&out[0], m->request_id);
    out[4] = m->actor_id;
    return 5;
}
int mcu_unpack_lock_command(const uint8_t *in, size_t len, msg_lock_command_t *out)
{
    if (!in || !out || len < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out->request_id = get_u32(&in[0]);
    out->actor_id = in[4];
    return 5;
}

/* ---- LOCK_STATUS (6 bytes) ---- */
int mcu_pack_lock_status(const msg_lock_status_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->state;
    out[1] = m->reason;
    put_u32(&out[2], m->request_id);
    return 6;
}
int mcu_unpack_lock_status(const uint8_t *in, size_t len, msg_lock_status_t *out)
{
    if (!in || !out || len < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out->state = in[0];
    out->reason = in[1];
    out->request_id = get_u32(&in[2]);
    return 6;
}

/* ---- DOOR_STATUS (1 byte) ---- */
int mcu_pack_door_status(const msg_door_status_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 1) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->door_state;
    return 1;
}
int mcu_unpack_door_status(const uint8_t *in, size_t len, msg_door_status_t *out)
{
    if (!in || !out || len < 1) return MCU_ERR_BUFFER_TOO_SMALL;
    out->door_state = in[0];
    return 1;
}

/* ---- EVENT (9 bytes) ---- */
int mcu_pack_event(const msg_event_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 9) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->event_type;
    put_u32(&out[1], m->timestamp);
    put_u32(&out[5], m->metadata);
    return 9;
}
int mcu_unpack_event(const uint8_t *in, size_t len, msg_event_t *out)
{
    if (!in || !out || len < 9) return MCU_ERR_BUFFER_TOO_SMALL;
    out->event_type = in[0];
    out->timestamp = get_u32(&in[1]);
    out->metadata = get_u32(&in[5]);
    return 9;
}

/* ---- CONFIGURATION (5 bytes) ---- */
int mcu_pack_configuration(const msg_configuration_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->key;
    put_u32(&out[1], m->value);
    return 5;
}
int mcu_unpack_configuration(const uint8_t *in, size_t len, msg_configuration_t *out)
{
    if (!in || !out || len < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out->key = in[0];
    out->value = get_u32(&in[1]);
    return 5;
}

/* ---- NACK (3 bytes) ---- */
int mcu_pack_nack(const msg_nack_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 3) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->reason;
    put_u16(&out[1], m->rejected_seq);
    return 3;
}
int mcu_unpack_nack(const uint8_t *in, size_t len, msg_nack_t *out)
{
    if (!in || !out || len < 3) return MCU_ERR_BUFFER_TOO_SMALL;
    out->reason = in[0];
    out->rejected_seq = get_u16(&in[1]);
    return 3;
}

/* ---- ACK (2 bytes) ---- */
int mcu_pack_ack(const msg_ack_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 2) return MCU_ERR_BUFFER_TOO_SMALL;
    put_u16(&out[0], m->acked_seq);
    return 2;
}
int mcu_unpack_ack(const uint8_t *in, size_t len, msg_ack_t *out)
{
    if (!in || !out || len < 2) return MCU_ERR_BUFFER_TOO_SMALL;
    out->acked_seq = get_u16(&in[0]);
    return 2;
}

/* ---- HEARTBEAT (5 bytes) ---- */
int mcu_pack_heartbeat(const msg_heartbeat_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    put_u32(&out[0], m->uptime_seconds);
    out[4] = m->free_resource_percent;
    return 5;
}
int mcu_unpack_heartbeat(const uint8_t *in, size_t len, msg_heartbeat_t *out)
{
    if (!in || !out || len < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out->uptime_seconds = get_u32(&in[0]);
    out->free_resource_percent = in[4];
    return 5;
}

/* ---- ERROR (5 bytes) ---- */
int mcu_pack_error(const msg_error_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->error_code;
    put_u32(&out[1], m->context);
    return 5;
}
int mcu_unpack_error(const uint8_t *in, size_t len, msg_error_t *out)
{
    if (!in || !out || len < 5) return MCU_ERR_BUFFER_TOO_SMALL;
    out->error_code = in[0];
    out->context = get_u32(&in[1]);
    return 5;
}

/* ---- FIRMWARE_INFO (7 bytes) ---- */
int mcu_pack_firmware_info(const msg_firmware_info_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 7) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->major; out[1] = m->minor; out[2] = m->patch;
    put_u32(&out[3], m->build_id);
    return 7;
}
int mcu_unpack_firmware_info(const uint8_t *in, size_t len, msg_firmware_info_t *out)
{
    if (!in || !out || len < 7) return MCU_ERR_BUFFER_TOO_SMALL;
    out->major = in[0]; out->minor = in[1]; out->patch = in[2];
    out->build_id = get_u32(&in[3]);
    return 7;
}

/* ---- OTA_STATUS (3 bytes) ---- */
int mcu_pack_ota_status(const msg_ota_status_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 3) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->state; out[1] = m->progress_percent; out[2] = m->last_error;
    return 3;
}
int mcu_unpack_ota_status(const uint8_t *in, size_t len, msg_ota_status_t *out)
{
    if (!in || !out || len < 3) return MCU_ERR_BUFFER_TOO_SMALL;
    out->state = in[0]; out->progress_percent = in[1]; out->last_error = in[2];
    return 3;
}

/* ---- TELEMETRY (1 + count*9 bytes) ---- */
int mcu_pack_telemetry(const msg_telemetry_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out) return MCU_ERR_INVALID_ARG;
    if (m->count > MCU_TELEMETRY_MAX_SAMPLES) return MCU_ERR_INVALID_ARG;
    size_t total = 1u + (size_t)m->count * 9u;
    if (cap < total) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->count;
    for (uint8_t i = 0; i < m->count; i++) {
        uint8_t *p = &out[1 + (size_t)i * 9u];
        put_u32(&p[0], m->samples[i].timestamp);
        p[4] = m->samples[i].sample_type;
        put_i32(&p[5], m->samples[i].value);
    }
    return (int)total;
}
int mcu_unpack_telemetry(const uint8_t *in, size_t len, msg_telemetry_t *out)
{
    if (!in || !out || len < 1) return MCU_ERR_BUFFER_TOO_SMALL;
    uint8_t count = in[0];
    if (count > MCU_TELEMETRY_MAX_SAMPLES) return MCU_ERR_INVALID_ARG;
    size_t total = 1u + (size_t)count * 9u;
    if (len < total) return MCU_ERR_BUFFER_TOO_SMALL;
    out->count = count;
    for (uint8_t i = 0; i < count; i++) {
        const uint8_t *p = &in[1 + (size_t)i * 9u];
        out->samples[i].timestamp = get_u32(&p[0]);
        out->samples[i].sample_type = p[4];
        out->samples[i].value = get_i32(&p[5]);
    }
    return (int)total;
}

/* ---- ALERT (6 bytes) ---- */
int mcu_pack_alert(const msg_alert_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out[0] = m->event_type;
    out[1] = m->priority;
    put_u32(&out[2], m->timestamp);
    return 6;
}
int mcu_unpack_alert(const uint8_t *in, size_t len, msg_alert_t *out)
{
    if (!in || !out || len < 6) return MCU_ERR_BUFFER_TOO_SMALL;
    out->event_type = in[0];
    out->priority = in[1];
    out->timestamp = get_u32(&in[2]);
    return 6;
}

/* ---- TIME_SYNC (4 bytes) ---- */
int mcu_pack_time_sync(const msg_time_sync_t *m, uint8_t *out, size_t cap)
{
    if (!m || !out || cap < 4) return MCU_ERR_BUFFER_TOO_SMALL;
    put_u32(&out[0], m->epoch_seconds);
    return 4;
}
int mcu_unpack_time_sync(const uint8_t *in, size_t len, msg_time_sync_t *out)
{
    if (!in || !out || len < 4) return MCU_ERR_BUFFER_TOO_SMALL;
    out->epoch_seconds = get_u32(&in[0]);
    return 4;
}
