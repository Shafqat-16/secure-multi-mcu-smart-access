/**
 * @file ble_server.h
 * @brief Minimal GATT server output abstraction. The BLE layer's job is
 *        to move bytes in and out of characteristics; it does not decide
 *        what those bytes mean -- that is the protocol/security/access
 *        control layers' job (see nrf52840/README.md for the full
 *        layering: BLE -> Protocol -> Security -> Access Control ->
 *        Device Communication -> Application State).
 *
 * `ble_server_ops_t` is the one thing the handler modules need from a
 * concrete BLE stack: the ability to push a notification for a given
 * characteristic. Reads are served by the concrete stack directly from
 * whatever the application last set (out of scope for this abstraction).
 * This indirection is what makes ble_auth_handler.c / ble_command_handler.c
 * / ble_status_notifier.c fully host-testable without Zephyr Bluetooth.
 */
#ifndef BLE_SERVER_H
#define BLE_SERVER_H

#include "mcu_types.h"
#include "ble_gatt_service.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef mcu_status_t (*ble_notify_fn)(void *ctx, ble_char_id_t id, const uint8_t *data, size_t len);

typedef struct ble_server_ops {
    ble_notify_fn notify;
    void *ctx;
} ble_server_ops_t;

/** Convenience wrapper with bounds checking against ble_char_max_len(). */
mcu_status_t ble_server_notify(const ble_server_ops_t *ops, ble_char_id_t id,
                                const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BLE_SERVER_H */
