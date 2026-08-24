#include "test_framework.h"
#include "cellular_sm.h"

static void drive_to_connected(cellular_sm_t *sm, uint32_t *t)
{
    TEST_ASSERT_EQ(cellular_sm_handle_event(sm, CELL_EVT_POWER_ON, *t), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(sm), CELL_STATE_INITIALIZING);
    TEST_ASSERT_EQ(cellular_sm_handle_event(sm, CELL_EVT_MODEM_READY, *t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(sm), CELL_STATE_SEARCHING);
    TEST_ASSERT_EQ(cellular_sm_handle_event(sm, CELL_EVT_NETWORK_FOUND, *t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(sm), CELL_STATE_REGISTERING);
    TEST_ASSERT_EQ(cellular_sm_handle_event(sm, CELL_EVT_REGISTERED, *t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(sm), CELL_STATE_CONNECTED);
}

static void test_full_bring_up_and_data_path(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 1000;

    drive_to_connected(&sm, &t);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_DATA_READY, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_TRANSMITTING);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_TX_COMPLETE, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_DATA_READY, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_TRANSMITTING);
}

static void test_invalid_transition_rejected(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    /* Cannot jump straight to CONNECTED from OFFLINE. */
    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_REGISTERED, 0), MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_OFFLINE);
}

static void test_search_timeout_network_unavailable(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 0;
    cellular_sm_handle_event(&sm, CELL_EVT_POWER_ON, t);
    cellular_sm_handle_event(&sm, CELL_EVT_MODEM_READY, t);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SEARCHING);

    cellular_sm_tick(&sm, CELL_TIMEOUT_SEARCHING_MS - 1);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SEARCHING); /* not yet */

    cellular_sm_tick(&sm, CELL_TIMEOUT_SEARCHING_MS + 1);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);
    TEST_ASSERT(event_log_count(&log) >= 1u);
    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, EVENT_CELLULAR_FAILURE);
}

static void test_registration_timeout(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    cellular_sm_handle_event(&sm, CELL_EVT_POWER_ON, 0);
    cellular_sm_handle_event(&sm, CELL_EVT_MODEM_READY, 0);
    cellular_sm_handle_event(&sm, CELL_EVT_NETWORK_FOUND, 0);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_REGISTERING);

    cellular_sm_tick(&sm, CELL_TIMEOUT_REGISTERING_MS + 1);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);
}

static void test_cloud_unavailable_while_connected(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 0;
    drive_to_connected(&sm, &t);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_CLOUD_UNAVAILABLE, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);
}

static void test_sleep_wake_cycle(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 0;
    drive_to_connected(&sm, &t);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_GO_IDLE, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE);

    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_SLEEP_REQUEST, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP);

    /* Wake straight to TRANSMITTING when urgent data is pending. */
    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_WAKE_TX, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_TRANSMITTING);

    /* Back to sleep, this time auto-wake via the periodic keep-alive tick. */
    cellular_sm_handle_event(&sm, CELL_EVT_TX_COMPLETE, t += 10);
    cellular_sm_handle_event(&sm, CELL_EVT_SLEEP_REQUEST, t += 10);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP);
    uint32_t sleep_entered = t;

    cellular_sm_tick(&sm, sleep_entered + CELL_TIMEOUT_SLEEP_MS - 1);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_SLEEP); /* not yet */

    cellular_sm_tick(&sm, sleep_entered + CELL_TIMEOUT_SLEEP_MS + 1);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_IDLE);
}

/**
 * Explicit project requirement: bounded reconnect, never an infinite retry
 * loop. Drive the state machine through repeated ERROR -> RECOVERY ->
 * INITIALIZING -> (fails again) -> ERROR cycles and confirm that after
 * CELLULAR_MAX_RECONNECT_ATTEMPTS the state machine refuses to keep
 * retrying automatically and the attempt counter never exceeds the
 * ceiling, no matter how many more times recovery is requested.
 */
