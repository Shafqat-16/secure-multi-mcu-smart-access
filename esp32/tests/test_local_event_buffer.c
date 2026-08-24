#include "test_framework.h"
#include "local_event_buffer.h"

static void test_record_and_read_back_oldest_first(void)
{
    local_event_buffer_t buf;
    local_event_buffer_init(&buf);
    TEST_ASSERT_EQ(local_event_buffer_count(&buf), 0u);

    local_event_buffer_record(&buf, EVENT_DOOR_OPEN, 100, 1);
    local_event_buffer_record(&buf, EVENT_DOOR_CLOSED, 200, 2);
    TEST_ASSERT_EQ(local_event_buffer_count(&buf), 2u);

    event_record_t out[2];
    TEST_ASSERT_EQ(local_event_buffer_read(&buf, out, 2), 2u);
    TEST_ASSERT_EQ(out[0].type, (uint8_t)EVENT_DOOR_OPEN);
    TEST_ASSERT_EQ(out[1].type, (uint8_t)EVENT_DOOR_CLOSED);
}

static void test_log_accessor_is_usable_by_lock_sm(void)
{
    /* local_event_buffer_log() must hand back a pointer lock_sm_init()
     * can use directly (see platform/main/app_main.c's wiring). */
    local_event_buffer_t buf;
    local_event_buffer_init(&buf);
    event_log_t *log = local_event_buffer_log(&buf);
    TEST_ASSERT(log != NULL);
    event_log_push(log, EVENT_TAMPER, 1, 2);
    TEST_ASSERT_EQ(local_event_buffer_count(&buf), 1u);
}

static void test_dropped_count_reflects_overflow(void)
{
    local_event_buffer_t buf;
    local_event_buffer_init(&buf);
    for (uint32_t i = 0; i < EVENT_LOG_CAPACITY + 5; i++) {
        local_event_buffer_record(&buf, EVENT_LOW_BATTERY, i, 0);
    }
    TEST_ASSERT_EQ(local_event_buffer_count(&buf), (size_t)EVENT_LOG_CAPACITY);
    TEST_ASSERT_EQ(local_event_buffer_dropped_count(&buf), 5u);
}

static void test_persist_and_restore_are_honestly_not_implemented(void)
{
    local_event_buffer_t buf;
    local_event_buffer_init(&buf);
    /* Host build has no NVS -- these must say so rather than silently
     * pretending to succeed (see local_event_buffer.h). */
    TEST_ASSERT_EQ(local_event_buffer_persist(&buf), MCU_ERR_NOT_IMPLEMENTED);
    TEST_ASSERT_EQ(local_event_buffer_restore(&buf), MCU_ERR_NOT_IMPLEMENTED);
}

static void test_null_safe(void)
{
    local_event_buffer_init(NULL);
    local_event_buffer_record(NULL, EVENT_TAMPER, 0, 0);
    TEST_ASSERT_EQ(local_event_buffer_count(NULL), 0u);
    TEST_ASSERT_EQ(local_event_buffer_dropped_count(NULL), 0u);
    TEST_ASSERT_EQ(local_event_buffer_read(NULL, NULL, 0), 0u);
    TEST_ASSERT(local_event_buffer_log(NULL) == NULL);
}

int main(void)
{
    RUN_TEST(test_record_and_read_back_oldest_first);
    RUN_TEST(test_log_accessor_is_usable_by_lock_sm);
    RUN_TEST(test_dropped_count_reflects_overflow);
    RUN_TEST(test_persist_and_restore_are_honestly_not_implemented);
    RUN_TEST(test_null_safe);
    TEST_SUMMARY();
}
