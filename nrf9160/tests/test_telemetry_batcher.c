#include "test_framework.h"
#include "telemetry_batcher.h"

static void test_high_priority_bypasses_batching_immediately(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);

    TEST_ASSERT_EQ(telemetry_batcher_submit(&b, PRIORITY_HIGH, 0x09 /* EVENT_TAMPER */, 100, 0, 0), MCU_OK);

    /* Available immediately -- no tick(), no waiting for a batch window. */
    msg_alert_t alert;
    TEST_ASSERT(telemetry_batcher_next_alert(&b, &alert));
    TEST_ASSERT_EQ(alert.event_type, 0x09);
    TEST_ASSERT_EQ(alert.priority, (uint8_t)PRIORITY_HIGH);
    TEST_ASSERT_EQ(alert.timestamp, 100u);

    /* Nothing else queued. */
    TEST_ASSERT(!telemetry_batcher_next_alert(&b, &alert));
    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->high_dispatched, 1u);
}

static void test_high_priority_fifo_ordering(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);
    telemetry_batcher_submit(&b, PRIORITY_HIGH, 1, 10, 0, 0);
    telemetry_batcher_submit(&b, PRIORITY_HIGH, 2, 20, 0, 0);
    telemetry_batcher_submit(&b, PRIORITY_HIGH, 3, 30, 0, 0);

    msg_alert_t a;
    TEST_ASSERT(telemetry_batcher_next_alert(&b, &a)); TEST_ASSERT_EQ(a.event_type, 1);
    TEST_ASSERT(telemetry_batcher_next_alert(&b, &a)); TEST_ASSERT_EQ(a.event_type, 2);
    TEST_ASSERT(telemetry_batcher_next_alert(&b, &a)); TEST_ASSERT_EQ(a.event_type, 3);
    TEST_ASSERT(!telemetry_batcher_next_alert(&b, &a));
}

static void test_medium_batches_on_threshold(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);

    for (uint32_t i = 0; i < TELEMETRY_MEDIUM_FLUSH_THRESHOLD - 1; i++) {
        telemetry_batcher_submit(&b, PRIORITY_MEDIUM, 5, 1000 + i, (int32_t)i, 0);
    }
    telemetry_batcher_tick(&b, 1);
    msg_telemetry_t batch;
    TEST_ASSERT(!telemetry_batcher_take_medium_batch(&b, &batch)); /* below threshold, interval not elapsed */

    /* One more sample crosses the threshold. */
    telemetry_batcher_submit(&b, PRIORITY_MEDIUM, 5, 2000, 99, 0);
    telemetry_batcher_tick(&b, 2);
    TEST_ASSERT(telemetry_batcher_take_medium_batch(&b, &batch));
    TEST_ASSERT_EQ(batch.count, TELEMETRY_MEDIUM_FLUSH_THRESHOLD);
    TEST_ASSERT_EQ(batch.samples[TELEMETRY_MEDIUM_FLUSH_THRESHOLD - 1].value, 99);

    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->medium_batches_sent, 1u);
}

static void test_low_flushes_on_long_interval_not_short_one(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);
    telemetry_batcher_submit(&b, PRIORITY_LOW, 1, 0, 42, 0);

    msg_telemetry_t batch;
    telemetry_batcher_tick(&b, TELEMETRY_MEDIUM_FLUSH_INTERVAL_MS + 1); /* short interval elapsed, but that's MEDIUM's */
    TEST_ASSERT(!telemetry_batcher_take_low_batch(&b, &batch)); /* LOW must wait for its own long interval */

    telemetry_batcher_tick(&b, TELEMETRY_LOW_FLUSH_INTERVAL_MS + 1);
    TEST_ASSERT(telemetry_batcher_take_low_batch(&b, &batch));
    TEST_ASSERT_EQ(batch.count, 1u);
    TEST_ASSERT_EQ(batch.samples[0].value, 42);
}

static void test_low_batch_caps_at_max_samples(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);
    for (uint32_t i = 0; i < MCU_TELEMETRY_MAX_SAMPLES; i++) {
        telemetry_batcher_submit(&b, PRIORITY_LOW, 1, i, (int32_t)i, 0);
    }
    telemetry_batcher_tick(&b, 0); /* threshold == MCU_TELEMETRY_MAX_SAMPLES hit immediately */
    msg_telemetry_t batch;
    TEST_ASSERT(telemetry_batcher_take_low_batch(&b, &batch));
    TEST_ASSERT_EQ(batch.count, MCU_TELEMETRY_MAX_SAMPLES);
}

/**
 * Explicit project requirement: bounded overflow policy. If a LOW batch
 * isn't drained in time and more LOW samples keep arriving, the oldest
 * LOW sample is dropped (never grows past MCU_TELEMETRY_MAX_SAMPLES) and
 * the drop is counted, never silent.
 */
