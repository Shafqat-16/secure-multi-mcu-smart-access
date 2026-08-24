#include "fsm.h"

mcu_status_t fsm_step(const fsm_definition_t *def, uint8_t current_state,
                       uint8_t event, uint8_t *out_next_state)
{
    if (def == NULL || out_next_state == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < def->transition_count; i++) {
        if (def->transitions[i].from_state == current_state &&
            def->transitions[i].event == event) {
            *out_next_state = def->transitions[i].to_state;
            return MCU_OK;
        }
    }
    return MCU_ERR_STATE_TRANSITION;
}
