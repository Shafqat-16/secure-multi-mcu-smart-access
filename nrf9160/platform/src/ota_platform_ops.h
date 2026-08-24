/**
 * @file ota_platform_ops.h
 * @brief On-target ota_manager_ops_t backend using the nRF Connect SDK's
 *        FOTA download library (<net/fota_download.h>) and DFU target
 *        library (<dfu/dfu_target.h>), with MCUboot performing the actual
 *        signature/integrity verification at boot (see ota_manager.h's
 *        production verification note -- nothing here re-implements that).
 *
 * NOT exercised by `west build` in this deliverable (see
 * nrf9160/README.md); the required host test build links
 * nrf9160/ota/ota_mock_ops.c instead. Provided to show the intended,
 * SDK-idiomatic wiring for a reviewer.
 *
 * Implementation note: fota_download_start() is asynchronous (progress
 * and completion arrive via a callback). Because OTATask (see
 * platform/src/main.c) runs on its own dedicated, low-priority thread
 * with a generous stack and is not time-critical, this adapter blocks
 * that thread on a k_sem given by the callback -- a deliberate, documented
 * simplification that keeps ota_manager_ops_t's simple synchronous
 * bool-returning shape (shared with the host mock in ota_mock_ops.h)
 * instead of introducing a second, async-only ops contract.
 */
#ifndef NRF9160_PLATFORM_OTA_PLATFORM_OPS_H
#define NRF9160_PLATFORM_OTA_PLATFORM_OPS_H

#include "ota_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ota_platform_ctx {
    const char *manifest_host; /* version-check endpoint, from deployment config */
    const char *image_host;
    const char *image_file;
    int         sec_tag;       /* TLS credential tag provisioned via modem_key_mgmt */
} ota_platform_ctx_t;

void ota_platform_ctx_init(ota_platform_ctx_t *ctx, const char *manifest_host,
                            const char *image_host, const char *image_file, int sec_tag);

/** Ops table bound to an ota_platform_ctx_t* passed as ctx. */
extern const ota_manager_ops_t OTA_PLATFORM_OPS;

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_PLATFORM_OTA_PLATFORM_OPS_H */
