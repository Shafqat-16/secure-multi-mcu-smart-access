#include "test_framework.h"
#include "lock_sm.h"

/* ------------------------------------------------------------------------
 * Happy path
 * ------------------------------------------------------------------------ */
static void test_full_unlock_lock_cycle(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    uint32_t t = 1000;

    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);

    /* Door starts closed for this scenario. */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, t, 0), MCU_OK);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, t, 42), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);
    TEST_ASSERT_EQ(lock_sm_get_pending_request_id(&sm), 42u);

    /* Door opens then closes again (someone walked through). */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_OPENED, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED); /* informational only */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, t += 10, 0), MCU_OK);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, t += 10, 43), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKING);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED, t += 10, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
    TEST_ASSERT_EQ(lock_sm_get_pending_request_id(&sm), 43u);
}

/* ------------------------------------------------------------------------
 * Safety invariant #1: can't lock a door that isn't confirmed closed.
 * ------------------------------------------------------------------------ */
static void test_lock_command_blocked_when_door_open(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    uint32_t t = 0;

    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, t, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, t, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);

    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_OPENED, t, 0);
    TEST_ASSERT_EQ(lock_sm_get_door_position(&sm), DOOR_STATE_OPEN);

    size_t before = event_log_count(&log);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, t, 99), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
    TEST_ASSERT_EQ(lock_sm_get_last_reason(&sm), LOCK_REASON_DOOR_OPEN);
    TEST_ASSERT(event_log_count(&log) > before); /* EVENT_LOCK_DENIED recorded */

    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, (uint8_t)EVENT_LOCK_DENIED);
}

static void test_lock_command_blocked_when_door_never_reported(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    uint32_t t = 0;

    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, t, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, t, 0);
    TEST_ASSERT_EQ(lock_sm_get_door_position(&sm), DOOR_STATE_UNKNOWN);

    /* Fail-safe: DOOR_STATE_UNKNOWN must be treated the same as OPEN --
     * "not known to be open" is not proof the door is closed. */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, t, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
}

static void test_lock_command_allowed_when_door_confirmed_closed(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    uint32_t t = 0;

    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, t, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, t, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, t, 0);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, t, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKING);
}

/* ------------------------------------------------------------------------
 * Safety invariant #2: door opening unexpectedly while LOCKED.
 * ------------------------------------------------------------------------ */
static void test_unexpected_door_open_while_locked_forces_fault(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_OPENED, 500, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
    TEST_ASSERT_EQ(lock_sm_get_last_reason(&sm), LOCK_REASON_UNEXPECTED_DOOR_OPEN);

    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, (uint8_t)EVENT_DOOR_OPEN);
}

static void test_door_open_close_while_unlocked_is_informational_only(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_OPENED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);
}

static void test_door_position_dedupe_avoids_log_spam(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);

    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, 0, 0); /* no-op: already CLOSED-equivalent? no, starts UNKNOWN */
    size_t count_after_first = event_log_count(&log);
    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, 0, 0); /* repeat, same reading */
    TEST_ASSERT_EQ(event_log_count(&log), count_after_first); /* no duplicate entry */
}

/* ------------------------------------------------------------------------
 * Actuator failure paths -- must never resolve to UNLOCKED implicitly.
 * ------------------------------------------------------------------------ */
static void test_actuator_timeout_during_unlocking_goes_to_fault(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 7);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_TIMEOUT, 100, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
    TEST_ASSERT(lock_sm_get_state(&sm) != LOCK_STATE_UNLOCKED);
}

static void test_actuator_timeout_during_locking_goes_to_fault(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKING);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_TIMEOUT, 100, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

