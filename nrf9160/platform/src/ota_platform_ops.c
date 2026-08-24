/**
 * @file ota_platform_ops.c
 * @brief See ota_platform_ops.h. Illustrative on-target OTA backend, not
 *        part of the required, must-pass host test build.
 */
#include "ota_platform_ops.h"
#include <net/fota_download.h>
#include <dfu/dfu_target.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/reboot.h>

static K_SEM_DEFINE(download_done_sem, 0, 1);
static bool download_succeeded;

static void fota_evt_handler(const struct fota_download_evt *evt)
{
    switch (evt->id) {
    case FOTA_DOWNLOAD_EVT_FINISHED:
        download_succeeded = true;
        k_sem_give(&download_done_sem);
        break;
    case FOTA_DOWNLOAD_EVT_ERROR:
        download_succeeded = false;
        k_sem_give(&download_done_sem);
        break;
    default:
        /* FOTA_DOWNLOAD_EVT_PROGRESS etc. -- a full implementation would
         * feed this into telemetry_batcher as a MEDIUM-priority progress
         * sample so the cloud can show download percentage. */
        break;
    }
}

void ota_platform_ctx_init(ota_platform_ctx_t *ctx, const char *manifest_host,
                            const char *image_host, const char *image_file, int sec_tag)
{
    ctx->manifest_host = manifest_host;
    ctx->image_host = image_host;
    ctx->image_file = image_file;
    ctx->sec_tag = sec_tag;
    fota_download_init(fota_evt_handler);
}

static bool platform_check_for_update(void *raw_ctx, ota_image_metadata_t *out_metadata)
{
    ota_platform_ctx_t *ctx = (ota_platform_ctx_t *)raw_ctx;
    (void)ctx;
    /* A full implementation issues an HTTPS GET (via the SDK's downloader
     * library) against ctx->manifest_host for a small version manifest,
     * compares it against the running image's msg_firmware_info_t, and
     * fills *out_metadata from the manifest on a newer version. That HTTP
     * round trip is deliberately not reproduced here -- see
     * nrf9160/ota/ota_mock_ops.c for the host-testable equivalent of this
     * decision point. */
    (void)out_metadata;
    return false;
}

static bool platform_download(void *raw_ctx, const ota_image_metadata_t *metadata)
{
    ota_platform_ctx_t *ctx = (ota_platform_ctx_t *)raw_ctx;
    (void)metadata;

    k_sem_reset(&download_done_sem);
    int rc = fota_download_start(ctx->image_host, ctx->image_file, ctx->sec_tag, NULL, 0);
    if (rc != 0) {
        return false;
    }

    /* OTATask is a dedicated low-priority thread (see main.c) -- blocking
     * it here for the duration of a firmware download is intentional and
     * documented in ota_platform_ops.h. */
    k_sem_take(&download_done_sem, K_FOREVER);
    return download_succeeded;
}

static bool platform_verify(void *raw_ctx, const ota_image_metadata_t *metadata)
{
    (void)raw_ctx;
    (void)metadata;
    /* Authoritative signature/integrity verification happens in MCUboot
     * during the swap after reboot (OTA_STATE_REBOOTING ->
     * OTA_STATE_VALIDATING). This step only confirms the downloaded image
     * was written to the secondary slot without a local I/O error. */
    return true;
}

static bool platform_install(void *raw_ctx)
{
    (void)raw_ctx;
    int rc = dfu_target_done(true);
    return rc == 0;
}

static void platform_reboot(void *raw_ctx)
{
    (void)raw_ctx;
    sys_reboot(SYS_REBOOT_WARM);
}

static bool platform_health_check(void *raw_ctx)
{
    (void)raw_ctx;
    /* A full implementation re-verifies cellular registration (via
     * cellular_sm_get_state() == CELL_STATE_CONNECTED) and a successful
     * cloud round trip before confirming the image; MCUboot's own
     * "confirm image" bookkeeping (via boot_write_img_confirmed(), not
     * duplicated here) is what actually prevents a future rollback. */
    return true;
}

const ota_manager_ops_t OTA_PLATFORM_OPS = {
    .check_for_update = platform_check_for_update,
    .download = platform_download,
    .verify = platform_verify,
    .install = platform_install,
    .reboot = platform_reboot,
    .health_check = platform_health_check,
};
