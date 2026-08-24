#include "test_framework.h"
#include "alert_manager.h"

static void test_first_occurrence_always_dispatches(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 10000u);

    bool dispatched = false;
    TEST_ASSERT_EQ(alert_manager_raise(&mgr, EVENT_TAMPER, 100, 0, 0, &dispatched), MCU_OK);
    TEST_ASSERT(dispatched);
    TEST_ASSERT_EQ(alert_manager_total_dispatched(&mgr), 1u);
    TEST_ASSERT_EQ(event_log_count(&log), 1u);

    msg_alert_t alert;
    TEST_ASSERT(telemetry_batcher_next_alert(&batcher, &alert));
    TEST_ASSERT_EQ(alert.event_type, (uint8_t)EVENT_TAMPER);
}

/**
 * Explicit project requirement: a flapping fault must not spam identical
 * alerts. Repeats of the SAME event_type within the cooldown window are
 * suppressed from the cloud dispatch path but counted, never silently
 * discarded -- and the local audit trail (event_log_t) still records
 * every occurrence regardless.
 */
static void test_flapping_fault_suppressed_within_cooldown(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 5000u);

    bool dispatched;
    alert_manager_raise(&mgr, EVENT_MOTOR_FAULT, 0, 0, 0, &dispatched);
    TEST_ASSERT(dispatched);

    for (int i = 1; i <= 4; i++) {
        alert_manager_raise(&mgr, EVENT_MOTOR_FAULT, (uint32_t)i, 0, (uint32_t)(i * 100), &dispatched);
        TEST_ASSERT(!dispatched);
    }

    TEST_ASSERT_EQ(alert_manager_suppressed_count(&mgr, EVENT_MOTOR_FAULT), 4u);
    TEST_ASSERT_EQ(alert_manager_total_suppressed(&mgr), 4u);
    TEST_ASSERT_EQ(alert_manager_total_dispatched(&mgr), 1u);

    /* Never silently discarded: the audit trail has all 5 occurrences even
     * though only 1 was dispatched to the cloud. */
    TEST_ASSERT_EQ(event_log_count(&log), 5u);

    /* Only the first dispatch actually reached the immediate alert queue. */
    msg_alert_t alert;
    TEST_ASSERT(telemetry_batcher_next_alert(&batcher, &alert));
    TEST_ASSERT(!telemetry_batcher_next_alert(&batcher, &alert));
}

static void test_dispatch_resumes_after_cooldown_and_resets_window(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 1000u);

    bool dispatched;
    alert_manager_raise(&mgr, EVENT_TAMPER, 0, 0, 0, &dispatched);
    TEST_ASSERT(dispatched);

    alert_manager_raise(&mgr, EVENT_TAMPER, 0, 0, 500, &dispatched);
    TEST_ASSERT(!dispatched);
    TEST_ASSERT_EQ(alert_manager_suppressed_count(&mgr, EVENT_TAMPER), 1u);

    /* Cooldown has now elapsed relative to the last dispatch (t=0). */
    alert_manager_raise(&mgr, EVENT_TAMPER, 0, 0, 1001, &dispatched);
    TEST_ASSERT(dispatched);
    TEST_ASSERT_EQ(alert_manager_total_dispatched(&mgr), 2u);
    /* New dispatch window starts fresh. */
    TEST_ASSERT_EQ(alert_manager_suppressed_count(&mgr, EVENT_TAMPER), 0u);
}

static void test_dedup_is_per_event_type_not_global(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 10000u);

    bool dispatched;
    alert_manager_raise(&mgr, EVENT_TAMPER, 0, 0, 0, &dispatched);
    TEST_ASSERT(dispatched);
    /* A different event type is unaffected by TAMPER's cooldown window. */
    alert_manager_raise(&mgr, EVENT_AUTH_LOCKOUT, 0, 0, 10, &dispatched);
    TEST_ASSERT(dispatched);

    TEST_ASSERT_EQ(alert_manager_total_dispatched(&mgr), 2u);
    TEST_ASSERT_EQ(alert_manager_total_suppressed(&mgr), 0u);
}

static void test_invalid_event_type_rejected(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 1000u);

    TEST_ASSERT_EQ(alert_manager_raise(&mgr, (event_type_t)ALERT_DEDUP_TABLE_SIZE, 0, 0, 0, NULL),
                   MCU_ERR_INVALID_ARG);
}

static void test_out_dispatched_pointer_is_optional(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 1000u);

    /* Must not crash when the caller doesn't care about the outcome. */
    TEST_ASSERT_EQ(alert_manager_raise(&mgr, EVENT_LOW_BATTERY, 0, 0, 0, NULL), MCU_OK);
}

static void test_default_cooldown_used_when_zero_passed(void)
{
    event_log_t log; event_log_init(&log);
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    alert_manager_t mgr; alert_manager_init(&mgr, &log, &batcher, 0u);
    TEST_ASSERT_EQ(mgr.cooldown_ms, (uint32_t)ALERT_DEDUP_DEFAULT_COOLDOWN_MS);
}

int main(void)
{
    RUN_TEST(test_first_occurrence_always_dispatches);
    RUN_TEST(test_flapping_fault_suppressed_within_cooldown);
    RUN_TEST(test_dispatch_resumes_after_cooldown_and_resets_window);
    RUN_TEST(test_dedup_is_per_event_type_not_global);
    RUN_TEST(test_invalid_event_type_rejected);
    RUN_TEST(test_out_dispatched_pointer_is_optional);
    RUN_TEST(test_default_cooldown_used_when_zero_passed);
    TEST_SUMMARY();
}
