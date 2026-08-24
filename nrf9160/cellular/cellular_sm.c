#include "cellular_sm.h"
#include "fsm.h"

static const fsm_transition_t CELL_TRANSITIONS[] = {
    { CELL_STATE_OFFLINE,      CELL_EVT_POWER_ON,           CELL_STATE_INITIALIZING },

    { CELL_STATE_INITIALIZING, CELL_EVT_MODEM_READY,        CELL_STATE_SEARCHING    },
    { CELL_STATE_INITIALIZING, CELL_EVT_MODEM_INIT_FAILED,  CELL_STATE_ERROR        },

    { CELL_STATE_SEARCHING,    CELL_EVT_NETWORK_FOUND,      CELL_STATE_REGISTERING  },
    { CELL_STATE_SEARCHING,    CELL_EVT_SEARCH_TIMEOUT,     CELL_STATE_ERROR        },

    { CELL_STATE_REGISTERING,  CELL_EVT_REGISTERED,         CELL_STATE_CONNECTED    },
    { CELL_STATE_REGISTERING,  CELL_EVT_REGISTRATION_FAILED,CELL_STATE_ERROR        },
    { CELL_STATE_REGISTERING,  CELL_EVT_REGISTRATION_TIMEOUT,CELL_STATE_ERROR       },

    { CELL_STATE_CONNECTED,    CELL_EVT_DATA_READY,         CELL_STATE_TRANSMITTING },
    { CELL_STATE_CONNECTED,    CELL_EVT_GO_IDLE,             CELL_STATE_IDLE        },
    { CELL_STATE_CONNECTED,    CELL_EVT_CLOUD_UNAVAILABLE,   CELL_STATE_ERROR       },
    { CELL_STATE_CONNECTED,    CELL_EVT_LINK_LOST,           CELL_STATE_ERROR       },
    { CELL_STATE_CONNECTED,    CELL_EVT_SLEEP_REQUEST,       CELL_STATE_SLEEP       },

    { CELL_STATE_TRANSMITTING, CELL_EVT_TX_COMPLETE,         CELL_STATE_IDLE        },
    { CELL_STATE_TRANSMITTING, CELL_EVT_TX_FAILED,           CELL_STATE_ERROR       },
    { CELL_STATE_TRANSMITTING, CELL_EVT_CLOUD_UNAVAILABLE,   CELL_STATE_ERROR       },
    { CELL_STATE_TRANSMITTING, CELL_EVT_LINK_LOST,           CELL_STATE_ERROR       },

    { CELL_STATE_IDLE,         CELL_EVT_DATA_READY,          CELL_STATE_TRANSMITTING},
    { CELL_STATE_IDLE,         CELL_EVT_CLOUD_UNAVAILABLE,   CELL_STATE_ERROR       },
    { CELL_STATE_IDLE,         CELL_EVT_LINK_LOST,           CELL_STATE_ERROR       },
    { CELL_STATE_IDLE,         CELL_EVT_SLEEP_REQUEST,       CELL_STATE_SLEEP       },

    { CELL_STATE_SLEEP,        CELL_EVT_WAKE_IDLE,           CELL_STATE_IDLE        },
    { CELL_STATE_SLEEP,        CELL_EVT_WAKE_TX,             CELL_STATE_TRANSMITTING},
    { CELL_STATE_SLEEP,        CELL_EVT_LINK_LOST,           CELL_STATE_ERROR       },

    { CELL_STATE_ERROR,        CELL_EVT_RECOVER,             CELL_STATE_RECOVERY    },
    { CELL_STATE_ERROR,        CELL_EVT_RESET,               CELL_STATE_OFFLINE     },

    { CELL_STATE_RECOVERY,     CELL_EVT_RETRY,               CELL_STATE_INITIALIZING},
    { CELL_STATE_RECOVERY,     CELL_EVT_RESET,               CELL_STATE_OFFLINE     },
};

static const fsm_definition_t CELL_FSM = {
    .transitions = CELL_TRANSITIONS,
    .transition_count = sizeof(CELL_TRANSITIONS) / sizeof(CELL_TRANSITIONS[0]),
};

/** Events that indicate a connectivity fault worth recording in the audit log. */
static bool is_fault_event(cellular_event_t evt)
{
    switch (evt) {
    case CELL_EVT_MODEM_INIT_FAILED:
    case CELL_EVT_SEARCH_TIMEOUT:
    case CELL_EVT_REGISTRATION_FAILED:
    case CELL_EVT_REGISTRATION_TIMEOUT:
    case CELL_EVT_TX_FAILED:
    case CELL_EVT_CLOUD_UNAVAILABLE:
    case CELL_EVT_LINK_LOST:
        return true;
    default:
        return false;
    }
}

void cellular_sm_init(cellular_sm_t *sm, event_log_t *log)
{
    sm->state = CELL_STATE_OFFLINE;
    sm->state_entered_ms = 0;
    sm->reconnect_attempts = 0;
    sm->backoff_ms = CELLULAR_RECOVERY_BACKOFF_BASE_MS;
    sm->ceiling_logged = false;
    sm->log = log;
}

