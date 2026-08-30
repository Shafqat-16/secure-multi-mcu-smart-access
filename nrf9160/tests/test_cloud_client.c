#include "test_framework.h"
#include "cloud_client.h"
#include "cloud_mock_transport.h"
#include "event_log.h"
#include <string.h>

static void test_build_heartbeat(void)
{
    msg_heartbeat_t hb = { .uptime_seconds = 3600, .free_resource_percent = 72 };
    char buf[CLOUD_PAYLOAD_MAX_LEN];
    int n = cloud_build_heartbeat(buf, sizeof(buf), "dev-1", &hb, 1700000000u);
    TEST_ASSERT(n > 0);
    TEST_ASSERT(strstr(buf, "\"type\":\"heartbeat\"") != NULL);
    TEST_ASSERT(strstr(buf, "\"device_id\":\"dev-1\"") != NULL);
    TEST_ASSERT(strstr(buf, "\"uptime_s\":3600") != NULL);
    TEST_ASSERT(strstr(buf, "\"free_pct\":72") != NULL);
    TEST_ASSERT(strstr(buf, "\"epoch\":1700000000") != NULL);
}

static void test_build_security_event(void)
{
    msg_alert_t alert = { .event_type = EVENT_TAMPER, .priority = (uint8_t)PRIORITY_HIGH, .timestamp = 55 };
    char buf[CLOUD_PAYLOAD_MAX_LEN];
    int n = cloud_build_security_event(buf, sizeof(buf), "dev-1", &alert);
    TEST_ASSERT(n > 0);
    TEST_ASSERT(strstr(buf, "\"type\":\"security_event\"") != NULL);
    TEST_ASSERT(strstr(buf, "\"priority\":2") != NULL);
}

static void test_build_telemetry_batch(void)
{
    msg_telemetry_t batch;
    batch.count = 2;
    batch.samples[0] = (telemetry_sample_t){ .timestamp = 1, .sample_type = 3, .value = -5 };
    batch.samples[1] = (telemetry_sample_t){ .timestamp = 2, .sample_type = 4, .value = 100 };

    char buf[CLOUD_PAYLOAD_MAX_LEN];
    int n = cloud_build_telemetry_batch(buf, sizeof(buf), "dev-1", &batch);
    TEST_ASSERT(n > 0);
    TEST_ASSERT(strstr(buf, "\"count\":2") != NULL);
    TEST_ASSERT(strstr(buf, "\"value\":-5") != NULL);
    TEST_ASSERT(strstr(buf, "\"value\":100") != NULL);
}

static void test_build_rejects_oversized_batch_count(void)
{
    msg_telemetry_t batch;
    batch.count = MCU_TELEMETRY_MAX_SAMPLES + 1; /* corrupt/invalid input */
    char buf[CLOUD_PAYLOAD_MAX_LEN];
    TEST_ASSERT_EQ(cloud_build_telemetry_batch(buf, sizeof(buf), "dev-1", &batch), MCU_ERR_INVALID_ARG);
}

static void test_build_truncation_detected(void)
{
    msg_heartbeat_t hb = { .uptime_seconds = 1, .free_resource_percent = 1 };
    char tiny[8];
    int rc = cloud_build_heartbeat(tiny, sizeof(tiny), "dev-1", &hb, 0);
    TEST_ASSERT_EQ(rc, MCU_ERR_BUFFER_TOO_SMALL);
}

static void test_mock_transport_records_publish(void)
{
    cloud_mock_transport_t mock; cloud_mock_transport_init(&mock);
    cloud_client_t client;
    cloud_client_init(&client, &CLOUD_MOCK_TRANSPORT_OPS, &mock, "dev-1", "site/gw");

    TEST_ASSERT_EQ(cloud_client_connect(&client), MCU_OK);
    TEST_ASSERT(client.connected);
    TEST_ASSERT_EQ(mock.connect_calls, 1u);

    msg_heartbeat_t hb = { .uptime_seconds = 10, .free_resource_percent = 50 };
    TEST_ASSERT_EQ(cloud_client_publish_heartbeat(&client, &hb, 123), MCU_OK);

    TEST_ASSERT_EQ(cloud_mock_transport_count(&mock), 1u);
    const cloud_mock_record_t *rec = cloud_mock_transport_get(&mock, 0);
    TEST_ASSERT(rec != NULL);
    TEST_ASSERT_EQ(strcmp(rec->topic, "site/gw/heartbeat"), 0);
    TEST_ASSERT(strstr((const char *)rec->payload, "\"type\":\"heartbeat\"") != NULL);
}

static void test_mock_transport_topic_routing_per_message_type(void)
{
    cloud_mock_transport_t mock; cloud_mock_transport_init(&mock);
    cloud_client_t client;
    cloud_client_init(&client, &CLOUD_MOCK_TRANSPORT_OPS, &mock, "dev-1", "prefix");

    msg_alert_t alert = { .event_type = EVENT_TAMPER, .priority = (uint8_t)PRIORITY_HIGH, .timestamp = 1 };
    msg_event_t evt = { .event_type = EVENT_UNLOCK_SUCCESS, .timestamp = 2, .metadata = 0 };
    msg_device_status_t status = { .battery_percent = 90, .lock_state = 0, .door_state = 0, .fault_flags = 0, .uptime_seconds = 5 };
    msg_firmware_info_t fw = { .major = 1, .minor = 0, .patch = 0, .build_id = 1 };
    msg_configuration_t cfg = { .key = CFG_HEARTBEAT_PERIOD_MS, .value = 5000 };

    cloud_client_publish_security_event(&client, &alert);
    cloud_client_publish_access_event(&client, &evt);
    cloud_client_publish_device_info(&client, &status);
    cloud_client_publish_firmware_info(&client, &fw);
    cloud_client_publish_configuration_ack(&client, &cfg, MCU_OK);

    TEST_ASSERT_EQ(cloud_mock_transport_count(&mock), 5u);
    TEST_ASSERT_EQ(strcmp(cloud_mock_transport_get(&mock, 0)->topic, "prefix/event/security"), 0);
    TEST_ASSERT_EQ(strcmp(cloud_mock_transport_get(&mock, 1)->topic, "prefix/event/access"), 0);
    TEST_ASSERT_EQ(strcmp(cloud_mock_transport_get(&mock, 2)->topic, "prefix/info/device"), 0);
    TEST_ASSERT_EQ(strcmp(cloud_mock_transport_get(&mock, 3)->topic, "prefix/info/firmware"), 0);
    TEST_ASSERT_EQ(strcmp(cloud_mock_transport_get(&mock, 4)->topic, "prefix/config/ack"), 0);
}

static void test_connect_failure_propagates(void)
{
    cloud_mock_transport_t mock; cloud_mock_transport_init(&mock);
    mock.fail_connect = true;
    cloud_client_t client;
    cloud_client_init(&client, &CLOUD_MOCK_TRANSPORT_OPS, &mock, "dev-1", "site");

    TEST_ASSERT_EQ(cloud_client_connect(&client), MCU_ERR_HARDWARE_FAULT);
    TEST_ASSERT(!client.connected);
}

int main(void)
{
    RUN_TEST(test_build_heartbeat);
    RUN_TEST(test_build_security_event);
    RUN_TEST(test_build_telemetry_batch);
    RUN_TEST(test_build_rejects_oversized_batch_count);
    RUN_TEST(test_build_truncation_detected);
    RUN_TEST(test_mock_transport_records_publish);
    RUN_TEST(test_mock_transport_topic_routing_per_message_type);
    RUN_TEST(test_connect_failure_propagates);
    TEST_SUMMARY();
}
