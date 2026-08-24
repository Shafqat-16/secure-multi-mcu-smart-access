#include "lock_sm.h"
#include "fsm.h"

/* ------------------------------------------------------------------------
 * Transition table.
 *
 * Every row is a *physically legal* transition. Anything not listed here
 * is rejected by fsm_step() with MCU_ERR_STATE_TRANSITION -- for most
 * events that means "illegal, tell the caller", but for a handful of
 * events (LOCK_EVT_COMM_TIMEOUT, LOCK_EVT_INVALID_COMMAND) the *absence*
 * of a row for the current state is itself the desired safe behaviour
 * ("stay where you are"), and lock_sm_handle_event() interprets a
 * rejection of exactly those two events as an intentional no-op rather
 * than an error. See lock_sm.h for the numbered safety invariants this
 * table is designed around.
 * ------------------------------------------------------------------------ */
static const fsm_transition_t LOCK_TRANSITIONS[] = {
    /* --- Normal unlock path --- */
    { LOCK_STATE_LOCKED,    LOCK_EVT_CMD_UNLOCK,                          LOCK_STATE_UNLOCKING },
    { LOCK_STATE_UNLOCKING, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED,         LOCK_STATE_UNLOCKED  },
    { LOCK_STATE_UNLOCKING, LOCK_EVT_ACTUATOR_TIMEOUT,                    LOCK_STATE_FAULT     },
    { LOCK_STATE_UNLOCKING, LOCK_EVT_ACTUATOR_FAULT,                      LOCK_STATE_FAULT     },

    /* --- Normal lock path (only reachable when the door is confirmed
     * closed -- see the LOCK_EVT_CMD_LOCK handling below, which diverts
     * to the *_BLOCKED_DOOR_OPEN row instead whenever it is not). --- */
    { LOCK_STATE_UNLOCKED,  LOCK_EVT_CMD_LOCK,                            LOCK_STATE_LOCKING   },
    { LOCK_STATE_LOCKING,   LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED,           LOCK_STATE_LOCKED    },
    { LOCK_STATE_LOCKING,   LOCK_EVT_ACTUATOR_TIMEOUT,                    LOCK_STATE_FAULT     },
    { LOCK_STATE_LOCKING,   LOCK_EVT_ACTUATOR_FAULT,                      LOCK_STATE_FAULT     },

    /* --- Safety invariant #1: can't lock a door that isn't confirmed
     * closed -- divert to JAMMED rather than driving the motor into the
     * strike plate. --- */
    { LOCK_STATE_UNLOCKED,  LOCK_EVT_INTERNAL_LOCK_BLOCKED_DOOR_OPEN,     LOCK_STATE_JAMMED    },

    /* --- Safety invariant #2: the door opening with no preceding unlock
     * while nominally LOCKED is tamper-adjacent and always surfaced. --- */
    { LOCK_STATE_LOCKED,    LOCK_EVT_INTERNAL_UNEXPECTED_DOOR_OPEN,       LOCK_STATE_FAULT     },

    /* --- Cross-checked sensor disagreement while nominally settled. --- */
    { LOCK_STATE_LOCKED,    LOCK_EVT_SENSOR_DISAGREEMENT,                 LOCK_STATE_JAMMED    },
    { LOCK_STATE_UNLOCKED,  LOCK_EVT_SENSOR_DISAGREEMENT,                 LOCK_STATE_JAMMED    },

    /* --- Safety invariant #3: a dead uplink can force a transition
     * towards FAULT from the two states where staying put would mean
     * remaining trustingly unlocked with no way to receive a further
     * command, but it can NEVER reach/preserve UNLOCKED. LOCKED, LOCKING,
     * JAMMED and FAULT deliberately have no row here: for those, "no
     * legal transition" IS the safe response (stay put). --- */
    { LOCK_STATE_UNLOCKED,  LOCK_EVT_COMM_TIMEOUT,                        LOCK_STATE_FAULT     },
    { LOCK_STATE_UNLOCKING, LOCK_EVT_COMM_TIMEOUT,                        LOCK_STATE_FAULT     },

    /* --- Recovery / maintenance paths. --- */
    { LOCK_STATE_JAMMED,    LOCK_EVT_JAM_CLEARED,                         LOCK_STATE_LOCKED    },
    { LOCK_STATE_JAMMED,    LOCK_EVT_CMD_UNLOCK,                          LOCK_STATE_UNLOCKING },
    { LOCK_STATE_FAULT,     LOCK_EVT_FAULT_CLEARED,                       LOCK_STATE_LOCKED    },

    /* --- Safety invariant #5: watchdog-reset boot verification. lock_sm_init()
     * places the machine in FAULT when booting after a watchdog reset;
     * only an explicit sensor-corroborated confirmation may leave it. --- */
    { LOCK_STATE_FAULT,     LOCK_EVT_BOOT_CONFIRM_LOCKED,                 LOCK_STATE_LOCKED    },
    { LOCK_STATE_FAULT,     LOCK_EVT_BOOT_CONFIRM_UNLOCKED,               LOCK_STATE_UNLOCKED  },
};

