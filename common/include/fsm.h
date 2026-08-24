/**
 * @file fsm.h
 * @brief Tiny static transition-table finite state machine engine shared
 *        by every state machine in this project (access control, ESP32
 *        lock/door, nRF9160 cellular, OTA). Guarantees:
 *
 *          - Invalid transitions are rejected (MCU_ERR_STATE_TRANSITION),
 *            never silently applied.
 *          - No dynamic allocation; the transition table is a plain
 *            const array supplied by the caller (usually `static const`
 *            in the owning module), so it lives in flash/rodata.
 *          - Every accepted transition is identifiable by the
 *            (from_state, event) pair that produced it, which callers
 *            attach to event-log records for auditability.
 */
#ifndef MCU_FSM_H
#define MCU_FSM_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct fsm_transition {
    uint8_t from_state;
    uint8_t event;
    uint8_t to_state;
} fsm_transition_t;

typedef struct fsm_definition {
    const fsm_transition_t *transitions;
    size_t transition_count;
} fsm_definition_t;

/**
 * @brief Look up whether (current_state, event) is a legal transition.
 *
 * @return MCU_OK and *out_next_state set if legal;
 *         MCU_ERR_STATE_TRANSITION if no matching table entry exists.
 */
mcu_status_t fsm_step(const fsm_definition_t *def, uint8_t current_state,
                       uint8_t event, uint8_t *out_next_state);

#ifdef __cplusplus
}
#endif

#endif /* MCU_FSM_H */
