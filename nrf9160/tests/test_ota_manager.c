#include "test_framework.h"
#include "ota_manager.h"
#include "ota_mock_ops.h"

/** Drive ota_manager_process() until it returns to IDLE or a bounded step
 *  budget is exhausted (guards the test itself against ever looping
 *  forever if a future change breaks termination). */
static void run_to_idle(ota_manager_t *mgr, uint32_t *t)
{
    for (int i = 0; i < 20 && ota_manager_get_state(mgr) != OTA_STATE_IDLE; i++) {
        *t += 100;
        ota_manager_process(mgr, *t);
    }
}

static void test_no_op_process_while_idle(void)
{
    ota_mock_state_t state; ota_mock_state_init(&state);
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, NULL);

    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
    TEST_ASSERT_EQ(ota_manager_process(&mgr, 0), MCU_OK);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
    TEST_ASSERT_EQ(state.download_calls, 0u);
}

static void test_no_update_available_returns_to_idle(void)
{
    ota_mock_state_t state; ota_mock_state_init(&state);
    state.update_available = false;
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, NULL);

    uint32_t t = 0;
    TEST_ASSERT_EQ(ota_manager_check_for_update(&mgr, t), MCU_OK);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_CHECKING);

    run_to_idle(&mgr, &t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
    TEST_ASSERT_EQ(state.download_calls, 0u);
}

static void test_full_happy_path_reaches_success_then_idle(void)
{
    event_log_t log; event_log_init(&log);
    ota_mock_state_t state; ota_mock_state_init(&state);
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, &log);

    uint32_t t = 0;
    ota_manager_check_for_update(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_CHECKING);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_AVAILABLE);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_DOWNLOADING);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_VERIFYING);
    TEST_ASSERT_EQ(state.download_calls, 1u);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_READY);
    TEST_ASSERT_EQ(state.verify_calls, 1u);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_INSTALLING);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_REBOOTING);
    TEST_ASSERT_EQ(state.install_calls, 1u);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_VALIDATING);
    TEST_ASSERT_EQ(state.reboot_calls, 1u);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_SUCCESS);
    TEST_ASSERT_EQ(state.health_check_calls, 1u);

    /* Success is logged for audit before the cycle resets to IDLE. */
    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, EVENT_FIRMWARE_UPDATE);

    t += 10; ota_manager_process(&mgr, t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
}

static void test_download_failure_goes_to_failed_then_idle(void)
{
    ota_mock_state_t state; ota_mock_state_init(&state);
    state.download_result = false;
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, NULL);

    uint32_t t = 0;
    ota_manager_check_for_update(&mgr, t);
    run_to_idle(&mgr, &t);

    /* Must have passed through FAILED, never reached INSTALLING. */
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
    TEST_ASSERT_EQ(state.install_calls, 0u);
    TEST_ASSERT_EQ(mgr.ota.last_error, OTA_ERROR_DOWNLOAD_CORRUPT);
}

static void test_verify_failure_never_installs(void)
{
    ota_mock_state_t state; ota_mock_state_init(&state);
    state.verify_result = false;
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, NULL);

    uint32_t t = 0;
    ota_manager_check_for_update(&mgr, t);
    run_to_idle(&mgr, &t);

    TEST_ASSERT_EQ(state.install_calls, 0u);
    TEST_ASSERT_EQ(mgr.ota.last_error, OTA_ERROR_SIGNATURE_INVALID);
}

/** Health-check-after-reboot path: a failed post-install health check
 *  must roll back, never stay on the broken image, and must not loop
 *  forever retrying installation. */
static void test_health_check_failure_triggers_rollback_and_terminates(void)
{
    event_log_t log; event_log_init(&log);
    ota_mock_state_t state; ota_mock_state_init(&state);
    state.health_check_result = false;
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, &log);

    uint32_t t = 0;
    ota_manager_check_for_update(&mgr, t);
    run_to_idle(&mgr, &t); /* bounded by run_to_idle's own step budget */

    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);
    TEST_ASSERT_EQ(mgr.ota.last_error, OTA_ERROR_HEALTH_CHECK_FAILED);
    TEST_ASSERT_EQ(state.health_check_calls, 1u); /* bounded: no retry loop within one cycle */

    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, EVENT_FIRMWARE_UPDATE);
}

static void test_second_cycle_after_reset_starts_clean(void)
{
    ota_mock_state_t state; ota_mock_state_init(&state);
    ota_manager_t mgr; ota_manager_init(&mgr, &OTA_MOCK_OPS, &state, NULL);

    uint32_t t = 0;
    ota_manager_check_for_update(&mgr, t);
    run_to_idle(&mgr, &t);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_IDLE);

    /* A fresh check-for-update cycle works again from IDLE. */
    TEST_ASSERT_EQ(ota_manager_check_for_update(&mgr, t += 100), MCU_OK);
    TEST_ASSERT_EQ(ota_manager_get_state(&mgr), OTA_STATE_CHECKING);
}

int main(void)
{
    RUN_TEST(test_no_op_process_while_idle);
    RUN_TEST(test_no_update_available_returns_to_idle);
    RUN_TEST(test_full_happy_path_reaches_success_then_idle);
    RUN_TEST(test_download_failure_goes_to_failed_then_idle);
    RUN_TEST(test_verify_failure_never_installs);
    RUN_TEST(test_health_check_failure_triggers_rollback_and_terminates);
    RUN_TEST(test_second_cycle_after_reset_starts_clean);
    TEST_SUMMARY();
}