static void test_low_overflow_drops_oldest_and_counts(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);

    /* Fill to capacity without ever calling tick(), so nothing flushes. */
    for (uint32_t i = 0; i < MCU_TELEMETRY_MAX_SAMPLES; i++) {
        telemetry_batcher_submit(&b, PRIORITY_LOW, 1, i, (int32_t)i, 0);
    }
    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->low_dropped, 0u);

    /* Three more arrive before any flush -- oldest three (values 0,1,2)
     * must be evicted, capacity must never be exceeded. */
    telemetry_batcher_submit(&b, PRIORITY_LOW, 1, 100, 100, 0);
    telemetry_batcher_submit(&b, PRIORITY_LOW, 1, 101, 101, 0);
    telemetry_batcher_submit(&b, PRIORITY_LOW, 1, 102, 102, 0);
    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->low_dropped, 3u);
    TEST_ASSERT_EQ(b.low_count, MCU_TELEMETRY_MAX_SAMPLES);

    telemetry_batcher_tick(&b, 0);
    msg_telemetry_t batch;
    TEST_ASSERT(telemetry_batcher_take_low_batch(&b, &batch));
    TEST_ASSERT_EQ(batch.count, MCU_TELEMETRY_MAX_SAMPLES);
    /* Oldest surviving sample should be value 3 (0,1,2 were dropped),
     * newest should be 102. */
    TEST_ASSERT_EQ(batch.samples[0].value, 3);
    TEST_ASSERT_EQ(batch.samples[MCU_TELEMETRY_MAX_SAMPLES - 1].value, 102);
}

/** HIGH priority must never be dropped by ordinary MEDIUM/LOW overflow. */
static void test_high_priority_never_dropped_by_low_medium_pressure(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);

    for (uint32_t i = 0; i < MCU_TELEMETRY_MAX_SAMPLES * 3u; i++) {
        telemetry_batcher_submit(&b, PRIORITY_LOW, 1, i, (int32_t)i, 0);
        telemetry_batcher_submit(&b, PRIORITY_MEDIUM, 2, i, (int32_t)i, 0);
    }
    telemetry_batcher_submit(&b, PRIORITY_HIGH, 9, 999, 0, 0);

    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->high_dropped, 0u);
    msg_alert_t alert;
    TEST_ASSERT(telemetry_batcher_next_alert(&b, &alert));
    TEST_ASSERT_EQ(alert.event_type, 9);
}

/** Even the HIGH queue itself is bounded; the pathological-outage fallback
 *  still counts every drop rather than growing unboundedly or crashing. */
static void test_high_queue_bounded_even_under_extreme_flood(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);
    for (uint32_t i = 0; i < TELEMETRY_HIGH_QUEUE_CAP + 5u; i++) {
        telemetry_batcher_submit(&b, PRIORITY_HIGH, (uint8_t)(i & 0xFFu), i, 0, 0);
    }
    TEST_ASSERT_EQ(telemetry_batcher_stats(&b)->high_dropped, 5u);
    TEST_ASSERT_EQ(b.high_count, TELEMETRY_HIGH_QUEUE_CAP);
}

static void test_ready_batch_not_overwritten_before_drain(void)
{
    telemetry_batcher_t b; telemetry_batcher_init(&b);
    for (uint32_t i = 0; i < TELEMETRY_MEDIUM_FLUSH_THRESHOLD; i++) {
        telemetry_batcher_submit(&b, PRIORITY_MEDIUM, 1, i, (int32_t)i, 0);
    }
    telemetry_batcher_tick(&b, 0);
    TEST_ASSERT(b.medium_batch_ready);

    /* New MEDIUM items keep accumulating into `pending`, NOT overwriting
     * the still-undrained ready batch. */
    telemetry_batcher_submit(&b, PRIORITY_MEDIUM, 1, 500, 500, 0);
    telemetry_batcher_tick(&b, 1);

    msg_telemetry_t batch;
    TEST_ASSERT(telemetry_batcher_take_medium_batch(&b, &batch));
    TEST_ASSERT_EQ(batch.count, TELEMETRY_MEDIUM_FLUSH_THRESHOLD); /* the original batch, intact */
    TEST_ASSERT_EQ(batch.samples[0].value, 0);
}

int main(void)
{
    RUN_TEST(test_high_priority_bypasses_batching_immediately);
    RUN_TEST(test_high_priority_fifo_ordering);
    RUN_TEST(test_medium_batches_on_threshold);
    RUN_TEST(test_low_flushes_on_long_interval_not_short_one);
    RUN_TEST(test_low_batch_caps_at_max_samples);
    RUN_TEST(test_low_overflow_drops_oldest_and_counts);
    RUN_TEST(test_high_priority_never_dropped_by_low_medium_pressure);
    RUN_TEST(test_high_queue_bounded_even_under_extreme_flood);
    RUN_TEST(test_ready_batch_not_overwritten_before_drain);
    TEST_SUMMARY();
}
