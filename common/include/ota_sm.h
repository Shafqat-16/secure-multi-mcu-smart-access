/**
 * @file ota_sm.h
 * @brief Shared OTA (firmware update) state machine used by every MCU
 *        target. Platform-specific download/verify/apply mechanics live
 *        behind the ota_platform_ops_t callback table (see
 *        docs/ota_architecture.md); this module only owns the state
 *        machine, image metadata bookkeeping and rollback policy.
 *
 * Production verification/authenticity notes (see docs/ota_architecture.md):
 *   - nRF52840 / nRF9160: image authenticity & integrity are verified by
 *     MCUboot (the nRF Connect SDK's bootloader), which validates a
 *     signature over the image before allowing boot -- this module's
 *     OTA_EVT_VERIFY_* events correspond to MCUboot's image validation
 *     result surfaced back to the application.
 *   - ESP32: ESP-IDF's native OTA + secure boot / flash encryption
 *     perform the equivalent role.
 * No custom cryptographic verification is implemented in this project;
 * this module only sequences the standard states around whatever the
 * platform bootloader reports.
 */
#ifndef OTA_SM_H
#define OTA_SM_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum ota_state {
    OTA_STATE_IDLE = 0,
    OTA_STATE_CHECKING,
    OTA_STATE_AVAILABLE,
    OTA_STATE_DOWNLOADING,
    OTA_STATE_VERIFYING,
    OTA_STATE_READY,
    OTA_STATE_INSTALLING,
    OTA_STATE_REBOOTING,
    OTA_STATE_VALIDATING,
    OTA_STATE_SUCCESS,
    OTA_STATE_ROLLBACK,
    OTA_STATE_FAILED,
    OTA_STATE_COUNT
} ota_state_t;

typedef enum ota_event {
    OTA_EVT_CHECK_START = 0,
    OTA_EVT_NO_UPDATE,
    OTA_EVT_UPDATE_FOUND,
    OTA_EVT_DOWNLOAD_START,
    OTA_EVT_DOWNLOAD_COMPLETE,
    OTA_EVT_DOWNLOAD_FAILED,
    OTA_EVT_VERIFY_OK,
    OTA_EVT_VERIFY_FAILED,
    OTA_EVT_INSTALL_START,
    OTA_EVT_INSTALL_COMPLETE,
    OTA_EVT_INSTALL_FAILED,
    OTA_EVT_REBOOT,
    OTA_EVT_HEALTH_CHECK_OK,
    OTA_EVT_HEALTH_CHECK_FAILED,
    OTA_EVT_RESET,
    OTA_EVT_COUNT
} ota_event_t;

typedef enum ota_error {
    OTA_ERROR_NONE = 0,
    OTA_ERROR_DOWNLOAD_TIMEOUT,
    OTA_ERROR_DOWNLOAD_CORRUPT,
    OTA_ERROR_SIGNATURE_INVALID,
    OTA_ERROR_VERSION_DOWNGRADE,
    OTA_ERROR_INSTALL_FAILED,
    OTA_ERROR_HEALTH_CHECK_FAILED,
    OTA_ERROR_INSUFFICIENT_STORAGE,
} ota_error_t;

/** Compact firmware image metadata (also mirrors msg_firmware_info_t). */
typedef struct ota_image_metadata {
    uint8_t  major, minor, patch;
    uint32_t build_id;
    uint32_t size_bytes;
    uint8_t  sha256[32]; /* content hash, verified against the bootloader-checked image */
} ota_image_metadata_t;

/** Health-check retry budget: how many VALIDATING attempts before a
 *  failed update is abandoned via rollback (bounded, no infinite loop). */
#define OTA_MAX_VALIDATION_ATTEMPTS 3u

typedef struct ota_context {
    ota_state_t state;
    ota_error_t last_error;
    ota_image_metadata_t pending_image;
    uint8_t  progress_percent;
    uint8_t  validation_attempts;
} ota_context_t;

void ota_init(ota_context_t *ctx);

/**
 * @return MCU_OK if the transition is legal, MCU_ERR_STATE_TRANSITION
 *         otherwise (state unchanged).
 */
mcu_status_t ota_handle_event(ota_context_t *ctx, ota_event_t evt);

ota_state_t ota_get_state(const ota_context_t *ctx);
const char *ota_state_name(ota_state_t state);

#ifdef __cplusplus
}
#endif

#endif /* OTA_SM_H */
