#include "test_framework.h"
#include "mcu_sequence.h"

static void test_first_packet_accepted(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 0), MCU_SEQ_ACCEPT_NEW);
}

static void test_in_order_accepted(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    mcu_sequence_validate(&t, 10);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 11), MCU_SEQ_ACCEPT_NEW);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 12), MCU_SEQ_ACCEPT_NEW);
}

static void test_duplicate_rejected(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    mcu_sequence_validate(&t, 5);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 5), MCU_SEQ_REJECT_DUPLICATE);
}

static void test_old_packet_rejected(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    mcu_sequence_validate(&t, 100);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 100 - MCU_SEQ_WINDOW_SIZE), MCU_SEQ_REJECT_TOO_OLD);
}

static void test_reordered_within_window_accepted_once(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    mcu_sequence_validate(&t, 20);
    mcu_sequence_validate(&t, 22); /* 21 skipped (in flight, reordered) */
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 21), MCU_SEQ_ACCEPT_NEW);   /* arrives late, still in window */
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 21), MCU_SEQ_REJECT_DUPLICATE); /* replayed */
}

static void test_wraparound_u16(void)
{
    mcu_sequence_tracker_t t;
    mcu_sequence_reset(&t);
    mcu_sequence_validate(&t, 65534);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 65535), MCU_SEQ_ACCEPT_NEW);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 0), MCU_SEQ_ACCEPT_NEW); /* wraps */
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 1), MCU_SEQ_ACCEPT_NEW);
    TEST_ASSERT_EQ(mcu_sequence_validate(&t, 65535), MCU_SEQ_REJECT_DUPLICATE); /* replay after wrap */
}

static void test_generator_wraps(void)
{
    mcu_sequence_generator_t gen;
    mcu_sequence_generator_init(&gen, 65534);
    TEST_ASSERT_EQ(mcu_sequence_generator_next(&gen), 65534);
    TEST_ASSERT_EQ(mcu_sequence_generator_next(&gen), 65535);
    TEST_ASSERT_EQ(mcu_sequence_generator_next(&gen), 0); /* wraps to 0 */
}

int main(void)
{
    RUN_TEST(test_first_packet_accepted);
    RUN_TEST(test_in_order_accepted);
    RUN_TEST(test_duplicate_rejected);
    RUN_TEST(test_old_packet_rejected);
    RUN_TEST(test_reordered_within_window_accepted_once);
    RUN_TEST(test_wraparound_u16);
    RUN_TEST(test_generator_wraps);
    TEST_SUMMARY();
}
