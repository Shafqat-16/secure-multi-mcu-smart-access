#include "credential_store.h"
#include <string.h>

void credential_store_init(credential_store_t *store)
{
    memset(store, 0, sizeof(*store));
}

mcu_status_t credential_store_add(credential_store_t *store, uint32_t credential_id,
                                   const uint8_t key[CREDENTIAL_KEY_LEN])
{
    if (store == NULL || key == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (store->count >= CREDENTIAL_STORE_MAX_ENTRIES) {
        return MCU_ERR_QUEUE_FULL;
    }
    credential_t *slot = &store->entries[store->count++];
    slot->credential_id = credential_id;
    memcpy(slot->pairing_key, key, CREDENTIAL_KEY_LEN);
    slot->in_use = true;
    slot->revoked = false;
    return MCU_OK;
}

mcu_status_t credential_store_find(const credential_store_t *store, uint32_t credential_id,
                                    credential_t *out)
{
    if (store == NULL || out == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < store->count; i++) {
        if (store->entries[i].in_use && store->entries[i].credential_id == credential_id) {
            *out = store->entries[i];
            return MCU_OK;
        }
    }
    return MCU_ERR_INVALID_ARG;
}

bool credential_store_is_authorized(const credential_store_t *store, uint32_t credential_id)
{
    credential_t cred;
    if (credential_store_find(store, credential_id, &cred) != MCU_OK) {
        return false;
    }
    return cred.in_use && !cred.revoked;
}

mcu_status_t credential_store_revoke(credential_store_t *store, uint32_t credential_id)
{
    for (size_t i = 0; i < store->count; i++) {
        if (store->entries[i].in_use && store->entries[i].credential_id == credential_id) {
            store->entries[i].revoked = true;
            return MCU_OK;
        }
    }
    return MCU_ERR_INVALID_ARG;
}
