#define _POSIX_C_SOURCE 200809L /* for strnlen() */
#include "cloud_mock_transport.h"
#include <string.h>

void cloud_mock_transport_init(cloud_mock_transport_t *mock)
{
    memset(mock, 0, sizeof(*mock));
}

static mcu_status_t mock_connect(void *ctx)
{
    cloud_mock_transport_t *mock = (cloud_mock_transport_t *)ctx;
    mock->connect_calls++;
    return mock->fail_connect ? MCU_ERR_HARDWARE_FAULT : MCU_OK;
}

static mcu_status_t mock_publish(void *ctx, const char *topic, const uint8_t *payload, size_t payload_len)
{
    cloud_mock_transport_t *mock = (cloud_mock_transport_t *)ctx;
    mock->total_publishes++;

    if (mock->fail_publish) {
        return MCU_ERR_HARDWARE_FAULT;
    }
    if (payload_len > CLOUD_PAYLOAD_MAX_LEN) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    if (mock->count >= CLOUD_MOCK_MAX_RECORDS) {
        /* Bounded test-harness buffer; oldest records are simply not kept
         * once full since tests only need to inspect the timeline that
         * fits, and total_publishes above still reflects the true count. */
        return MCU_OK;
    }

    cloud_mock_record_t *rec = &mock->records[mock->count];
    size_t topic_len = strnlen(topic, CLOUD_TOPIC_MAX_LEN - 1u);
    memcpy(rec->topic, topic, topic_len);
    rec->topic[topic_len] = '\0';
    memcpy(rec->payload, payload, payload_len);
    rec->payload_len = payload_len;
    mock->count++;

    return MCU_OK;
}

static mcu_status_t mock_subscribe(void *ctx, const char *topic)
{
    (void)ctx;
    (void)topic;
    return MCU_OK;
}

const cloud_transport_ops_t CLOUD_MOCK_TRANSPORT_OPS = {
    .connect = mock_connect,
    .publish = mock_publish,
    .subscribe = mock_subscribe,
};

size_t cloud_mock_transport_count(const cloud_mock_transport_t *mock)
{
    return mock->count;
}

const cloud_mock_record_t *cloud_mock_transport_get(const cloud_mock_transport_t *mock, size_t index)
{
    if (index >= mock->count) {
        return NULL;
    }
    return &mock->records[index];
}
