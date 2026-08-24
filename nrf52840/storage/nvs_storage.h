/**
 * @file nvs_storage.h
 * @brief Persistence abstraction for credentials and device
 *        configuration that must survive a reboot.
 *
 * The credential_store_t and configuration values themselves are plain
 * RAM structures (see credential_store.h) so the rest of the firmware
 * never depends on a specific storage backend; this module only owns
 * (de)serializing them to/from a byte blob and handing that blob to a
 * platform-supplied key/value backend via storage_ops_t.
 *
 * On target hardware the backend should be the Zephyr NVS subsystem
 * (CONFIG_NVS / the Settings subsystem, `zephyr/fs/nvs.h`) writing into
 * a dedicated flash partition, ideally with the credential blob
 * encrypted at rest (e.g. via the PSA Crypto API / hardware KMU on
 * nRF52840) -- this module does not implement that encryption itself,
 * it only defines where it would plug in (see docs/security_architecture.md).
 */
#ifndef NVS_STORAGE_H
#define NVS_STORAGE_H

#include "mcu_types.h"
#include "credential_store.h"

#ifdef __cplusplus
extern "C" {
#endif

#define STORAGE_KEY_CREDENTIALS 1u

typedef mcu_status_t (*storage_write_fn)(void *ctx, uint32_t key, const uint8_t *data, size_t len);
typedef mcu_status_t (*storage_read_fn)(void *ctx, uint32_t key, uint8_t *out, size_t cap, size_t *out_len);

typedef struct storage_ops {
    storage_write_fn write;
    storage_read_fn  read;
    void *ctx;
} storage_ops_t;

/** Serializes the credential table and writes it via `ops`. */
mcu_status_t storage_save_credentials(const storage_ops_t *ops, const credential_store_t *store);

/**
 * @brief Reads and deserializes the credential table via `ops`.
 * @return MCU_OK on success, MCU_ERR_STORAGE_CORRUPT if the stored blob
 *         has an unexpected size/shape (e.g. flash was erased/corrupted),
 *         or the backend's own read error otherwise.
 */
mcu_status_t storage_load_credentials(const storage_ops_t *ops, credential_store_t *out_store);

#ifdef __cplusplus
}
#endif

#endif /* NVS_STORAGE_H */
