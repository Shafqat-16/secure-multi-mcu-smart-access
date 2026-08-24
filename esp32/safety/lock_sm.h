/**
 * @file lock_sm.h
 * @brief Authoritative lock/door state machine for the ESP32 physical
 *        actuator controller.
 *
 * This is the safety-critical core of the ESP32 subsystem: it is the
 * single source of truth for "what is the deadbolt currently doing",
 * built on the shared static-transition-table engine in fsm.h exactly
 * like nrf52840/access_control/access_control_sm.c. It knows nothing
 * about UART framing, the nRF52840 link or GPIO/LEDC -- it is driven
 * purely by events raised by the layers around it (command_validator,
 * actuator polling, door_sensor polling, safety_monitor, the comms
 * link's timeout/retry logic), which keeps it host-testable and keeps
 * the safety invariants below enforceable in one place.
 *
 * Safety invariants enforced by this module (see lock_sm.c for the
 * transition table that encodes each one):
 *
 *   1. A LOCK command is only ever allowed to drive the motor when the
 *      door is POSITIVELY CONFIRMED closed. If the door is open, or the
 *      door position has never been reported (DOOR_STATE_UNKNOWN), the
 *      command is diverted to LOCK_STATE_JAMMED rather than driving the
 *      bolt into an open strike plate. This is a deliberate fail-safe
 *      choice: "not known to be open" is treated the same as "open",
 *      because a bare absence of a CLOSED reading is not proof of
 *      anything.
 *   2. The door opening while the state machine believes it is LOCKED
 *      is tamper-adjacent and can never be silently accepted: it always
 *      forces LOCK_STATE_FAULT so the condition is surfaced upstream
 *      (via MSG_DEVICE_STATUS fault flags / MSG_EVENT), never merely
 *      recorded and ignored.
 *   3. A communication timeout from the nRF52840 link can NEVER cause
 *      an implicit transition into LOCK_STATE_UNLOCKED. The only two
 *      destinations reachable from a comms failure are "stay where you
 *      are" (already-safe states: LOCKED, LOCKING, JAMMED, FAULT) or
 *      LOCK_STATE_FAULT (from UNLOCKED/UNLOCKING, where remaining
 *      trustingly unlocked/unlocking with a dead uplink is not
 *      acceptable). See test_lock_sm.c for the test that pins this down.
 *   4. Malformed/invalid commands that reach this layer (defensively --
 *      command_validator should already have filtered them) are
 *      rejected without crashing and without any state change.
 *   5. After a watchdog reset the machine boots into LOCK_STATE_FAULT
 *      ("untrusted") rather than assuming the last known state was
 *      LOCKED; only an explicit sensor-corroborated confirmation event
 *      is allowed to leave that state, per lock_sm_init().
 */
#ifndef LOCK_SM_H
#define LOCK_SM_H

#include "mcu_types.h"
#include "event_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum lock_state {
    LOCK_STATE_LOCKED = 0,   /**< Bolt confirmed engaged, door not moving. */
    LOCK_STATE_UNLOCKING,    /**< Actuator commanded to retract, awaiting confirmation. */
    LOCK_STATE_UNLOCKED,     /**< Bolt confirmed retracted. */
    LOCK_STATE_LOCKING,      /**< Actuator commanded to engage, awaiting confirmation. */
    LOCK_STATE_JAMMED,       /**< Mechanism cannot complete the requested motion (e.g. door
                               *   open, or a bolt/door sensor disagreement) -- needs the
                               *   physical condition resolved before it can proceed. */
    LOCK_STATE_FAULT,        /**< Motor/comm/tamper fault or unverified post-reset state --
                               *   needs an explicit recovery/confirmation event to leave. */
    LOCK_STATE_COUNT
} lock_state_t;

/** Door position as reported by the door sensor, tracked as a guard
 *  input to this state machine rather than as a primary FSM state (the
 *  door can open/close in almost any lock state; only its *interaction*
 *  with lock state matters, which is handled explicitly below). */
