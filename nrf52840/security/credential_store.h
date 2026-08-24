/**
 * @file credential_store.h
 * @brief Credential management abstraction: a fixed-size, statically
 *        allocated table mapping a credential id (e.g. one per paired
 *        mobile app / user) to its provisioned pairing key and
 *        active/revoked status.
 *
 * This deliberately separates "credential storage" from "authentication"
 * (session.c verifies a proof against the key looked up here) and from
 * "authorization" (a credential must be both `active` and not `revoked`
 * to be usable -- richer policy such as time-of-day schedules can be
 * added as additional fields without touching the crypto layer).
 *
 * On production hardware the backing store should be the nRF52840's
 * internal flash via the Zephyr Settings subsystem, with pairing keys
 * held in encrypted-at-rest storage; see storage/README.md and
 * docs/security_architecture.md for the credential lifecycle.
 */
#ifndef CREDENTIAL_STORE_H
#define CREDENTIAL_STORE_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define CREDENTIAL_STORE_MAX_ENTRIES 8u
#define CREDENTIAL_KEY_LEN           32u /* == SESSION_KEY_LEN */

typedef struct credential {
    uint32_t credential_id;
    uint8_t  pairing_key[CREDENTIAL_KEY_LEN];
    bool     in_use;
    bool     revoked;
} credential_t;

typedef struct credential_store {
    credential_t entries[CREDENTIAL_STORE_MAX_ENTRIES];
    size_t       count;
} credential_store_t;

void credential_store_init(credential_store_t *store);

/** Provision a new credential. Fails with MCU_ERR_QUEUE_FULL once
 *  CREDENTIAL_STORE_MAX_ENTRIES is reached. */
mcu_status_t credential_store_add(credential_store_t *store, uint32_t credential_id,
                                   const uint8_t key[CREDENTIAL_KEY_LEN]);

/** Look up a credential. Returns MCU_ERR_INVALID_ARG if not found. Does
 *  NOT check `revoked` -- callers that need an authorization decision
 *  should use credential_store_is_authorized(). */
mcu_status_t credential_store_find(const credential_store_t *store, uint32_t credential_id,
                                    credential_t *out);

/** Authorization check: credential exists, is in_use and not revoked. */
bool credential_store_is_authorized(const credential_store_t *store, uint32_t credential_id);

mcu_status_t credential_store_revoke(credential_store_t *store, uint32_t credential_id);

#ifdef __cplusplus
}
#endif

#endif /* CREDENTIAL_STORE_H */
