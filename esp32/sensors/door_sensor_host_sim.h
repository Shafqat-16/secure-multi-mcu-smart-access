/**
 * @file door_sensor_host_sim.h
 * @brief Settable, fault-injectable door sensor backend for host unit
 *        tests (see esp32/tests/test_door_sensor_host_sim.c and
 *        test_safety_monitor.c).
 */
#ifndef DOOR_SENSOR_HOST_SIM_H
#define DOOR_SENSOR_HOST_SIM_H

#include "door_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct door_sensor_host_sim {
    door_sensor_reading_t reading;
} door_sensor_host_sim_t;

void door_sensor_host_sim_init(door_sensor_host_sim_t *sim, door_sensor_reading_t initial_reading);

/** Directly set the next value read() will return -- simulates the door
 *  physically moving or a fault condition appearing/clearing. */
void door_sensor_host_sim_set(door_sensor_host_sim_t *sim, door_sensor_reading_t reading);

/** Returns the static ops vtable to pass to door_sensor_init(); ctx must
 *  be a pointer to a caller-owned, initialized door_sensor_host_sim_t. */
const door_sensor_ops_t *door_sensor_host_sim_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* DOOR_SENSOR_HOST_SIM_H */
