#include "test_framework.h"
#include "power.h"

static void bring_up_to_connected_idle(cellular_sm_t *sm, event_log_t *log, uint32_t *t)
{
    cellular_sm_init(sm, log);
    cellular_sm_handle_event(sm, CELL_EVT_POWER_ON, *t);
    cellular_sm_handle_event(sm, CELL_EVT_MODEM_READY, *t);
    cellular_sm_handle_event(sm, CELL_EVT_NETWORK_FOUND, *t);
    cellular_sm_handle_event(sm, CELL_EVT_REGISTERED, *t);
    cellular_sm_handle_event(sm, CELL_EVT_GO_IDLE, *t);
}

static void test_requests_sleep_after_idle_grace_period_with_no_work(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm;
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    uint32_t t = 0;
    bring_up_to_connected_idle(&sm, &log, &t);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE);

    power_manager_t pm;
    power_manager_init(&pm, &sm, &batcher, 5000u);

    power_manager_tick(&pm, t + 100);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE); /* grace period not elapsed */

    power_manager_tick(&pm, t + 5001);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP);
}

static void test_does_not_sleep_while_work_pending(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm;
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    uint32_t t = 0;
    bring_up_to_connected_idle(&sm, &log, &t);

    telemetry_batcher_submit(&batcher, PRIORITY_HIGH, 1, 0, 0, 0);

    power_manager_t pm;
    power_manager_init(&pm, &sm, &batcher, 100u);

    power_manager_tick(&pm, t + 1000); /* well past the grace period */
    /* Work pending -> should have moved toward TRANSMITTING, not SLEEP. */
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_TRANSMITTING);
}

static void test_wakes_for_high_priority_alert(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm;
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    uint32_t t = 0;
    bring_up_to_connected_idle(&sm, &log, &t);
    cellular_sm_handle_event(&sm, CELL_EVT_SLEEP_REQUEST, t);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP);

    telemetry_batcher_submit(&batcher, PRIORITY_HIGH, 9, t, 0, 0);

    power_manager_t pm;
    power_manager_init(&pm, &sm, &batcher, 100u);
    power_manager_tick(&pm, t + 1);

    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_TRANSMITTING);
}

static void test_wakes_idle_for_ready_batch(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm;
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    uint32_t t = 0;
    bring_up_to_connected_idle(&sm, &log, &t);
    cellular_sm_handle_event(&sm, CELL_EVT_SLEEP_REQUEST, t);

    for (uint32_t i = 0; i < TELEMETRY_LOW_FLUSH_THRESHOLD; i++) {
        telemetry_batcher_submit(&batcher, PRIORITY_LOW, 1, i, (int32_t)i, 0);
    }
    telemetry_batcher_tick(&batcher, 0);
    TEST_ASSERT(batcher.low_batch_ready);

    power_manager_t pm;
    power_manager_init(&pm, &sm, &batcher, 100u);
    power_manager_tick(&pm, t + 1);

    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE);
}

static void test_stays_asleep_with_no_pending_work(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm;
    telemetry_batcher_t batcher; telemetry_batcher_init(&batcher);
    uint32_t t = 0;
    bring_up_to_connected_idle(&sm, &log, &t);
    cellular_sm_handle_event(&sm, CELL_EVT_SLEEP_REQUEST, t);

    power_manager_t pm;
    power_manager_init(&pm, &sm, &batcher, 100u);
    power_manager_tick(&pm, t + 1);

    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP);
    TEST_ASSERT(!power_manager_has_pending_work(&pm));
}

int main(void)
{
    RUN_TEST(test_requests_sleep_after_idle_grace_period_with_no_work);
    RUN_TEST(test_does_not_sleep_while_work_pending);
    RUN_TEST(test_wakes_for_high_priority_alert);
    RUN_TEST(test_wakes_idle_for_ready_batch);
    RUN_TEST(test_stays_asleep_with_no_pending_work);
    TEST_SUMMARY();
}