static void test_actuator_hard_fault_during_motion_goes_to_fault(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_FAULT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

/* ------------------------------------------------------------------------
 * Sensor disagreement -> JAMMED.
 * ------------------------------------------------------------------------ */
static void test_sensor_disagreement_while_locked_goes_to_jammed(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_SENSOR_DISAGREEMENT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
}

static void test_sensor_disagreement_while_unlocked_goes_to_jammed(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_SENSOR_DISAGREEMENT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
}

/* ------------------------------------------------------------------------
 * Safety invariant #3: comms timeout must NEVER cause an implicit unlock.
 * ------------------------------------------------------------------------ */
static void test_comm_timeout_while_locked_stays_locked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

static void test_comm_timeout_while_unlocked_forces_fault_never_stays_unlocked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT(lock_sm_get_state(&sm) != LOCK_STATE_UNLOCKED);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

static void test_comm_timeout_while_unlocking_forces_fault(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT(lock_sm_get_state(&sm) != LOCK_STATE_UNLOCKED);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

static void test_comm_timeout_while_locking_stays_locking(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_DOOR_CLOSED, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_LOCK, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKING);

    /* Already converging towards the safe state -- comm loss mid-LOCKING
     * changes nothing; the actuator keeps running and its own timeout
     * (lock_sm_tick) is what would eventually catch a real failure. */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKING);
}

static void test_comm_timeout_while_jammed_or_fault_is_a_safe_noop(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_SENSOR_DISAGREEMENT, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);

    event_log_t log2; event_log_init(&log2);
    lock_sm_t sm2; lock_sm_init(&sm2, &log2, false);
    lock_sm_handle_event(&sm2, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm2, LOCK_EVT_ACTUATOR_TIMEOUT, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm2), LOCK_STATE_FAULT);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm2, LOCK_EVT_COMM_TIMEOUT, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm2), LOCK_STATE_FAULT);
}

/* ------------------------------------------------------------------------
 * Invalid / malformed commands: reject, never crash, never change state.
 * ------------------------------------------------------------------------ */
static void test_invalid_command_rejected_without_state_change(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    size_t before = event_log_count(&log);

    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_INVALID_COMMAND, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
    TEST_ASSERT(event_log_count(&log) > before);

    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, (uint8_t)EVENT_MALFORMED_PACKET);
}

static void test_illegal_transition_rejected_with_error_and_no_state_change(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    /* Can't confirm "locked" out of thin air while already LOCKED. */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED, 0, 0),
                   MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

static void test_out_of_range_event_rejected(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, (lock_event_t)0xFF, 0, 0), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

/* ------------------------------------------------------------------------
 * Actuator dwell-timeout tick.
 * ------------------------------------------------------------------------ */
static void test_tick_synthesizes_actuator_timeout(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 1000, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING);

    lock_sm_tick(&sm, 1000 + LOCK_ACTUATOR_TIMEOUT_MS - 1);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING); /* not yet */

    lock_sm_tick(&sm, 1000 + LOCK_ACTUATOR_TIMEOUT_MS + 1);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

static void test_tick_is_a_noop_in_settled_states(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_tick(&sm, 1000000);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

/* ------------------------------------------------------------------------
 * Recovery paths.
 * ------------------------------------------------------------------------ */
static void test_jam_cleared_returns_to_locked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_SENSOR_DISAGREEMENT, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_JAM_CLEARED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

static void test_jam_can_be_escaped_via_unlock_command(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_SENSOR_DISAGREEMENT, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_JAMMED);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKING);
}

static void test_fault_cleared_returns_to_locked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&sm, LOCK_EVT_ACTUATOR_TIMEOUT, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_FAULT_CLEARED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

/* ------------------------------------------------------------------------
 * Safety invariant #5: watchdog-reset boot verification.
 * ------------------------------------------------------------------------ */
static void test_cold_boot_assumes_locked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
    TEST_ASSERT_EQ(event_log_count(&log), 0u);
}

static void test_watchdog_reset_boots_untrusted_and_logs(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, true);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
    TEST_ASSERT_EQ(event_log_count(&log), 1u);

    event_record_t rec;
    TEST_ASSERT(event_log_latest(&log, &rec));
    TEST_ASSERT_EQ(rec.type, (uint8_t)EVENT_WATCHDOG_RESET);

    /* Must NOT trust LOCKED until sensors corroborate it -- a plain
     * command cannot bypass this. */
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 0, 0), MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

