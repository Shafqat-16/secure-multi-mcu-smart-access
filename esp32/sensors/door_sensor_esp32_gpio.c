/**
 * @file door_sensor_esp32_gpio.c
 * @brief See door_sensor_esp32_gpio.h -- NOT BUILD-VERIFIED (no ESP-IDF
 *        toolchain in this environment). Excluded from esp32/tests/Makefile
 *        on purpose; only door_sensor_host_sim.c is used for host testing.
 */
#include "door_sensor_esp32_gpio.h"

#include "driver/gpio.h"
#include "esp_err.h"

mcu_status_t door_sensor_esp32_gpio_init(door_sensor_esp32_gpio_t *drv,
                                          const door_sensor_esp32_gpio_config_t *config)
{
    if (drv == NULL || config == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    drv->config = *config;

    gpio_config_t cfg = {
        .pin_bit_mask = (1ULL << drv->config.gpio_num),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, /* active-low: switch pulls to GND when closed */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&cfg) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }

    drv->last_raw_level = gpio_get_level(drv->config.gpio_num);
    drv->last_change_ms = 0;
    /* Until the debounce window has elapsed at least once, report FAULT
     * rather than guessing -- matches the general "don't trust a reading
     * until it is corroborated" posture used throughout this subsystem. */
    drv->debounced_reading = DOOR_SENSOR_FAULT;
    drv->initialized = true;
    return MCU_OK;
}

void door_sensor_esp32_gpio_poll(door_sensor_esp32_gpio_t *drv, uint32_t now_ms)
{
    if (drv == NULL || !drv->initialized) {
        return;
    }

    int level = gpio_get_level(drv->config.gpio_num);
    if (level != drv->last_raw_level) {
        drv->last_raw_level = level;
        drv->last_change_ms = now_ms;
        return; /* restart the debounce window; don't trust it yet */
    }

    if ((now_ms - drv->last_change_ms) >= DOOR_SENSOR_DEBOUNCE_MS) {
        drv->debounced_reading = (level == 0) ? DOOR_SENSOR_CLOSED : DOOR_SENSOR_OPEN;
    }
}

static door_sensor_reading_t gpio_read(void *ctx)
{
    door_sensor_esp32_gpio_t *drv = (door_sensor_esp32_gpio_t *)ctx;
    if (drv == NULL || !drv->initialized) {
        return DOOR_SENSOR_FAULT;
    }
    return drv->debounced_reading;
}

static const door_sensor_ops_t ESP32_GPIO_OPS = {
    .read = gpio_read,
};

const door_sensor_ops_t *door_sensor_esp32_gpio_ops(void)
{
    return &ESP32_GPIO_OPS;
}
