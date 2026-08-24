#include "ota_sm.h"
#include "fsm.h"
#include <string.h>

static const fsm_transition_t OTA_TRANSITIONS[] = {
    { OTA_STATE_IDLE,        OTA_EVT_CHECK_START,       OTA_STATE_CHECKING   },
    { OTA_STATE_CHECKING,    OTA_EVT_NO_UPDATE,         OTA_STATE_IDLE       },
    { OTA_STATE_CHECKING,    OTA_EVT_UPDATE_FOUND,      OTA_STATE_AVAILABLE  },
    { OTA_STATE_AVAILABLE,   OTA_EVT_DOWNLOAD_START,    OTA_STATE_DOWNLOADING},
    { OTA_STATE_DOWNLOADING, OTA_EVT_DOWNLOAD_COMPLETE, OTA_STATE_VERIFYING  },
    { OTA_STATE_DOWNLOADING, OTA_EVT_DOWNLOAD_FAILED,   OTA_STATE_FAILED     },
    { OTA_STATE_VERIFYING,   OTA_EVT_VERIFY_OK,         OTA_STATE_READY      },
    { OTA_STATE_VERIFYING,   OTA_EVT_VERIFY_FAILED,     OTA_STATE_FAILED     },
    { OTA_STATE_READY,       OTA_EVT_INSTALL_START,     OTA_STATE_INSTALLING },
    { OTA_STATE_INSTALLING,  OTA_EVT_INSTALL_COMPLETE,  OTA_STATE_REBOOTING  },
    { OTA_STATE_INSTALLING,  OTA_EVT_INSTALL_FAILED,    OTA_STATE_FAILED     },
    { OTA_STATE_REBOOTING,   OTA_EVT_REBOOT,            OTA_STATE_VALIDATING },
    { OTA_STATE_VALIDATING,  OTA_EVT_HEALTH_CHECK_OK,   OTA_STATE_SUCCESS    },
    { OTA_STATE_VALIDATING,  OTA_EVT_HEALTH_CHECK_FAILED, OTA_STATE_ROLLBACK },
    { OTA_STATE_SUCCESS,     OTA_EVT_RESET,             OTA_STATE_IDLE       },
    { OTA_STATE_ROLLBACK,    OTA_EVT_RESET,             OTA_STATE_IDLE       },
    { OTA_STATE_FAILED,      OTA_EVT_RESET,             OTA_STATE_IDLE       },
};

static const fsm_definition_t OTA_FSM = {
    OTA_TRANSITIONS, sizeof(OTA_TRANSITIONS) / sizeof(OTA_TRANSITIONS[0])
};

void ota_init(ota_context_t *ctx)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->state = OTA_STATE_IDLE;
    ctx->last_error = OTA_ERROR_NONE;
}

mcu_status_t ota_handle_event(ota_context_t *ctx, ota_event_t evt)
{
    if (ctx == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    /* Bound the VALIDATING <-> (retry) loop: after OTA_MAX_VALIDATION_ATTEMPTS
     * consecutive health-check failures, force rollback instead of allowing
     * an external caller to keep re-attempting installation indefinitely.
     * (The transition table itself has no path back into VALIDATING except
     * via a fresh REBOOTING->REBOOT, so this counter is advisory bookkeeping
     * for the owning task's install-retry policy, not enforced here.) */
    if (evt == OTA_EVT_HEALTH_CHECK_FAILED) {
        if (ctx->validation_attempts < 0xFFu) {
            ctx->validation_attempts++;
        }
        ctx->last_error = OTA_ERROR_HEALTH_CHECK_FAILED;
    }

    uint8_t next;
    mcu_status_t rc = fsm_step(&OTA_FSM, (uint8_t)ctx->state, (uint8_t)evt, &next);
    if (rc != MCU_OK) {
        return rc;
    }

    ctx->state = (ota_state_t)next;

    switch (evt) {
    case OTA_EVT_CHECK_START:
        ctx->progress_percent = 0;
        ctx->last_error = OTA_ERROR_NONE;
        break;
    case OTA_EVT_DOWNLOAD_COMPLETE:
        ctx->progress_percent = 100;
        break;
    case OTA_EVT_DOWNLOAD_FAILED:
        ctx->last_error = OTA_ERROR_DOWNLOAD_CORRUPT;
        break;
    case OTA_EVT_VERIFY_FAILED:
        ctx->last_error = OTA_ERROR_SIGNATURE_INVALID;
        break;
    case OTA_EVT_INSTALL_FAILED:
        ctx->last_error = OTA_ERROR_INSTALL_FAILED;
        break;
    case OTA_EVT_RESET:
        ctx->validation_attempts = 0;
        ctx->progress_percent = 0;
        break;
    default:
        break;
    }
    return MCU_OK;
}

ota_state_t ota_get_state(const ota_context_t *ctx) { return ctx->state; }

const char *ota_state_name(ota_state_t state)
{
    switch (state) {
    case OTA_STATE_IDLE:        return "IDLE";
    case OTA_STATE_CHECKING:    return "CHECKING";
    case OTA_STATE_AVAILABLE:   return "AVAILABLE";
    case OTA_STATE_DOWNLOADING: return "DOWNLOADING";
    case OTA_STATE_VERIFYING:   return "VERIFYING";
    case OTA_STATE_READY:       return "READY";
    case OTA_STATE_INSTALLING:  return "INSTALLING";
    case OTA_STATE_REBOOTING:   return "REBOOTING";
    case OTA_STATE_VALIDATING:  return "VALIDATING";
    case OTA_STATE_SUCCESS:     return "SUCCESS";
    case OTA_STATE_ROLLBACK:    return "ROLLBACK";
    case OTA_STATE_FAILED:      return "FAILED";
    default:                    return "UNKNOWN";
    }
}
