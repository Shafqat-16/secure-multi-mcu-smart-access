#include "telemetry_batcher.h"
#include <string.h>

void telemetry_batcher_init(telemetry_batcher_t *b)
{
    memset(b, 0, sizeof(*b));
}

/* ---- HIGH: bounded ring of ready-to-send alerts ------------------------ */

static void high_queue_push(telemetry_batcher_t *b, uint8_t event_type, uint32_t timestamp_s)
{
    if (b->high_count == TELEMETRY_HIGH_QUEUE_CAP) {
        /* Pathological outage fallback documented in the header: evict the
         * oldest HIGH alert rather than grow unboundedly, but always count
         * it so the drop is observable (event_log_t retains the original
         * record independently via alert_manager). */
        b->high_head = (b->high_head + 1u) % TELEMETRY_HIGH_QUEUE_CAP;
        b->high_count--;
        b->stats.high_dropped++;
    }

    size_t tail = (b->high_head + b->high_count) % TELEMETRY_HIGH_QUEUE_CAP;
    b->high_queue[tail].event_type = event_type;
    b->high_queue[tail].priority = (uint8_t)PRIORITY_HIGH;
    b->high_queue[tail].timestamp = timestamp_s;
    b->high_count++;
}

bool telemetry_batcher_next_alert(telemetry_batcher_t *b, msg_alert_t *out_alert)
{
    if (b->high_count == 0) {
        return false;
    }
    *out_alert = b->high_queue[b->high_head];
    b->high_head = (b->high_head + 1u) % TELEMETRY_HIGH_QUEUE_CAP;
    b->high_count--;
    b->stats.high_dispatched++;
    return true;
}

/* ---- MEDIUM / LOW: bounded batch accumulators -------------------------- */

static void pending_push(telemetry_sample_t *pending, uint8_t *count, uint32_t *dropped_stat,
                          uint8_t sample_type, uint32_t timestamp_s, int32_t value)
{
    if (*count == MCU_TELEMETRY_MAX_SAMPLES) {
        /* Drop the oldest sample of this same priority to make room; this
         * is the documented bounded-overflow policy (never grow, never
         * drop a HIGHER priority item, always count). Cost is a bounded
         * (<= MCU_TELEMETRY_MAX_SAMPLES-1 element) shift, not an unbounded
         * loop. */
        memmove(&pending[0], &pending[1], (size_t)(MCU_TELEMETRY_MAX_SAMPLES - 1) * sizeof(pending[0]));
        (*dropped_stat)++;
        *count = MCU_TELEMETRY_MAX_SAMPLES - 1u;
    }

    pending[*count].timestamp = timestamp_s;
    pending[*count].sample_type = sample_type;
    pending[*count].value = value;
    (*count)++;
}

mcu_status_t telemetry_batcher_submit(telemetry_batcher_t *b, mcu_priority_t priority,
                                       uint8_t type, uint32_t timestamp_s,
                                       int32_t value, uint32_t now_ms)
{
    if (b == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    switch (priority) {
    case PRIORITY_HIGH:
        (void)value; /* msg_alert_t carries no numeric value field */
        high_queue_push(b, type, timestamp_s);
        break;

    case PRIORITY_MEDIUM:
        if (b->medium_count == 0) {
            b->medium_first_item_ms = now_ms;
        }
        pending_push(b->medium_pending, &b->medium_count, &b->stats.medium_dropped,
                     type, timestamp_s, value);
        break;

    case PRIORITY_LOW:
        if (b->low_count == 0) {
            b->low_first_item_ms = now_ms;
        }
        pending_push(b->low_pending, &b->low_count, &b->stats.low_dropped,
                     type, timestamp_s, value);
        break;

    default:
        return MCU_ERR_INVALID_ARG;
    }

    return MCU_OK;
}

static void maybe_flush(telemetry_sample_t *pending, uint8_t *count, uint32_t *first_item_ms,
                         bool *batch_ready, msg_telemetry_t *ready_batch, uint32_t *sent_stat,
                         uint32_t now_ms, uint32_t flush_interval_ms, uint8_t flush_threshold)
{
    if (*batch_ready) {
        /* Previous batch not yet drained by the caller -- keep accumulating
         * (bounded by pending_push's own eviction policy) rather than
         * silently overwriting it. */
        return;
    }
    if (*count == 0) {
        return;
    }

    bool threshold_hit = *count >= flush_threshold;
    bool interval_hit = (now_ms - *first_item_ms) >= flush_interval_ms;
    if (!threshold_hit && !interval_hit) {
        return;
    }

    ready_batch->count = *count;
    memcpy(ready_batch->samples, pending, (size_t)(*count) * sizeof(pending[0]));
    *batch_ready = true;
    (*sent_stat)++;
    *count = 0;
}

void telemetry_batcher_tick(telemetry_batcher_t *b, uint32_t now_ms)
{
    if (b == NULL) {
        return;
    }

    maybe_flush(b->medium_pending, &b->medium_count, &b->medium_first_item_ms,
                &b->medium_batch_ready, &b->medium_ready_batch, &b->stats.medium_batches_sent,
                now_ms, TELEMETRY_MEDIUM_FLUSH_INTERVAL_MS, TELEMETRY_MEDIUM_FLUSH_THRESHOLD);

    maybe_flush(b->low_pending, &b->low_count, &b->low_first_item_ms,
                &b->low_batch_ready, &b->low_ready_batch, &b->stats.low_batches_sent,
                now_ms, TELEMETRY_LOW_FLUSH_INTERVAL_MS, TELEMETRY_LOW_FLUSH_THRESHOLD);
}

bool telemetry_batcher_take_medium_batch(telemetry_batcher_t *b, msg_telemetry_t *out)
{
    if (!b->medium_batch_ready) {
        return false;
    }
    *out = b->medium_ready_batch;
    b->medium_batch_ready = false;
    return true;
}

bool telemetry_batcher_take_low_batch(telemetry_batcher_t *b, msg_telemetry_t *out)
{
    if (!b->low_batch_ready) {
        return false;
    }
    *out = b->low_ready_batch;
    b->low_batch_ready = false;
    return true;
}

const telemetry_batch_stats_t *telemetry_batcher_stats(const telemetry_batcher_t *b)
{
    return &b->stats;
}