typedef enum lock_door_state {
    DOOR_STATE_UNKNOWN = 0, /**< No confirmed reading yet (e.g. since boot). */
    DOOR_STATE_CLOSED,
    DOOR_STATE_OPEN,
} lock_door_state_t;

typedef enum lock_event {
    LOCK_EVT_CMD_LOCK = 0,                 /**< Validated LOCK command accepted by command_validator. */
    LOCK_EVT_CMD_UNLOCK,                   /**< Validated UNLOCK command accepted by command_validator. */
    LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED,    /**< Actuator/position feedback confirms bolt engaged. */
    LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED,  /**< Actuator/position feedback confirms bolt retracted. */
    LOCK_EVT_ACTUATOR_TIMEOUT,             /**< Motor did not complete within LOCK_ACTUATOR_TIMEOUT_MS. */
    LOCK_EVT_ACTUATOR_FAULT,               /**< Actuator driver reports a hard fault mid-motion. */
    LOCK_EVT_DOOR_OPENED,                  /**< Door sensor reports OPEN (any lock state). */
    LOCK_EVT_DOOR_CLOSED,                  /**< Door sensor reports CLOSED (any lock state). */
    LOCK_EVT_SENSOR_DISAGREEMENT,          /**< safety_monitor: settled state disagrees with
                                             *   cross-checked actuator/door sensor readings. */
    LOCK_EVT_COMM_TIMEOUT,                 /**< Link/heartbeat to the nRF52840 timed out. */
    LOCK_EVT_INVALID_COMMAND,              /**< Defensive: malformed/unsupported command reached
                                             *   this layer (command_validator should already have
                                             *   rejected it -- this is a belt-and-braces path). */
    LOCK_EVT_JAM_CLEARED,                  /**< Maintenance/recovery: jam condition resolved and
                                             *   sensors re-verified before calling this. */
    LOCK_EVT_FAULT_CLEARED,                /**< Maintenance/recovery: fault condition resolved. */
    LOCK_EVT_BOOT_CONFIRM_LOCKED,          /**< Post-watchdog-reset: sensors positively confirm the
                                             *   bolt is actually locked. */
    LOCK_EVT_BOOT_CONFIRM_UNLOCKED,        /**< Post-watchdog-reset: sensors positively confirm the
                                             *   bolt is actually unlocked. */
    LOCK_EVT_COUNT,

    /* Internal-only effective events, never passed in by callers directly
     * (lock_sm_handle_event() synthesizes these from the public events
     * above based on tracked guard state). Exposed in the header only so
     * the transition table and lock_sm_state_name()-style debug helpers
     * in lock_sm.c can reference them; callers should not use these. */
    LOCK_EVT_INTERNAL_LOCK_BLOCKED_DOOR_OPEN = LOCK_EVT_COUNT,
    LOCK_EVT_INTERNAL_UNEXPECTED_DOOR_OPEN,
    LOCK_EVT_INTERNAL_COUNT
} lock_event_t;

/** Reason code mirrored into msg_lock_status_t.reason so the nRF52840 /
 *  mobile app can render *why* the state changed, not just what it is. */
typedef enum lock_status_reason {
    LOCK_REASON_COMMANDED = 0,     /**< Normal command-driven transition. */
    LOCK_REASON_ACTUATOR_TIMEOUT,
    LOCK_REASON_ACTUATOR_FAULT,
    LOCK_REASON_DOOR_OPEN,         /**< LOCK command blocked: door not confirmed closed. */
    LOCK_REASON_UNEXPECTED_DOOR_OPEN, /**< Door opened while nominally LOCKED. */
    LOCK_REASON_SENSOR_DISAGREEMENT,
    LOCK_REASON_COMM_TIMEOUT,
    LOCK_REASON_INVALID_COMMAND,
    LOCK_REASON_JAM_CLEARED,
    LOCK_REASON_FAULT_CLEARED,
    LOCK_REASON_BOOT_VERIFIED,
    LOCK_REASON_WATCHDOG_RESET_PENDING_VERIFY,
} lock_status_reason_t;

