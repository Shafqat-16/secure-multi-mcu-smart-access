/**
 * @file device_app.h
 * @brief Application-state layer: wires BLE handlers, the security
 *        session, the access-control state machine, the ESP32
 *        communication link and the event log into one coherent object.
 *
 * This is the bottom of the layered architecture described in
 * nrf52840/README.md:
 *
 *   BLE layer -> Protocol layer -> Security layer -> Access-control
 *   layer -> Device communication layer -> Application state (this file)
 *
 * Nothing in this file talks to a concrete BLE stack or UART peripheral;
 * it is driven by two entry points -- device_app_ble_write() for
 * inbound GATT writes and device_app_esp32_receive() for inbound UART
 * bytes from the ESP32 -- plus device_app_tick() for periodic/timeout
 * work. A concrete Zephyr integration (platform/zephyr_app.c) is a thin
 * shim that calls these three functions from the appropriate RTOS tasks
 * (see rtos/README.md for task assignments).
 */
#ifndef DEVICE_APP_H
#define DEVICE_APP_H

#include "mcu_types.h"
#include "mcu_link.h"
#include "session.h"
#include "credential_store.h"
#include "access_control_sm.h"
#include "event_log.h"
#include "ble_server.h"
#include "ble_auth_handler.h"
#include "ble_command_handler.h"
#include "ble_status_notifier.h"

#ifdef __cplusplus
extern "C" {
#endif

#define ESP32_LINK_KEY_LEN 32u

typedef struct device_app {
    credential_store_t credentials;
    session_context_t  session;
    access_control_t   ac;
    event_log_t         log;

    uint8_t  esp32_link_key[ESP32_LINK_KEY_LEN];
    mcu_link_t esp32_link;

    ble_server_ops_t      ble_ops;
    ble_auth_handler_t    auth_handler;
    ble_command_handler_t cmd_handler;
    ble_status_notifier_t notifier;

    uint8_t battery_percent;
    uint8_t door_state; /* mirrors the last MSG_DOOR_STATUS reported by the ESP32 */
    uint32_t pending_request_id;
} device_app_t;

/**
 * @param random_fn        CSPRNG hook for session nonces (see session.h).
 * @param esp32_send_fn    Transport function used by the esp32 mcu_link
 *                         to push encoded bytes to the UART driver.
 * @param esp32_send_ctx   Opaque context passed back to esp32_send_fn.
 * @param esp32_link_key   Pre-shared key authenticating the nRF52840<->ESP32
 *                         link, provisioned at manufacturing time (distinct
 *                         from any mobile-app pairing credential).
 * @param ble_notify_fn    Notification hook for the concrete BLE stack.
 * @param ble_notify_ctx   Opaque context passed back to ble_notify_fn.
 */
void device_app_init(device_app_t *app, session_random_fn random_fn,
                      mcu_link_send_fn esp32_send_fn, void *esp32_send_ctx,
                      const uint8_t esp32_link_key[ESP32_LINK_KEY_LEN],
                      ble_notify_fn ble_notify_fn_, void *ble_notify_ctx);

/** Dispatch an inbound GATT write to the appropriate handler. */
mcu_status_t device_app_ble_write(device_app_t *app, ble_char_id_t id, uint32_t now_ms,
                                   const uint8_t *data, size_t len);

/** Feed one candidate frame's worth of raw bytes received from the ESP32 UART link. */
mcu_status_t device_app_esp32_receive(device_app_t *app, uint32_t now_ms,
                                       const uint8_t *raw, size_t raw_len);

/** Periodic housekeeping: state-machine timeouts, session expiry, link retry/backoff. */
void device_app_tick(device_app_t *app, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* DEVICE_APP_H */
