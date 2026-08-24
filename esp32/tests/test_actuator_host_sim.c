#include "test_framework.h"
#include "actuator.h"
#include "actuator_host_sim.h"

static void test_init_rejects_incomplete_ops(void)
{
    actuator_ops_t bad_ops = {0};
    actuator_t act;
    TEST_ASSERT_EQ(actuator_init(&act, &bad_ops, NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(actuator_init(NULL, actuator_host_sim_ops(), NULL), MCU_ERR_INVALID_ARG);
}

static void test_normal_lock_motion_completes_after_travel_polls(void)
{
    actuator_host_sim_t sim;
    actuator_host_sim_init(&sim, ACTUATOR_POSITION_UNLOCKED);
    actuator_t act;
    TEST_ASSERT_EQ(actuator_init(&act, actuator_host_sim_ops(), &sim), MCU_OK);

    TEST_ASSERT_EQ(actuator_drive_lock(&act), MCU_OK);
    TEST_ASSERT_EQ(sim.drive_lock_calls, 1u);

    for (uint32_t i = 0; i < ACTUATOR_SIM_TRAVEL_POLLS - 1; i++) {
        TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_MOVING);
    }
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_LOCKED);
    /* Stays settled once reached. */
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_LOCKED);
}

static void test_normal_unlock_motion_completes(void)
{
    actuator_host_sim_t sim;
    actuator_host_sim_init(&sim, ACTUATOR_POSITION_LOCKED);
    actuator_t act;
    actuator_init(&act, actuator_host_sim_ops(), &sim);

    actuator_drive_unlock(&act);
    for (uint32_t i = 0; i < ACTUATOR_SIM_TRAVEL_POLLS; i++) {
        actuator_get_position(&act);
    }
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_UNLOCKED);
    TEST_ASSERT_EQ(sim.drive_unlock_calls, 1u);
}

static void test_stuck_fault_never_completes(void)
{
    actuator_host_sim_t sim;
    actuator_host_sim_init(&sim, ACTUATOR_POSITION_UNLOCKED);
    actuator_host_sim_set_fault(&sim, ACTUATOR_SIM_FAULT_STUCK);
    actuator_t act;
    actuator_init(&act, actuator_host_sim_ops(), &sim);

    actuator_drive_lock(&act);
    /* Poll far past the number of polls a normal motion would need --
     * a stuck motor must never report completion, which is exactly what
     * exercises the caller's own actuator-timeout logic (lock_sm_tick()). */
    for (int i = 0; i < 50; i++) {
        TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_MOVING);
    }
}

static void test_hard_fault_reports_fault_after_first_poll(void)
{
    actuator_host_sim_t sim;
    actuator_host_sim_init(&sim, ACTUATOR_POSITION_UNLOCKED);
    actuator_host_sim_set_fault(&sim, ACTUATOR_SIM_FAULT_HARD);
    actuator_t act;
    actuator_init(&act, actuator_host_sim_ops(), &sim);

    actuator_drive_lock(&act);
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_FAULT);
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_FAULT); /* stays FAULT */
}

static void test_stop_mid_travel_yields_unknown_position(void)
{
    actuator_host_sim_t sim;
    actuator_host_sim_init(&sim, ACTUATOR_POSITION_UNLOCKED);
    actuator_t act;
    actuator_init(&act, actuator_host_sim_ops(), &sim);

    actuator_drive_lock(&act);
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_MOVING);
    TEST_ASSERT_EQ(actuator_stop(&act), MCU_OK);
    TEST_ASSERT_EQ(sim.stop_calls, 1u);
    TEST_ASSERT_EQ(actuator_get_position(&act), ACTUATOR_POSITION_UNKNOWN);
}

static void test_null_actuator_calls_are_safe(void)
{
    TEST_ASSERT_EQ(actuator_drive_lock(NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(actuator_drive_unlock(NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(actuator_stop(NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(actuator_get_position(NULL), ACTUATOR_POSITION_UNKNOWN);
}

int main(void)
{
    RUN_TEST(test_init_rejects_incomplete_ops);
    RUN_TEST(test_normal_lock_motion_completes_after_travel_polls);
    RUN_TEST(test_normal_unlock_motion_completes);
    RUN_TEST(test_stuck_fault_never_completes);
    RUN_TEST(test_hard_fault_reports_fault_after_first_poll);
    RUN_TEST(test_stop_mid_travel_yields_unknown_position);
    RUN_TEST(test_null_actuator_calls_are_safe);
    TEST_SUMMARY();
}
