/**
 * @file zephyr_storage_backend.c
 * @brief NVS-backed storage_ops_t implementation for nvs_storage.h.
 *
 * NOT BUILD-VERIFIED (see nrf52840/README.md). Written against
 * `zephyr/fs/nvs.h` conventions (nvs_fs mounted over a flash partition
 * defined in the board's devicetree / partition table).
 */
#include <zephyr/kernel.h>
#include <zephyr/fs/nvs.h>
#include <zephyr/storage/flash_map.h>

#include "nvs_storage.h"

static struct nvs_fs fs;

int zephyr_storage_backend_init(void)
{
    fs.flash_device = FIXED_PARTITION_DEVICE(storage_partition);
    fs.offset = FIXED_PARTITION_OFFSET(storage_partition);
    fs.sector_size = 4096;
    fs.sector_count = 4;
    return nvs_mount(&fs);
}

static mcu_status_t zephyr_storage_write(void *ctx, uint32_t key, const uint8_t *data, size_t len)
{
    ARG_UNUSED(ctx);
    ssize_t rc = nvs_write(&fs, key, data, len);
    return (rc >= 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

static mcu_status_t zephyr_storage_read(void *ctx, uint32_t key, uint8_t *out, size_t cap, size_t *out_len)
{
    ARG_UNUSED(ctx);
    ssize_t rc = nvs_read(&fs, key, out, cap);
    if (rc < 0) {
        return MCU_ERR_STORAGE_CORRUPT;
    }
    *out_len = (size_t)rc;
    return MCU_OK;
}

const storage_ops_t zephyr_storage_ops = {
    .write = zephyr_storage_write,
    .read = zephyr_storage_read,
    .ctx = NULL,
};
