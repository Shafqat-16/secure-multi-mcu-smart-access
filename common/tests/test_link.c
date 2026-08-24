#include "test_framework.h"
#include "mcu_link.h"
#include <string.h>

typedef struct fake_transport {
    uint8_t last_frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t  last_len;
    int     send_count;
    bool    drop_next; /* simulate packet loss */
} fake_transport_t;

static mcu_status_t fake_send(void *ctx, const uint8_t *data, size_t len)
{
    fake_transport_t *t = (fake_transport_t *)ctx;
    t->send_count++;
    if (t->drop_next) {
        t->drop_next = false;
        return MCU_OK; /* "sent" but never arrives -- simulates loss */
    }
    memcpy(t->last_frame, data, len);
    t->last_len = len;
    return MCU_OK;
}

static void test_reliable_send_success_no_retry(void)
{
    fake_transport_t tx = {0};
    mcu_link_t link;
    mcu_link_init(&link, fake_send, &tx, NULL, 0, 0);

    uint8_t payload[] = { 0xAA };
    TEST_ASSERT_EQ(mcu_link_send_reliable(&link, 1000, MSG_HEARTBEAT, payload, 1), MCU_OK);
    TEST_ASSERT(mcu_link_is_awaiting_ack(&link));

    mcu_link_on_ack(&link, 0);
    TEST_ASSERT(!mcu_link_is_awaiting_ack(&link));
    TEST_ASSERT_EQ(tx.send_count, 1);
}

static void test_second_reliable_send_blocked_until_acked(void)
{
    fake_transport_t tx = {0};
    mcu_link_t link;
    mcu_link_init(&link, fake_send, &tx, NULL, 0, 0);

    uint8_t payload[] = { 1 };
    mcu_link_send_reliable(&link, 0, MSG_HEARTBEAT, payload, 1);
    TEST_ASSERT_EQ(mcu_link_send_reliable(&link, 1, MSG_HEARTBEAT, payload, 1), MCU_ERR_QUEUE_FULL);

    mcu_link_on_ack(&link, 0);
    TEST_ASSERT_EQ(mcu_link_send_reliable(&link, 2, MSG_HEARTBEAT, payload, 1), MCU_OK);
}

static void test_tick_retries_on_timeout(void)
{
    fake_transport_t tx = {0};
    mcu_link_t link;
    mcu_link_init(&link, fake_send, &tx, NULL, 0, 0);

    uint8_t payload[] = { 1 };
    mcu_link_send_reliable(&link, 0, MSG_HEARTBEAT, payload, 1);
    TEST_ASSERT_EQ(tx.send_count, 1);

    /* Not yet timed out. */
    TEST_ASSERT_EQ(mcu_link_tick(&link, MCU_PROTO_ACK_TIMEOUT_MS - 1), MCU_OK);
    TEST_ASSERT_EQ(tx.send_count, 1);

    /* Timed out -> retransmit. */
    TEST_ASSERT_EQ(mcu_link_tick(&link, MCU_PROTO_ACK_TIMEOUT_MS + 1), MCU_OK);
    TEST_ASSERT_EQ(tx.send_count, 2);
}

static void test_retry_exhaustion_reports_link_failure(void)
{
    fake_transport_t tx = {0};
    mcu_link_t link;
    mcu_link_init(&link, fake_send, &tx, NULL, 0, 0);

    uint8_t payload[] = { 1 };
    mcu_link_send_reliable(&link, 0, MSG_HEARTBEAT, payload, 1);

    uint32_t now = 0;
    mcu_status_t rc = MCU_OK;
    for (unsigned i = 0; i < MCU_PROTO_MAX_RETRIES; i++) {
        now += MCU_PROTO_ACK_TIMEOUT_MS + (uint32_t)i * MCU_PROTO_RETRY_BACKOFF_MS + 1;
        rc = mcu_link_tick(&link, now);
    }
    /* One more tick beyond the retry budget must report exhaustion. */
    now += MCU_PROTO_ACK_TIMEOUT_MS + (uint32_t)MCU_PROTO_MAX_RETRIES * MCU_PROTO_RETRY_BACKOFF_MS + 1;
    rc = mcu_link_tick(&link, now);
    TEST_ASSERT_EQ(rc, MCU_ERR_RETRY_EXHAUSTED);
    TEST_ASSERT(!mcu_link_is_awaiting_ack(&link));
}

static void test_receive_rejects_duplicate(void)
{
    fake_transport_t tx = {0};
    mcu_link_t link;
    mcu_link_init(&link, fake_send, &tx, NULL, 0, 0);

    /* Build a frame as if from a peer: reuse encode directly. */
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_HEARTBEAT;
    frame.header.sequence = 5;
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len);

    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_link_receive(&link, wire, len, &decoded), MCU_OK);
    TEST_ASSERT_EQ(mcu_link_receive(&link, wire, len, &decoded), MCU_ERR_SEQUENCE_DUPLICATE);
}

int main(void)
{
    RUN_TEST(test_reliable_send_success_no_retry);
    RUN_TEST(test_second_reliable_send_blocked_until_acked);
    RUN_TEST(test_tick_retries_on_timeout);
    RUN_TEST(test_retry_exhaustion_reports_link_failure);
    RUN_TEST(test_receive_rejects_duplicate);
    TEST_SUMMARY();
}
