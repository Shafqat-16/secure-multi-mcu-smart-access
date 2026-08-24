/**
 * @file cloud_mock_transport.h
 * @brief Host/mock cloud_transport_ops_t backend: records every published
 *        message instead of touching a socket, so cloud_client.h and
 *        every layer above it (telemetry batcher, alert manager, OTA
 *        manager) can be exercised by plain host gcc unit tests without a
 *        real MQTT broker or modem.
 */
#ifndef NRF9160_CLOUD_MOCK_TRANSPORT_H
#define NRF9160_CLOUD_MOCK_TRANSPORT_H

#include "cloud_client.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bounded record capacity -- test-harness memory only, not a device budget. */
#define CLOUD_MOCK_MAX_RECORDS 32u

typedef struct cloud_mock_record {
    char    topic[CLOUD_TOPIC_MAX_LEN];
    uint8_t payload[CLOUD_PAYLOAD_MAX_LEN];
    size_t  payload_len;
} cloud_mock_record_t;

typedef struct cloud_mock_transport {
    cloud_mock_record_t records[CLOUD_MOCK_MAX_RECORDS];
    size_t   count;          /* records actually stored, <= CLOUD_MOCK_MAX_RECORDS */
    uint32_t total_publishes;/* including any beyond the recorded cap */
    uint32_t connect_calls;
    bool     fail_connect;   /* inject a connect failure for tests */
    bool     fail_publish;   /* inject a publish failure for tests */
} cloud_mock_transport_t;

void cloud_mock_transport_init(cloud_mock_transport_t *mock);

/** Ops table bound to a cloud_mock_transport_t* passed as ctx. */
extern const cloud_transport_ops_t CLOUD_MOCK_TRANSPORT_OPS;

/** Convenience accessors for tests. */
size_t cloud_mock_transport_count(const cloud_mock_transport_t *mock);
const cloud_mock_record_t *cloud_mock_transport_get(const cloud_mock_transport_t *mock, size_t index);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_CLOUD_MOCK_TRANSPORT_H */
