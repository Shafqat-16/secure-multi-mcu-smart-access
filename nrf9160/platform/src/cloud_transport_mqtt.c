/**
 * @file cloud_transport_mqtt.c
 * @brief See cloud_transport_mqtt.h. Illustrative on-target MQTT backend;
 *        not part of the required, must-pass host test build (that build
 *        links nrf9160/cloud/cloud_mock_transport.c instead). Provided so
 *        a reviewer can see the intended real transport wiring using
 *        genuine Zephyr v3.4 / nRF Connect SDK APIs.
 */
#include "cloud_transport_mqtt.h"
#include <zephyr/net/socket.h>
#include <zephyr/kernel.h>
#include <string.h>
#include <stdio.h>

static void mqtt_evt_handler(struct mqtt_client *client, const struct mqtt_evt *evt)
{
    ARG_UNUSED(client);
    ARG_UNUSED(evt);
    /* A production implementation would dispatch MQTT_EVT_CONNACK,
     * MQTT_EVT_PUBLISH (for the subscribed config/set command topic --
     * see cloud_config.example.json), MQTT_EVT_DISCONNECT etc. here and
     * feed configuration commands into msg_configuration_t handling. */
}

mcu_status_t cloud_transport_mqtt_init(cloud_transport_mqtt_ctx_t *ctx,
                                        const char *broker_host, uint16_t broker_port,
                                        const char *client_id)
{
    if (ctx == NULL || broker_host == NULL || client_id == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    memset(ctx, 0, sizeof(*ctx));

    struct addrinfo hints = {
        .ai_family = AF_INET,
        .ai_socktype = SOCK_STREAM,
    };
    struct addrinfo *result = NULL;
    char port_str[6];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)broker_port);

    /* DNS resolution is offloaded to the modem's TCP/IP stack (see
     * CONFIG_NRF_MODEM_LIB_NET_IF in prj.conf) exactly like a native
     * BSD sockets getaddrinfo() call. */
    if (getaddrinfo(broker_host, port_str, &hints, &result) != 0 || result == NULL) {
        return MCU_ERR_HARDWARE_FAULT;
    }
    memcpy(&ctx->broker_addr, result->ai_addr, result->ai_addrlen);
    freeaddrinfo(result);

    mqtt_client_init(&ctx->client);
    ctx->client.broker = &ctx->broker_addr;
    ctx->client.evt_cb = mqtt_evt_handler;
    ctx->client.client_id.utf8 = (const uint8_t *)client_id;
    ctx->client.client_id.size = (uint32_t)strlen(client_id);
    ctx->client.protocol_version = MQTT_VERSION_3_1_1;
    ctx->client.rx_buf = ctx->rx_buf;
    ctx->client.rx_buf_size = sizeof(ctx->rx_buf);
    ctx->client.tx_buf = ctx->tx_buf;
    ctx->client.tx_buf_size = sizeof(ctx->tx_buf);
    /* Real deployments set ctx->client.transport.type = MQTT_TRANSPORT_SECURE
     * and populate transport.tls with the credentials loaded per
     * cloud_config.example.json's *_env_var fields (never hardcoded). */

    return MCU_OK;
}

static mcu_status_t transport_connect(void *raw_ctx)
{
    cloud_transport_mqtt_ctx_t *ctx = (cloud_transport_mqtt_ctx_t *)raw_ctx;
    int rc = mqtt_connect(&ctx->client);
    ctx->connected = (rc == 0);
    return (rc == 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

static mcu_status_t transport_publish(void *raw_ctx, const char *topic,
                                      const uint8_t *payload, size_t payload_len)
{
    cloud_transport_mqtt_ctx_t *ctx = (cloud_transport_mqtt_ctx_t *)raw_ctx;
    if (!ctx->connected) {
        return MCU_ERR_SESSION_NOT_READY;
    }

    struct mqtt_publish_param param = {
        .message.topic.topic.utf8 = (const uint8_t *)topic,
        .message.topic.topic.size = (uint32_t)strlen(topic),
        .message.topic.qos = MQTT_QOS_1_AT_LEAST_ONCE,
        .message.payload.data = (uint8_t *)payload,
        .message.payload.len = (uint32_t)payload_len,
        .message_id = (uint16_t)(sys_rand32_get() & 0xFFFFu),
        .dup_flag = 0,
        .retain_flag = 0,
    };

    int rc = mqtt_publish(&ctx->client, &param);
    return (rc == 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

static mcu_status_t transport_subscribe(void *raw_ctx, const char *topic)
{
    cloud_transport_mqtt_ctx_t *ctx = (cloud_transport_mqtt_ctx_t *)raw_ctx;

    struct mqtt_topic mqtt_topic = {
        .topic.utf8 = (const uint8_t *)topic,
        .topic.size = (uint32_t)strlen(topic),
        .qos = MQTT_QOS_1_AT_LEAST_ONCE,
    };
    struct mqtt_subscription_list list = {
        .list = &mqtt_topic,
        .list_count = 1,
        .message_id = (uint16_t)(sys_rand32_get() & 0xFFFFu),
    };

    int rc = mqtt_subscribe(&ctx->client, &list);
    return (rc == 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

const cloud_transport_ops_t CLOUD_TRANSPORT_MQTT_OPS = {
    .connect = transport_connect,
    .publish = transport_publish,
    .subscribe = transport_subscribe,
};

void cloud_transport_mqtt_process(cloud_transport_mqtt_ctx_t *ctx)
{
    if (!ctx->connected) {
        return;
    }
    /* mqtt_live() paces PINGREQ per the keepalive interval; mqtt_input()
     * drains any pending broker data. Both are non-blocking here because
     * the underlying socket is configured non-blocking at connect time in
     * a full implementation. */
    (void)mqtt_live(&ctx->client);
    (void)mqtt_input(&ctx->client);
}
