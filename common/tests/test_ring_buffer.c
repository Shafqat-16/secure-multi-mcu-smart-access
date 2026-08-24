#include "test_framework.h"
#include "ring_buffer.h"

static void test_basic_push_pop(void)
{
    uint8_t storage[8];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, sizeof(storage));

    TEST_ASSERT(ring_buffer_is_empty(&rb));
    uint8_t in[] = { 1, 2, 3 };
    TEST_ASSERT_EQ(ring_buffer_push(&rb, in, 3), MCU_OK);
    TEST_ASSERT_EQ(ring_buffer_count(&rb), 3u);

    uint8_t out[3] = {0};
    size_t read = 0;
    TEST_ASSERT_EQ(ring_buffer_pop(&rb, out, 3, &read), MCU_OK);
    TEST_ASSERT_EQ(read, 3u);
    TEST_ASSERT_EQ(out[0], 1); TEST_ASSERT_EQ(out[1], 2); TEST_ASSERT_EQ(out[2], 3);
    TEST_ASSERT(ring_buffer_is_empty(&rb));
}

static void test_wraparound(void)
{
    uint8_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, sizeof(storage));

    uint8_t a[] = { 1, 2, 3 };
    TEST_ASSERT_EQ(ring_buffer_push(&rb, a, 3), MCU_OK);
    uint8_t out[2]; size_t read;
    ring_buffer_pop(&rb, out, 2, &read); /* consume 1,2 -> tail advances past wrap point */

    uint8_t b[] = { 4, 5, 6 };
    TEST_ASSERT_EQ(ring_buffer_push(&rb, b, 3), MCU_OK); /* wraps around the backing array */
    TEST_ASSERT_EQ(ring_buffer_count(&rb), 4u);

    uint8_t final_out[4];
    ring_buffer_pop(&rb, final_out, 4, &read);
    TEST_ASSERT_EQ(read, 4u);
    TEST_ASSERT_EQ(final_out[0], 3); TEST_ASSERT_EQ(final_out[1], 4);
    TEST_ASSERT_EQ(final_out[2], 5); TEST_ASSERT_EQ(final_out[3], 6);
}

static void test_overflow_rejected_atomically(void)
{
    uint8_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, sizeof(storage));

    uint8_t a[] = { 1, 2, 3 };
    ring_buffer_push(&rb, a, 3);

    uint8_t too_much[] = { 4, 5 }; /* only 1 byte free */
    TEST_ASSERT_EQ(ring_buffer_push(&rb, too_much, 2), MCU_ERR_BUFFER_OVERFLOW);
    TEST_ASSERT_EQ(ring_buffer_count(&rb), 3u); /* unchanged: no partial write */
}

static void test_peek_does_not_consume(void)
{
    uint8_t storage[4];
    ring_buffer_t rb;
    ring_buffer_init(&rb, storage, sizeof(storage));
    uint8_t a[] = { 9, 8 };
    ring_buffer_push(&rb, a, 2);

    uint8_t peeked[2]; size_t read;
    ring_buffer_peek(&rb, peeked, 2, &read);
    TEST_ASSERT_EQ(read, 2u);
    TEST_ASSERT_EQ(ring_buffer_count(&rb), 2u); /* still there */

    TEST_ASSERT_EQ(ring_buffer_discard(&rb, 1), 1u);
    TEST_ASSERT_EQ(ring_buffer_count(&rb), 1u);
}

int main(void)
{
    RUN_TEST(test_basic_push_pop);
    RUN_TEST(test_wraparound);
    RUN_TEST(test_overflow_rejected_atomically);
    RUN_TEST(test_peek_does_not_consume);
    TEST_SUMMARY();
}
