#include "event_log.h"

void event_log_init(event_log_t *log)
{
    log->head = 0;
    log->count = 0;
    log->dropped = 0;
}

void event_log_push(event_log_t *log, event_type_t type, uint32_t timestamp, uint32_t metadata)
{
    log->entries[log->head].type = (uint8_t)type;
    log->entries[log->head].timestamp = timestamp;
    log->entries[log->head].metadata = metadata;

    log->head = (log->head + 1) % EVENT_LOG_CAPACITY;

    if (log->count < EVENT_LOG_CAPACITY) {
        log->count++;
    } else {
        log->dropped++;
    }
}

size_t event_log_count(const event_log_t *log) { return log->count; }
uint32_t event_log_dropped_count(const event_log_t *log) { return log->dropped; }

size_t event_log_read(const event_log_t *log, event_record_t *out, size_t max_count)
{
    size_t to_read = (max_count < log->count) ? max_count : log->count;
    /* Oldest entry index: if buffer isn't full yet, oldest is index 0.
     * If full, oldest is `head` (about to be overwritten next). */
    size_t start = (log->count < EVENT_LOG_CAPACITY) ? 0 : log->head;

    for (size_t i = 0; i < to_read; i++) {
        out[i] = log->entries[(start + i) % EVENT_LOG_CAPACITY];
    }
    return to_read;
}

bool event_log_latest(const event_log_t *log, event_record_t *out)
{
    if (log->count == 0) {
        return false;
    }
    size_t last_index = (log->head + EVENT_LOG_CAPACITY - 1) % EVENT_LOG_CAPACITY;
    *out = log->entries[last_index];
    return true;
}

void event_log_clear(event_log_t *log)
{
    log->head = 0;
    log->count = 0;
    log->dropped = 0;
}