/** Actuator command dwell timeout: how long LOCKING/UNLOCKING may remain
 *  in progress before lock_sm_tick() synthesizes LOCK_EVT_ACTUATOR_TIMEOUT.
 *  Mirrors the magnitude used by nrf52840/access_control's actuator
 *  dwell timeouts (docs/state_machines.md); named here rather than
 *  inlined so the policy is visible and adjustable in one place. */
#define LOCK_ACTUATOR_TIMEOUT_MS 4000u

typedef struct lock_sm {
    lock_state_t       state;
    lock_door_state_t  door_position;
    uint32_t            state_entered_ms;
    uint32_t            pending_request_id; /**< Correlates the in-flight command with its result. */
    lock_status_reason_t last_reason;
    event_log_t        *log; /**< Not owned; caller-provided (see storage/local_event_buffer.h). */
} lock_sm_t;

/**
 * @brief Initialize the state machine.
 *
 * @param sm    State machine to initialize.
 * @param log   Event log to record transitions into (not owned/copied).
 * @param booted_after_watchdog_reset  Pass true when this boot followed an
 *              unexpected reset (watchdog, brown-out, panic). When true the
 *              machine starts in LOCK_STATE_FAULT rather than assuming the
 *              previous LOCKED state is still valid; only
 *              LOCK_EVT_BOOT_CONFIRM_LOCKED/UNLOCKED (fed once the door and
 *              actuator sensors have been polled at least once) may leave
 *              it. A normal cold boot starts in LOCK_STATE_LOCKED, matching
 *              the project-wide convention (see access_control_sm.c).
 */
void lock_sm_init(lock_sm_t *sm, event_log_t *log, bool booted_after_watchdog_reset);

/**
 * @brief Feed an external event into the state machine.
 *
 * @param now_ms      Current monotonic time in milliseconds (caller-supplied
 *                    so the module stays platform-independent and testable).
 * @param request_id  Optional correlation id (from msg_lock_command_t),
 *                    stored for echoing back in MSG_LOCK_STATUS; pass 0 if
 *                    not applicable to this event.
 * @return MCU_OK if the event was accepted (this includes events that are
 *         legitimately absorbed with no state change, e.g. a comms timeout
 *         while already LOCKED, or a rejected invalid command -- both are
 *         MCU_OK because they were handled correctly, not because a
 *         transition occurred); MCU_ERR_STATE_TRANSITION if the event is
 *         not valid in the current state at all (state is left unchanged).
 */
mcu_status_t lock_sm_handle_event(lock_sm_t *sm, lock_event_t evt, uint32_t now_ms,
                                   uint32_t request_id);

/**
 * @brief Must be called periodically (e.g. every 50-100ms from SafetyTask
 *        or safety_monitor_tick()). Synthesizes LOCK_EVT_ACTUATOR_TIMEOUT
 *        when LOCKING/UNLOCKING has overstayed LOCK_ACTUATOR_TIMEOUT_MS.
 *        Bounded, non-blocking -- safe to call from a tight periodic task.
 */
void lock_sm_tick(lock_sm_t *sm, uint32_t now_ms);

lock_state_t lock_sm_get_state(const lock_sm_t *sm);
lock_door_state_t lock_sm_get_door_position(const lock_sm_t *sm);
lock_status_reason_t lock_sm_get_last_reason(const lock_sm_t *sm);
uint32_t lock_sm_get_pending_request_id(const lock_sm_t *sm);

const char *lock_sm_state_name(lock_state_t state);
const char *lock_sm_door_state_name(lock_door_state_t state);

#ifdef __cplusplus
}
#endif

#endif /* LOCK_SM_H */
