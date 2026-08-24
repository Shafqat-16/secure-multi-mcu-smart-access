#include "safety_monitor.h"
#include <stddef.h>

mcu_status_t safety_monitor_init(safety_monitor_t *mon, lock_sm_t *sm, actuator_t *act,
                                  door_sensor_t *door)
{
    if (mon == NULL || sm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    mon->lock_sm = sm;
    mon->actuator = act;
    mon->door_sensor = door;
    return MCU_OK;
}

void safety_monitor_tick(safety_monitor_t *mon, uint32_t now_ms)
{
    if (mon == NULL || mon->lock_sm == NULL) {
        return;
    }

    /* 1. Bounded actuator command timeout -- never a blocking wait, just
     *    a dwell-time check against the last recorded state-entry time. */
    lock_sm_tick(mon->lock_sm, now_ms);

    /* 2. Door position sensor -> lock_sm. lock_sm itself decides whether
     *    a given transition is safety-relevant (e.g. door opening while
     *    LOCKED forces FAULT); this layer only forwards a *trustworthy*
     *    reading. DOOR_SENSOR_FAULT is deliberately NOT translated into
     *    either DOOR_OPEN or DOOR_CLOSED -- an untrustworthy sensor must
     *    never be allowed to silently clear (or silently trigger) a
     *    safety invariant. */
    if (mon->door_sensor != NULL) {
        door_sensor_reading_t reading = door_sensor_read(mon->door_sensor);
        if (reading == DOOR_SENSOR_OPEN) {
            (void)lock_sm_handle_event(mon->lock_sm, LOCK_EVT_DOOR_OPENED, now_ms, 0);
        } else if (reading == DOOR_SENSOR_CLOSED) {
            (void)lock_sm_handle_event(mon->lock_sm, LOCK_EVT_DOOR_CLOSED, now_ms, 0);
        }
    }

    /* 3. Cross-check the actuator's own position feedback against the
     *    lock_sm's settled belief. Only meaningful once the actuator is
     *    idle (LOCKED/UNLOCKED) -- while a command is in flight
     *    (LOCKING/UNLOCKING) a transient MOVING/UNKNOWN reading is
     *    expected and is not a disagreement. JAMMED/FAULT already need
     *    intervention and are left alone here. */
    if (mon->actuator != NULL) {
        lock_state_t state = lock_sm_get_state(mon->lock_sm);
        actuator_position_t pos = actuator_get_position(mon->actuator);
        bool disagreement = false;

        if (state == LOCK_STATE_LOCKED && pos != ACTUATOR_POSITION_LOCKED) {
            disagreement = true;
        } else if (state == LOCK_STATE_UNLOCKED && pos != ACTUATOR_POSITION_UNLOCKED) {
            disagreement = true;
        }

        if (disagreement) {
            (void)lock_sm_handle_event(mon->lock_sm, LOCK_EVT_SENSOR_DISAGREEMENT, now_ms, 0);
        }
    }
}
