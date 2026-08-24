/**
 * @file power.h
 * @brief Power-saving scheduling strategy tying modem wake/sleep to the
 *        telemetry batching cadence.
 *
 * DESIGN TARGET (qualitative -- no current-consumption or battery-life
 * figures are claimed here; those depend on carrier network parameters,
 * antenna/board revision and duty cycle, and must be measured on real
 * hardware, not asserted in source comments):
 *
 *   The nRF9160 modem supports LTE-M/NB-IoT Power Saving Mode (PSM) and
 *   extended Discontinuous Reception (eDRX). On real hardware these are
 *   requested via the nRF Connect SDK's LTE link-control library
 *   (<modem/lte_lc.h>) and configured through Kconfig:
 *     - CONFIG_LTE_PSM_REQ, CONFIG_LTE_PSM_REQ_RPTAU, CONFIG_LTE_PSM_REQ_RAT
 *       (requested periodic-TAU / active-time, encoded per 3GPP TS 24.008)
 *     - CONFIG_LTE_EDRX_REQ, CONFIG_LTE_EDRX_REQ_VALUE_LTE_M /
 *       CONFIG_LTE_EDRX_REQ_VALUE_NBIOT (requested eDRX cycle length)
 *   The network ultimately grants (or denies/shortens) these requests;
 *   the application only ever *requests* a policy and reacts to whatever
 *   the modem reports back (an on-target concern handled in platform/,
 *   not in this portable module).
 *
 *   STRATEGY implemented by this module (platform-independent, host
 *   testable): only wake the radio out of PSM/eDRX-equivalent sleep when
 *   there is a concrete reason to -- either a HIGH-priority alert must go
 *   out immediately (telemetry_batcher's immediate queue is non-empty) or
 *   a MEDIUM/LOW batch has become ready to flush (telemetry_batcher_tick()
 *   has materialized one). Absent either condition, once the cellular
 *   link has been idle for power_manager_t.idle_before_sleep_ms it
 *   requests cellular_sm_t to transition CONNECTED/IDLE -> SLEEP. The
 *   periodic keep-alive wake while asleep (CELL_TIMEOUT_SLEEP_MS in
 *   cellular_sm.h) stands in for the eDRX paging-window cadence the real
 *   modem would use to remain reachable for cloud-initiated commands.
 *
 *   This module is deliberately a thin *scheduling policy* layer: it owns
 *   no hardware access itself, only decides when to ask cellular_sm_t to
 *   sleep or wake.
 */
#ifndef NRF9160_POWER_H
#define NRF9160_POWER_H

#include "mcu_types.h"
#include "cellular_sm.h"
#include "telemetry_batcher.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Grace period an otherwise-idle link waits before requesting sleep, so a
 *  burst of closely-spaced traffic doesn't thrash sleep/wake. Tunable per
 *  deployment; not a measured power figure. */
#define POWER_DEFAULT_IDLE_BEFORE_SLEEP_MS 15000u

typedef struct power_manager {
    cellular_sm_t       *cellular; /* not owned */
    telemetry_batcher_t *batcher;  /* not owned */
    uint32_t idle_before_sleep_ms;
} power_manager_t;

void power_manager_init(power_manager_t *pm, cellular_sm_t *cellular,
                         telemetry_batcher_t *batcher, uint32_t idle_before_sleep_ms);

/**
 * @brief Call periodically (e.g. every 1s from PowerTask). Requests
 *        SLEEP when the link is idle with nothing pending, and requests
 *        the appropriate wake (WAKE_TX for a HIGH alert, WAKE_IDLE for a
 *        ready batch) when work appears while asleep.
 */
void power_manager_tick(power_manager_t *pm, uint32_t now_ms);

/** True if there is currently any work (HIGH alert or ready batch) that
 *  would justify keeping/bringing the radio awake. Exposed for tests and
 *  for PowerTask's own logging/telemetry. */
bool power_manager_has_pending_work(const power_manager_t *pm);

#ifdef __cplusplus
}
#endif

#endif /* NRF9160_POWER_H */
