/**
 * @file ota_mock_ops.h
 * @brief Host-testable mock implementation of ota_manager_ops_t.
 *
 * Every stage's outcome (update-available, download, verify, install,
 * health-check) is independently injectable so tests can exercise every
 * success/failure path through ota_manager.c without any real network or
 * bootloader. See nrf9160/tests/test_ota_manager.c for usage.
 */
#ifndef NRF9160_OTA_MOCK_OPS_H
#define NRF9160_OTA_MOCK_OPS_H

#include "ota_manager.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ota_mock_state {
    bool update_available;
    ota_image_metadata_t available_image;

    bool download_result;
    bool verify_result;
    bool install_result;
    bool health_check_result;

    uint32_t download_calls;
    uint32_t verify_calls;
    uint32_t install_calls;
    uint32_t reboot_calls;
    uint32_t health_check_calls;
} ota_mock_state_t;

void ota_mock_state_init(ota_mock_state_t *state);

/** Ops table bound to an ota_mock_state_t* passed as ctx. */
extern const ota_manager_ops_t OTA_MOCK_OPS;

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_OTA_MOCK_OPS_H */
