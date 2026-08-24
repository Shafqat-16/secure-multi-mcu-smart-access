/**
 * @file access_control_sm.h
 * @brief Formal access-control state machine for the nRF52840.
 *
 * This is the authoritative lock-workflow state machine described in
 * docs/state_machines.md. It knows nothing about BLE, UART framing or
 * cryptography -- it is driven purely by events raised by the layers
 * above/below it (BLE layer, security/session layer, ESP32 communication
 * layer), which keeps it trivially host-testable and keeps "what is the
 * lock currently doing" as a single source of truth.
 *
 * Every transition is looked up in a static table (see fsm.h) so illegal
 * transitions are rejected rather than silently applied, and every
 * accepted transition is written to the shared event log for
 * auditability.
 */
#ifndef ACCESS_CONTROL_SM_H
#define ACCESS_CONTROL_SM_H

#include "mcu_types.h"
#include "event_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum access_control_state {
    AC_STATE_LOCKED = 0,
    AC_STATE_UNLOCK_REQUESTED,
    AC_STATE_AUTHENTICATING,
    AC_STATE_AUTHORIZED,
    AC_STATE_UNLOCKING,
    AC_STATE_UNLOCKED,
    AC_STATE_LOCK_REQUESTED,
    AC_STATE_LOCKING,
    AC_STATE_FAULT,
    AC_STATE_ALARM,
    AC_STATE_COUNT
} access_control_state_t;

typedef enum access_control_event {
    AC_EVT_UNLOCK_REQUEST = 0,
    AC_EVT_LOCK_REQUEST,
    AC_EVT_AUTH_START,
    AC_EVT_AUTH_SUCCESS,
    AC_EVT_AUTH_FAILURE,
    AC_EVT_AUTH_LOCKOUT,
    AC_EVT_ACTUATOR_CMD_SENT,
    AC_EVT_ACTUATOR_UNLOCKED,
    AC_EVT_ACTUATOR_LOCKED,
    AC_EVT_ACTUATOR_TIMEOUT,
    AC_EVT_ACTUATOR_FAULT,
    AC_EVT_TAMPER_DETECTED,
    AC_EVT_FAULT_CLEARED,
    AC_EVT_ALARM_ACKNOWLEDGED,
    AC_EVT_TIMEOUT,
    AC_EVT_COUNT
} access_control_event_t;

/** Per-state dwell timeout, in milliseconds, before AC_EVT_TIMEOUT is
 *  synthesized by access_control_tick(). 0 means "no timeout" (the state
 *  can only be left by an explicit external event). */
#define AC_TIMEOUT_UNLOCK_REQUESTED_MS  5000u  /* waiting for auth to start */
#define AC_TIMEOUT_AUTHENTICATING_MS    5000u  /* challenge/response round trip */
#define AC_TIMEOUT_UNLOCKED_HOLD_MS    10000u  /* auto re-lock after unlock */
#define AC_TIMEOUT_LOCK_REQUESTED_MS    2000u
#define AC_TIMEOUT_UNLOCKING_MS         4000u  /* actuator command ack */
#define AC_TIMEOUT_LOCKING_MS           4000u

typedef struct access_control {
    access_control_state_t state;
    uint32_t state_entered_ms;
    uint32_t pending_request_id;
    uint8_t  failed_auth_attempts;
    uint32_t lockout_until_ms;      /* 0 = not locked out */
    uint32_t lockout_duration_ms;   /* current backoff duration, escalates */
    event_log_t *log;               /* not owned; caller-provided */
} access_control_t;

void access_control_init(access_control_t *ac, event_log_t *log);

/**
 * @brief Feed an external event into the state machine.
 *
 * @param now_ms  Current monotonic time in milliseconds (caller-supplied
 *                so the module stays platform independent and testable).
 * @param request_id Optional correlation id (e.g. BLE request), stored
 *                for echoing back in MSG_LOCK_STATUS; pass 0 if unused.
 * @return MCU_OK if the transition was legal and applied,
 *         MCU_ERR_STATE_TRANSITION if the event is not valid in the
 *         current state (state is left unchanged),
 *         MCU_ERR_AUTH_LOCKED_OUT if AC_EVT_UNLOCK_REQUEST arrives while
 *         a lockout is active.
 */
mcu_status_t access_control_handle_event(access_control_t *ac, access_control_event_t evt,
                                          uint32_t now_ms, uint32_t request_id);

/**
 * @brief Must be called periodically (e.g. every 100ms from AccessControlTask).
 *        Synthesizes AC_EVT_TIMEOUT when the current state has overstayed
 *        its configured dwell time.
 */
void access_control_tick(access_control_t *ac, uint32_t now_ms);

access_control_state_t access_control_get_state(const access_control_t *ac);

/** True if a failed-authentication lockout is currently in effect. */
bool access_control_is_locked_out(const access_control_t *ac, uint32_t now_ms);

/** Milliseconds remaining in the current lockout, 0 if not locked out. */
uint32_t access_control_lockout_remaining_ms(const access_control_t *ac, uint32_t now_ms);

const char *access_control_state_name(access_control_state_t state);

#ifdef __cplusplus
}
#endif

#endif /* ACCESS_CONTROL_SM_H */
