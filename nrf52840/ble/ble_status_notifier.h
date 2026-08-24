/**
 * @file ble_status_notifier.h
 * @brief Publishes Lock Status / Door Status / Battery Status / Event
 *        Log notifications whenever the underlying state changes.
 *        Called by the application-state layer (device_app.c) after it
 *        processes an access-control transition, a door-sensor update
 *        from the ESP32 link, or a new event-log entry -- this module
 *        never polls, it is purely reactive to avoid needless BLE
 *        traffic (and the airtime/power cost that comes with it).
 */
#ifndef BLE_STATUS_NOTIFIER_H
#define BLE_STATUS_NOTIFIER_H

#include "mcu_types.h"
#include "ble_server.h"
#include "access_control_sm.h"
#include "event_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ble_status_notifier {
    const ble_server_ops_t *server;
} ble_status_notifier_t;

void ble_status_notifier_init(ble_status_notifier_t *n, const ble_server_ops_t *server);

mcu_status_t ble_status_notifier_lock_status(ble_status_notifier_t *n, access_control_state_t state,
                                              uint8_t reason, uint32_t request_id);

mcu_status_t ble_status_notifier_door_status(ble_status_notifier_t *n, uint8_t door_state);

mcu_status_t ble_status_notifier_battery_status(ble_status_notifier_t *n, uint8_t battery_percent);

mcu_status_t ble_status_notifier_event(ble_status_notifier_t *n, const event_record_t *record);

#ifdef __cplusplus
}
#endif

#endif /* BLE_STATUS_NOTIFIER_H */
