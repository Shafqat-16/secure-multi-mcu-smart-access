#include "alert_manager.h"

void alert_manager_init(alert_manager_t *mgr, event_log_t *log,
                         telemetry_batcher_t *batcher, uint32_t cooldown_ms)
{
    mgr->log = log;
    mgr->batcher = batcher;
    mgr->cooldown_ms = (cooldown_ms != 0u) ? cooldown_ms : ALERT_DEDUP_DEFAULT_COOLDOWN_MS;
    for (size_t i = 0; i < ALERT_DEDUP_TABLE_SIZE; i++) {
        mgr->slots[i].active = false;
        mgr->slots[i].last_dispatch_ms = 0;
        mgr->slots[i].suppressed_count = 0;
    }
    mgr->total_suppressed = 0;
    mgr->total_dispatched = 0;
}

mcu_status_t alert_manager_raise(alert_manager_t *mgr, event_type_t event_type,
                                  uint32_t timestamp_s, uint32_t metadata,
                                  uint32_t now_ms, bool *out_dispatched)
{
    if (mgr == NULL || (uint32_t)event_type >= ALERT_DEDUP_TABLE_SIZE) {
        return MCU_ERR_INVALID_ARG;
    }

    /* Durable local audit trail: always recorded regardless of dedup
     * outcome (event_log_t itself is a bounded ring with its own drop
     * counter, so this can never grow unboundedly either). */
    if (mgr->log) {
        event_log_push(mgr->log, event_type, timestamp_s, metadata);
    }

    alert_dedup_slot_t *slot = &mgr->slots[(uint8_t)event_type];
    bool within_cooldown = slot->active &&
                            ((now_ms - slot->last_dispatch_ms) < mgr->cooldown_ms);

    if (within_cooldown) {
        slot->suppressed_count++;
        mgr->total_suppressed++;
        if (out_dispatched) {
            *out_dispatched = false;
        }
        return MCU_OK;
    }

    if (mgr->batcher) {
        (void)telemetry_batcher_submit(mgr->batcher, PRIORITY_HIGH, (uint8_t)event_type,
                                        timestamp_s, 0, now_ms);
    }
    slot->active = true;
    slot->last_dispatch_ms = now_ms;
    slot->suppressed_count = 0; /* new dispatch window starts fresh */
    mgr->total_dispatched++;
    if (out_dispatched) {
        *out_dispatched = true;
    }
    return MCU_OK;
}

uint32_t alert_manager_suppressed_count(const alert_manager_t *mgr, event_type_t event_type)
{
    if (mgr == NULL || (uint32_t)event_type >= ALERT_DEDUP_TABLE_SIZE) {
        return 0;
    }
    return mgr->slots[(uint8_t)event_type].suppressed_count;
}

uint32_t alert_manager_total_suppressed(const alert_manager_t *mgr)
{
    return mgr ? mgr->total_suppressed : 0;
}

uint32_t alert_manager_total_dispatched(const alert_manager_t *mgr)
{
    return mgr ? mgr->total_dispatched : 0;
}
