#include "test_framework.h"
#include "power.h"

static void test_connected_is_always_active(void)
{
    power_policy_t p; power_policy_init(&p, 5000);
    TEST_ASSERT_EQ(power_policy_evaluate(&p, POWER_MODE_SLEEP, 999999, true), POWER_MODE_ACTIVE);
}

static void test_within_fast_window_advertises(void)
{
    power_policy_t p; power_policy_init(&p, 5000);
    TEST_ASSERT_EQ(power_policy_evaluate(&p, POWER_MODE_SLEEP, 4999, false), POWER_MODE_IDLE_ADVERTISING);
}

static void test_past_fast_window_sleeps(void)
{
    power_policy_t p; power_policy_init(&p, 5000);
    TEST_ASSERT_EQ(power_policy_evaluate(&p, POWER_MODE_IDLE_ADVERTISING, 5001, false), POWER_MODE_SLEEP);
}

int main(void)
{
    RUN_TEST(test_connected_is_always_active);
    RUN_TEST(test_within_fast_window_advertises);
    RUN_TEST(test_past_fast_window_sleeps);
    TEST_SUMMARY();
}
