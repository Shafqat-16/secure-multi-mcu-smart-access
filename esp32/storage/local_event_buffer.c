#include "local_event_buffer.h"
#include <stddef.h>

void local_event_buffer_init(local_event_buffer_t *buf)
{
    if (buf == NULL) {
        return;
    }
    event_log_init(&buf->log);
}

void local_event_buffer_record(local_event_buffer_t *buf, event_type_t type, uint32_t timestamp,
                                uint32_t metadata)
{
    if (buf == NULL) {
        return;
    }
    event_log_push(&buf->log, type, timestamp, metadata);
}

event_log_t *local_event_buffer_log(local_event_buffer_t *buf)
{
    if (buf == NULL) {
        return NULL;
    }
    return &buf->log;
}

size_t local_event_buffer_count(const local_event_buffer_t *buf)
{
    if (buf == NULL) {
        return 0;
    }
    return event_log_count(&buf->log);
}

uint32_t local_event_buffer_dropped_count(const local_event_buffer_t *buf)
{
    if (buf == NULL) {
        return 0;
    }
    return event_log_dropped_count(&buf->log);
}

size_t local_event_buffer_read(const local_event_buffer_t *buf, event_record_t *out,
                                size_t max_count)
{
    if (buf == NULL) {
        return 0;
    }
    return event_log_read(&buf->log, out, max_count);
}

mcu_status_t local_event_buffer_persist(const local_event_buffer_t *buf)
{
    (void)buf;
    /* No-op stub: this host build has no NVS. See local_event_buffer.h
     * for the real ESP-IDF target behaviour (nvs_set_blob + nvs_commit). */
    return MCU_ERR_NOT_IMPLEMENTED;
}

mcu_status_t local_event_buffer_restore(local_event_buffer_t *buf)
{
    (void)buf;
    /* No-op stub: this host build has no NVS. See local_event_buffer.h
     * for the real ESP-IDF target behaviour (nvs_get_blob). */
    return MCU_ERR_NOT_IMPLEMENTED;
}
