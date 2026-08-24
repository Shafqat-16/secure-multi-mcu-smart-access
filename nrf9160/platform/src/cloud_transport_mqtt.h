/**
 * @file cloud_transport_mqtt.h
 * @brief On-target cloud_transport_ops_t backend using Zephyr's MQTT
 *        client library (<zephyr/net/mqtt.h>) over the nRF9160's
 *        modem-offloaded TLS socket.
 *
 * This is the real counterpart to nrf9160/cloud/cloud_mock_transport.h
 * used by the host test suite: same cloud_transport_ops_t shape, real
 * network I/O behind it. NOT exercised by `west build` in this
 * deliverable (see nrf9160/README.md) -- provided to show the intended,
 * SDK-idiomatic wiring for a reviewer.
 */
#ifndef NRF9160_PLATFORM_CLOUD_TRANSPORT_MQTT_H
#define NRF9160_PLATFORM_CLOUD_TRANSPORT_MQTT_H

#include "cloud_client.h"
#include <zephyr/net/mqtt.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Fixed, statically-allocated MQTT client context -- no heap allocation,
 *  consistent with the rest of this project's coding standard. Buffer
 *  sizes are generous relative to CLOUD_PAYLOAD_MAX_LEN. */
typedef struct cloud_transport_mqtt_ctx {
    struct mqtt_client client;
    uint8_t rx_buf[512];
    uint8_t tx_buf[512];
    struct sockaddr_storage broker_addr;
    bool connected;
} cloud_transport_mqtt_ctx_t;

/**
 * @brief Resolve the broker, populate the mqtt_client, but do not yet
 *        connect (that happens in the ops->connect() call, driven by
 *        cloud_client_connect()).
 *
 * @param broker_host  From nrf9160/cloud/cloud_config.example.json's
 *                      "broker_host" field, resolved via a real deployment
 *                      config source (env var / secrets partition), never
 *                      a hardcoded literal in production firmware.
 */
mcu_status_t cloud_transport_mqtt_init(cloud_transport_mqtt_ctx_t *ctx,
                                        const char *broker_host, uint16_t broker_port,
                                        const char *client_id);

/** Ops table bound to a cloud_transport_mqtt_ctx_t* passed as ctx. */
extern const cloud_transport_ops_t CLOUD_TRANSPORT_MQTT_OPS;

/** Must be pumped periodically (CloudTask) to drive mqtt_live()/mqtt_input(). */
void cloud_transport_mqtt_process(cloud_transport_mqtt_ctx_t *ctx);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_PLATFORM_CLOUD_TRANSPORT_MQTT_H */
