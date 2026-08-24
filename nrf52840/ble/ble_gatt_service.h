/**
 * @file ble_gatt_service.h
 * @brief Custom GATT service definition (characteristic identifiers and
 *        UUID strings) for the Secure Access Service. This is the single
 *        source of truth for the nRF52840 side; it MUST stay in sync
 *        with docs/ble_gatt_reference.md and mobile/lib/services/ble/.
 *
 * Deliberately platform-independent: this header contains no Zephyr
 * Bluetooth API calls, only the identifiers and payload-size table. The
 * concrete Zephyr `BT_GATT_SERVICE_DEFINE` wiring lives in
 * platform/zephyr_gatt_service.c and maps 1:1 onto ble_char_id_t below.
 */
#ifndef BLE_GATT_SERVICE_H
#define BLE_GATT_SERVICE_H

#include "mcu_types.h"
#include "mcu_protocol.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BLE_GATT_SERVICE_UUID "6e6c0001-0000-4b1e-9a3d-8f1c2e4b7a00"

typedef enum ble_char_id {
    BLE_CHAR_DEVICE_INFO = 0,     /* 6e6c0002-... Read                  */
    BLE_CHAR_FIRMWARE_VERSION,    /* 6e6c0003-... Read                  */
    BLE_CHAR_LOCK_STATUS,         /* 6e6c0004-... Read, Notify          */
    BLE_CHAR_DOOR_STATUS,         /* 6e6c0005-... Read, Notify          */
    BLE_CHAR_BATTERY_STATUS,      /* 6e6c0006-... Read, Notify          */
    BLE_CHAR_AUTHENTICATION,      /* 6e6c0007-... Write                 */
    BLE_CHAR_CHALLENGE,           /* 6e6c0008-... Notify                */
    BLE_CHAR_AUTH_RESPONSE,       /* 6e6c0009-... Write                 */
    BLE_CHAR_LOCK_COMMAND,        /* 6e6c000a-... Write                 */
    BLE_CHAR_UNLOCK_COMMAND,      /* 6e6c000b-... Write                 */
    BLE_CHAR_EVENT_LOG,           /* 6e6c000c-... Read, Notify          */
    BLE_CHAR_CONFIGURATION,       /* 6e6c000d-... Read, Write           */
    BLE_CHAR_COUNT
} ble_char_id_t;

/** 128-bit UUID string for each characteristic, indexed by ble_char_id_t. */
extern const char *const BLE_CHAR_UUID[BLE_CHAR_COUNT];

/** Maximum payload this characteristic ever carries, per docs/ble_gatt_reference.md. */
uint16_t ble_char_max_len(ble_char_id_t id);

#ifdef __cplusplus
}
#endif

#endif /* BLE_GATT_SERVICE_H */
