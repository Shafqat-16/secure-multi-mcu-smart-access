#include "power.h"

void power_policy_init(power_policy_t *policy, uint32_t fast_adv_window_ms)
{
    policy->fast_adv_window_ms = fast_adv_window_ms;
}

power_mode_t power_policy_evaluate(const power_policy_t *policy, power_mode_t current,
                                    uint32_t ms_since_wake_event, bool ble_connected)
{
    (void)current;
    if (ble_connected) {
        return POWER_MODE_ACTIVE;
    }
    if (ms_since_wake_event < policy->fast_adv_window_ms) {
        return POWER_MODE_IDLE_ADVERTISING; /* still within the fast-advertising window */
    }
    return POWER_MODE_SLEEP;
}
