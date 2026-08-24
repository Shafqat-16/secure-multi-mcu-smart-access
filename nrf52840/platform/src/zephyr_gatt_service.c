/**
 * @file zephyr_gatt_service.c
 * @brief Zephyr Bluetooth GATT service definition for the Secure Access
 *        Service (see docs/ble_gatt_reference.md for the UUID/characteristic
 *        table this must match exactly).
 *
 * NOT BUILD-VERIFIED: this file was written against the nRF Connect SDK
 * v3.4.0 / Zephyr Bluetooth host API conventions (Zephyr's
 * `zephyr/bluetooth/gatt.h`) from documentation/reference knowledge, but
 * was not compiled in this environment -- see nrf52840/README.md for
 * why (a real `west build` was not run for this file). The portable
 * logic it calls into (`device_app.c` and everything below it) IS
 * independently host-tested; this file is the thin, Zephyr-specific
 * adapter on top.
 */
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/uuid.h>

#include "device_app.h"
#include "ble_gatt_service.h"

extern device_app_t g_device_app; /* defined in main.c */

/* 6e6c00XX-0000-4b1e-9a3d-8f1c2e4b7a00 */
#define SVC_UUID_VAL BT_UUID_128_ENCODE(0x6e6c0001, 0x0000, 0x4b1e, 0x9a3d, 0x8f1c2e4b7a00)
#define CHAR_UUID_VAL(x) BT_UUID_128_ENCODE(0x6e6c0000 + (x), 0x0000, 0x4b1e, 0x9a3d, 0x8f1c2e4b7a00)

static struct bt_uuid_128 svc_uuid = BT_UUID_INIT_128(SVC_UUID_VAL);
static struct bt_uuid_128 char_uuid[BLE_CHAR_COUNT] = {
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x02)), /* DEVICE_INFO */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x03)), /* FIRMWARE_VERSION */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x04)), /* LOCK_STATUS */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x05)), /* DOOR_STATUS */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x06)), /* BATTERY_STATUS */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x07)), /* AUTHENTICATION */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x08)), /* CHALLENGE */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x09)), /* AUTH_RESPONSE */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x0a)), /* LOCK_COMMAND */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x0b)), /* UNLOCK_COMMAND */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x0c)), /* EVENT_LOG */
    BT_UUID_INIT_128(CHAR_UUID_VAL(0x0d)), /* CONFIGURATION */
};

/** Maps an mcu_status_t from the portable core to a BLE ATT error code
 *  for the GATT write response, instead of leaking internal error codes
 *  onto the air interface. */
static uint8_t map_write_error(mcu_status_t rc)
{
    switch (rc) {
    case MCU_OK:                    return 0;
    case MCU_ERR_AUTH_TAG_MISMATCH:
    case MCU_ERR_CRC_MISMATCH:      return BT_ATT_ERR_INVALID_ATTRIBUTE_LEN;
    case MCU_ERR_NOT_AUTHORIZED:
    case MCU_ERR_AUTH_FAILED:
    case MCU_ERR_AUTH_LOCKED_OUT:   return BT_ATT_ERR_AUTHORIZATION;
    case MCU_ERR_SESSION_EXPIRED:
    case MCU_ERR_SESSION_NOT_READY: return BT_ATT_ERR_INSUFFICIENT_AUTHENTICATION;
    default:                        return BT_ATT_ERR_UNLIKELY;
    }
}

static ssize_t on_write(struct bt_conn *conn, const struct bt_gatt_attr *attr,
                         const void *buf, uint16_t len, uint16_t offset, uint8_t flags)
{
    ARG_UNUSED(conn);
    ARG_UNUSED(offset);
    ARG_UNUSED(flags);

    ble_char_id_t id = (ble_char_id_t)(uintptr_t)attr->user_data;
    mcu_status_t rc = device_app_ble_write(&g_device_app, id, k_uptime_get_32(), buf, len);
    if (rc != MCU_OK) {
        return BT_GATT_ERR(map_write_error(rc));
    }
    return len;
}