static void test_bounded_reconnect_never_retries_forever(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 0;

    cellular_sm_handle_event(&sm, CELL_EVT_POWER_ON, t);
    cellular_sm_handle_event(&sm, CELL_EVT_MODEM_INIT_FAILED, t);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);

    for (uint8_t i = 0; i < CELLULAR_MAX_RECONNECT_ATTEMPTS; i++) {
        t += 1000;
        TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_RECOVER, t), MCU_OK);
        TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_RECOVERY);
        TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), (uint8_t)(i + 1));

        t += 10;
        cellular_sm_handle_event(&sm, CELL_EVT_RETRY, t);
        TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_INITIALIZING);

        t += 10;
        cellular_sm_handle_event(&sm, CELL_EVT_MODEM_INIT_FAILED, t);
        TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);
    }

    TEST_ASSERT(cellular_sm_reconnect_ceiling_reached(&sm));
    TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), CELLULAR_MAX_RECONNECT_ATTEMPTS);

    /* The ceiling must hold no matter how many further times recovery is
     * requested -- this is what "never retry forever" means in practice. */
    for (int i = 0; i < 50; i++) {
        t += 1000;
        TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_RECOVER, t), MCU_ERR_RETRY_EXHAUSTED);
        TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_ERROR);
        TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), CELLULAR_MAX_RECONNECT_ATTEMPTS);
    }

    /* The ceiling-reached failure is logged exactly once, not once per
     * rejected retry -- also a bounded-growth requirement. */
    uint32_t cellular_failures = 0;
    event_record_t recs[EVENT_LOG_CAPACITY];
    size_t n = event_log_read(&log, recs, EVENT_LOG_CAPACITY);
    for (size_t i = 0; i < n; i++) {
        if (recs[i].type == EVENT_CELLULAR_FAILURE) {
            cellular_failures++;
        }
    }
    /* One failure logged per ERROR entry during the loop (6 total: the
     * initial MODEM_INIT_FAILED + 5 re-entries) plus exactly one for the
     * ceiling itself -- never growing further across the 50 extra calls. */
    TEST_ASSERT_EQ(cellular_failures, (uint32_t)(CELLULAR_MAX_RECONNECT_ATTEMPTS + 1u + 1u));

    /* An explicit reset clears the policy and re-arms recovery. */
    TEST_ASSERT_EQ(cellular_sm_handle_event(&sm, CELL_EVT_RESET, t += 10), MCU_OK);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_OFFLINE);
    TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), 0);
    TEST_ASSERT(!cellular_sm_reconnect_ceiling_reached(&sm));
}

static void test_successful_reconnect_resets_attempts(void)
{
    event_log_t log; event_log_init(&log);
    cellular_sm_t sm; cellular_sm_init(&sm, &log);
    uint32_t t = 0;

    cellular_sm_handle_event(&sm, CELL_EVT_POWER_ON, t);
    cellular_sm_handle_event(&sm, CELL_EVT_MODEM_INIT_FAILED, t);
    cellular_sm_handle_event(&sm, CELL_EVT_RECOVER, t += 10);
    TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), 1);
    cellular_sm_handle_event(&sm, CELL_EVT_RETRY, t += 10);
    cellular_sm_handle_event(&sm, CELL_EVT_MODEM_READY, t += 10);
    cellular_sm_handle_event(&sm, CELL_EVT_NETWORK_FOUND, t += 10);
    cellular_sm_handle_event(&sm, CELL_EVT_REGISTERED, t += 10);
    TEST_ASSERT_EQ(cellular_sm_get_state(&sm), CELL_STATE_CONNECTED);
    TEST_ASSERT_EQ(cellular_sm_reconnect_attempts(&sm), 0);
}

static void test_state_name_not_null(void)
{
    for (int s = CELL_STATE_OFFLINE; s < CELL_STATE_COUNT; s++) {
        TEST_ASSERT(cellular_sm_state_name((cellular_state_t)s) != NULL);
    }
}

int main(void)
{
    RUN_TEST(test_full_bring_up_and_data_path);
    RUN_TEST(test_invalid_transition_rejected);
    RUN_TEST(test_search_timeout_network_unavailable);
    RUN_TEST(test_registration_timeout);
    RUN_TEST(test_cloud_unavailable_while_connected);
    RUN_TEST(test_sleep_wake_cycle);
    RUN_TEST(test_bounded_reconnect_never_retries_forever);
    RUN_TEST(test_successful_reconnect_resets_attempts);
    RUN_TEST(test_state_name_not_null);
    TEST_SUMMARY();
}
