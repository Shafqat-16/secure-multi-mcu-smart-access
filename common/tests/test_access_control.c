#include "test_framework.h"
#include "access_control_sm.h"

static void test_full_unlock_lock_cycle(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    uint32_t t = 1000;

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, t, 55), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCK_REQUESTED);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_AUTH_START, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_AUTHENTICATING);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_AUTH_SUCCESS, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_AUTHORIZED);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_ACTUATOR_CMD_SENT, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCKING);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_ACTUATOR_UNLOCKED, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCKED);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_LOCK_REQUEST, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCK_REQUESTED);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_ACTUATOR_CMD_SENT, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKING);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_ACTUATOR_LOCKED, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);

    TEST_ASSERT_EQ(event_log_count(&log), 2u); /* UNLOCK_SUCCESS + LOCK_SUCCESS */
}

static void test_invalid_transition_rejected(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    /* Cannot go straight to ACTUATOR_UNLOCKED from LOCKED. */
    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_ACTUATOR_UNLOCKED, 0, 0), MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);
}

static void test_auth_failure_returns_to_locked(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 1);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_FAILURE, 0, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);
    TEST_ASSERT_EQ(ac.failed_auth_attempts, 1);
}

static void test_lockout_after_threshold_and_escalating_backoff(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    uint32_t t = 0;

    for (uint8_t i = 0; i < AUTH_MAX_FAILED_ATTEMPTS - 1; i++) {
        access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, t, 0);
        access_control_handle_event(&ac, AC_EVT_AUTH_START, t, 0);
        access_control_handle_event(&ac, AC_EVT_AUTH_FAILURE, t, 0);
        TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);
        t += 100;
    }

    /* The Nth failure crosses the threshold -> ALARM + lockout window opens. */
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, t, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, t, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_FAILURE, t, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_ALARM);
    TEST_ASSERT(access_control_is_locked_out(&ac, t));
    TEST_ASSERT_EQ(access_control_lockout_remaining_ms(&ac, t), AUTH_LOCKOUT_DURATION_MS);

    /* While locked out, further unlock requests are rejected without a
     * state transition and without consuming another attempt. */
    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, t, 0), MCU_ERR_AUTH_LOCKED_OUT);

    /* Acknowledge the alarm (e.g. maintenance action) -> back to LOCKED,
     * but lockout timer itself is independent and still enforced. */
    access_control_handle_event(&ac, AC_EVT_ALARM_ACKNOWLEDGED, t, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);
    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, t, 0), MCU_ERR_AUTH_LOCKED_OUT);

    /* After the lockout window elapses, unlock requests are accepted again. */
    uint32_t after = t + AUTH_LOCKOUT_DURATION_MS + 1;
    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, after, 0), MCU_OK);
}

static void test_successful_auth_resets_failure_counter(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_FAILURE, 0, 0);
    TEST_ASSERT_EQ(ac.failed_auth_attempts, 1);

    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_SUCCESS, 0, 0);
    TEST_ASSERT_EQ(ac.failed_auth_attempts, 0);
}

static void test_tamper_preempts_any_active_state(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, 0, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_AUTHENTICATING);

    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_TAMPER_DETECTED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_ALARM);
}

static void test_actuator_timeout_during_unlocking_goes_to_fault_never_unlocked(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_START, 0, 0);
    access_control_handle_event(&ac, AC_EVT_AUTH_SUCCESS, 0, 0);
    access_control_handle_event(&ac, AC_EVT_ACTUATOR_CMD_SENT, 0, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCKING);

    access_control_handle_event(&ac, AC_EVT_ACTUATOR_TIMEOUT, 0, 0);
    /* Safety requirement: a communication/actuator failure must NEVER
     * result in an implicit UNLOCKED state. */
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_FAULT);
    TEST_ASSERT(access_control_get_state(&ac) != AC_STATE_UNLOCKED);
}

static void test_tick_synthesizes_timeout(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    access_control_handle_event(&ac, AC_EVT_UNLOCK_REQUEST, 0, 0);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCK_REQUESTED);

    access_control_tick(&ac, AC_TIMEOUT_UNLOCK_REQUESTED_MS - 1);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_UNLOCK_REQUESTED); /* not yet */

    access_control_tick(&ac, AC_TIMEOUT_UNLOCK_REQUESTED_MS + 1);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED); /* timed out back to LOCKED */
}

static void test_fault_recovery(void)
{
    event_log_t log; event_log_init(&log);
    access_control_t ac; access_control_init(&ac, &log);
    ac.state = AC_STATE_FAULT;
    TEST_ASSERT_EQ(access_control_handle_event(&ac, AC_EVT_FAULT_CLEARED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&ac), AC_STATE_LOCKED);
}

int main(void)
{
    RUN_TEST(test_full_unlock_lock_cycle);
    RUN_TEST(test_invalid_transition_rejected);
    RUN_TEST(test_auth_failure_returns_to_locked);
    RUN_TEST(test_lockout_after_threshold_and_escalating_backoff);
    RUN_TEST(test_successful_auth_resets_failure_counter);
    RUN_TEST(test_tamper_preempts_any_active_state);
    RUN_TEST(test_actuator_timeout_during_unlocking_goes_to_fault_never_unlocked);
    RUN_TEST(test_tick_synthesizes_timeout);
    RUN_TEST(test_fault_recovery);
    TEST_SUMMARY();
}
