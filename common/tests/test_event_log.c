#include "test_framework.h"
#include "event_log.h"

static void test_push_and_read_order(void)
{
    event_log_t log;
    event_log_init(&log);
    event_log_push(&log, EVENT_DOOR_OPEN, 100, 0);
    event_log_push(&log, EVENT_DOOR_CLOSED, 200, 0);
    TEST_ASSERT_EQ(event_log_count(&log), 2u);

    event_record_t out[2];
    TEST_ASSERT_EQ(event_log_read(&log, out, 2), 2u);
    TEST_ASSERT_EQ(out[0].type, (uint8_t)EVENT_DOOR_OPEN);
    TEST_ASSERT_EQ(out[0].timestamp, 100u);
    TEST_ASSERT_EQ(out[1].type, (uint8_t)EVENT_DOOR_CLOSED);
}

static void test_overflow_evicts_oldest_and_counts_dropped(void)
{
    event_log_t log;
    event_log_init(&log);
    for (uint32_t i = 0; i < EVENT_LOG_CAPACITY + 3; i++) {
        event_log_push(&log, EVENT_LOW_BATTERY, i, i);
    }
    TEST_ASSERT_EQ(event_log_count(&log), (size_t)EVENT_LOG_CAPACITY);
    TEST_ASSERT_EQ(event_log_dropped_count(&log), 3u);

    event_record_t oldest;
    event_log_read(&log, &oldest, 1);
    /* The first 3 pushes (timestamps 0,1,2) were evicted; oldest remaining is ts=3. */
    TEST_ASSERT_EQ(oldest.timestamp, 3u);
}

static void test_latest(void)
{
    event_log_t log;
    event_log_init(&log);
    event_record_t out;
    TEST_ASSERT(!event_log_latest(&log, &out));

    event_log_push(&log, EVENT_TAMPER, 1, 0);
    event_log_push(&log, EVENT_MOTOR_FAULT, 2, 0);
    TEST_ASSERT(event_log_latest(&log, &out));
    TEST_ASSERT_EQ(out.type, (uint8_t)EVENT_MOTOR_FAULT);
}

static void test_clear(void)
{
    event_log_t log;
    event_log_init(&log);
    event_log_push(&log, EVENT_TAMPER, 1, 0);
    event_log_clear(&log);
    TEST_ASSERT_EQ(event_log_count(&log), 0u);
    TEST_ASSERT_EQ(event_log_dropped_count(&log), 0u);
}

int main(void)
{
    RUN_TEST(test_push_and_read_order);
    RUN_TEST(test_overflow_evicts_oldest_and_counts_dropped);
    RUN_TEST(test_latest);
    RUN_TEST(test_clear);
    TEST_SUMMARY();
}
