#include "nvs_storage.h"
#include <string.h>

#define ENTRY_WIRE_LEN (4u + CREDENTIAL_KEY_LEN + 1u) /* id + key + revoked */
#define BLOB_MAX_LEN (4u + CREDENTIAL_STORE_MAX_ENTRIES * ENTRY_WIRE_LEN)

static void put_u32(uint8_t *b, uint32_t v)
{
    b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24);
}
static uint32_t get_u32(const uint8_t *b)
{
    return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
}

mcu_status_t storage_save_credentials(const storage_ops_t *ops, const credential_store_t *store)
{
    if (ops == NULL || ops->write == NULL || store == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    uint8_t blob[BLOB_MAX_LEN];
    put_u32(blob, (uint32_t)store->count);
    size_t offset = 4;
    for (size_t i = 0; i < store->count; i++) {
        put_u32(&blob[offset], store->entries[i].credential_id);
        memcpy(&blob[offset + 4], store->entries[i].pairing_key, CREDENTIAL_KEY_LEN);
        blob[offset + 4 + CREDENTIAL_KEY_LEN] = store->entries[i].revoked ? 1u : 0u;
        offset += ENTRY_WIRE_LEN;
    }

    return ops->write(ops->ctx, STORAGE_KEY_CREDENTIALS, blob, offset);
}

mcu_status_t storage_load_credentials(const storage_ops_t *ops, credential_store_t *out_store)
{
    if (ops == NULL || ops->read == NULL || out_store == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    uint8_t blob[BLOB_MAX_LEN];
    size_t blob_len = 0;
    mcu_status_t rc = ops->read(ops->ctx, STORAGE_KEY_CREDENTIALS, blob, sizeof(blob), &blob_len);
    if (rc != MCU_OK) {
        return rc;
    }
    if (blob_len < 4) {
        return MCU_ERR_STORAGE_CORRUPT;
    }

    uint32_t count = get_u32(blob);
    if (count > CREDENTIAL_STORE_MAX_ENTRIES || blob_len != 4u + count * ENTRY_WIRE_LEN) {
        return MCU_ERR_STORAGE_CORRUPT;
    }

    credential_store_init(out_store);
    size_t offset = 4;
    for (uint32_t i = 0; i < count; i++) {
        uint32_t id = get_u32(&blob[offset]);
        mcu_status_t add_rc = credential_store_add(out_store, id, &blob[offset + 4]);
        if (add_rc != MCU_OK) {
            return MCU_ERR_STORAGE_CORRUPT;
        }
        if (blob[offset + 4 + CREDENTIAL_KEY_LEN] != 0) {
            credential_store_revoke(out_store, id);
        }
        offset += ENTRY_WIRE_LEN;
    }
    return MCU_OK;
}