static void test_watchdog_reset_boot_confirm_locked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, true);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_BOOT_CONFIRM_LOCKED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_LOCKED);
}

static void test_watchdog_reset_boot_confirm_unlocked(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, true);
    TEST_ASSERT_EQ(lock_sm_handle_event(&sm, LOCK_EVT_BOOT_CONFIRM_UNLOCKED, 0, 0), MCU_OK);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_UNLOCKED);
}

/* ------------------------------------------------------------------------
 * Debug helpers.
 * ------------------------------------------------------------------------ */
static void test_state_name_helpers_cover_every_state(void)
{
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_LOCKED), "LOCKED") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_UNLOCKING), "UNLOCKING") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_UNLOCKED), "UNLOCKED") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_LOCKING), "LOCKING") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_JAMMED), "JAMMED") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name(LOCK_STATE_FAULT), "FAULT") == 0);
    TEST_ASSERT(strcmp(lock_sm_state_name((lock_state_t)0xFF), "UNKNOWN") == 0);

    TEST_ASSERT(strcmp(lock_sm_door_state_name(DOOR_STATE_UNKNOWN), "UNKNOWN") == 0);
    TEST_ASSERT(strcmp(lock_sm_door_state_name(DOOR_STATE_CLOSED), "CLOSED") == 0);
    TEST_ASSERT(strcmp(lock_sm_door_state_name(DOOR_STATE_OPEN), "OPEN") == 0);
}

int main(void)
{
    RUN_TEST(test_full_unlock_lock_cycle);
    RUN_TEST(test_lock_command_blocked_when_door_open);
    RUN_TEST(test_lock_command_blocked_when_door_never_reported);
    RUN_TEST(test_lock_command_allowed_when_door_confirmed_closed);
    RUN_TEST(test_unexpected_door_open_while_locked_forces_fault);
    RUN_TEST(test_door_open_close_while_unlocked_is_informational_only);
    RUN_TEST(test_door_position_dedupe_avoids_log_spam);
    RUN_TEST(test_actuator_timeout_during_unlocking_goes_to_fault);
    RUN_TEST(test_actuator_timeout_during_locking_goes_to_fault);
    RUN_TEST(test_actuator_hard_fault_during_motion_goes_to_fault);
    RUN_TEST(test_sensor_disagreement_while_locked_goes_to_jammed);
    RUN_TEST(test_sensor_disagreement_while_unlocked_goes_to_jammed);
    RUN_TEST(test_comm_timeout_while_locked_stays_locked);
    RUN_TEST(test_comm_timeout_while_unlocked_forces_fault_never_stays_unlocked);
    RUN_TEST(test_comm_timeout_while_unlocking_forces_fault);
    RUN_TEST(test_comm_timeout_while_locking_stays_locking);
    RUN_TEST(test_comm_timeout_while_jammed_or_fault_is_a_safe_noop);
    RUN_TEST(test_invalid_command_rejected_without_state_change);
    RUN_TEST(test_illegal_transition_rejected_with_error_and_no_state_change);
    RUN_TEST(test_out_of_range_event_rejected);
    RUN_TEST(test_tick_synthesizes_actuator_timeout);
    RUN_TEST(test_tick_is_a_noop_in_settled_states);
    RUN_TEST(test_jam_cleared_returns_to_locked);
    RUN_TEST(test_jam_can_be_escaped_via_unlock_command);
    RUN_TEST(test_fault_cleared_returns_to_locked);
    RUN_TEST(test_cold_boot_assumes_locked);
    RUN_TEST(test_watchdog_reset_boots_untrusted_and_logs);
    RUN_TEST(test_watchdog_reset_boot_confirm_locked);
    RUN_TEST(test_watchdog_reset_boot_confirm_unlocked);
    RUN_TEST(test_state_name_helpers_cover_every_state);
    TEST_SUMMARY();
}
