/**
 * @file power.c
 * @brief Host-testable bookkeeping for power.h. Tracks the requested mode
 *        only; it does not touch any hardware/ESP-IDF power management
 *        API -- see power.h for exactly what the real ESP-IDF target
 *        should do at each entry point. No current-consumption behaviour
 *        is implemented or implied here.
 */
#include "power.h"

static power_mode_t g_power_mode = POWER_MODE_ACTIVE;
static bool g_wifi_power_save_enabled = false;

mcu_status_t power_enter_active(void)
{
    g_power_mode = POWER_MODE_ACTIVE;
    return MCU_OK;
}

mcu_status_t power_enter_idle(void)
{
    g_power_mode = POWER_MODE_IDLE;
    return MCU_OK;
}

mcu_status_t power_set_wifi_power_save(bool enable)
{
    g_wifi_power_save_enabled = enable;
    return MCU_OK;
}

power_mode_t power_get_mode(void)
{
    return g_power_mode;
}