static const fsm_definition_t LOCK_FSM = {
    .transitions = LOCK_TRANSITIONS,
    .transition_count = sizeof(LOCK_TRANSITIONS) / sizeof(LOCK_TRANSITIONS[0]),
};

void lock_sm_init(lock_sm_t *sm, event_log_t *log, bool booted_after_watchdog_reset)
{
    if (sm == NULL) {
        return;
    }
    sm->state = booted_after_watchdog_reset ? LOCK_STATE_FAULT : LOCK_STATE_LOCKED;
    sm->door_position = DOOR_STATE_UNKNOWN;
    sm->state_entered_ms = 0;
    sm->pending_request_id = 0;
    sm->last_reason = booted_after_watchdog_reset
                           ? LOCK_REASON_WATCHDOG_RESET_PENDING_VERIFY
                           : LOCK_REASON_COMMANDED;
    sm->log = log;

    if (booted_after_watchdog_reset && log != NULL) {
        event_log_push(log, EVENT_WATCHDOG_RESET, 0, 0);
    }
}

mcu_status_t lock_sm_handle_event(lock_sm_t *sm, lock_event_t evt, uint32_t now_ms,
                                   uint32_t request_id)
{
    if (sm == NULL || evt >= LOCK_EVT_COUNT) {
        /* LOCK_EVT_INTERNAL_* values are synthesized below, never accepted
         * directly from callers. */
        return MCU_ERR_INVALID_ARG;
    }

    lock_event_t effective_evt = evt;

    /* Door-position bookkeeping and the door-related safety guards live
     * here, ahead of the generic fsm_step() call below, exactly like
     * access_control_sm.c's AUTH_FAILURE -> AUTH_LOCKOUT escalation: the
     * table encodes the *legal graph*, this function encodes the
     * *policy* of which effective event a given input maps to. */
    if (evt == LOCK_EVT_DOOR_OPENED) {
        if (sm->door_position == DOOR_STATE_OPEN) {
            return MCU_OK; /* no change; avoid log spam from a noisy sensor */
        }
        sm->door_position = DOOR_STATE_OPEN;
        if (sm->log) {
            event_log_push(sm->log, EVENT_DOOR_OPEN, now_ms, (uint32_t)sm->state);
        }
        if (sm->state != LOCK_STATE_LOCKED) {
            return MCU_OK; /* informational everywhere except LOCKED */
        }
        effective_evt = LOCK_EVT_INTERNAL_UNEXPECTED_DOOR_OPEN;
    } else if (evt == LOCK_EVT_DOOR_CLOSED) {
        if (sm->door_position == DOOR_STATE_CLOSED) {
            return MCU_OK;
        }
        sm->door_position = DOOR_STATE_CLOSED;
        if (sm->log) {
            event_log_push(sm->log, EVENT_DOOR_CLOSED, now_ms, (uint32_t)sm->state);
        }
        return MCU_OK; /* purely informational; never itself an FSM transition */
    } else if (evt == LOCK_EVT_CMD_LOCK) {
        /* Fail-safe: require *positive* confirmation the door is closed.
         * DOOR_STATE_UNKNOWN (nothing reported yet, e.g. very early boot)
         * is treated the same as OPEN -- absence of a CLOSED reading is
         * not proof of anything. */
        if (sm->door_position != DOOR_STATE_CLOSED) {
            effective_evt = LOCK_EVT_INTERNAL_LOCK_BLOCKED_DOOR_OPEN;
        }
    }

    uint8_t next_state_u8;
    mcu_status_t rc = fsm_step(&LOCK_FSM, (uint8_t)sm->state, (uint8_t)effective_evt, &next_state_u8);
    if (rc != MCU_OK) {
        /* For these two events specifically, "no legal transition from
         * here" is the intended safe behaviour (stay put), not an error
         * to propagate -- see the safety invariants in lock_sm.h. */
        if (evt == LOCK_EVT_COMM_TIMEOUT) {
            if (sm->log) {
                event_log_push(sm->log, EVENT_COMMUNICATION_FAILURE, now_ms, (uint32_t)sm->state);
            }
            sm->last_reason = LOCK_REASON_COMM_TIMEOUT;
            return MCU_OK;
        }
        if (evt == LOCK_EVT_INVALID_COMMAND) {
            if (sm->log) {
                event_log_push(sm->log, EVENT_MALFORMED_PACKET, now_ms, (uint32_t)sm->state);
            }
            sm->last_reason = LOCK_REASON_INVALID_COMMAND;
            return MCU_OK;
        }
        return rc;
    }

    lock_state_t old_state = sm->state;
    sm->state = (lock_state_t)next_state_u8;
    sm->state_entered_ms = now_ms;
    if (request_id != 0) {
        sm->pending_request_id = request_id;
    }

    switch (effective_evt) {
    case LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED:
        sm->last_reason = LOCK_REASON_COMMANDED;
        if (sm->log) {
            event_log_push(sm->log, EVENT_LOCK_SUCCESS, now_ms, sm->pending_request_id);
        }
        break;
    case LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED:
        sm->last_reason = LOCK_REASON_COMMANDED;
        if (sm->log) {
            event_log_push(sm->log, EVENT_UNLOCK_SUCCESS, now_ms, sm->pending_request_id);
        }
        break;
    case LOCK_EVT_ACTUATOR_TIMEOUT:
        sm->last_reason = LOCK_REASON_ACTUATOR_TIMEOUT;
        if (sm->log) {
            event_log_push(sm->log, EVENT_MOTOR_FAULT, now_ms, (uint32_t)old_state);
            if (old_state == LOCK_STATE_UNLOCKING) {
                event_log_push(sm->log, EVENT_UNLOCK_DENIED, now_ms, sm->pending_request_id);
            } else if (old_state == LOCK_STATE_LOCKING) {
                event_log_push(sm->log, EVENT_LOCK_DENIED, now_ms, sm->pending_request_id);
            }
        }
        break;
    case LOCK_EVT_ACTUATOR_FAULT:
        sm->last_reason = LOCK_REASON_ACTUATOR_FAULT;
        if (sm->log) {
            event_log_push(sm->log, EVENT_MOTOR_FAULT, now_ms, (uint32_t)old_state);
            if (old_state == LOCK_STATE_UNLOCKING) {
                event_log_push(sm->log, EVENT_UNLOCK_DENIED, now_ms, sm->pending_request_id);
            } else if (old_state == LOCK_STATE_LOCKING) {
                event_log_push(sm->log, EVENT_LOCK_DENIED, now_ms, sm->pending_request_id);
            }
        }
        break;
    case LOCK_EVT_INTERNAL_LOCK_BLOCKED_DOOR_OPEN:
        sm->last_reason = LOCK_REASON_DOOR_OPEN;
        if (sm->log) {
            event_log_push(sm->log, EVENT_LOCK_DENIED, now_ms, sm->pending_request_id);
        }
        break;
    case LOCK_EVT_INTERNAL_UNEXPECTED_DOOR_OPEN:
        /* EVENT_DOOR_OPEN was already logged above when the door-position
         * guard detected the transition; the state change to FAULT is
         * itself how this is "reported upstream" (via MSG_DEVICE_STATUS
         * fault flags / MSG_LOCK_STATUS reason on the next status push). */
        sm->last_reason = LOCK_REASON_UNEXPECTED_DOOR_OPEN;
        break;
    case LOCK_EVT_SENSOR_DISAGREEMENT:
        /* No dedicated "sensor mismatch" event_type_t exists in the
         * shared taxonomy (see common/include/event_log.h); MOTOR_FAULT
         * is the closest available bucket for a mechanical/positional
         * anomaly and is reused deliberately here. The richer
         * FAULT_SENSOR_MISMATCH bit in mcu_fault_flags_t (reported via
         * MSG_DEVICE_STATUS) is where a consumer can disambiguate this
         * from an actual motor timeout if needed. */
        sm->last_reason = LOCK_REASON_SENSOR_DISAGREEMENT;
        if (sm->log) {
            event_log_push(sm->log, EVENT_MOTOR_FAULT, now_ms, (uint32_t)old_state);
        }
        break;
    case LOCK_EVT_JAM_CLEARED:
        sm->last_reason = LOCK_REASON_JAM_CLEARED;
        break;
    case LOCK_EVT_FAULT_CLEARED:
        sm->last_reason = LOCK_REASON_FAULT_CLEARED;
        break;
    case LOCK_EVT_BOOT_CONFIRM_LOCKED:
    case LOCK_EVT_BOOT_CONFIRM_UNLOCKED:
        sm->last_reason = LOCK_REASON_BOOT_VERIFIED;
        break;
    case LOCK_EVT_CMD_LOCK:
    case LOCK_EVT_CMD_UNLOCK:
        sm->last_reason = LOCK_REASON_COMMANDED;
        break;
    default:
        break;
    }

    return MCU_OK;
}

