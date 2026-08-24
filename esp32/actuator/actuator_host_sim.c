#include "actuator_host_sim.h"
#include <stddef.h>

void actuator_host_sim_init(actuator_host_sim_t *sim, actuator_position_t initial_position)
{
    if (sim == NULL) {
        return;
    }
    sim->position = initial_position;
    sim->target = initial_position;
    sim->polls_remaining = 0;
    sim->fault_mode = ACTUATOR_SIM_FAULT_NONE;
    sim->drive_lock_calls = 0;
    sim->drive_unlock_calls = 0;
    sim->stop_calls = 0;
}

void actuator_host_sim_set_fault(actuator_host_sim_t *sim, actuator_sim_fault_t mode)
{
    if (sim == NULL) {
        return;
    }
    sim->fault_mode = mode;
}

static mcu_status_t sim_start_motion(actuator_host_sim_t *sim, actuator_position_t target)
{
    if (sim == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    sim->target = target;
    sim->position = ACTUATOR_POSITION_MOVING;
    sim->polls_remaining = ACTUATOR_SIM_TRAVEL_POLLS;
    return MCU_OK;
}

static mcu_status_t sim_drive_lock(void *ctx)
{
    actuator_host_sim_t *sim = (actuator_host_sim_t *)ctx;
    if (sim == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    sim->drive_lock_calls++;
    return sim_start_motion(sim, ACTUATOR_POSITION_LOCKED);
}

static mcu_status_t sim_drive_unlock(void *ctx)
{
    actuator_host_sim_t *sim = (actuator_host_sim_t *)ctx;
    if (sim == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    sim->drive_unlock_calls++;
    return sim_start_motion(sim, ACTUATOR_POSITION_UNLOCKED);
}

static mcu_status_t sim_stop(void *ctx)
{
    actuator_host_sim_t *sim = (actuator_host_sim_t *)ctx;
    if (sim == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    sim->stop_calls++;
    /* Emergency stop mid-travel leaves position genuinely indeterminate
     * on real hardware (limit switches not yet reached); model that
     * honestly rather than guessing locked/unlocked. */
    if (sim->position == ACTUATOR_POSITION_MOVING) {
        sim->position = ACTUATOR_POSITION_UNKNOWN;
    }
    sim->polls_remaining = 0;
    return MCU_OK;
}

static actuator_position_t sim_get_position(void *ctx)
{
    actuator_host_sim_t *sim = (actuator_host_sim_t *)ctx;
    if (sim == NULL) {
        return ACTUATOR_POSITION_UNKNOWN;
    }
    if (sim->position != ACTUATOR_POSITION_MOVING) {
        return sim->position; /* idle at a stable/final/fault position */
    }

    switch (sim->fault_mode) {
    case ACTUATOR_SIM_FAULT_STUCK:
        return ACTUATOR_POSITION_MOVING; /* never advances */
    case ACTUATOR_SIM_FAULT_HARD:
        sim->position = ACTUATOR_POSITION_FAULT;
        return sim->position;
    case ACTUATOR_SIM_FAULT_NONE:
    default:
        if (sim->polls_remaining > 0) {
            sim->polls_remaining--;
        }
        if (sim->polls_remaining == 0) {
            sim->position = sim->target;
        }
        return sim->position;
    }
}

static const actuator_ops_t HOST_SIM_OPS = {
    .drive_lock = sim_drive_lock,
    .drive_unlock = sim_drive_unlock,
    .stop = sim_stop,
    .get_position = sim_get_position,
};

const actuator_ops_t *actuator_host_sim_ops(void)
{
    return &HOST_SIM_OPS;
}