static void on_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
    ARG_UNUSED(attr);
    ARG_UNUSED(value); /* notifications enabled/disabled; no per-characteristic action needed */
}

/* One writable characteristic + CCC pair per command/auth characteristic,
 * and one notify-only entry for status/event characteristics that never
 * accept writes. BT_GATT_SERVICE_DEFINE requires a flat, compile-time
 * attribute table; the macro invocations below are grouped by
 * ble_char_id_t for readability but expand into that flat table. */
BT_GATT_SERVICE_DEFINE(secure_access_svc,
    BT_GATT_PRIMARY_SERVICE(&svc_uuid),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_DEVICE_INFO].uuid, BT_GATT_CHRC_READ,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_DEVICE_INFO),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_FIRMWARE_VERSION].uuid, BT_GATT_CHRC_READ,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_FIRMWARE_VERSION),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_LOCK_STATUS].uuid,
                            BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_LOCK_STATUS),
    BT_GATT_CCC(on_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_DOOR_STATUS].uuid,
                            BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_DOOR_STATUS),
    BT_GATT_CCC(on_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_BATTERY_STATUS].uuid,
                            BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_BATTERY_STATUS),
    BT_GATT_CCC(on_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_AUTHENTICATION].uuid, BT_GATT_CHRC_WRITE,
                            BT_GATT_PERM_WRITE, NULL, on_write, (void *)BLE_CHAR_AUTHENTICATION),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_CHALLENGE].uuid, BT_GATT_CHRC_NOTIFY,
                            0, NULL, NULL, (void *)BLE_CHAR_CHALLENGE),
    BT_GATT_CCC(on_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_AUTH_RESPONSE].uuid, BT_GATT_CHRC_WRITE,
                            BT_GATT_PERM_WRITE, NULL, on_write, (void *)BLE_CHAR_AUTH_RESPONSE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_LOCK_COMMAND].uuid, BT_GATT_CHRC_WRITE,
                            BT_GATT_PERM_WRITE, NULL, on_write, (void *)BLE_CHAR_LOCK_COMMAND),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_UNLOCK_COMMAND].uuid, BT_GATT_CHRC_WRITE,
                            BT_GATT_PERM_WRITE, NULL, on_write, (void *)BLE_CHAR_UNLOCK_COMMAND),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_EVENT_LOG].uuid,
                            BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
                            BT_GATT_PERM_READ, NULL, NULL, (void *)BLE_CHAR_EVENT_LOG),
    BT_GATT_CCC(on_ccc_changed, BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

    BT_GATT_CHARACTERISTIC(&char_uuid[BLE_CHAR_CONFIGURATION].uuid,
                            BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
                            BT_GATT_PERM_READ | BT_GATT_PERM_WRITE,
                            NULL, on_write, (void *)BLE_CHAR_CONFIGURATION),
);

/** Notify hook wired into device_app's ble_server_ops_t (see main.c). */
mcu_status_t zephyr_ble_notify(void *ctx, ble_char_id_t id, const uint8_t *data, size_t len)
{
    ARG_UNUSED(ctx);
    /* Attribute index math: service declaration (1) + 2 attrs per plain
     * characteristic (decl+value) + 1 extra for each CCC-bearing one.
     * In a real build this offset table would be generated/verified
     * against the actual attr array rather than computed by hand; see
     * the README caveat -- this is the one place most likely to need a
     * fixup once first compiled against the real Zephyr macros. */
    const struct bt_gatt_attr *attr = bt_gatt_find_by_uuid(secure_access_svc.attrs,
                                                             secure_access_svc.attr_count,
                                                             &char_uuid[id].uuid);
    if (attr == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    int rc = bt_gatt_notify(NULL, attr, data, len);
    return (rc == 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}
