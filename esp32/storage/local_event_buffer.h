/**
 * @file local_event_buffer.h
 * @brief Thin wrapper over the shared event_log_t ring buffer, providing
 *        local event buffering on the ESP32 for diagnostics when the
 *        uplink to the nRF52840 (and, transitively, the nRF9160 cellular
 *        gateway) is down.
 *
 * All of the actual ring-buffer logic lives in common/include/event_log.h
 * -- this module intentionally does not duplicate it. What it adds is:
 *   - a single, named buffer instance per subsystem (so lock_sm,
 *     safety_monitor and esp32_comm all log into the same place), and
 *   - persist/restore hooks describing where non-volatile storage plugs
 *     in on real hardware.
 *
 * Persistence is NOT implemented for the host build: there is no ESP-IDF
 * NVS available off-target, and no other persistence mechanism has been
 * specified for the host test environment. local_event_buffer_persist()/
 * _restore() honestly report MCU_ERR_NOT_IMPLEMENTED rather than
 * pretending to succeed -- see the .c file for exactly what the real
 * ESP-IDF target should do instead.
 */
#ifndef LOCAL_EVENT_BUFFER_H
#define LOCAL_EVENT_BUFFER_H

#include "mcu_types.h"
#include "event_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct local_event_buffer {
    event_log_t log;
} local_event_buffer_t;

void local_event_buffer_init(local_event_buffer_t *buf);

/** Record one event. Never fails/blocks (see event_log_push()). */
void local_event_buffer_record(local_event_buffer_t *buf, event_type_t type, uint32_t timestamp,
                                uint32_t metadata);

/** Direct access to the underlying log, e.g. for lock_sm_init()'s `log`
 *  parameter or for the comms layer to drain records into MSG_EVENT
 *  frames once the uplink is back up. */
event_log_t *local_event_buffer_log(local_event_buffer_t *buf);

size_t local_event_buffer_count(const local_event_buffer_t *buf);
uint32_t local_event_buffer_dropped_count(const local_event_buffer_t *buf);

/** Read up to `max_count` records, oldest-first, without consuming them
 *  (mirrors event_log_read() semantics). */
size_t local_event_buffer_read(const local_event_buffer_t *buf, event_record_t *out,
                                size_t max_count);

/**
 * @brief Flush the buffer to non-volatile storage.
 *
 * Real ESP-IDF target: write the ring buffer contents to an NVS blob
 * (nvs_open()/nvs_set_blob()/nvs_commit()) in a dedicated namespace,
 * e.g. "evtlog", so buffered diagnostics survive a reset/power loss even
 * while the uplink to the nRF52840 is down. NOT implemented here.
 */
mcu_status_t local_event_buffer_persist(const local_event_buffer_t *buf);

/**
 * @brief Restore the buffer from non-volatile storage at boot.
 *
 * Real ESP-IDF target: nvs_get_blob() from the same "evtlog" namespace.
 * NOT implemented here.
 */
mcu_status_t local_event_buffer_restore(local_event_buffer_t *buf);

#ifdef __cplusplus
}
#endif

#endif /* LOCAL_EVENT_BUFFER_H */
