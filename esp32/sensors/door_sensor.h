/**
 * @file door_sensor.h
 * @brief Platform-independent abstraction over the door-position sensor
 *        (reed switch / hall-effect sensor on the door frame).
 *
 * Deliberately has no dependency on safety/lock_sm.h: this module only
 * reports what the sensor sees. It is safety_monitor.c that interprets a
 * door_sensor_reading_t against the lock state machine and decides what
 * it means (see safety/safety_monitor.c and the safety invariants
 * documented in safety/lock_sm.h).
 *
 *   - door_sensor_host_sim.c  : settable/injectable backend for host tests.
 *   - door_sensor_esp32_gpio.c: ESP-IDF v5.x driver/gpio.h based backend for
 *                               real hardware. NOT build-verified in this
 *                               environment -- see esp32/README.md.
 */
#ifndef ESP32_DOOR_SENSOR_H
#define ESP32_DOOR_SENSOR_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum door_sensor_reading {
    DOOR_SENSOR_CLOSED = 0,
    DOOR_SENSOR_OPEN,
    DOOR_SENSOR_FAULT,  /**< Sensor reading is not trustworthy (e.g. wiring
                          *   fault, debounce window not yet settled). Callers
                          *   must not treat this as either CLOSED or OPEN. */
} door_sensor_reading_t;

typedef struct door_sensor_ops {
    /** Poll the current reading. Must not block. */
    door_sensor_reading_t (*read)(void *ctx);
} door_sensor_ops_t;

typedef struct door_sensor {
    const door_sensor_ops_t *ops; /**< Not owned; must outlive this struct. */
    void *ctx;
} door_sensor_t;

mcu_status_t door_sensor_init(door_sensor_t *sensor, const door_sensor_ops_t *ops, void *ctx);
door_sensor_reading_t door_sensor_read(door_sensor_t *sensor);

#ifdef __cplusplus
}
#endif

#endif /* ESP32_DOOR_SENSOR_H */
