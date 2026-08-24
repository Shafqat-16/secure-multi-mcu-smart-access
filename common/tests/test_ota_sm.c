#include "test_framework.h"
#include "ota_sm.h"

static void test_happy_path(void)
{
    ota_context_t ctx; ota_init(&ctx);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_CHECK_START), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_UPDATE_FOUND), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_START), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_COMPLETE), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_VERIFY_OK), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_INSTALL_START), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_INSTALL_COMPLETE), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_REBOOT), MCU_OK);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_HEALTH_CHECK_OK), MCU_OK);
    TEST_ASSERT_EQ(ota_get_state(&ctx), OTA_STATE_SUCCESS);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_RESET), MCU_OK);
    TEST_ASSERT_EQ(ota_get_state(&ctx), OTA_STATE_IDLE);
}

static void test_verification_failure_goes_to_failed_not_installed(void)
{
    ota_context_t ctx; ota_init(&ctx);
    ota_handle_event(&ctx, OTA_EVT_CHECK_START);
    ota_handle_event(&ctx, OTA_EVT_UPDATE_FOUND);
    ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_START);
    ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_COMPLETE);
    ota_handle_event(&ctx, OTA_EVT_VERIFY_FAILED);
    TEST_ASSERT_EQ(ota_get_state(&ctx), OTA_STATE_FAILED);
    TEST_ASSERT_EQ(ctx.last_error, OTA_ERROR_SIGNATURE_INVALID);
    /* Never allowed to reach INSTALLING from FAILED without a fresh check. */
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_INSTALL_START), MCU_ERR_STATE_TRANSITION);
}

static void test_health_check_failure_triggers_rollback(void)
{
    ota_context_t ctx; ota_init(&ctx);
    ota_handle_event(&ctx, OTA_EVT_CHECK_START);
    ota_handle_event(&ctx, OTA_EVT_UPDATE_FOUND);
    ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_START);
    ota_handle_event(&ctx, OTA_EVT_DOWNLOAD_COMPLETE);
    ota_handle_event(&ctx, OTA_EVT_VERIFY_OK);
    ota_handle_event(&ctx, OTA_EVT_INSTALL_START);
    ota_handle_event(&ctx, OTA_EVT_INSTALL_COMPLETE);
    ota_handle_event(&ctx, OTA_EVT_REBOOT);
    ota_handle_event(&ctx, OTA_EVT_HEALTH_CHECK_FAILED);
    TEST_ASSERT_EQ(ota_get_state(&ctx), OTA_STATE_ROLLBACK);
    TEST_ASSERT_EQ(ctx.validation_attempts, 1);
}

static void test_illegal_skip_rejected(void)
{
    ota_context_t ctx; ota_init(&ctx);
    TEST_ASSERT_EQ(ota_handle_event(&ctx, OTA_EVT_INSTALL_START), MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(ota_get_state(&ctx), OTA_STATE_IDLE);
}

int main(void)
{
    RUN_TEST(test_happy_path);
    RUN_TEST(test_verification_failure_goes_to_failed_not_installed);
    RUN_TEST(test_health_check_failure_triggers_rollback);
    RUN_TEST(test_illegal_skip_rejected);
    TEST_SUMMARY();
}
