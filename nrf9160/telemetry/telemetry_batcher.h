/**
 * @file telemetry_batcher.h
 * @brief Event prioritization and batching for the nRF9160 cellular
 *        uplink -- implements the project requirement "do not transmit
 *        every local event individually; implement event prioritization
 *        and batching" (see docs/state_machines.md).
 *
 * Design:
 *   - HIGH priority (unauthorized access, tamper, repeated auth failure,
 *     critical actuator fault) is never batched. It is pushed straight
 *     into a small bounded "immediate" queue and drained as MSG_ALERT
 *     frames on the very next opportunity the cellular link is available
 *     (see cellular_sm.h / ota... no -- cloud_client.h publish path).
 *   - MEDIUM priority (lock state changes, configuration changes) batches
 *     into msg_telemetry_t with a SHORT flush interval/threshold so
 *     operationally relevant changes still reach the cloud promptly.
 *   - LOW priority (heartbeat, routine telemetry, battery) batches into
 *     msg_telemetry_t with a LONG flush interval, up to
 *     MCU_TELEMETRY_MAX_SAMPLES per batch, to minimise radio wake-ups.
 *
 * Bounded overflow policy (no silent unbounded growth, ever):
 *   - MEDIUM and LOW each accumulate into their own fixed
 *     MCU_TELEMETRY_MAX_SAMPLES-slot array. If a batch is still pending
 *     drain by the caller when its flush condition is next reached, new
 *     accumulation continues into a bounded ring; once that array is full
 *     the OLDEST sample of the SAME priority is evicted to make room and
 *     a per-priority drop counter is incremented. Nothing is ever grown
 *     dynamically and drops are always counted, never silent.
 *   - HIGH priority alerts use a separate, larger fixed queue
 *     (TELEMETRY_HIGH_QUEUE_CAP) and are drained aggressively (immediate
 *     dispatch, not held for a batch window) so under normal operation
 *     this queue cannot fill. In the pathological case of a link outage
 *     long enough to fill even that queue, the batcher still refuses to
 *     grow unboundedly: the oldest HIGH alert is evicted and
 *     stats.high_dropped is incremented so the drop is observable (never
 *     a *silent* drop) -- callers additionally have alert_manager.h's
 *     event_log_t backstop, which independently records every HIGH event
 *     regardless of transmit queue state.
 */
#ifndef NRF9160_TELEMETRY_BATCHER_H
#define NRF9160_TELEMETRY_BATCHER_H

#include "mcu_types.h"
#include "mcu_messages.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bounded capacity for outstanding immediate (HIGH) alerts. Sized well
 *  above what normal operation should ever queue -- see overflow policy
 *  note above for the pathological-outage fallback. */
#define TELEMETRY_HIGH_QUEUE_CAP 8u

/** MEDIUM: short cadence, flush early once a handful of changes accrue. */
#define TELEMETRY_MEDIUM_FLUSH_INTERVAL_MS 5000u
#define TELEMETRY_MEDIUM_FLUSH_THRESHOLD   4u

/** LOW: long cadence, only flush early once the batch is completely full. */
#define TELEMETRY_LOW_FLUSH_INTERVAL_MS   60000u
#define TELEMETRY_LOW_FLUSH_THRESHOLD     MCU_TELEMETRY_MAX_SAMPLES

typedef struct telemetry_batch_stats {
    uint32_t high_dispatched;      /* HIGH alerts handed out via next_alert() */
    uint32_t high_dropped;         /* see pathological-outage note above */
    uint32_t medium_dropped;       /* oldest-sample-evicted count, MEDIUM */
    uint32_t low_dropped;          /* oldest-sample-evicted count, LOW */
    uint32_t medium_batches_sent;
    uint32_t low_batches_sent;
} telemetry_batch_stats_t;

typedef struct telemetry_batcher {
    /* HIGH: bounded FIFO of ready-to-send alerts. */
    msg_alert_t high_queue[TELEMETRY_HIGH_QUEUE_CAP];
    size_t high_head;
    size_t high_count;

    /* MEDIUM: in-progress batch accumulator. */
    telemetry_sample_t medium_pending[MCU_TELEMETRY_MAX_SAMPLES];
    uint8_t  medium_count;
    uint32_t medium_first_item_ms;
    bool     medium_batch_ready;
    msg_telemetry_t medium_ready_batch;

    /* LOW: in-progress batch accumulator. */
    telemetry_sample_t low_pending[MCU_TELEMETRY_MAX_SAMPLES];
    uint8_t  low_count;
    uint32_t low_first_item_ms;
    bool     low_batch_ready;
    msg_telemetry_t low_ready_batch;

    telemetry_batch_stats_t stats;
} telemetry_batcher_t;

void telemetry_batcher_init(telemetry_batcher_t *b);

/**
 * @brief Submit one event/sample for transmission.
 *
 * @param priority     PRIORITY_HIGH bypasses batching (see submit path in
 *                     the .c file); PRIORITY_MEDIUM/PRIORITY_LOW batch.
 * @param type         event_type_t (HIGH/MEDIUM) or a device metric id
 *                     (LOW), reused verbatim as telemetry_sample_t.sample_type.
 * @param timestamp_s  Wall-clock seconds (epoch, once time-synced) or
 *                     seconds-since-boot -- caller's choice, echoed as-is.
 * @param value        Numeric payload for MEDIUM/LOW samples; ignored for
 *                      HIGH (msg_alert_t carries no value field).
 * @param now_ms       Monotonic milliseconds, used for flush-interval timing.
 * @return MCU_OK on success. Never fails due to a full queue -- overflow
 *         is handled per the bounded eviction policy documented above and
 *         reported via the stats.*_dropped counters instead of an error
 *         return, since dropping-oldest-and-continuing is the intended
 *         behaviour, not a fault condition.
 */
mcu_status_t telemetry_batcher_submit(telemetry_batcher_t *b, mcu_priority_t priority,
                                       uint8_t type, uint32_t timestamp_s,
                                       int32_t value, uint32_t now_ms);

/**
 * @brief Must be called periodically. Evaluates MEDIUM/LOW flush
 *        conditions (threshold reached or interval elapsed) and, if a
 *        batch isn't already waiting to be drained, materializes it into
 *        the corresponding ready_batch for take_*_batch() to retrieve.
 */
void telemetry_batcher_tick(telemetry_batcher_t *b, uint32_t now_ms);

/** Pop the oldest ready HIGH alert. Returns false if none pending. */
bool telemetry_batcher_next_alert(telemetry_batcher_t *b, msg_alert_t *out_alert);

/** Retrieve + clear a ready MEDIUM batch. Returns false if none ready. */
bool telemetry_batcher_take_medium_batch(telemetry_batcher_t *b, msg_telemetry_t *out);

/** Retrieve + clear a ready LOW batch. Returns false if none ready. */
bool telemetry_batcher_take_low_batch(telemetry_batcher_t *b, msg_telemetry_t *out);

const telemetry_batch_stats_t *telemetry_batcher_stats(const telemetry_batcher_t *b);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_TELEMETRY_BATCHER_H */
