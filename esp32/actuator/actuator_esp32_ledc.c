/**
 * @file actuator_esp32_ledc.c
 * @brief See actuator_esp32_ledc.h -- NOT BUILD-VERIFIED (no ESP-IDF
 *        toolchain in this environment). Excluded from esp32/tests/Makefile
 *        on purpose; only actuator_host_sim.c is used for host testing.
 */
#include "actuator_esp32_ledc.h"

#include "driver/ledc.h"
#include "driver/gpio.h"
#include "esp_err.h"

/* LEDC peripheral assignment. A single low-speed timer/channel is
 * sufficient for a slow lock actuator (no need for the high-speed
 * group used by e.g. RGB LED / motor-control-grade PWM). */
#define ACTUATOR_LEDC_TIMER      LEDC_TIMER_0
#define ACTUATOR_LEDC_MODE       LEDC_LOW_SPEED_MODE
#define ACTUATOR_LEDC_CHANNEL    LEDC_CHANNEL_0
#define ACTUATOR_LEDC_DUTY_RES   LEDC_TIMER_10_BIT
#define ACTUATOR_LEDC_FREQ_HZ    5000u

static actuator_esp32_ledc_t *g_active_drv; /* single actuator instance on this MCU */

static uint32_t duty_from_percent(uint32_t percent)
{
    if (percent > 100u) {
        percent = 100u;
    }
    uint32_t max_duty = (1u << 10) - 1u; /* matches ACTUATOR_LEDC_DUTY_RES */
    return (max_duty * percent) / 100u;
}

mcu_status_t actuator_esp32_ledc_init(actuator_esp32_ledc_t *drv,
                                       const actuator_esp32_ledc_config_t *config)
{
    if (drv == NULL || config == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    drv->config = *config;

    ledc_timer_config_t timer_cfg = {
        .speed_mode = ACTUATOR_LEDC_MODE,
        .duty_resolution = ACTUATOR_LEDC_DUTY_RES,
        .timer_num = ACTUATOR_LEDC_TIMER,
        .freq_hz = ACTUATOR_LEDC_FREQ_HZ,
        .clk_cfg = LEDC_AUTO_CLK,
    };
    if (ledc_timer_config(&timer_cfg) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }

    ledc_channel_config_t channel_cfg = {
        .gpio_num = drv->config.gpio_motor_enable,
        .speed_mode = ACTUATOR_LEDC_MODE,
        .channel = ACTUATOR_LEDC_CHANNEL,
        .timer_sel = ACTUATOR_LEDC_TIMER,
        .duty = 0,
        .hpoint = 0,
    };
    if (ledc_channel_config(&channel_cfg) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }

    gpio_config_t dir_cfg = {
        .pin_bit_mask = (1ULL << drv->config.gpio_direction),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&dir_cfg) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }

    gpio_config_t limit_cfg = {
        .pin_bit_mask = (1ULL << drv->config.gpio_limit_locked) |
                        (1ULL << drv->config.gpio_limit_unlocked),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE, /* active-low limit switches */
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    if (gpio_config(&limit_cfg) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }

    drv->initialized = true;
    g_active_drv = drv;
    return MCU_OK;
}

static mcu_status_t ledc_drive_lock(void *ctx)
{
    actuator_esp32_ledc_t *drv = (actuator_esp32_ledc_t *)ctx;
    if (drv == NULL || !drv->initialized) {
        return MCU_ERR_INVALID_ARG;
    }
    gpio_set_level(drv->config.gpio_direction, 1); /* 1 = towards LOCKED, board-specific */
    uint32_t duty = duty_from_percent(drv->config.pwm_duty_percent);
    if (ledc_set_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL, duty) != ESP_OK ||
        ledc_update_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }
    return MCU_OK;
}

static mcu_status_t ledc_drive_unlock(void *ctx)
{
    actuator_esp32_ledc_t *drv = (actuator_esp32_ledc_t *)ctx;
    if (drv == NULL || !drv->initialized) {
        return MCU_ERR_INVALID_ARG;
    }
    gpio_set_level(drv->config.gpio_direction, 0); /* 0 = towards UNLOCKED */
    uint32_t duty = duty_from_percent(drv->config.pwm_duty_percent);
    if (ledc_set_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL, duty) != ESP_OK ||
        ledc_update_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }
    return MCU_OK;
}

static mcu_status_t ledc_stop(void *ctx)
{
    actuator_esp32_ledc_t *drv = (actuator_esp32_ledc_t *)ctx;
    if (drv == NULL || !drv->initialized) {
        return MCU_ERR_INVALID_ARG;
    }
    if (ledc_set_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL, 0) != ESP_OK ||
        ledc_update_duty(ACTUATOR_LEDC_MODE, ACTUATOR_LEDC_CHANNEL) != ESP_OK) {
        return MCU_ERR_HARDWARE_FAULT;
    }
    return MCU_OK;
}

static actuator_position_t ledc_get_position(void *ctx)
{
    actuator_esp32_ledc_t *drv = (actuator_esp32_ledc_t *)ctx;
    if (drv == NULL || !drv->initialized) {
        return ACTUATOR_POSITION_UNKNOWN;
    }
    /* Limit switches are wired active-low: level 0 == switch closed ==
     * end-stop reached. Both asserted simultaneously is a wiring/sensor
     * fault, not a valid physical state. */
    bool at_locked = (gpio_get_level(drv->config.gpio_limit_locked) == 0);
    bool at_unlocked = (gpio_get_level(drv->config.gpio_limit_unlocked) == 0);

    if (at_locked && at_unlocked) {
        return ACTUATOR_POSITION_FAULT;
    }
    if (at_locked) {
        return ACTUATOR_POSITION_LOCKED;
    }
    if (at_unlocked) {
        return ACTUATOR_POSITION_UNLOCKED;
    }
    return ACTUATOR_POSITION_MOVING; /* neither limit switch reached yet */
}

static const actuator_ops_t ESP32_LEDC_OPS = {
    .drive_lock = ledc_drive_lock,
    .drive_unlock = ledc_drive_unlock,
    .stop = ledc_stop,
    .get_position = ledc_get_position,
};

const actuator_ops_t *actuator_esp32_ledc_ops(void)
{
    return &ESP32_LEDC_OPS;
}
