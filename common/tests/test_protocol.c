#include "test_framework.h"
#include "mcu_protocol.h"
#include <string.h>

static void test_encode_decode_roundtrip_unauthenticated(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_HEARTBEAT;
    frame.header.flags = 0;
    frame.header.sequence = 42;
    frame.header.payload_len = 4;
    memcpy(frame.payload, "PING", 4);

    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN];
    size_t wire_len = 0;
    TEST_ASSERT_EQ(mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &wire_len), MCU_OK);
    TEST_ASSERT_EQ(wire_len, (size_t)MCU_PROTO_HEADER_LEN + 4u);

    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, wire_len, NULL, 0, &decoded), MCU_OK);
    TEST_ASSERT_EQ(decoded.header.msg_type, MSG_HEARTBEAT);
    TEST_ASSERT_EQ(decoded.header.sequence, 42);
    TEST_ASSERT_EQ(decoded.header.payload_len, 4);
    TEST_ASSERT(memcmp(decoded.payload, "PING", 4) == 0);
}

static void test_encode_decode_roundtrip_authenticated(void)
{
    const uint8_t key[] = "test-session-key-32-bytes-long!";
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_UNLOCK_COMMAND;
    frame.header.flags = MCU_FLAG_AUTHENTICATED;
    frame.header.sequence = 7;
    frame.header.payload_len = 5;
    memcpy(frame.payload, "AUTH!", 5);

    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN];
    size_t wire_len = 0;
    TEST_ASSERT_EQ(mcu_frame_encode(&frame, key, sizeof(key) - 1, wire, sizeof(wire), &wire_len), MCU_OK);
    TEST_ASSERT_EQ(wire_len, (size_t)MCU_PROTO_HEADER_LEN + 5u + MCU_PROTO_AUTH_TAG_LEN);

    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, wire_len, key, sizeof(key) - 1, &decoded), MCU_OK);
    TEST_ASSERT(memcmp(decoded.payload, "AUTH!", 5) == 0);
}

static void test_decode_rejects_bad_sync(void)
{
    uint8_t wire[MCU_PROTO_HEADER_LEN] = {0};
    wire[0] = 0x00; wire[1] = 0x00;
    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, sizeof(wire), NULL, 0, &decoded), MCU_ERR_BAD_SYNC);
}

static void test_decode_rejects_bad_version(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = 99;
    frame.header.msg_type = MSG_HELLO;
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    /* Encode manually bypassing version validation (encode doesn't check version value). */
    mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len);
    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, len, NULL, 0, &decoded), MCU_ERR_BAD_VERSION);
}

static void test_decode_rejects_corrupted_header(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_HELLO;
    frame.header.payload_len = 0;
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len);

    wire[3] ^= 0xFF; /* corrupt msg_type after CRC was computed -> CRC mismatch */
    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, len, NULL, 0, &decoded), MCU_ERR_CRC_MISMATCH);
}

static void test_decode_rejects_wrong_auth_key(void)
{
    const uint8_t key[] = "correct-key";
    const uint8_t wrong_key[] = "wrong-key!!";
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_LOCK_COMMAND;
    frame.header.flags = MCU_FLAG_AUTHENTICATED;
    frame.header.payload_len = 0;

    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    mcu_frame_encode(&frame, key, sizeof(key) - 1, wire, sizeof(wire), &len);

    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, len, wrong_key, sizeof(wrong_key) - 1, &decoded),
                   MCU_ERR_AUTH_TAG_MISMATCH);
}

static void test_decode_rejects_unknown_msg_type(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = 0x7F; /* not a defined message type */
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len);
    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, len, NULL, 0, &decoded), MCU_ERR_UNKNOWN_MSG_TYPE);
}

static void test_decode_rejects_truncated_frame(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_HELLO;
    frame.header.payload_len = 6;
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len);

    mcu_frame_t decoded;
    TEST_ASSERT_EQ(mcu_frame_decode(wire, len - 2, NULL, 0, &decoded), MCU_ERR_BUFFER_TOO_SMALL);
}

static void test_encode_rejects_oversized_payload(void)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_EVENT;
    frame.header.payload_len = MCU_PROTO_MAX_PAYLOAD_LEN + 1; /* invalid, but payload_len is uint8_t
                                                                  capped at 255; force via direct set */
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t len;
    if (frame.header.payload_len > MCU_PROTO_MAX_PAYLOAD_LEN) {
        TEST_ASSERT_EQ(mcu_frame_encode(&frame, NULL, 0, wire, sizeof(wire), &len), MCU_ERR_INVALID_ARG);
    }
}

int main(void)
{
    RUN_TEST(test_encode_decode_roundtrip_unauthenticated);
    RUN_TEST(test_encode_decode_roundtrip_authenticated);
    RUN_TEST(test_decode_rejects_bad_sync);
    RUN_TEST(test_decode_rejects_bad_version);
    RUN_TEST(test_decode_rejects_corrupted_header);
    RUN_TEST(test_decode_rejects_wrong_auth_key);
    RUN_TEST(test_decode_rejects_unknown_msg_type);
    RUN_TEST(test_decode_rejects_truncated_frame);
    RUN_TEST(test_encode_rejects_oversized_payload);
    TEST_SUMMARY();
}
