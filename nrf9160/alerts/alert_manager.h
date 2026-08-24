/**
 * @file alert_manager.h
 * @brief HIGH-priority security/fault alert path for the nRF9160 gateway.
 *
 * Wraps two things every HIGH-priority event needs:
 *   1. event_log_t   -- the durable local audit trail (every raised event
 *      is always recorded here, regardless of dedup/rate-limit outcome).
 *   2. telemetry_batcher_t's immediate (non-batched) HIGH path -- the
 *      actual cloud-bound dispatch.
 *
 * ...and adds dedup/rate-limiting on top of the dispatch side: a flapping
 * fault (e.g. a sensor bouncing FAULT_MOTOR on/off, or repeated tamper
 * triggers) must not spam the cloud channel with an identical alert every
 * time it fires. Policy (bounded, never a silent discard):
 *   - The first occurrence of a given event_type always dispatches
 *     immediately.
 *   - Further occurrences of the SAME event_type within
 *     ALERT_DEDUP_COOLDOWN_MS of the last dispatch are suppressed from the
 *     cloud path, but never silently: each suppressed occurrence
 *     increments a per-event-type counter (and a running total) that
 *     callers/tests can read back via alert_manager_suppressed_count() /
 *     alert_manager_total_suppressed(). The record itself is still written
 *     to event_log_t either way, so the local audit trail never loses an
 *     occurrence even when the cloud dispatch is throttled.
 *   - Once the cooldown window elapses, the next occurrence dispatches
 *     again and that event_type's suppressed counter resets to 0 for the
 *     new window.
 *
 * The dedup table is a fixed-size array indexed directly by event_type_t
 * (bounded by ALERT_DEDUP_TABLE_SIZE, sized to comfortably cover every
 * value in event_log.h's event_type_t) -- no dynamic allocation, no
 * unbounded growth.
 */
#ifndef NRF9160_ALERT_MANAGER_H
#define NRF9160_ALERT_MANAGER_H

#include "mcu_types.h"
#include "event_log.h"
#include "telemetry_batcher.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Must exceed the largest event_type_t numeric value (currently 0x14). */
#define ALERT_DEDUP_TABLE_SIZE 32u

/** Default suppression window; pass a different value to
 *  alert_manager_init() to tune per-deployment. */
#define ALERT_DEDUP_DEFAULT_COOLDOWN_MS 10000u

typedef struct alert_dedup_slot {
    bool     active;            /* has this event_type ever been dispatched? */
    uint32_t last_dispatch_ms;
    uint32_t suppressed_count;  /* occurrences suppressed in the current window */
} alert_dedup_slot_t;

typedef struct alert_manager {
    event_log_t        *log;      /* not owned */
    telemetry_batcher_t *batcher; /* not owned */
    uint32_t cooldown_ms;
    alert_dedup_slot_t slots[ALERT_DEDUP_TABLE_SIZE];
    uint32_t total_suppressed;
    uint32_t total_dispatched;
} alert_manager_t;

void alert_manager_init(alert_manager_t *mgr, event_log_t *log,
                         telemetry_batcher_t *batcher, uint32_t cooldown_ms);

/**
 * @brief Raise a HIGH-priority alert.
 *
 * Always appends to event_log_t. Dispatches to the cloud-bound immediate
 * queue (telemetry_batcher_submit, PRIORITY_HIGH) unless an identical
 * event_type was dispatched within the last cooldown_ms, in which case
 * the occurrence is counted but not re-dispatched (see header policy
 * comment).
 *
 * @param out_dispatched Optional (may be NULL): set to true if this call
 *                        resulted in an actual cloud dispatch, false if it
 *                        was suppressed by the dedup window.
 * @return MCU_OK on success, MCU_ERR_INVALID_ARG if mgr/event_type is
 *         invalid.
 */
mcu_status_t alert_manager_raise(alert_manager_t *mgr, event_type_t event_type,
                                  uint32_t timestamp_s, uint32_t metadata,
                                  uint32_t now_ms, bool *out_dispatched);

/** Suppressed-occurrence count for event_type in its current cooldown window. */
uint32_t alert_manager_suppressed_count(const alert_manager_t *mgr, event_type_t event_type);

/** Running total of suppressed occurrences across all event types. */
uint32_t alert_manager_total_suppressed(const alert_manager_t *mgr);

/** Running total of alerts actually dispatched to the cloud path. */
uint32_t alert_manager_total_dispatched(const alert_manager_t *mgr);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_ALERT_MANAGER_H */
