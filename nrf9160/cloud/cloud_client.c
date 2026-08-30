#define _POSIX_C_SOURCE 200809L /* for strnlen() */
#include "cloud_client.h"
#include <stdio.h>
#include <string.h>

/** snprintf() wrapper that turns truncation/encoding errors into a
 *  consistent negative mcu_status_t rather than a silently-truncated
 *  buffer. */
static int finish_write(int written, size_t cap)
{
    if (written < 0 || (size_t)written >= cap) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    return written;
}

void cloud_client_init(cloud_client_t *client, const cloud_transport_ops_t *ops, void *ctx,
                        const char *device_id, const char *topic_prefix)
{
    memset(client, 0, sizeof(*client));
    client->ops = ops;
    client->ctx = ctx;
    client->connected = false;

    size_t id_len = strnlen(device_id, CLOUD_DEVICE_ID_MAX_LEN - 1u);
    memcpy(client->device_id, device_id, id_len);
    client->device_id[id_len] = '\0';

    size_t prefix_len = strnlen(topic_prefix, CLOUD_TOPIC_PREFIX_MAX_LEN - 1u);
    memcpy(client->topic_prefix, topic_prefix, prefix_len);
    client->topic_prefix[prefix_len] = '\0';
}

mcu_status_t cloud_client_connect(cloud_client_t *client)
{
    if (client == NULL || client->ops == NULL || client->ops->connect == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    mcu_status_t rc = client->ops->connect(client->ctx);
    client->connected = (rc == MCU_OK);
    return rc;
}

mcu_status_t cloud_client_publish_raw(cloud_client_t *client, const char *topic_suffix,
                                      const uint8_t *payload, size_t payload_len)
{
    if (client == NULL || client->ops == NULL || client->ops->publish == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    char topic[CLOUD_TOPIC_MAX_LEN];
    int written = snprintf(topic, sizeof(topic), "%s/%s", client->topic_prefix, topic_suffix);
    if (finish_write(written, sizeof(topic)) < 0) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }

    return client->ops->publish(client->ctx, topic, payload, payload_len);
}

/* ------------------------------------------------------------------------
 * Compact JSON builders
 * ------------------------------------------------------------------------ */

int cloud_build_heartbeat(char *out, size_t cap, const char *device_id,
                           const msg_heartbeat_t *hb, uint32_t epoch_seconds)
{
    if (out == NULL || device_id == NULL || hb == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"heartbeat\",\"device_id\":\"%s\",\"uptime_s\":%u,"
        "\"free_pct\":%u,\"epoch\":%u}",
        device_id, (unsigned)hb->uptime_seconds, (unsigned)hb->free_resource_percent,
        (unsigned)epoch_seconds);
    return finish_write(written, cap);
}

int cloud_build_security_event(char *out, size_t cap, const char *device_id,
                                const msg_alert_t *alert)
{
    if (out == NULL || device_id == NULL || alert == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"security_event\",\"device_id\":\"%s\",\"event_type\":%u,"
        "\"priority\":%u,\"timestamp\":%u}",
        device_id, (unsigned)alert->event_type, (unsigned)alert->priority,
        (unsigned)alert->timestamp);
    return finish_write(written, cap);
}

int cloud_build_access_event(char *out, size_t cap, const char *device_id,
                              const msg_event_t *event)
{
    if (out == NULL || device_id == NULL || event == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"access_event\",\"device_id\":\"%s\",\"event_type\":%u,"
        "\"timestamp\":%u,\"metadata\":%u}",
        device_id, (unsigned)event->event_type, (unsigned)event->timestamp,
        (unsigned)event->metadata);
    return finish_write(written, cap);
}

int cloud_build_telemetry_batch(char *out, size_t cap, const char *device_id,
                                 const msg_telemetry_t *batch)
{
    if (out == NULL || device_id == NULL || batch == NULL || batch->count > MCU_TELEMETRY_MAX_SAMPLES) {
        return MCU_ERR_INVALID_ARG;
    }

    size_t pos = 0;
    int written = snprintf(out + pos, cap - pos,
        "{\"type\":\"telemetry\",\"device_id\":\"%s\",\"count\":%u,\"samples\":[",
        device_id, (unsigned)batch->count);
    if (written < 0 || (size_t)written >= cap - pos) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    pos += (size_t)written;

    /* Bounded loop: batch->count <= MCU_TELEMETRY_MAX_SAMPLES (8), enforced
     * above and by every producer of msg_telemetry_t. */
    for (uint8_t i = 0; i < batch->count; i++) {
        written = snprintf(out + pos, cap - pos, "%s{\"ts\":%u,\"type\":%u,\"value\":%d}",
                            (i == 0) ? "" : ",",
                            (unsigned)batch->samples[i].timestamp,
                            (unsigned)batch->samples[i].sample_type,
                            (int)batch->samples[i].value);
        if (written < 0 || (size_t)written >= cap - pos) {
            return MCU_ERR_BUFFER_TOO_SMALL;
        }
        pos += (size_t)written;
    }

    written = snprintf(out + pos, cap - pos, "]}");
    if (written < 0 || (size_t)written >= cap - pos) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    pos += (size_t)written;

    return (int)pos;
}

int cloud_build_device_info(char *out, size_t cap, const char *device_id,
                             const msg_device_status_t *status)
{
    if (out == NULL || device_id == NULL || status == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"device_status\",\"device_id\":\"%s\",\"battery_pct\":%u,"
        "\"lock_state\":%u,\"door_state\":%u,\"fault_flags\":%u,\"uptime_s\":%u}",
        device_id, (unsigned)status->battery_percent, (unsigned)status->lock_state,
        (unsigned)status->door_state, (unsigned)status->fault_flags,
        (unsigned)status->uptime_seconds);
    return finish_write(written, cap);
}

int cloud_build_firmware_info(char *out, size_t cap, const char *device_id,
                               const msg_firmware_info_t *fw)
{
    if (out == NULL || device_id == NULL || fw == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"firmware_info\",\"device_id\":\"%s\",\"major\":%u,\"minor\":%u,"
        "\"patch\":%u,\"build_id\":%u}",
        device_id, (unsigned)fw->major, (unsigned)fw->minor, (unsigned)fw->patch,
        (unsigned)fw->build_id);
    return finish_write(written, cap);
}

int cloud_build_configuration_ack(char *out, size_t cap, const char *device_id,
                                   const msg_configuration_t *cfg, mcu_status_t applied_status)
{
    if (out == NULL || device_id == NULL || cfg == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int written = snprintf(out, cap,
        "{\"type\":\"config_ack\",\"device_id\":\"%s\",\"key\":%u,\"value\":%u,\"status\":%d}",
        device_id, (unsigned)cfg->key, (unsigned)cfg->value, (int)applied_status);
    return finish_write(written, cap);
}

/* ------------------------------------------------------------------------
 * High-level publish helpers
 * ------------------------------------------------------------------------ */

/** Shared pattern: build into a stack buffer, publish under topic_suffix. */
#define PUBLISH_HELPER(topic_suffix, build_call) \
    do { \
        char payload[CLOUD_PAYLOAD_MAX_LEN]; \
        int len = (build_call); \
        if (len < 0) { \
            return (mcu_status_t)len; \
        } \
        return cloud_client_publish_raw(client, (topic_suffix), (const uint8_t *)payload, (size_t)len); \
    } while (0)

mcu_status_t cloud_client_publish_heartbeat(cloud_client_t *client, const msg_heartbeat_t *hb,
                                            uint32_t epoch_seconds)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("heartbeat", cloud_build_heartbeat(payload, sizeof(payload), client->device_id, hb, epoch_seconds));
}

mcu_status_t cloud_client_publish_security_event(cloud_client_t *client, const msg_alert_t *alert)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("event/security", cloud_build_security_event(payload, sizeof(payload), client->device_id, alert));
}

mcu_status_t cloud_client_publish_access_event(cloud_client_t *client, const msg_event_t *event)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("event/access", cloud_build_access_event(payload, sizeof(payload), client->device_id, event));
}

mcu_status_t cloud_client_publish_telemetry_batch(cloud_client_t *client, const msg_telemetry_t *batch)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("telemetry", cloud_build_telemetry_batch(payload, sizeof(payload), client->device_id, batch));
}

mcu_status_t cloud_client_publish_device_info(cloud_client_t *client, const msg_device_status_t *status)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("info/device", cloud_build_device_info(payload, sizeof(payload), client->device_id, status));
}

mcu_status_t cloud_client_publish_firmware_info(cloud_client_t *client, const msg_firmware_info_t *fw)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("info/firmware", cloud_build_firmware_info(payload, sizeof(payload), client->device_id, fw));
}

mcu_status_t cloud_client_publish_configuration_ack(cloud_client_t *client,
                                                    const msg_configuration_t *cfg,
                                                    mcu_status_t applied_status)
{
    if (client == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    PUBLISH_HELPER("config/ack", cloud_build_configuration_ack(payload, sizeof(payload), client->device_id, cfg, applied_status));
}

#undef PUBLISH_HELPER
