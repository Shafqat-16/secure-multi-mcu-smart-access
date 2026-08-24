#include "ble_gatt_service.h"

const char *const BLE_CHAR_UUID[BLE_CHAR_COUNT] = {
    [BLE_CHAR_DEVICE_INFO]      = "6e6c0002-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_FIRMWARE_VERSION] = "6e6c0003-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_LOCK_STATUS]      = "6e6c0004-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_DOOR_STATUS]      = "6e6c0005-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_BATTERY_STATUS]   = "6e6c0006-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_AUTHENTICATION]   = "6e6c0007-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_CHALLENGE]        = "6e6c0008-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_AUTH_RESPONSE]    = "6e6c0009-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_LOCK_COMMAND]     = "6e6c000a-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_UNLOCK_COMMAND]   = "6e6c000b-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_EVENT_LOG]        = "6e6c000c-0000-4b1e-9a3d-8f1c2e4b7a00",
    [BLE_CHAR_CONFIGURATION]    = "6e6c000d-0000-4b1e-9a3d-8f1c2e4b7a00",
};

uint16_t ble_char_max_len(ble_char_id_t id)
{
    switch (id) {
    case BLE_CHAR_DEVICE_INFO:      return 6;
    case BLE_CHAR_FIRMWARE_VERSION: return 7;
    case BLE_CHAR_LOCK_STATUS:      return 6;
    case BLE_CHAR_DOOR_STATUS:      return 1;
    case BLE_CHAR_BATTERY_STATUS:   return 1;
    case BLE_CHAR_AUTHENTICATION:   return 20;
    case BLE_CHAR_CHALLENGE:        return 48;
    case BLE_CHAR_AUTH_RESPONSE:    return 48;
    case BLE_CHAR_LOCK_COMMAND:     return MCU_PROTO_MAX_FRAME_LEN;
    case BLE_CHAR_UNLOCK_COMMAND:   return MCU_PROTO_MAX_FRAME_LEN;
    case BLE_CHAR_EVENT_LOG:        return 9;
    case BLE_CHAR_CONFIGURATION:    return 5;
    default:                        return 0;
    }
}
