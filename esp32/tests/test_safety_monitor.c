#include "test_framework.h"
#include "safety_monitor.h"
#include "actuator_host_sim.h"
#include "door_sensor_host_sim.h"

typedef struct fixture {
    event_log_t log;
    lock_sm_t sm;
    actuator_host_sim_t actuator_sim;
    actuator_t actuator;
    door_sensor_host_sim_t door_sim;
    door_sensor_t door;
    safety_monitor_t mon;
} fixture_t;

static void fixture_init(fixture_t *f, actuator_position_t actuator_pos,
                          door_sensor_reading_t door_reading)
{
    event_log_init(&f->log);
    lock_sm_init(&f->sm, &f->log, false);
    actuator_host_sim_init(&f->actuator_sim, actuator_pos);
    actuator_init(&f->actuator, actuator_host_sim_ops(), &f->actuator_sim);
    door_sensor_host_sim_init(&f->door_sim, door_reading);
    door_sensor_init(&f->door, door_sensor_host_sim_ops(), &f->door_sim);
    safety_monitor_init(&f->mon, &f->sm, &f->actuator, &f->door);
}

static void test_init_rejects_null(void)
{
    safety_monitor_t mon;
    lock_sm_t sm;
    event_log_t log; event_log_init(&log);
    lock_sm_init(&sm, &log, false);
    TEST_ASSERT_EQ(safety_monitor_init(NULL, &sm, NULL, NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(safety_monitor_init(&mon, NULL, NULL, NULL), MCU_ERR_INVALID_ARG);
    /* Actuator/door are optional (NULL skips that cross-check). */
    TEST_ASSERT_EQ(safety_monitor_init(&mon, &sm, NULL, NULL), MCU_OK);
}

static void test_door_open_while_locked_forces_fault(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_LOCKED, DOOR_SENSOR_OPEN);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKED);

    safety_monitor_tick(&f.mon, 100);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_FAULT);
}

static void test_door_closed_while_locked_stays_locked(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_LOCKED, DOOR_SENSOR_CLOSED);
    safety_monitor_tick(&f.mon, 100);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKED);
}

static void test_door_sensor_fault_is_not_translated_to_open_or_closed(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_LOCKED, DOOR_SENSOR_FAULT);
    safety_monitor_tick(&f.mon, 100);
    /* A FAULTy sensor must not be able to silently clear or trigger the
     * door-open safety invariant -- stays LOCKED, door position stays
     * whatever it was (UNKNOWN, since no trustworthy reading arrived). */
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKED);
    TEST_ASSERT_EQ(lock_sm_get_door_position(&f.sm), DOOR_STATE_UNKNOWN);
}

static void test_actuator_disagreement_while_locked_forces_jammed(void)
{
    fixture_t f;
    /* lock_sm believes LOCKED, but the actuator's own feedback disagrees. */
    fixture_init(&f, ACTUATOR_POSITION_UNLOCKED, DOOR_SENSOR_CLOSED);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKED);

    safety_monitor_tick(&f.mon, 100);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_JAMMED);
}

static void test_actuator_disagreement_while_unlocked_forces_jammed(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_LOCKED, DOOR_SENSOR_OPEN);
    lock_sm_handle_event(&f.sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&f.sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_UNLOCKED);
    /* actuator_sim still reports LOCKED even though lock_sm was told
     * UNLOCKED -- a genuine disagreement the cross-check must catch. */

    safety_monitor_tick(&f.mon, 100);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_JAMMED);
}

static void test_no_false_disagreement_while_actuator_mid_motion(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_UNLOCKED, DOOR_SENSOR_CLOSED);
    /* Get to UNLOCKED with a confirmed-closed door first, so CMD_LOCK is
     * actually legal (see safety invariant #1 in lock_sm.h). */
    lock_sm_handle_event(&f.sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&f.sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    lock_sm_handle_event(&f.sm, LOCK_EVT_DOOR_CLOSED, 0, 0);

    lock_sm_handle_event(&f.sm, LOCK_EVT_CMD_LOCK, 0, 0);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKING);
    actuator_drive_lock(&f.actuator); /* actuator now MOVING for a few polls */

    /* While LOCKING, a transient MOVING reading must not be treated as a
     * disagreement (the cross-check only applies to settled LOCKED/UNLOCKED). */
    safety_monitor_tick(&f.mon, 100);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKING);
}

static void test_stuck_actuator_eventually_times_out_via_tick(void)
{
    fixture_t f;
    fixture_init(&f, ACTUATOR_POSITION_UNLOCKED, DOOR_SENSOR_CLOSED);
    lock_sm_handle_event(&f.sm, LOCK_EVT_CMD_UNLOCK, 0, 0);
    lock_sm_handle_event(&f.sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, 0, 0);
    lock_sm_handle_event(&f.sm, LOCK_EVT_DOOR_CLOSED, 0, 0);
    actuator_host_sim_set_fault(&f.actuator_sim, ACTUATOR_SIM_FAULT_STUCK);

    lock_sm_handle_event(&f.sm, LOCK_EVT_CMD_LOCK, 1000, 0);
    actuator_drive_lock(&f.actuator);
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_LOCKING);

    /* Tick repeatedly with time advancing past the actuator dwell
     * timeout -- safety_monitor_tick() must surface this as FAULT via
     * lock_sm_tick() without ever blocking or looping internally. */
    uint32_t t = 1000;
    for (int i = 0; i < 10 && lock_sm_get_state(&f.sm) == LOCK_STATE_LOCKING; i++) {
        t += LOCK_ACTUATOR_TIMEOUT_MS / 4u;
        safety_monitor_tick(&f.mon, t);
    }
    TEST_ASSERT_EQ(lock_sm_get_state(&f.sm), LOCK_STATE_FAULT);
}

static void test_tick_with_null_actuator_and_door_only_runs_lock_sm_tick(void)
{
    event_log_t log; event_log_init(&log);
    lock_sm_t sm; lock_sm_init(&sm, &log, false);
    safety_monitor_t mon;
    safety_monitor_init(&mon, &sm, NULL, NULL);

    lock_sm_handle_event(&sm, LOCK_EVT_CMD_UNLOCK, 1000, 0);
    safety_monitor_tick(&mon, 1000 + LOCK_ACTUATOR_TIMEOUT_MS + 1);
    TEST_ASSERT_EQ(lock_sm_get_state(&sm), LOCK_STATE_FAULT);
}

int main(void)
{
    RUN_TEST(test_init_rejects_null);
    RUN_TEST(test_door_open_while_locked_forces_fault);
    RUN_TEST(test_door_closed_while_locked_stays_locked);
    RUN_TEST(test_door_sensor_fault_is_not_translated_to_open_or_closed);
    RUN_TEST(test_actuator_disagreement_while_locked_forces_jammed);
    RUN_TEST(test_actuator_disagreement_while_unlocked_forces_jammed);
    RUN_TEST(test_no_false_disagreement_while_actuator_mid_motion);
    RUN_TEST(test_stuck_actuator_eventually_times_out_via_tick);
    RUN_TEST(test_tick_with_null_actuator_and_door_only_runs_lock_sm_tick);
    TEST_SUMMARY();
}
