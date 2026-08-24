#include "actuator.h"
#include <stddef.h>

mcu_status_t actuator_init(actuator_t *act, const actuator_ops_t *ops, void *ctx)
{
    if (act == NULL || ops == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (ops->drive_lock == NULL || ops->drive_unlock == NULL ||
        ops->stop == NULL || ops->get_position == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    act->ops = ops;
    act->ctx = ctx;
    return MCU_OK;
}

mcu_status_t actuator_drive_lock(actuator_t *act)
{
    if (act == NULL || act->ops == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    return act->ops->drive_lock(act->ctx);
}

mcu_status_t actuator_drive_unlock(actuator_t *act)
{
    if (act == NULL || act->ops == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    return act->ops->drive_unlock(act->ctx);
}

mcu_status_t actuator_stop(actuator_t *act)
{
    if (act == NULL || act->ops == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    return act->ops->stop(act->ctx);
}

actuator_position_t actuator_get_position(actuator_t *act)
{
    if (act == NULL || act->ops == NULL) {
        return ACTUATOR_POSITION_UNKNOWN;
    }
    return act->ops->get_position(act->ctx);
}