void lock_sm_tick(lock_sm_t *sm, uint32_t now_ms)
{
    if (sm == NULL) {
        return;
    }

    if (sm->state != LOCK_STATE_LOCKING && sm->state != LOCK_STATE_UNLOCKING) {
        return; /* only LOCKING/UNLOCKING have a dwell timeout */
    }

    if ((now_ms - sm->state_entered_ms) >= LOCK_ACTUATOR_TIMEOUT_MS) {
        (void)lock_sm_handle_event(sm, LOCK_EVT_ACTUATOR_TIMEOUT, now_ms, 0);
    }
}

lock_state_t lock_sm_get_state(const lock_sm_t *sm)
{
    return sm->state;
}

lock_door_state_t lock_sm_get_door_position(const lock_sm_t *sm)
{
    return sm->door_position;
}

lock_status_reason_t lock_sm_get_last_reason(const lock_sm_t *sm)
{
    return sm->last_reason;
}

uint32_t lock_sm_get_pending_request_id(const lock_sm_t *sm)
{
    return sm->pending_request_id;
}

const char *lock_sm_state_name(lock_state_t state)
{
    switch (state) {
    case LOCK_STATE_LOCKED:    return "LOCKED";
    case LOCK_STATE_UNLOCKING: return "UNLOCKING";
    case LOCK_STATE_UNLOCKED:  return "UNLOCKED";
    case LOCK_STATE_LOCKING:   return "LOCKING";
    case LOCK_STATE_JAMMED:    return "JAMMED";
    case LOCK_STATE_FAULT:     return "FAULT";
    default:                   return "UNKNOWN";
    }
}

const char *lock_sm_door_state_name(lock_door_state_t state)
{
    switch (state) {
    case DOOR_STATE_UNKNOWN: return "UNKNOWN";
    case DOOR_STATE_CLOSED:  return "CLOSED";
    case DOOR_STATE_OPEN:    return "OPEN";
    default:                 return "UNKNOWN";
    }
}
