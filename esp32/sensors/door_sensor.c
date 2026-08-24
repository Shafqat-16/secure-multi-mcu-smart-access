#include "door_sensor.h"
#include <stddef.h>

mcu_status_t door_sensor_init(door_sensor_t *sensor, const door_sensor_ops_t *ops, void *ctx)
{
    if (sensor == NULL || ops == NULL || ops->read == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    sensor->ops = ops;
    sensor->ctx = ctx;
    return MCU_OK;
}

door_sensor_reading_t door_sensor_read(door_sensor_t *sensor)
{
    if (sensor == NULL || sensor->ops == NULL) {
        return DOOR_SENSOR_FAULT;
    }
    return sensor->ops->read(sensor->ctx);
}
