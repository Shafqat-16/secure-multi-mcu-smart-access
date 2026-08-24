#include "test_framework.h"
#include "mcu_messages.h"
#include <string.h>

static void test_device_status_roundtrip(void)
{
    msg_device_status_t in = { .battery_percent = 87, .lock_state = 0, .door_state = 1,
                                .fault_flags = FAULT_LOW_BATTERY, .uptime_seconds = 123456 };
    uint8_t buf[MCU_PROTO_MAX_PAYLOAD_LEN];
    int n = mcu_pack_device_status(&in, buf, sizeof(buf));
    TEST_ASSERT_EQ(n, 8);

    msg_device_status_t out;
    TEST_ASSERT_EQ(mcu_unpack_device_status(buf, (size_t)n, &out), 8);
    TEST_ASSERT_EQ(out.battery_percent, 87);
    TEST_ASSERT_EQ(out.fault_flags, FAULT_LOW_BATTERY);
    TEST_ASSERT_EQ(out.uptime_seconds, 123456u);
}

static void test_auth_request_roundtrip(void)
{
    msg_auth_request_t in;
    in.credential_id = 0xDEADBEEF;
    for (unsigned i = 0; i < SESSION_NONCE_LEN; i++) in.nonce[i] = (uint8_t)(i * 3);

    uint8_t buf[MCU_PROTO_MAX_PAYLOAD_LEN];
    int n = mcu_pack_auth_request(&in, buf, sizeof(buf));
    TEST_ASSERT_EQ(n, 4 + SESSION_NONCE_LEN);

    msg_auth_request_t out;
    mcu_unpack_auth_request(buf, (size_t)n, &out);
    TEST_ASSERT_EQ(out.credential_id, 0xDEADBEEFu);
    TEST_ASSERT(memcmp(in.nonce, out.nonce, SESSION_NONCE_LEN) == 0);
}

static void test_auth_response_roundtrip(void)
{
    msg_auth_response_t in;
    for (unsigned i = 0; i < SESSION_NONCE_LEN; i++) in.nonce_echo[i] = (uint8_t)i;
    for (unsigned i = 0; i < 32; i++) in.proof[i] = (uint8_t)(255 - i);

    uint8_t buf[MCU_PROTO_MAX_PAYLOAD_LEN];
    int n = mcu_pack_auth_response(&in, buf, sizeof(buf));
    TEST_ASSERT_EQ(n, 48);

    msg_auth_response_t out;
    mcu_unpack_auth_response(buf, (size_t)n, &out);
    TEST_ASSERT(memcmp(in.nonce_echo, out.nonce_echo, SESSION_NONCE_LEN) == 0);
    TEST_ASSERT(memcmp(in.proof, out.proof, 32) == 0);
}

static void test_telemetry_roundtrip(void)
{
    msg_telemetry_t in = {0};
    in.count = 2;
    in.samples[0] = (telemetry_sample_t){ .timestamp = 1, .sample_type = 5, .value = -42 };
    in.samples[1] = (telemetry_sample_t){ .timestamp = 2, .sample_type = 6, .value = 100 };

    uint8_t buf[MCU_PROTO_MAX_PAYLOAD_LEN];
    int n = mcu_pack_telemetry(&in, buf, sizeof(buf));
    TEST_ASSERT_EQ(n, 1 + 2 * 9);

    msg_telemetry_t out;
    mcu_unpack_telemetry(buf, (size_t)n, &out);
    TEST_ASSERT_EQ(out.count, 2);
    TEST_ASSERT_EQ(out.samples[0].value, -42);
    TEST_ASSERT_EQ(out.samples[1].timestamp, 2u);
}

static void test_pack_rejects_undersized_buffer(void)
{
    msg_ack_t in = { .acked_seq = 5 };
    uint8_t buf[1];
    TEST_ASSERT_EQ(mcu_pack_ack(&in, buf, sizeof(buf)), MCU_ERR_BUFFER_TOO_SMALL);
}

int main(void)
{
    RUN_TEST(test_device_status_roundtrip);
    RUN_TEST(test_auth_request_roundtrip);
    RUN_TEST(test_auth_response_roundtrip);
    RUN_TEST(test_telemetry_roundtrip);
    RUN_TEST(test_pack_rejects_undersized_buffer);
    TEST_SUMMARY();
}
