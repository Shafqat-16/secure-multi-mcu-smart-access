/**
 * @file cellular_sm.h
 * @brief Cellular connectivity state machine for the nRF9160 gateway.
 *
 * Owns modem bring-up, network search/registration, the connected/idle/
 * transmitting data-path states, a bounded reconnect-with-backoff recovery
 * path, and a power-saving SLEEP state (design target: LTE-M/NB-IoT PSM or
 * eDRX, see power/power.h). Mirrors the structure of
 * nrf52840/access_control/access_control_sm.h: a static fsm.h transition
 * table, init()/handle_event()/tick()/state_name(), and event-log
 * integration for auditability.
 *
 * Bounded-retry requirement (explicit project requirement, see
 * nrf9160/tests/test_cellular_sm.c): a modem/network fault moves the state
 * machine to ERROR. Recovery is attempted automatically (via
 * cellular_sm_tick()) with an exponentially escalating backoff, exactly
 * like access_control's auth-lockout backoff. After
 * CELLULAR_MAX_RECONNECT_ATTEMPTS consecutive failed recovery cycles, the
 * state machine stops attempting further recovery and remains in ERROR,
 * raising EVENT_CELLULAR_FAILURE exactly once for the ceiling -- it never
 * loops forever. A successful CONNECTED entry resets the counter.
 */
#ifndef NRF9160_CELLULAR_SM_H
#define NRF9160_CELLULAR_SM_H

#include "mcu_types.h"
#include "event_log.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum cellular_state {
    CELL_STATE_OFFLINE = 0,
    CELL_STATE_INITIALIZING,
    CELL_STATE_SEARCHING,
    CELL_STATE_REGISTERING,
    CELL_STATE_CONNECTED,
    CELL_STATE_TRANSMITTING,
    CELL_STATE_IDLE,
    CELL_STATE_SLEEP,
    CELL_STATE_ERROR,
    CELL_STATE_RECOVERY,
    CELL_STATE_COUNT
} cellular_state_t;

typedef enum cellular_event {
    CELL_EVT_POWER_ON = 0,          /* OFFLINE -> INITIALIZING */
    CELL_EVT_MODEM_READY,           /* INITIALIZING -> SEARCHING */
    CELL_EVT_MODEM_INIT_FAILED,     /* INITIALIZING -> ERROR */
    CELL_EVT_NETWORK_FOUND,         /* SEARCHING -> REGISTERING */
    CELL_EVT_SEARCH_TIMEOUT,        /* SEARCHING -> ERROR (network unavailable) */
    CELL_EVT_REGISTERED,            /* REGISTERING -> CONNECTED */
    CELL_EVT_REGISTRATION_FAILED,   /* REGISTERING -> ERROR */
    CELL_EVT_REGISTRATION_TIMEOUT,  /* REGISTERING -> ERROR */
    CELL_EVT_DATA_READY,            /* CONNECTED/IDLE -> TRANSMITTING */
    CELL_EVT_GO_IDLE,               /* CONNECTED -> IDLE (nothing pending) */
    CELL_EVT_TX_COMPLETE,           /* TRANSMITTING -> IDLE */
    CELL_EVT_TX_FAILED,             /* TRANSMITTING -> ERROR */
    CELL_EVT_CLOUD_UNAVAILABLE,     /* CONNECTED/IDLE/TRANSMITTING -> ERROR */
    CELL_EVT_LINK_LOST,             /* any connected substate -> ERROR */
    CELL_EVT_SLEEP_REQUEST,         /* CONNECTED/IDLE -> SLEEP (PSM/eDRX) */
    CELL_EVT_WAKE_IDLE,             /* SLEEP -> IDLE (periodic keep-alive wake) */
    CELL_EVT_WAKE_TX,               /* SLEEP -> TRANSMITTING (urgent data pending) */
    CELL_EVT_RECOVER,               /* ERROR -> RECOVERY (bounded, see .c) */
    CELL_EVT_RETRY,                 /* RECOVERY -> INITIALIZING */
    CELL_EVT_RESET,                 /* ERROR/RECOVERY -> OFFLINE (manual/watchdog reset) */
    CELL_EVT_COUNT
} cellular_event_t;

/** Per-state dwell timeouts, in milliseconds (0 = no tick-driven timeout). */
#define CELL_TIMEOUT_INITIALIZING_MS   10000u
#define CELL_TIMEOUT_SEARCHING_MS      60000u  /* network unavailable ceiling */
#define CELL_TIMEOUT_REGISTERING_MS    30000u
#define CELL_TIMEOUT_SLEEP_MS         120000u  /* periodic eDRX/PSM wake for keep-alive */

/** Bounded reconnect policy -- never retry forever. */
#define CELLULAR_MAX_RECONNECT_ATTEMPTS     5u
#define CELLULAR_RECOVERY_BACKOFF_BASE_MS 5000u
#define CELLULAR_RECOVERY_BACKOFF_MAX_MS 300000u /* 5 minute ceiling */
#define CELLULAR_RECOVERY_INIT_DELAY_MS   1000u  /* RECOVERY -> INITIALIZING delay */

typedef struct cellular_sm {
    cellular_state_t state;
    uint32_t state_entered_ms;
    uint8_t  reconnect_attempts;
    uint32_t backoff_ms;          /* current escalated backoff, resets on success */
    bool     ceiling_logged;      /* EVENT_CELLULAR_FAILURE logged once at ceiling */
    event_log_t *log;             /* not owned; caller-provided */
} cellular_sm_t;

void cellular_sm_init(cellular_sm_t *sm, event_log_t *log);

/**
 * @brief Feed an external event into the state machine.
 *
 * @return MCU_OK if applied, MCU_ERR_STATE_TRANSITION if the event is not
 *         legal from the current state, MCU_ERR_RETRY_EXHAUSTED if
 *         CELL_EVT_RECOVER arrives after the reconnect ceiling has already
 *         been reached (state remains ERROR, no transition applied).
 */
mcu_status_t cellular_sm_handle_event(cellular_sm_t *sm, cellular_event_t evt, uint32_t now_ms);

/**
 * @brief Must be called periodically (e.g. every 100-1000ms from
 *        CellularTask). Synthesizes timeouts and drives the bounded
 *        auto-recovery backoff.
 */
void cellular_sm_tick(cellular_sm_t *sm, uint32_t now_ms);

cellular_state_t cellular_sm_get_state(const cellular_sm_t *sm);
uint8_t cellular_sm_reconnect_attempts(const cellular_sm_t *sm);

/** True once the reconnect ceiling has been reached and no further
 *  automatic recovery will be attempted until an explicit CELL_EVT_RESET. */
bool cellular_sm_reconnect_ceiling_reached(const cellular_sm_t *sm);

const char *cellular_sm_state_name(cellular_state_t state);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_CELLULAR_SM_H */
