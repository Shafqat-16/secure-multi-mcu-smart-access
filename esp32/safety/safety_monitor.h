/**
 * @file safety_monitor.h
 * @brief Periodic, tick-driven cross-check between the lock state
 *        machine's belief about the world and what the physical sensors
 *        actually report.
 *
 * This is the single entry point the SafetyTask (see
 * platform/main/app_main.c) calls every tick. It never blocks and does a
 * bounded amount of work per call:
 *   1. Ages out any in-flight actuator command (LOCK_ACTUATOR_TIMEOUT_MS),
 *      by delegating to lock_sm_tick().
 *   2. Polls the door-position sensor and feeds confirmed open/closed
 *      readings into the lock state machine, which itself enforces the
 *      "door open while LOCKED" safety invariant (see safety/lock_sm.h).
 *   3. Cross-checks the actuator's own position feedback against the
 *      lock state machine's settled belief (LOCKED/UNLOCKED) and forces
 *      LOCK_STATE_JAMMED on disagreement.
 */
#ifndef SAFETY_MONITOR_H
#define SAFETY_MONITOR_H

#include "mcu_types.h"
#include "lock_sm.h"
#include "actuator.h"
#include "door_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct safety_monitor {
    lock_sm_t     *lock_sm;     /**< Not owned. */
    actuator_t    *actuator;    /**< Not owned; may be NULL to skip actuator cross-checks. */
    door_sensor_t *door_sensor; /**< Not owned; may be NULL to skip door polling. */
} safety_monitor_t;

mcu_status_t safety_monitor_init(safety_monitor_t *mon, lock_sm_t *sm, actuator_t *act,
                                  door_sensor_t *door);

/**
 * @brief Must be called periodically (e.g. every 50-100ms from
 *        SafetyTask). Bounded, non-blocking.
 */
void safety_monitor_tick(safety_monitor_t *mon, uint32_t now_ms);

#ifdef __cplusplus
}
#endif

#endif /* SAFETY_MONITOR_H */
