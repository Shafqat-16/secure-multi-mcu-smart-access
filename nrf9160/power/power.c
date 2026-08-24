#include "power.h"

void power_manager_init(power_manager_t *pm, cellular_sm_t *cellular,
                         telemetry_batcher_t *batcher, uint32_t idle_before_sleep_ms)
{
    pm->cellular = cellular;
    pm->batcher = batcher;
    pm->idle_before_sleep_ms = (idle_before_sleep_ms != 0u)
                                   ? idle_before_sleep_ms
                                   : POWER_DEFAULT_IDLE_BEFORE_SLEEP_MS;
}

bool power_manager_has_pending_work(const power_manager_t *pm)
{
    if (pm == NULL || pm->batcher == NULL) {
        return false;
    }
    return (pm->batcher->high_count > 0) ||
           pm->batcher->medium_batch_ready ||
           pm->batcher->low_batch_ready;
}

void power_manager_tick(power_manager_t *pm, uint32_t now_ms)
{
    if (pm == NULL || pm->cellular == NULL || pm->batcher == NULL) {
        return;
    }

    cellular_state_t state = cellular_sm_get_state(pm->cellular);
    bool work_pending = power_manager_has_pending_work(pm);

    if (state == CELL_STATE_IDLE) {
        if (work_pending) {
            (void)cellular_sm_handle_event(pm->cellular, CELL_EVT_DATA_READY, now_ms);
        } else if ((now_ms - pm->cellular->state_entered_ms) >= pm->idle_before_sleep_ms) {
            (void)cellular_sm_handle_event(pm->cellular, CELL_EVT_SLEEP_REQUEST, now_ms);
        }
        return;
    }

    if (state == CELL_STATE_SLEEP) {
        if (pm->batcher->high_count > 0) {
            /* HIGH-priority alert must go out immediately -- wake straight
             * into TRANSMITTING rather than idling first. */
            (void)cellular_sm_handle_event(pm->cellular, CELL_EVT_WAKE_TX, now_ms);
        } else if (pm->batcher->medium_batch_ready || pm->batcher->low_batch_ready) {
            (void)cellular_sm_handle_event(pm->cellular, CELL_EVT_WAKE_IDLE, now_ms);
        }
        /* Otherwise stay asleep; cellular_sm_tick()'s CELL_TIMEOUT_SLEEP_MS
         * periodic wake covers the eDRX/PSM keep-alive cadence. */
    }
}
