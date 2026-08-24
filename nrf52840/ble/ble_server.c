#include "ble_server.h"

mcu_status_t ble_server_notify(const ble_server_ops_t *ops, ble_char_id_t id,
                                const uint8_t *data, size_t len)
{
    if (ops == NULL || ops->notify == NULL || data == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (len > ble_char_max_len(id)) {
        return MCU_ERR_BUFFER_OVERFLOW;
    }
    return ops->notify(ops->ctx, id, data, len);
}
