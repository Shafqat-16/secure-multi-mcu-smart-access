/**
 * @file cloud_client.h
 * @brief Transport-agnostic cloud communication abstraction for the
 *        nRF9160 gateway.
 *
 * The rest of the nRF9160 application (telemetry batcher, alert manager,
 * OTA manager) never talks to a concrete MQTT/HTTPS library directly. It
 * only ever calls cloud_client_publish_*() against this module, which in
 * turn calls through a small ops/vtable (cloud_transport_ops_t) supplied
 * at init time. This keeps every upper layer host-testable (link the mock
 * transport, see cloud_mock_transport.h) and keeps the on-target MQTT
 * stack swappable without touching application logic.
 *
 * ON-TARGET TRANSPORT (not implemented here -- platform/ wires this up):
 *   A real nRF9160 build would implement cloud_transport_ops_t on top of
 *   Zephyr's MQTT helper (<zephyr/net/mqtt.h>) using a TLS-wrapped socket
 *   provided by the nRF Connect SDK's offloaded modem TCP/IP stack (see
 *   <modem/nrf_modem_lib.h>), or alternatively via the nRF Connect SDK's
 *   nRF Cloud (<net/nrf_cloud.h>) or AWS IoT libraries, which layer the
 *   same publish/subscribe shape over device-shadow-style topics. None of
 *   that is implemented in this portable core -- see platform/src/main.c
 *   for where the real ops struct would be constructed and handed to
 *   cloud_client_init().
 *
 * MESSAGE FORMAT: compact JSON.
 *   Chosen (documented rationale) over a second custom binary format
 *   because:
 *     - The wire protocol between the three MCUs (mcu_protocol.h) already
 *       is the bandwidth-critical, tightly-constrained hop (BLE ATT_MTU /
 *       UART); the nRF9160 <-> cloud hop runs over LTE-M/NB-IoT with a far
 *       larger effective MTU, so the extra bytes of JSON are an acceptable
 *       trade for interoperability.
 *     - Every mainstream IoT cloud backend (AWS IoT, Azure IoT Hub, nRF
 *       Cloud, generic MQTT brokers used by tools/ and simulation/)
 *       natively expects JSON payloads/device-shadow documents; emitting
 *       our own binary format would require a bespoke decoder on the
 *       cloud side for no benefit.
 *     - It keeps the payloads human-readable during field debugging
 *       (packet capture, broker web console) without extra tooling.
 *   Builders below hand-format compact JSON with snprintf() into a
 *   caller-owned fixed buffer (no dynamic allocation, bounded, truncation
 *   is detected and reported as MCU_ERR_BUFFER_TOO_SMALL) rather than
 *   pulling in a JSON library, since the message shapes are small, fixed
 *   and fully known at compile time.
 */
#ifndef NRF9160_CLOUD_CLIENT_H
#define NRF9160_CLOUD_CLIENT_H

#include "mcu_types.h"
#include "mcu_messages.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CLOUD_DEVICE_ID_MAX_LEN     32u
#define CLOUD_TOPIC_PREFIX_MAX_LEN  64u
#define CLOUD_TOPIC_MAX_LEN        128u
#define CLOUD_PAYLOAD_MAX_LEN      256u

/* ------------------------------------------------------------------------
 * Transport ops (vtable). A concrete backend (mock, or a real Zephyr MQTT
 * wrapper) implements these three functions and hands a
 * cloud_transport_ops_t + opaque ctx to cloud_client_init().
 * ------------------------------------------------------------------------ */
typedef mcu_status_t (*cloud_connect_fn)(void *ctx);
typedef mcu_status_t (*cloud_publish_fn)(void *ctx, const char *topic,
                                         const uint8_t *payload, size_t payload_len);
typedef mcu_status_t (*cloud_subscribe_fn)(void *ctx, const char *topic);

typedef struct cloud_transport_ops {
    cloud_connect_fn   connect;
    cloud_publish_fn   publish;
    cloud_subscribe_fn subscribe; /* may be NULL if the backend never subscribes */
} cloud_transport_ops_t;

typedef struct cloud_client {
    const cloud_transport_ops_t *ops; /* not owned */
    void   *ctx;                      /* opaque, passed through to ops */
    char    device_id[CLOUD_DEVICE_ID_MAX_LEN];
    char    topic_prefix[CLOUD_TOPIC_PREFIX_MAX_LEN];
    bool    connected;
} cloud_client_t;

void cloud_client_init(cloud_client_t *client, const cloud_transport_ops_t *ops, void *ctx,
                        const char *device_id, const char *topic_prefix);

/** Calls ops->connect(); sets client->connected on MCU_OK. */
mcu_status_t cloud_client_connect(cloud_client_t *client);

/** Publish a pre-built payload under "<topic_prefix>/<topic_suffix>". */
mcu_status_t cloud_client_publish_raw(cloud_client_t *client, const char *topic_suffix,
                                      const uint8_t *payload, size_t payload_len);

/* ------------------------------------------------------------------------
 * Compact JSON message builders. Each returns the number of bytes written
 * (excluding the NUL terminator) or a negative mcu_status_t on error.
 * These are pure functions (no I/O) so they are trivially unit-testable.
 * ------------------------------------------------------------------------ */
int cloud_build_heartbeat(char *out, size_t cap, const char *device_id,
                           const msg_heartbeat_t *hb, uint32_t epoch_seconds);

int cloud_build_security_event(char *out, size_t cap, const char *device_id,
                                const msg_alert_t *alert);

int cloud_build_access_event(char *out, size_t cap, const char *device_id,
                              const msg_event_t *event);

int cloud_build_telemetry_batch(char *out, size_t cap, const char *device_id,
                                 const msg_telemetry_t *batch);

int cloud_build_device_info(char *out, size_t cap, const char *device_id,
                             const msg_device_status_t *status);

int cloud_build_firmware_info(char *out, size_t cap, const char *device_id,
                               const msg_firmware_info_t *fw);

int cloud_build_configuration_ack(char *out, size_t cap, const char *device_id,
                                   const msg_configuration_t *cfg, mcu_status_t applied_status);

/* ------------------------------------------------------------------------
 * High-level publish helpers: build + publish under the conventional topic
 * suffix in one call.
 * ------------------------------------------------------------------------ */
mcu_status_t cloud_client_publish_heartbeat(cloud_client_t *client, const msg_heartbeat_t *hb,
                                            uint32_t epoch_seconds);
mcu_status_t cloud_client_publish_security_event(cloud_client_t *client, const msg_alert_t *alert);
mcu_status_t cloud_client_publish_access_event(cloud_client_t *client, const msg_event_t *event);
mcu_status_t cloud_client_publish_telemetry_batch(cloud_client_t *client, const msg_telemetry_t *batch);
mcu_status_t cloud_client_publish_device_info(cloud_client_t *client, const msg_device_status_t *status);
mcu_status_t cloud_client_publish_firmware_info(cloud_client_t *client, const msg_firmware_info_t *fw);
mcu_status_t cloud_client_publish_configuration_ack(cloud_client_t *client,
                                                    const msg_configuration_t *cfg,
                                                    mcu_status_t applied_status);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_CLOUD_CLIENT_H */
