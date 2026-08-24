#include "ota_manager.h"
#include <string.h>

void ota_manager_init(ota_manager_t *mgr, const ota_manager_ops_t *ops, void *ctx, event_log_t *log)
{
    ota_init(&mgr->ota);
    mgr->ops = ops;
    mgr->ctx = ctx;
    mgr->log = log;
}

mcu_status_t ota_manager_check_for_update(ota_manager_t *mgr, uint32_t now_ms)
{
    (void)now_ms;
    if (mgr == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    return ota_handle_event(&mgr->ota, OTA_EVT_CHECK_START);
}

mcu_status_t ota_manager_process(ota_manager_t *mgr, uint32_t now_ms)
{
    if (mgr == NULL || mgr->ops == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    ota_event_t evt;

    switch (ota_get_state(&mgr->ota)) {
    case OTA_STATE_IDLE:
        return MCU_OK; /* nothing to do until ota_manager_check_for_update() */

    case OTA_STATE_CHECKING: {
        ota_image_metadata_t md;
        memset(&md, 0, sizeof(md));
        bool found = mgr->ops->check_for_update(mgr->ctx, &md);
        if (found) {
            mgr->ota.pending_image = md;
            evt = OTA_EVT_UPDATE_FOUND;
        } else {
            evt = OTA_EVT_NO_UPDATE;
        }
        break;
    }

    case OTA_STATE_AVAILABLE:
        evt = OTA_EVT_DOWNLOAD_START;
        break;

    case OTA_STATE_DOWNLOADING:
        evt = mgr->ops->download(mgr->ctx, &mgr->ota.pending_image)
                  ? OTA_EVT_DOWNLOAD_COMPLETE : OTA_EVT_DOWNLOAD_FAILED;
        break;

    case OTA_STATE_VERIFYING:
        evt = mgr->ops->verify(mgr->ctx, &mgr->ota.pending_image)
                  ? OTA_EVT_VERIFY_OK : OTA_EVT_VERIFY_FAILED;
        break;

    case OTA_STATE_READY:
        evt = OTA_EVT_INSTALL_START;
        break;

    case OTA_STATE_INSTALLING:
        evt = mgr->ops->install(mgr->ctx) ? OTA_EVT_INSTALL_COMPLETE : OTA_EVT_INSTALL_FAILED;
        break;

    case OTA_STATE_REBOOTING:
        if (mgr->ops->reboot) {
            mgr->ops->reboot(mgr->ctx);
        }
        evt = OTA_EVT_REBOOT;
        break;

    case OTA_STATE_VALIDATING:
        evt = mgr->ops->health_check(mgr->ctx) ? OTA_EVT_HEALTH_CHECK_OK : OTA_EVT_HEALTH_CHECK_FAILED;
        break;

    case OTA_STATE_SUCCESS:
    case OTA_STATE_ROLLBACK:
    case OTA_STATE_FAILED:
        evt = OTA_EVT_RESET;
        break;

    default:
        return MCU_ERR_STATE_TRANSITION;
    }

    mcu_status_t rc = ota_handle_event(&mgr->ota, evt);
    if (rc != MCU_OK) {
        return rc;
    }

    if (mgr->log) {
        switch (ota_get_state(&mgr->ota)) {
        case OTA_STATE_SUCCESS:
            event_log_push(mgr->log, EVENT_FIRMWARE_UPDATE, now_ms, mgr->ota.pending_image.build_id);
            break;
        case OTA_STATE_FAILED:
        case OTA_STATE_ROLLBACK:
            event_log_push(mgr->log, EVENT_FIRMWARE_UPDATE, now_ms, (uint32_t)mgr->ota.last_error);
            break;
        default:
            break;
        }
    }

    return MCU_OK;
}

ota_state_t ota_manager_get_state(const ota_manager_t *mgr)
{
    return ota_get_state(&mgr->ota);
}
