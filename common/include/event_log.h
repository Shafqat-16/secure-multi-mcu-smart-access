/**
 * @file event_log.h
 * @brief Compact, fixed-capacity ring buffer of security/operational
 *        event records, shared by all three MCU targets.
 *
 * Each record is 9 bytes (see event_record_t) which keeps
 * EVENT_LOG_CAPACITY entries within a small, statically-sized RAM
 * footprint (see docs/memory_architecture.md for the exact figure).
 * When full, the oldest record is silently overwritten (FIFO eviction) --
 * callers that need eviction notifications should watch the `dropped`
 * counter exposed by event_log_dropped_count().
 */
#ifndef EVENT_LOG_H
#define EVENT_LOG_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum event_type {
    EVENT_UNLOCK_SUCCESS        = 0x01,
    EVENT_UNLOCK_DENIED         = 0x02,
    EVENT_LOCK_SUCCESS          = 0x03,
    EVENT_LOCK_DENIED           = 0x04,
    EVENT_AUTH_FAILURE          = 0x05,
    EVENT_AUTH_LOCKOUT          = 0x06,
    EVENT_DOOR_OPEN             = 0x07,
    EVENT_DOOR_CLOSED           = 0x08,
    EVENT_TAMPER                = 0x09,
    EVENT_MOTOR_FAULT           = 0x0A,
    EVENT_COMMUNICATION_FAILURE = 0x0B,
    EVENT_CELLULAR_FAILURE      = 0x0C,
    EVENT_LOW_BATTERY           = 0x0D,
    EVENT_FIRMWARE_UPDATE       = 0x0E,
    EVENT_WATCHDOG_RESET        = 0x0F,
    EVENT_SESSION_ESTABLISHED   = 0x10,
    EVENT_SESSION_EXPIRED       = 0x11,
    EVENT_REPLAY_REJECTED       = 0x12,
    EVENT_MALFORMED_PACKET      = 0x13,
    EVENT_CLOUD_FAILURE         = 0x14,
} event_type_t;

/** 9 bytes: matches msg_event_t on-wire layout exactly. */
typedef struct event_record {
    uint8_t  type;       /* event_type_t */
    uint32_t timestamp;  /* seconds since boot/epoch, set by caller */
    uint32_t metadata;   /* event-specific, e.g. request_id or error code */
} event_record_t;

typedef struct event_log {
    event_record_t entries[EVENT_LOG_CAPACITY];
    size_t head;   /* next write index */
    size_t count;  /* number of valid entries, <= EVENT_LOG_CAPACITY */
    uint32_t dropped; /* entries evicted because the log was full */
} event_log_t;

void event_log_init(event_log_t *log);

/** Append a record, evicting the oldest if full. Never fails/blocks. */
void event_log_push(event_log_t *log, event_type_t type, uint32_t timestamp, uint32_t metadata);

size_t event_log_count(const event_log_t *log);
uint32_t event_log_dropped_count(const event_log_t *log);

/**
 * @brief Read up to `max_count` records starting at logical index 0
 *        (oldest available), oldest-first.
 * @return number of records written to out.
 */
size_t event_log_read(const event_log_t *log, event_record_t *out, size_t max_count);

/** Read the single most recent record. Returns false if log is empty. */
bool event_log_latest(const event_log_t *log, event_record_t *out);

void event_log_clear(event_log_t *log);

#ifdef __cplusplus
}
#endif

#endif /* EVENT_LOG_H */
