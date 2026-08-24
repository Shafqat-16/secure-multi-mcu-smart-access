/**
 * @file actuator_host_sim.h
 * @brief Deterministic, fault-injectable actuator backend for host unit
 *        tests (see esp32/tests/test_actuator_host_sim.c and
 *        test_lock_sm.c / test_safety_monitor.c which drive lock_sm and
 *        safety_monitor end-to-end through this backend).
 *
 * Motor travel time is modeled as a fixed number of get_position() polls
 * rather than wall-clock time, so tests are deterministic and independent
 * of any timer: call get_position() N times (e.g. once per simulated
 * safety_monitor_tick()) and the simulated bolt arrives at its target.
 */
#ifndef ACTUATOR_HOST_SIM_H
#define ACTUATOR_HOST_SIM_H

#include "actuator.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Number of get_position() polls a normal (fault-free) motion takes to
 *  complete. Chosen small so tests stay fast; the exact value has no
 *  bearing on real hardware timing. */
#define ACTUATOR_SIM_TRAVEL_POLLS 3u

typedef enum actuator_sim_fault {
    ACTUATOR_SIM_FAULT_NONE = 0, /**< Completes normally after ACTUATOR_SIM_TRAVEL_POLLS polls. */
    ACTUATOR_SIM_FAULT_STUCK,    /**< "Stuck motor" / "never completes": get_position() reports
                                   *   ACTUATOR_POSITION_MOVING forever once a drive_* command is
                                   *   issued, exercising the caller's own actuator-timeout logic
                                   *   (lock_sm_tick()) rather than any timeout inside this sim. */
    ACTUATOR_SIM_FAULT_HARD,     /**< Driver-detected stall/overcurrent: reports MOVING for the
                                   *   first poll, then ACTUATOR_POSITION_FAULT from then on. */
} actuator_sim_fault_t;

typedef struct actuator_host_sim {
    actuator_position_t   position;
    actuator_position_t   target;
    uint8_t                polls_remaining;
    actuator_sim_fault_t   fault_mode;
    uint32_t               drive_lock_calls;   /**< Diagnostics for tests. */
    uint32_t               drive_unlock_calls;
    uint32_t               stop_calls;
} actuator_host_sim_t;

/** Initialize the simulated backend, idle at `initial_position`. */
void actuator_host_sim_init(actuator_host_sim_t *sim, actuator_position_t initial_position);

/** Inject a fault mode; takes effect on the next drive_lock()/drive_unlock(). */
void actuator_host_sim_set_fault(actuator_host_sim_t *sim, actuator_sim_fault_t mode);

/** Returns the static ops vtable to pass to actuator_init(); ctx must be
 *  a pointer to a caller-owned, initialized actuator_host_sim_t. */
const actuator_ops_t *actuator_host_sim_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* ACTUATOR_HOST_SIM_H */
