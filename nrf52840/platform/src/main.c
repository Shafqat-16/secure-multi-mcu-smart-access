/**
 * @file main.c
 * @brief Zephyr application entry point: wires the RTOS task
 *        architecture documented in nrf52840/rtos/README.md to the
 *        portable device_app_t core.
 *
 * NOT BUILD-VERIFIED in this session -- see nrf52840/README.md. The
 * portable logic this file drives (device_app_init/_ble_write/
 * _esp32_receive/_tick) is independently host-tested; see
 * nrf52840/tests/.
 */
#include <zephyr/kernel.h>
#include <zephyr/random/random.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/drivers/watchdog.h>

#include "device_app.h"
#include "power.h"

device_app_t g_device_app; /* referenced by zephyr_gatt_service.c */

extern mcu_status_t zephyr_ble_notify(void *ctx, ble_char_id_t id, const uint8_t *data, size_t len);
extern mcu_status_t zephyr_uart_send(void *ctx, const uint8_t *data, size_t len);
extern size_t zephyr_uart_poll_frame(uint8_t *out_buf, size_t out_cap);
extern void zephyr_uart_transport_init(void);
extern int zephyr_storage_backend_init(void);
extern const storage_ops_t zephyr_storage_ops;

static void platform_random_fill(uint8_t *out, size_t len)
{
    sys_csrand_get(out, len); /* hardware TRNG-backed CSPRNG, see Zephyr's entropy subsystem */
}

/* ---- AccessControlTask: periodic FSM timeout tick ---------------------- */
static void access_control_task_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    while (1) {
        device_app_tick(&g_device_app, k_uptime_get_32());
        k_sleep(K_MSEC(100));
    }
}
K_THREAD_DEFINE(access_control_task, 1024, access_control_task_fn, NULL, NULL, NULL, 7, 0, 0);

/* ---- CommunicationTask: drain UART frames from the ESP32 link --------- */
static void communication_task_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    uint8_t frame[MCU_PROTO_MAX_FRAME_LEN];
    while (1) {
        size_t len = zephyr_uart_poll_frame(frame, sizeof(frame));
        if (len > 0) {
            device_app_esp32_receive(&g_device_app, k_uptime_get_32(), frame, len);
        } else {
            k_sleep(K_MSEC(20));
        }
    }
}
K_THREAD_DEFINE(communication_task, 1536, communication_task_fn, NULL, NULL, NULL, 7, 0, 0);

/* ---- WatchdogTask: feed the hardware watchdog while other tasks are alive */
static const struct device *wdt_dev = DEVICE_DT_GET_OR_NULL(DT_ALIAS(watchdog0));
static int wdt_channel;

static void watchdog_task_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    while (1) {
        if (wdt_dev != NULL) {
            wdt_feed(wdt_dev, wdt_channel);
        }
        k_sleep(K_SECONDS(1));
    }
}
K_THREAD_DEFINE(watchdog_task, 512, watchdog_task_fn, NULL, NULL, NULL, 0, 0, 0);

/* ---- PowerTask: advertising-interval / sleep-mode policy -------------- */
static void power_task_fn(void *a, void *b, void *c)
{
    ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
    power_policy_t policy;
    power_policy_init(&policy, 5000);
    uint32_t last_wake_ms = k_uptime_get_32();
    while (1) {
        /* A real implementation tracks BLE connection state via
         * connected()/disconnected() callbacks; simplified here to show
         * the decision function's call site. */
        power_mode_t mode = power_policy_evaluate(&policy, POWER_MODE_SLEEP,
                                                   k_uptime_get_32() - last_wake_ms, false);
        ARG_UNUSED(mode); /* would drive bt_le_adv_update_param() */
        k_sleep(K_SECONDS(1));
    }
}
K_THREAD_DEFINE(power_task, 512, power_task_fn, NULL, NULL, NULL, 10, 0, 0);

int main(void)
{
    uint8_t esp32_link_key[ESP32_LINK_KEY_LEN];
    platform_random_fill(esp32_link_key, sizeof(esp32_link_key)); /* placeholder: production
        provisioning writes a manufacturing-time key here instead of a random one each boot */

    device_app_init(&g_device_app, platform_random_fill, zephyr_uart_send, NULL,
                     esp32_link_key, zephyr_ble_notify, NULL);

    zephyr_storage_backend_init();
    storage_load_credentials(&zephyr_storage_ops, &g_device_app.credentials);

    zephyr_uart_transport_init();

    if (wdt_dev != NULL) {
        struct wdt_timeout_cfg wdt_cfg = {
            .window = { .min = 0, .max = 5000 },
            .callback = NULL,
            .flags = WDT_FLAG_RESET_SOC,
        };
        wdt_channel = wdt_install_timeout(wdt_dev, &wdt_cfg);
        wdt_setup(wdt_dev, WDT_OPT_PAUSE_HALTED_BY_DBG);
    }

    bt_enable(NULL);
    /* Advertising parameters/start would be configured here using the
     * BLE fast/slow-advertising strategy from power/power.h. */

    return 0;
}
