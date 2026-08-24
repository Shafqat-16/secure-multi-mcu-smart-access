#include "ble_status_notifier.h"
#include "mcu_messages.h"

void ble_status_notifier_init(ble_status_notifier_t *n, const ble_server_ops_t *server)
{
    n->server = server;
}

mcu_status_t ble_status_notifier_lock_status(ble_status_notifier_t *n, access_control_state_t state,
                                              uint8_t reason, uint32_t request_id)
{
    msg_lock_status_t status = { .state = (uint8_t)state, .reason = reason, .request_id = request_id };
    uint8_t buf[6];
    int len = mcu_pack_lock_status(&status, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return ble_server_notify(n->server, BLE_CHAR_LOCK_STATUS, buf, (size_t)len);
}

mcu_status_t ble_status_notifier_door_status(ble_status_notifier_t *n, uint8_t door_state)
{
    return ble_server_notify(n->server, BLE_CHAR_DOOR_STATUS, &door_state, 1);
}

mcu_status_t ble_status_notifier_battery_status(ble_status_notifier_t *n, uint8_t battery_percent)
{
    return ble_server_notify(n->server, BLE_CHAR_BATTERY_STATUS, &battery_percent, 1);
}

mcu_status_t ble_status_notifier_event(ble_status_notifier_t *n, const event_record_t *record)
{
    msg_event_t evt = { .event_type = record->type, .timestamp = record->timestamp, .metadata = record->metadata };
    uint8_t buf[9];
    int len = mcu_pack_event(&evt, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return ble_server_notify(n->server, BLE_CHAR_EVENT_LOG, buf, (size_t)len);
}
