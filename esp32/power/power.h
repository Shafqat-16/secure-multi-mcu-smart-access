/**
 * @file power.h
 * @brief Design-only power mode abstraction for the ESP32 subsystem.
 *
 * This header describes *intent*, not measured behaviour: no current
 * consumption figures are asserted anywhere here or in power.c because
 * none have been measured on real hardware in this environment. Treat
 * every comment below as a design target to validate once real hardware
 * profiling is possible, not as a spec that has been met.
 *
 * Design intent:
 *   - ACTIVE mode: full CPU clock, Wi-Fi radio (if used for diagnostics/
 *     OTA) in normal power mode. Entered on any UART activity from the
 *     nRF52840, an in-flight actuator command, or a door sensor
 *     transition -- i.e. whenever CommunicationTask/ActuatorTask/
 *     SafetyTask have real work pending.
 *   - IDLE mode: reduced CPU frequency scaling (ESP-IDF dynamic frequency
 *     scaling / automatic light-sleep, see sdkconfig.defaults) and Wi-Fi
 *     modem-sleep power save enabled. Entered once all of the above are
 *     quiescent and the lock is in a settled state (LOCKED or UNLOCKED,
 *     not LOCKING/UNLOCKING/JAMMED/FAULT -- the actuator and safety
 *     checks must never be starved of CPU time while anything is moving
 *     or unresolved).
 *
 * The ESP32 in this project's topology is a UART peripheral to the
 * nRF52840 (see communication/esp32_comm.h); Wi-Fi is not on the
 * critical path for lock safety and is only relevant for optional
 * diagnostics/OTA, which is why its power-save toggle is exposed
 * separately from the two coarse power modes below rather than being
 * implied by them.
 */
#ifndef ESP32_POWER_H
#define ESP32_POWER_H

#include "mcu_types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum power_mode {
    POWER_MODE_ACTIVE = 0,
    POWER_MODE_IDLE,
} power_mode_t;

/**
 * @brief Enter ACTIVE mode.
 *
 * Design target (real ESP-IDF target): disable automatic light-sleep for
 * the duration of active work via esp_pm_lock_acquire() on a
 * previously-created ESP_PM_CPU_FREQ_MAX lock, so CommunicationTask/
 * ActuatorTask/SafetyTask see consistent latency while a command or
 * motor motion is in flight.
 */
mcu_status_t power_enter_active(void);

/**
 * @brief Enter IDLE mode.
 *
 * Design target (real ESP-IDF target): release the frequency-max PM lock
 * (esp_pm_lock_release()) so the ESP-IDF power management framework is
 * free to apply automatic light-sleep / DFS between ticks. Callers must
 * only invoke this once the lock state machine is settled (see the
 * design-intent note above) -- this function does not itself check that;
 * it is the caller's (PowerTask/idle-detection logic's) responsibility.
 */
mcu_status_t power_enter_idle(void);

/**
 * @brief Toggle Wi-Fi power-save mode.
 *
 * Design target (real ESP-IDF target): esp_wifi_set_ps(WIFI_PS_MIN_MODEM)
 * when enable=true, esp_wifi_set_ps(WIFI_PS_NONE) when enable=false (e.g.
 * during an active OTA transfer, where modem sleep would add latency/
 * jitter to a large download). No-op if Wi-Fi has not been initialized.
 */
mcu_status_t power_set_wifi_power_save(bool enable);

power_mode_t power_get_mode(void);

#ifdef __cplusplus
}
#endif

#endif /* ESP32_POWER_H */
