/**
 * @file door_sensor_esp32_gpio.h
 * @brief Real ESP-IDF v5.x door sensor backend: a single active-low reed
 *        switch / hall-effect sensor input with software debounce.
 *
 * *** NOT BUILD-VERIFIED IN THIS REPOSITORY / DEV ENVIRONMENT ***
 * No ESP-IDF toolchain is installed here (no `idf.py`, no
 * `driver/gpio.h`). Architecturally correct ESP-IDF v5.x usage to the
 * best of the author's knowledge, but never compiled/run in this
 * session -- see esp32/README.md.
 */
#ifndef DOOR_SENSOR_ESP32_GPIO_H
#define DOOR_SENSOR_ESP32_GPIO_H

#include "door_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Minimum time a raw GPIO level must be stable before it is trusted,
 *  to reject mechanical switch bounce. Applied in software since this
 *  is a slow-changing signal (door open/close), not worth a hardware
 *  RC filter. */
#define DOOR_SENSOR_DEBOUNCE_MS 50u

typedef struct door_sensor_esp32_gpio_config {
    int gpio_num; /**< Active-low: level 0 == door closed (switch made). */
} door_sensor_esp32_gpio_config_t;

typedef struct door_sensor_esp32_gpio {
    door_sensor_esp32_gpio_config_t config;
    bool initialized;
    int last_raw_level;
    uint32_t last_change_ms;
    door_sensor_reading_t debounced_reading;
} door_sensor_esp32_gpio_t;

mcu_status_t door_sensor_esp32_gpio_init(door_sensor_esp32_gpio_t *drv,
                                          const door_sensor_esp32_gpio_config_t *config);

/**
 * @brief Must be called periodically (e.g. from SensorTask) with the
 *        current monotonic time so the debounce window can be evaluated.
 *        door_sensor_read()/the ops.read() callback only returns the
 *        last debounced value and does not itself perform timing, to
 *        keep the ops interface free of a now_ms parameter.
 */
void door_sensor_esp32_gpio_poll(door_sensor_esp32_gpio_t *drv, uint32_t now_ms);

/** Returns the ops vtable to pass to door_sensor_init(); ctx must be a
 *  pointer to an initialized door_sensor_esp32_gpio_t. */
const door_sensor_ops_t *door_sensor_esp32_gpio_ops(void);

#ifdef __cplusplus
}
#endif

#endif /* DOOR_SENSOR_ESP32_GPIO_H */
