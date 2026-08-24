#include "test_framework.h"
#include "door_sensor.h"
#include "door_sensor_host_sim.h"

static void test_init_rejects_null(void)
{
    door_sensor_ops_t bad_ops = {0};
    door_sensor_t sensor;
    TEST_ASSERT_EQ(door_sensor_init(&sensor, &bad_ops, NULL), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(door_sensor_init(NULL, door_sensor_host_sim_ops(), NULL), MCU_ERR_INVALID_ARG);
}

static void test_read_reflects_injected_value(void)
{
    door_sensor_host_sim_t sim;
    door_sensor_host_sim_init(&sim, DOOR_SENSOR_CLOSED);
    door_sensor_t sensor;
    TEST_ASSERT_EQ(door_sensor_init(&sensor, door_sensor_host_sim_ops(), &sim), MCU_OK);

    TEST_ASSERT_EQ(door_sensor_read(&sensor), DOOR_SENSOR_CLOSED);

    door_sensor_host_sim_set(&sim, DOOR_SENSOR_OPEN);
    TEST_ASSERT_EQ(door_sensor_read(&sensor), DOOR_SENSOR_OPEN);

    door_sensor_host_sim_set(&sim, DOOR_SENSOR_FAULT);
    TEST_ASSERT_EQ(door_sensor_read(&sensor), DOOR_SENSOR_FAULT);
}

static void test_null_sensor_read_is_fault_not_crash(void)
{
    TEST_ASSERT_EQ(door_sensor_read(NULL), DOOR_SENSOR_FAULT);

    door_sensor_t sensor = { .ops = NULL, .ctx = NULL };
    TEST_ASSERT_EQ(door_sensor_read(&sensor), DOOR_SENSOR_FAULT);
}

int main(void)
{
    RUN_TEST(test_init_rejects_null);
    RUN_TEST(test_read_reflects_injected_value);
    RUN_TEST(test_null_sensor_read_is_fault_not_crash);
    TEST_SUMMARY();
}