mcu_status_t cellular_sm_handle_event(cellular_sm_t *sm, cellular_event_t evt, uint32_t now_ms)
{
    if (sm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    /* Bounded-retry gate: once the reconnect ceiling is reached, further
     * CELL_EVT_RECOVER requests are rejected outright and the state
     * machine stays parked in ERROR -- this is what prevents an infinite
     * retry loop. Only an explicit CELL_EVT_RESET (operator/watchdog
     * action) clears the counter and re-arms recovery. */
    if (evt == CELL_EVT_RECOVER && sm->state == CELL_STATE_ERROR &&
        sm->reconnect_attempts >= CELLULAR_MAX_RECONNECT_ATTEMPTS) {
        if (!sm->ceiling_logged && sm->log) {
            event_log_push(sm->log, EVENT_CELLULAR_FAILURE, now_ms, sm->reconnect_attempts);
            sm->ceiling_logged = true;
        }
        return MCU_ERR_RETRY_EXHAUSTED;
    }

    uint8_t next_state_u8;
    mcu_status_t rc = fsm_step(&CELL_FSM, (uint8_t)sm->state, (uint8_t)evt, &next_state_u8);
    if (rc != MCU_OK) {
        return rc;
    }

    cellular_state_t old_state = sm->state;
    sm->state = (cellular_state_t)next_state_u8;
    sm->state_entered_ms = now_ms;

    if (evt == CELL_EVT_RECOVER) {
        /* Escalate the backoff exactly once per recovery attempt, mirroring
         * access_control's lockout-doubling policy. */
        sm->reconnect_attempts++;
        sm->backoff_ms *= 2u;
        if (sm->backoff_ms > CELLULAR_RECOVERY_BACKOFF_MAX_MS) {
            sm->backoff_ms = CELLULAR_RECOVERY_BACKOFF_MAX_MS;
        }
    }

    if (evt == CELL_EVT_REGISTERED && sm->state == CELL_STATE_CONNECTED) {
        /* Successful (re)connection: the fault is resolved, reset policy. */
        sm->reconnect_attempts = 0;
        sm->backoff_ms = CELLULAR_RECOVERY_BACKOFF_BASE_MS;
        sm->ceiling_logged = false;
    }

    if (evt == CELL_EVT_RESET) {
        sm->reconnect_attempts = 0;
        sm->backoff_ms = CELLULAR_RECOVERY_BACKOFF_BASE_MS;
        sm->ceiling_logged = false;
    }

    if (sm->state == CELL_STATE_ERROR && is_fault_event(evt) && sm->log) {
        event_log_push(sm->log, EVENT_CELLULAR_FAILURE, now_ms, (uint32_t)old_state);
    }

    return MCU_OK;
}

void cellular_sm_tick(cellular_sm_t *sm, uint32_t now_ms)
{
    uint32_t dwell = now_ms - sm->state_entered_ms;

    switch (sm->state) {
    case CELL_STATE_INITIALIZING:
        if (dwell >= CELL_TIMEOUT_INITIALIZING_MS) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_MODEM_INIT_FAILED, now_ms);
        }
        break;
    case CELL_STATE_SEARCHING:
        if (dwell >= CELL_TIMEOUT_SEARCHING_MS) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_SEARCH_TIMEOUT, now_ms);
        }
        break;
    case CELL_STATE_REGISTERING:
        if (dwell >= CELL_TIMEOUT_REGISTERING_MS) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_REGISTRATION_TIMEOUT, now_ms);
        }
        break;
    case CELL_STATE_SLEEP:
        if (dwell >= CELL_TIMEOUT_SLEEP_MS) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_WAKE_IDLE, now_ms);
        }
        break;
    case CELL_STATE_ERROR:
        /* Auto-recovery after the current backoff has elapsed. Bounded by
         * the reconnect_attempts ceiling enforced in handle_event(). */
        if (dwell >= sm->backoff_ms) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_RECOVER, now_ms);
        }
        break;
    case CELL_STATE_RECOVERY:
        if (dwell >= CELLULAR_RECOVERY_INIT_DELAY_MS) {
            (void)cellular_sm_handle_event(sm, CELL_EVT_RETRY, now_ms);
        }
        break;
    default:
        break; /* OFFLINE / CONNECTED / TRANSMITTING / IDLE have no dwell timeout */
    }
}

cellular_state_t cellular_sm_get_state(const cellular_sm_t *sm)
{
    return sm->state;
}

uint8_t cellular_sm_reconnect_attempts(const cellular_sm_t *sm)
{
    return sm->reconnect_attempts;
}

bool cellular_sm_reconnect_ceiling_reached(const cellular_sm_t *sm)
{
    return sm->reconnect_attempts >= CELLULAR_MAX_RECONNECT_ATTEMPTS;
}

const char *cellular_sm_state_name(cellular_state_t state)
{
    switch (state) {
    case CELL_STATE_OFFLINE:      return "OFFLINE";
    case CELL_STATE_INITIALIZING: return "INITIALIZING";
    case CELL_STATE_SEARCHING:    return "SEARCHING";
    case CELL_STATE_REGISTERING:  return "REGISTERING";
    case CELL_STATE_CONNECTED:    return "CONNECTED";
    case CELL_STATE_TRANSMITTING: return "TRANSMITTING";
    case CELL_STATE_IDLE:         return "IDLE";
    case CELL_STATE_SLEEP:        return "SLEEP";
    case CELL_STATE_ERROR:        return "ERROR";
    case CELL_STATE_RECOVERY:     return "RECOVERY";
    default:                      return "UNKNOWN";
    }
}
