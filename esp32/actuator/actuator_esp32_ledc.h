/**
 * @file actuator_esp32_ledc.h
 * @brief Real ESP-IDF v5.x actuator backend for a DC motor lock actuator
 *        driven via the LEDC peripheral (PWM speed/duty) plus a direction
 *        GPIO and two limit-switch GPIOs for position feedback.
 *
 * *** NOT BUILD-VERIFIED IN THIS REPOSITORY / DEV ENVIRONMENT ***
 * This environment has no ESP-IDF toolchain installed (no `idf.py`, no
 * `driver/ledc.h`, no `driver/gpio.h` -- only Arduino ESP32 package
 * metadata exists here, not a real IDF). This file is architecturally
 * correct ESP-IDF v5.x driver usage to the best of the author's
 * knowledge, but it has never been compiled or run on hardware in this
 * session. Treat it as a reviewed starting point, not a tested driver.
 * See esp32/README.md for how to actually build/flash it once a real
 * ESP-IDF >= 5.1 environment is available.
 */
#ifndef ACTUATOR_ESP32_LEDC_H
#define ACTUATOR_ESP32_LEDC_H

#include "actuator.h"

#ifdef __cplusplus
extern "C" {
#endif

/** GPIO/LEDC assignment for the motor driver. Adjust to the real board's
 *  pinout before flashing -- these are placeholders, not a hardware spec. */
typedef struct actuator_esp32_ledc_config {
    int gpio_direction;      /**< Drives the H-bridge direction pin. */
    int gpio_motor_enable;   /**< LEDC PWM output pin (speed/duty). */
    int gpio_limit_locked;   /**< Active-low limit switch: bolt fully engaged. */
    int gpio_limit_unlocked; /**< Active-low limit switch: bolt fully retracted. */
    uint32_t pwm_duty_percent; /**< Design target drive duty cycle, 0..100. */
} actuator_esp32_ledc_config_t;

typedef struct actuator_esp32_ledc {
    actuator_esp32_ledc_config_t config;
    bool initialized;
} actuator_esp32_ledc_t;

/**
 * @brief One-time ESP-IDF peripheral setup (ledc_timer_config,
 *        ledc_channel_config, gpio_config for direction + limit switch
 *        inputs). Must be called once from app_main() before use.
 */
mcu_status_t actuator_esp32_ledc_init(actuator_esp32_ledc_t *drv,
                                       const actuator_esp32_ledc_config_t *config);

/** Returns the ops vtable to pass to actuator_init(); ctx must be a
 *  pointer to an initialized actuator_esp32_ledc_t. */
const actuator_ops_t *actuator_esp32_ledc_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* ACTUATOR_ESP32_LEDC_H */
