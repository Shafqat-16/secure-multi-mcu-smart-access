/**
 * @file ota_manager.h
 * @brief Thin nRF9160-specific manager that DRIVES the shared
 *        common/include/ota_sm.h state machine over cellular/cloud.
 *
 * This module intentionally contains no state-machine logic of its own --
 * ota_sm.h is already implemented and tested (see common/tests/test_ota_sm.c)
 * and owns every legal state transition and the bounded validation-attempt
 * counter. ota_manager.c only:
 *   1. Provides the nRF9160-specific trigger ("cellular just reached
 *      CONNECTED" -> fire OTA_EVT_CHECK_START).
 *   2. Drives the state machine forward one step at a time via a small
 *      ops/vtable (ota_manager_ops_t) so the actual download/verify/
 *      install/reboot/health-check mechanics are pluggable -- a mock
 *      implementation (ota_mock_ops.h) is provided for host tests, and a
 *      real on-target implementation would back these callbacks with
 *      Zephyr's DFU/MCUboot APIs (see platform/README notes below).
 *
 * PRODUCTION VERIFICATION NOTE (see also ota_sm.h's header comment):
 *   The `verify` callback here is a test/inject hook only. On real
 *   hardware, image authenticity and integrity are verified by MCUboot
 *   (the nRF Connect SDK's bootloader) during the swap performed after
 *   OTA_EVT_REBOOT -- this module does NOT implement, and must never
 *   implement, any custom cryptographic signature/hash verification. The
 *   `verify` ops callback on target would simply reflect whatever
 *   integrity check the downloader already performed on the received
 *   image chunks (e.g. a streaming CRC), with the authoritative
 *   accept/reject decision belonging to MCUboot at boot time (surfaced
 *   back to the application as the VALIDATING/health-check step).
 */
#ifndef NRF9160_OTA_MANAGER_H
#define NRF9160_OTA_MANAGER_H

#include "mcu_types.h"
#include "event_log.h"
#include "ota_sm.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Platform mechanics behind each OTA step. Every callback is
 *        synchronous and returns a simple success/failure boolean so both
 *        the mock harness and a real (blocking, work-queue-driven)
 *        implementation share the same shape.
 */
typedef struct ota_manager_ops {
    /** Query cloud/cellular for an available update. If one exists, fill
     *  *out_metadata and return true; return false if none available. */
    bool (*check_for_update)(void *ctx, ota_image_metadata_t *out_metadata);
    /** Download the image described by *metadata. */
    bool (*download)(void *ctx, const ota_image_metadata_t *metadata);
    /** Verify the downloaded image (see production note above). */
    bool (*verify)(void *ctx, const ota_image_metadata_t *metadata);
    /** Hand the verified image to the bootloader for installation. */
    bool (*install)(void *ctx);
    /** Request a reboot into the new image. */
    void (*reboot)(void *ctx);
    /** Post-reboot health check confirming the new image is functional. */
    bool (*health_check)(void *ctx);
} ota_manager_ops_t;

typedef struct ota_manager {
    ota_context_t ota;              /* the shared, already-tested state machine */
    const ota_manager_ops_t *ops;   /* not owned */
    void *ctx;                      /* opaque, passed through to ops */
    event_log_t *log;               /* not owned; may be NULL */
} ota_manager_t;

void ota_manager_init(ota_manager_t *mgr, const ota_manager_ops_t *ops, void *ctx, event_log_t *log);

/**
 * @brief nRF9160-specific trigger: call when cellular_sm reaches
 *        CELL_STATE_CONNECTED (or on a periodic check-for-update timer).
 *        No-op (returns MCU_ERR_STATE_TRANSITION) if a cycle is already
 *        in progress.
 */
mcu_status_t ota_manager_check_for_update(ota_manager_t *mgr, uint32_t now_ms);

/**
 * @brief Advance the OTA cycle by exactly one step, invoking whichever
 *        ops callback corresponds to the current ota_sm state and feeding
 *        its result back in as the appropriate ota_event_t. Callers
 *        (OTATask) call this repeatedly -- e.g. once per work-queue
 *        iteration -- until it reports OTA_STATE_IDLE again.
 *
 * @return MCU_OK if a step was taken (state may or may not have changed,
 *         e.g. IDLE is a no-op step), or a propagated ota_handle_event()
 *         error.
 */
mcu_status_t ota_manager_process(ota_manager_t *mgr, uint32_t now_ms);

ota_state_t ota_manager_get_state(const ota_manager_t *mgr);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_OTA_MANAGER_H */
