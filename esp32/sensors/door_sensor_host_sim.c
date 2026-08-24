#include "door_sensor_host_sim.h"
#include <stddef.h>

void door_sensor_host_sim_init(door_sensor_host_sim_t *sim, door_sensor_reading_t initial_reading)
{
    if (sim == NULL) {
        return;
    }
    sim->reading = initial_reading;
}

void door_sensor_host_sim_set(door_sensor_host_sim_t *sim, door_sensor_reading_t reading)
{
    if (sim == NULL) {
        return;
    }
    sim->reading = reading;
}

static door_sensor_reading_t sim_read(void *ctx)
{
    door_sensor_host_sim_t *sim = (door_sensor_host_sim_t *)ctx;
    if (sim == NULL) {
        return DOOR_SENSOR_FAULT;
    }
    return sim->reading;
}

static const door_sensor_ops_t HOST_SIM_OPS = {
    .read = sim_read,
};

const door_sensor_ops_t *door_sensor_host_sim_ops(void)
{
    return &HOST_SIM_OPS;
}
