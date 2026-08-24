#include "access_control_sm.h"
#include "fsm.h"

static const fsm_transition_t AC_TRANSITIONS[] = {
    { AC_STATE_LOCKED,            AC_EVT_UNLOCK_REQUEST,   AC_STATE_UNLOCK_REQUESTED },
    { AC_STATE_UNLOCK_REQUESTED,  AC_EVT_AUTH_START,       AC_STATE_AUTHENTICATING   },
    { AC_STATE_UNLOCK_REQUESTED,  AC_EVT_TIMEOUT,          AC_STATE_LOCKED           },
    { AC_STATE_AUTHENTICATING,    AC_EVT_AUTH_SUCCESS,     AC_STATE_AUTHORIZED       },
    { AC_STATE_AUTHENTICATING,    AC_EVT_AUTH_FAILURE,     AC_STATE_LOCKED           },
    { AC_STATE_AUTHENTICATING,    AC_EVT_AUTH_LOCKOUT,     AC_STATE_ALARM            },
    { AC_STATE_AUTHENTICATING,    AC_EVT_TIMEOUT,          AC_STATE_LOCKED           },
    { AC_STATE_AUTHORIZED,        AC_EVT_ACTUATOR_CMD_SENT,AC_STATE_UNLOCKING        },
    { AC_STATE_UNLOCKING,         AC_EVT_ACTUATOR_UNLOCKED,AC_STATE_UNLOCKED         },
    { AC_STATE_UNLOCKING,         AC_EVT_ACTUATOR_TIMEOUT, AC_STATE_FAULT            },
    { AC_STATE_UNLOCKING,         AC_EVT_ACTUATOR_FAULT,   AC_STATE_FAULT            },
    { AC_STATE_UNLOCKED,          AC_EVT_LOCK_REQUEST,     AC_STATE_LOCK_REQUESTED   },
    { AC_STATE_UNLOCKED,          AC_EVT_TIMEOUT,          AC_STATE_LOCK_REQUESTED   },
    { AC_STATE_LOCK_REQUESTED,    AC_EVT_ACTUATOR_CMD_SENT,AC_STATE_LOCKING          },
    { AC_STATE_LOCK_REQUESTED,    AC_EVT_TIMEOUT,          AC_STATE_LOCKING          },
    { AC_STATE_LOCKING,           AC_EVT_ACTUATOR_LOCKED,  AC_STATE_LOCKED           },
    { AC_STATE_LOCKING,           AC_EVT_ACTUATOR_TIMEOUT, AC_STATE_FAULT            },
    { AC_STATE_LOCKING,           AC_EVT_ACTUATOR_FAULT,   AC_STATE_FAULT            },
    { AC_STATE_FAULT,             AC_EVT_FAULT_CLEARED,    AC_STATE_LOCKED           },
    { AC_STATE_ALARM,             AC_EVT_ALARM_ACKNOWLEDGED,AC_STATE_LOCKED          },
    /* A tamper event pre-empts any active workflow and forces ALARM. */
    { AC_STATE_LOCKED,            AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_UNLOCK_REQUESTED,  AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_AUTHENTICATING,    AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_AUTHORIZED,        AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_UNLOCKING,         AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_UNLOCKED,          AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_LOCK_REQUESTED,    AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
    { AC_STATE_LOCKING,           AC_EVT_TAMPER_DETECTED,  AC_STATE_ALARM            },
};

static const fsm_definition_t AC_FSM = {
    .transitions = AC_TRANSITIONS,
    .transition_count = sizeof(AC_TRANSITIONS) / sizeof(AC_TRANSITIONS[0]),
};

void access_control_init(access_control_t *ac, event_log_t *log)
{
    ac->state = AC_STATE_LOCKED;
    ac->state_entered_ms = 0;
    ac->pending_request_id = 0;
    ac->failed_auth_attempts = 0;
    ac->lockout_until_ms = 0;
    ac->lockout_duration_ms = 0;
    ac->log = log;
}

bool access_control_is_locked_out(const access_control_t *ac, uint32_t now_ms)
{
    if (ac->lockout_until_ms == 0) {
        return false;
    }
    /* Unsigned subtraction: correct even across a millisecond-counter
     * wrap as long as the actual elapsed time is < ~49.7 days. */
    return (int32_t)(ac->lockout_until_ms - now_ms) > 0;
}

uint32_t access_control_lockout_remaining_ms(const access_control_t *ac, uint32_t now_ms)
{
    if (!access_control_is_locked_out(ac, now_ms)) {
        return 0;
    }
    return ac->lockout_until_ms - now_ms;
}

mcu_status_t access_control_handle_event(access_control_t *ac, access_control_event_t evt,
                                          uint32_t now_ms, uint32_t request_id)
{
    if (ac == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    if (evt == AC_EVT_UNLOCK_REQUEST && access_control_is_locked_out(ac, now_ms)) {
        if (ac->log) {
            event_log_push(ac->log, EVENT_UNLOCK_DENIED, now_ms, ac->failed_auth_attempts);
        }
        return MCU_ERR_AUTH_LOCKED_OUT;
    }

    /* Escalate to a lockout once the configured failure threshold is hit;
     * the caller (security/session layer) only ever reports plain
     * AUTH_FAILURE, the state machine owns the threshold policy. */
    access_control_event_t effective_evt = evt;
    if (evt == AC_EVT_AUTH_FAILURE) {
        if (ac->failed_auth_attempts < 0xFFu) {
            ac->failed_auth_attempts++;
        }
        if (ac->failed_auth_attempts >= AUTH_MAX_FAILED_ATTEMPTS) {
            effective_evt = AC_EVT_AUTH_LOCKOUT;
        }
    }

    uint8_t next_state_u8;
    mcu_status_t rc = fsm_step(&AC_FSM, (uint8_t)ac->state, (uint8_t)effective_evt, &next_state_u8);
    if (rc != MCU_OK) {
        return rc;
    }

    access_control_state_t old_state = ac->state;
    ac->state = (access_control_state_t)next_state_u8;
    ac->state_entered_ms = now_ms;
    if (request_id != 0) {
        ac->pending_request_id = request_id;
    }

    switch (effective_evt) {
    case AC_EVT_AUTH_FAILURE:
        if (ac->log) {
            event_log_push(ac->log, EVENT_AUTH_FAILURE, now_ms, ac->failed_auth_attempts);
        }
        break;
    case AC_EVT_AUTH_LOCKOUT:
        ac->lockout_duration_ms = (ac->lockout_duration_ms == 0)
                                       ? AUTH_LOCKOUT_DURATION_MS
                                       : ac->lockout_duration_ms * 2u;
        if (ac->lockout_duration_ms > AUTH_LOCKOUT_MAX_DURATION_MS) {
            ac->lockout_duration_ms = AUTH_LOCKOUT_MAX_DURATION_MS;
        }
        ac->lockout_until_ms = now_ms + ac->lockout_duration_ms;
        if (ac->log) {
            event_log_push(ac->log, EVENT_AUTH_LOCKOUT, now_ms, ac->lockout_duration_ms);
        }
        break;
    case AC_EVT_AUTH_SUCCESS:
        ac->failed_auth_attempts = 0;
        ac->lockout_duration_ms = 0;
        break;
    case AC_EVT_ACTUATOR_UNLOCKED:
        if (ac->log) {
            event_log_push(ac->log, EVENT_UNLOCK_SUCCESS, now_ms, ac->pending_request_id);
        }
        break;
    case AC_EVT_ACTUATOR_LOCKED:
        if (ac->log) {
            event_log_push(ac->log, EVENT_LOCK_SUCCESS, now_ms, ac->pending_request_id);
        }
        break;
    case AC_EVT_ACTUATOR_TIMEOUT:
    case AC_EVT_ACTUATOR_FAULT:
        if (ac->log) {
            event_log_push(ac->log, EVENT_MOTOR_FAULT, now_ms, (uint32_t)old_state);
            if (old_state == AC_STATE_UNLOCKING) {
                event_log_push(ac->log, EVENT_UNLOCK_DENIED, now_ms, ac->pending_request_id);
            } else if (old_state == AC_STATE_LOCKING) {
                event_log_push(ac->log, EVENT_LOCK_DENIED, now_ms, ac->pending_request_id);
            }
        }
        break;
    case AC_EVT_TAMPER_DETECTED:
        if (ac->log) {
            event_log_push(ac->log, EVENT_TAMPER, now_ms, (uint32_t)old_state);
        }
        break;
    default:
        break;
    }

    return MCU_OK;
}

void access_control_tick(access_control_t *ac, uint32_t now_ms)
{
    uint32_t timeout_ms = 0;
    access_control_event_t evt = AC_EVT_TIMEOUT;

    switch (ac->state) {
    case AC_STATE_UNLOCK_REQUESTED: timeout_ms = AC_TIMEOUT_UNLOCK_REQUESTED_MS; break;
    case AC_STATE_AUTHENTICATING:   timeout_ms = AC_TIMEOUT_AUTHENTICATING_MS;   break;
    case AC_STATE_UNLOCKED:         timeout_ms = AC_TIMEOUT_UNLOCKED_HOLD_MS;    break;
    case AC_STATE_LOCK_REQUESTED:   timeout_ms = AC_TIMEOUT_LOCK_REQUESTED_MS;   break;
    case AC_STATE_UNLOCKING:        timeout_ms = AC_TIMEOUT_UNLOCKING_MS; evt = AC_EVT_ACTUATOR_TIMEOUT; break;
    case AC_STATE_LOCKING:          timeout_ms = AC_TIMEOUT_LOCKING_MS;   evt = AC_EVT_ACTUATOR_TIMEOUT; break;
    default:
        return; /* LOCKED / AUTHORIZED / FAULT / ALARM have no dwell timeout */
    }

    if (timeout_ms != 0 && (now_ms - ac->state_entered_ms) >= timeout_ms) {
        (void)access_control_handle_event(ac, evt, now_ms, 0);
    }
}

access_control_state_t access_control_get_state(const access_control_t *ac)
{
    return ac->state;
}

const char *access_control_state_name(access_control_state_t state)
{
    switch (state) {
    case AC_STATE_LOCKED:           return "LOCKED";
    case AC_STATE_UNLOCK_REQUESTED: return "UNLOCK_REQUESTED";
    case AC_STATE_AUTHENTICATING:   return "AUTHENTICATING";
    case AC_STATE_AUTHORIZED:       return "AUTHORIZED";
    case AC_STATE_UNLOCKING:        return "UNLOCKING";
    case AC_STATE_UNLOCKED:         return "UNLOCKED";
    case AC_STATE_LOCK_REQUESTED:   return "LOCK_REQUESTED";
    case AC_STATE_LOCKING:          return "LOCKING";
    case AC_STATE_FAULT:            return "FAULT";
    case AC_STATE_ALARM:            return "ALARM";
    default:                        return "UNKNOWN";
    }
}
