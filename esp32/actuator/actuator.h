/**
 * @file actuator.h
 * @brief Platform-independent abstraction over the physical lock
 *        actuator (motor/solenoid + position feedback).
 *
 * lock_sm.c and the command-validation layer never touch hardware
 * directly -- they only ever see this small ops vtable, which is
 * implemented once per backend:
 *   - actuator_host_sim.c   : deterministic, fault-injectable backend for
 *                             host unit tests (see esp32/tests).
 *   - actuator_esp32_ledc.c : ESP-IDF v5.x driver/ledc.h based backend for
 *                             real hardware. NOT build-verified in this
 *                             environment (no ESP-IDF toolchain available
 *                             here) -- see esp32/README.md.
 *
 * All operations are non-blocking by design: drive_lock()/drive_unlock()
 * only issue the command (start the motor / assert the solenoid) and
 * return immediately; completion is observed by polling get_position()
 * from safety_monitor_tick(), never by busy-waiting inside this module.
 */
#ifndef ESP32_ACTUATOR_H
#define ESP32_ACTUATOR_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Bolt/motor position as reported by the actuator's own feedback path
 *  (limit switches, encoder, or driver-reported stall/overcurrent). This
 *  is intentionally a *different* signal from the door-position sensor
 *  in sensors/door_sensor.h -- safety_monitor cross-checks the two. */
typedef enum actuator_position {
    ACTUATOR_POSITION_UNKNOWN = 0, /**< No confirmed reading yet (e.g. just after init/stop). */
    ACTUATOR_POSITION_LOCKED,
    ACTUATOR_POSITION_UNLOCKED,
    ACTUATOR_POSITION_MOVING,      /**< In transit towards the last commanded direction. */
    ACTUATOR_POSITION_FAULT,       /**< Driver-detected hard fault (stall/overcurrent/stuck). */
} actuator_position_t;

typedef struct actuator_ops {
    /** Issue a "drive towards locked" command. Must not block. */
    mcu_status_t (*drive_lock)(void *ctx);
    /** Issue a "drive towards unlocked" command. Must not block. */
    mcu_status_t (*drive_unlock)(void *ctx);
    /** De-energize the motor immediately (emergency stop / fault recovery). */
    mcu_status_t (*stop)(void *ctx);
    /** Poll the current bolt/motor position. Must not block. */
    actuator_position_t (*get_position)(void *ctx);
} actuator_ops_t;

typedef struct actuator {
    const actuator_ops_t *ops; /**< Not owned; must outlive this struct. */
    void *ctx;                 /**< Opaque backend context passed to every op. */
} actuator_t;

mcu_status_t actuator_init(actuator_t *act, const actuator_ops_t *ops, void *ctx);

mcu_status_t actuator_drive_lock(actuator_t *act);
mcu_status_t actuator_drive_unlock(actuator_t *act);
mcu_status_t actuator_stop(actuator_t *act);
actuator_position_t actuator_get_position(actuator_t *act);

#ifdef __cplusplus
}
#endif

#endif /* ESP32_ACTUATOR_H */
