#include "test_framework.h"
#include "uart_framer.h"
#include "mcu_protocol.h"
#include <string.h>

static size_t build_frame(uint8_t *out, uint16_t seq, uint8_t payload_byte)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_HEARTBEAT;
    frame.header.sequence = seq;
    frame.header.payload_len = 1;
    frame.payload[0] = payload_byte;
    size_t len;
    mcu_frame_encode(&frame, NULL, 0, out, MCU_PROTO_MAX_FRAME_LEN, &len);
    return len;
}

static void test_extracts_single_frame(void)
{
    uint8_t storage[256];
    ring_buffer_t rx;
    ring_buffer_init(&rx, storage, sizeof(storage));
    uart_framer_t framer;
    uart_framer_init(&framer, &rx);

    uint8_t frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t frame_len = build_frame(frame, 1, 0xAB);
    ring_buffer_push(&rx, frame, frame_len);

    uint8_t out[MCU_PROTO_MAX_FRAME_LEN]; size_t out_len;
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_FRAME_READY);
    TEST_ASSERT_EQ(out_len, frame_len);
    TEST_ASSERT(memcmp(out, frame, frame_len) == 0);
    TEST_ASSERT(ring_buffer_is_empty(&rx));
}

static void test_partial_frame_waits_for_more_data(void)
{
    uint8_t storage[256];
    ring_buffer_t rx;
    ring_buffer_init(&rx, storage, sizeof(storage));
    uart_framer_t framer;
    uart_framer_init(&framer, &rx);

    uint8_t frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t frame_len = build_frame(frame, 1, 0xAB);
    ring_buffer_push(&rx, frame, frame_len - 2); /* withhold the last 2 bytes */

    uint8_t out[MCU_PROTO_MAX_FRAME_LEN]; size_t out_len;
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_NEED_MORE_DATA);

    ring_buffer_push(&rx, frame + frame_len - 2, 2); /* deliver the rest */
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_FRAME_READY);
    TEST_ASSERT_EQ(out_len, frame_len);
}

static void test_garbage_prefix_is_skipped(void)
{
    uint8_t storage[256];
    ring_buffer_t rx;
    ring_buffer_init(&rx, storage, sizeof(storage));
    uart_framer_t framer;
    uart_framer_init(&framer, &rx);

    uint8_t garbage[] = { 0x00, 0xFF, 0x5A, 0x00, 0x11 }; /* includes a false SYNC0 at index 2 */
    ring_buffer_push(&rx, garbage, sizeof(garbage));
    uint8_t frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t frame_len = build_frame(frame, 9, 0x42);
    ring_buffer_push(&rx, frame, frame_len);

    uint8_t out[MCU_PROTO_MAX_FRAME_LEN]; size_t out_len;
    uart_framer_result_t rc;
    int guard = 0;
    do {
        rc = uart_framer_poll(&framer, out, sizeof(out), &out_len);
        guard++;
    } while (rc == UART_FRAMER_RESYNCED && guard < 32);

    TEST_ASSERT_EQ(rc, UART_FRAMER_FRAME_READY);
    TEST_ASSERT_EQ(out_len, frame_len);
    TEST_ASSERT(memcmp(out, frame, frame_len) == 0);
}

static void test_two_back_to_back_frames(void)
{
    uint8_t storage[256];
    ring_buffer_t rx;
    ring_buffer_init(&rx, storage, sizeof(storage));
    uart_framer_t framer;
    uart_framer_init(&framer, &rx);

    uint8_t f1[MCU_PROTO_MAX_FRAME_LEN], f2[MCU_PROTO_MAX_FRAME_LEN];
    size_t l1 = build_frame(f1, 1, 0x01);
    size_t l2 = build_frame(f2, 2, 0x02);
    ring_buffer_push(&rx, f1, l1);
    ring_buffer_push(&rx, f2, l2);

    uint8_t out[MCU_PROTO_MAX_FRAME_LEN]; size_t out_len;
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_FRAME_READY);
    TEST_ASSERT_EQ(out[7], 1); /* payload_len byte, sanity */
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_FRAME_READY);
    TEST_ASSERT_EQ(uart_framer_poll(&framer, out, sizeof(out), &out_len), UART_FRAMER_NEED_MORE_DATA);
}

int main(void)
{
    RUN_TEST(test_extracts_single_frame);
    RUN_TEST(test_partial_frame_waits_for_more_data);
    RUN_TEST(test_garbage_prefix_is_skipped);
    RUN_TEST(test_two_back_to_back_frames);
    TEST_SUMMARY();
}
