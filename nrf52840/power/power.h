/**
 * @file power.h
 * @brief Low-power design strategy for the nRF52840 BLE role.
 *
 * DESIGN TARGETS ONLY -- nothing in this file is a measured current
 * consumption or battery-life figure. This project has not been run on
 * physical nRF52840 hardware in this environment; see
 * docs/power_management.md for the explicit design-vs-measured
 * separation this project maintains throughout.
 *
 * Strategy:
 *  - Advertising: fast advertising interval (~20-40ms, per Nordic's
 *    recommended fast/slow advertising pattern) for a bounded window
 *    after a wake event (button press, door-sensor change forwarded
 *    from the ESP32, or a just-completed lock/unlock cycle), falling
 *    back to a slow interval (~1-2s) the rest of the time to save
 *    radio-on time while still being discoverable.
 *  - Connection interval: negotiate a longer connection interval
 *    (~100-200ms) once a session is idle (no pending command), and a
 *    shorter one only transiently while actively exchanging the
 *    auth handshake or a lock/unlock command, via a Zephyr BT connection
 *    parameter update request.
 *  - CPU sleep: the application relies on Zephyr's tickless idle / System
 *    ON low-power mode between RTOS task wakeups; no busy-wait polling
 *    loops exist anywhere in the portable application logic (see
 *    access_control_sm.c / session.c), which is a prerequisite for this
 *    to be effective regardless of the exact measured current draw.
 *  - Wake sources: BLE connection/notification events, a GPIO wake pin
 *    (e.g. a physical button), and UART RX activity from the ESP32 link.
 */
#ifndef NRF52840_POWER_H
#define NRF52840_POWER_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum power_mode {
    POWER_MODE_ACTIVE,        /* BLE connected & handling traffic, fast adv/conn params */
    POWER_MODE_IDLE_ADVERTISING, /* slow advertising, no active connection */
    POWER_MODE_SLEEP,         /* CPU sleep between RTC-driven wakeups */
} power_mode_t;

typedef struct power_policy {
    uint32_t fast_adv_window_ms; /* how long to stay in fast-advertising after a wake event */
} power_policy_t;

void power_policy_init(power_policy_t *policy, uint32_t fast_adv_window_ms);

/** Pure decision function (host-testable): given the current mode, time
 *  since the last wake event, and the policy, what mode should be active? */
power_mode_t power_policy_evaluate(const power_policy_t *policy, power_mode_t current,
                                    uint32_t ms_since_wake_event, bool ble_connected);

#ifdef __cplusplus
}
#endif

#endif /* NRF52840_POWER_H */
