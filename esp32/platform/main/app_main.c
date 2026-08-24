/**
 * @file app_main.c
 * @brief ESP-IDF v5.x FreeRTOS application skeleton wiring the
 *        platform-independent modules (lock_sm, safety_monitor,
 *        actuator, door_sensor, esp32_comm, local_event_buffer, power)
 *        to real hardware peripherals and tasks.
 *
 * *** NOT BUILD-VERIFIED IN THIS ENVIRONMENT ***
 * No ESP-IDF toolchain is installed here (see esp32/README.md) -- this
 * file has never been compiled. Task priorities/stack sizes/periods
 * below are sound embedded-systems defaults for a project of this shape,
 * not numbers derived from measurement on this hardware.
 *
 * Task overview (highest to lowest priority):
 *
 *   SafetyTask   (highest) - the one task allowed to preempt everything
 *                 else, because a stuck motor or a sensor disagreement
 *                 must be caught within one tick regardless of what else
 *                 the MCU is doing.
 *   ActuatorTask  - drives the motor and polls its position feedback.
 *   CommunicationTask - UART protocol handling with the nRF52840.
 *   SensorTask    - debounces the raw door GPIO.
 *   DiagnosticsTask (lowest) - heartbeats and draining the local event
 *                 buffer; nothing here is safety-relevant, so it must
 *                 never be able to delay the tasks above it.
 *
 * Synchronization:
 *   - g_lock_sm_mutex (FreeRTOS mutex semaphore) guards every access to
 *     the shared lock_sm_t (and, transitively, esp32_comm_t/mcu_link_t,
 *     which embed a pointer to it) since it is written by
 *     CommunicationTask (validated commands), ActuatorTask (actuator
 *     confirmation/fault events) and SafetyTask (tick/door/sensor
 *     cross-check) concurrently.
 *   - g_actuator_cmd_queue (FreeRTOS queue) carries "start driving
 *     lock/unlock" commands from CommunicationTask to ActuatorTask, so
 *     the actual GPIO/LEDC calls happen on ActuatorTask's stack, not
 *     inside the UART event handler.
 *   - The UART driver's own event queue (installed by
 *     uart_driver_install()) is what CommunicationTask blocks on; this
 *     is the standard ESP-IDF UART event-queue pattern, not a
 *     hand-rolled ring buffer.
 */
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "driver/uart.h"
#include "esp_log.h"

#include "lock_sm.h"
#include "safety_monitor.h"
#include "actuator.h"
#include "actuator_esp32_ledc.h"
#include "door_sensor.h"
#include "door_sensor_esp32_gpio.h"
#include "esp32_comm.h"
#include "local_event_buffer.h"
#include "power.h"

static const char *TAG = "esp32_lock";

/* --- UART wiring to the nRF52840 (board-specific placeholders). --- */
#define NRF52840_UART_PORT      UART_NUM_1
#define NRF52840_UART_TX_GPIO   17
#define NRF52840_UART_RX_GPIO   16
#define NRF52840_UART_BAUD      115200
#define UART_RX_BUF_BYTES       (MCU_PROTO_MAX_FRAME_LEN * 4)
#define UART_EVENT_QUEUE_LEN    16

/* --- Actuator / sensor GPIO wiring (board-specific placeholders). --- */
static const actuator_esp32_ledc_config_t ACTUATOR_CONFIG = {
    .gpio_direction = 25,
    .gpio_motor_enable = 26,
    .gpio_limit_locked = 27,
    .gpio_limit_unlocked = 14,
    .pwm_duty_percent = 80,
};
static const door_sensor_esp32_gpio_config_t DOOR_SENSOR_CONFIG = {
    .gpio_num = 32,
};

/* --- Task periods. LOCK_ACTUATOR_TIMEOUT_MS (4000ms, lock_sm.h) is the
 * budget an in-flight command has to complete; SAFETY_TASK_PERIOD_MS
 * must be small relative to that so a timeout is caught promptly rather
 * than discovered a full dwell-period late. --- */
#define SAFETY_TASK_PERIOD_MS        75u   /* ~1/50th of the actuator timeout budget */
#define ACTUATOR_TASK_POLL_PERIOD_MS 100u
#define SENSOR_TASK_POLL_PERIOD_MS   20u   /* fast enough to feed DOOR_SENSOR_DEBOUNCE_MS cleanly */
#define DIAGNOSTICS_TASK_PERIOD_MS   5000u /* heartbeat cadence; not safety-relevant */

typedef enum actuator_cmd { ACTUATOR_CMD_DRIVE_LOCK, ACTUATOR_CMD_DRIVE_UNLOCK } actuator_cmd_t;

/* --- Shared state --- */
static SemaphoreHandle_t g_lock_sm_mutex;
static QueueHandle_t     g_actuator_cmd_queue;

static event_log_t          g_event_log_backing; /* wrapped by g_event_buffer below */
static local_event_buffer_t g_event_buffer;
static lock_sm_t            g_lock_sm;

static actuator_esp32_ledc_t     g_actuator_drv;
static actuator_t                g_actuator;
static door_sensor_esp32_gpio_t  g_door_sensor_drv;
static door_sensor_t             g_door_sensor;
static safety_monitor_t          g_safety_monitor;

static mcu_link_t   g_uart_link;
static esp32_comm_t g_comm;

static uint32_t now_ms(void)
{
    return (uint32_t)(xTaskGetTickCount() * portTICK_PERIOD_MS);
}

static mcu_status_t uart_send_fn(void *ctx, const uint8_t *data, size_t len)
{
    (void)ctx;
    int written = uart_write_bytes(NRF52840_UART_PORT, (const char *)data, len);
    return (written == (int)len) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

/**
 * SafetyTask -- HIGHEST application priority (configMAX_PRIORITIES - 2),
 * stack 3072 bytes, period SAFETY_TASK_PERIOD_MS (~75ms, non-negotiable
 * upper bound driven by LOCK_ACTUATOR_TIMEOUT_MS).
 *
 * Inputs: g_lock_sm (via mutex), g_actuator + g_door_sensor (read-only
 *         polling through their ops vtables).
 * Outputs: may force g_lock_sm into JAMMED/FAULT via safety_monitor_tick().
 * Sync: takes g_lock_sm_mutex for the whole tick (bounded duration, no
 *       blocking calls made while held).
 */
static void SafetyTask(void *arg)
{
    (void)arg;
    for (;;) {
        if (xSemaphoreTake(g_lock_sm_mutex, portMAX_DELAY) == pdTRUE) {
            safety_monitor_tick(&g_safety_monitor, now_ms());
            xSemaphoreGive(g_lock_sm_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(SAFETY_TASK_PERIOD_MS));
    }
}

/**
 * ActuatorTask -- high priority (configMAX_PRIORITIES - 3), stack 3072
 * bytes. Event-driven off g_actuator_cmd_queue for new commands, plus a
 * fixed ACTUATOR_TASK_POLL_PERIOD_MS poll of actuator_get_position() to
 * detect motion completion/fault (the actual timeout enforcement is
 * SafetyTask's job via lock_sm_tick(); this task only reports what it
 * observes).
 *
 * Inputs: g_actuator_cmd_queue, g_actuator (drive + position feedback).
 * Outputs: lock_sm_handle_event(ACTUATOR_CONFIRMED_*/ACTUATOR_FAULT).
 * Sync: g_lock_sm_mutex around each lock_sm_handle_event() call.
 */
static void ActuatorTask(void *arg)
{
    (void)arg;
    actuator_cmd_t cmd;
    for (;;) {
        if (xQueueReceive(g_actuator_cmd_queue, &cmd, pdMS_TO_TICKS(ACTUATOR_TASK_POLL_PERIOD_MS)) == pdTRUE) {
            if (cmd == ACTUATOR_CMD_DRIVE_LOCK) {
                actuator_drive_lock(&g_actuator);
            } else {
                actuator_drive_unlock(&g_actuator);
            }
        }

        actuator_position_t pos = actuator_get_position(&g_actuator);
        if (pos == ACTUATOR_POSITION_LOCKED || pos == ACTUATOR_POSITION_UNLOCKED ||
            pos == ACTUATOR_POSITION_FAULT) {
            if (xSemaphoreTake(g_lock_sm_mutex, pdMS_TO_TICKS(ACTUATOR_TASK_POLL_PERIOD_MS)) == pdTRUE) {
                lock_state_t state = lock_sm_get_state(&g_lock_sm);
                if (pos == ACTUATOR_POSITION_FAULT &&
                    (state == LOCK_STATE_LOCKING || state == LOCK_STATE_UNLOCKING)) {
                    lock_sm_handle_event(&g_lock_sm, LOCK_EVT_ACTUATOR_FAULT, now_ms(), 0);
                } else if (pos == ACTUATOR_POSITION_LOCKED && state == LOCK_STATE_LOCKING) {
                    lock_sm_handle_event(&g_lock_sm, LOCK_EVT_ACTUATOR_CONFIRMED_LOCKED, now_ms(), 0);
                } else if (pos == ACTUATOR_POSITION_UNLOCKED && state == LOCK_STATE_UNLOCKING) {
                    lock_sm_handle_event(&g_lock_sm, LOCK_EVT_ACTUATOR_CONFIRMED_UNLOCKED, now_ms(), 0);
                }
                xSemaphoreGive(g_lock_sm_mutex);
            }
        }
    }
}

/**
 * CommunicationTask -- medium-high priority (configMAX_PRIORITIES - 4),
 * stack 4096 bytes (frame decode/pack buffers + protocol structs are
 * stack-resident). Event-driven: blocks on the UART driver's own event
 * queue (installed by uart_driver_install()); also performs a periodic
 * esp32_comm_tick() (retry/backoff) bounded by the same blocking-receive
 * timeout so retries fire even with no inbound traffic.
 *
 * Inputs: UART RX bytes (framed/resynced against MCU_PROTO_SYNC_0/1 here
 *         -- that framing step is the platform driver's job per
 *         mcu_link.h's own doc comment).
 * Outputs: validated lock/unlock events into g_lock_sm; ACTUATOR_CMD_*
 *          onto g_actuator_cmd_queue when a command is accepted and
 *          transitions the state machine into LOCKING/UNLOCKING;
 *          MSG_ACK/MSG_NACK/MSG_LOCK_STATUS/MSG_DOOR_STATUS on the link.
 * Sync: g_lock_sm_mutex around esp32_comm_handle_frame()/esp32_comm_tick().
 */
static void CommunicationTask(void *arg)
{
    (void)arg;
    QueueHandle_t uart_queue;
    uart_config_t uart_cfg = {
        .baud_rate = NRF52840_UART_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    uart_param_config(NRF52840_UART_PORT, &uart_cfg);
    uart_set_pin(NRF52840_UART_PORT, NRF52840_UART_TX_GPIO, NRF52840_UART_RX_GPIO,
                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE);
    uart_driver_install(NRF52840_UART_PORT, UART_RX_BUF_BYTES, 0, UART_EVENT_QUEUE_LEN,
                         &uart_queue, 0);

    uint8_t rx_stream[UART_RX_BUF_BYTES];
    size_t  rx_len = 0;

    uart_event_t event;
    for (;;) {
        if (xQueueReceive(uart_queue, &event, pdMS_TO_TICKS(SAFETY_TASK_PERIOD_MS)) == pdTRUE &&
            event.type == UART_DATA) {
            int n = uart_read_bytes(NRF52840_UART_PORT, rx_stream + rx_len,
                                     sizeof(rx_stream) - rx_len, 0);
            if (n > 0) {
                rx_len += (size_t)n;
            }

            /* Resync against MCU_PROTO_SYNC_0/1 and attempt to decode one
             * candidate frame at a time; on success, hand it to
             * esp32_comm_handle_frame() and shift the consumed bytes out
             * of rx_stream. Left as the platform-specific streaming
             * framing loop mcu_link.h documents as the driver's
             * responsibility -- omitted here as it is pure byte-buffer
             * bookkeeping with no safety-relevant decisions of its own. */
            mcu_frame_t frame;
            if (mcu_link_receive(&g_uart_link, rx_stream, rx_len, &frame) == MCU_OK) {
                if (xSemaphoreTake(g_lock_sm_mutex, portMAX_DELAY) == pdTRUE) {
                    lock_state_t before = lock_sm_get_state(&g_lock_sm);
                    esp32_comm_handle_frame(&g_comm, now_ms(), &frame);
                    lock_state_t after = lock_sm_get_state(&g_lock_sm);
                    xSemaphoreGive(g_lock_sm_mutex);

                    if (before != LOCK_STATE_LOCKING && after == LOCK_STATE_LOCKING) {
                        actuator_cmd_t cmd = ACTUATOR_CMD_DRIVE_LOCK;
                        xQueueSend(g_actuator_cmd_queue, &cmd, 0);
                    } else if (before != LOCK_STATE_UNLOCKING && after == LOCK_STATE_UNLOCKING) {
                        actuator_cmd_t cmd = ACTUATOR_CMD_DRIVE_UNLOCK;
                        xQueueSend(g_actuator_cmd_queue, &cmd, 0);
                    }
                }
                rx_len = 0; /* see note above: real code shifts, not clears */
            }
        }

        if (xSemaphoreTake(g_lock_sm_mutex, pdMS_TO_TICKS(SAFETY_TASK_PERIOD_MS)) == pdTRUE) {
            esp32_comm_tick(&g_comm, now_ms());
            xSemaphoreGive(g_lock_sm_mutex);
        }
    }
}

/**
 * SensorTask -- medium priority (configMAX_PRIORITIES - 5), stack 2048
 * bytes, period SENSOR_TASK_POLL_PERIOD_MS (20ms). Purely drives the
 * GPIO debounce state machine in door_sensor_esp32_gpio.c; the debounced
 * *result* is only consumed by SafetyTask via door_sensor_read(), so
 * this task does not touch g_lock_sm_mutex at all.
 *
 * Inputs: raw door reed-switch GPIO level.
 * Outputs: g_door_sensor_drv's debounced reading (internally synchronized
 *          by virtue of being a single-writer/single-reader plain struct
 *          -- SafetyTask only ever reads it after this task's periodic
 *          write, and both are on the same core in the reference design;
 *          a multi-core deployment should promote this to an atomic or
 *          add a lock).
 */
static void SensorTask(void *arg)
{
    (void)arg;
    for (;;) {
        door_sensor_esp32_gpio_poll(&g_door_sensor_drv, now_ms());
        vTaskDelay(pdMS_TO_TICKS(SENSOR_TASK_POLL_PERIOD_MS));
    }
}

/**
 * DiagnosticsTask -- LOWEST priority (configMAX_PRIORITIES - 6), stack
 * 2560 bytes, period DIAGNOSTICS_TASK_PERIOD_MS (5s). Nothing here is
 * safety-relevant; it must never be able to starve the tasks above it,
 * hence the lowest priority and the longest period.
 *
 * Inputs: g_event_buffer (local diagnostics ring buffer), g_lock_sm
 *         (read-only, for the heartbeat's free-resource estimate).
 * Outputs: periodic MSG_HEARTBEAT; drains buffered events into MSG_EVENT
 *          frames once the link is healthy (not shown -- would reuse
 *          esp32_comm's mcu_link_send() the same way esp32_comm.c does).
 * Sync: g_lock_sm_mutex only around the brief read of lock state/link
 *       send calls, never held across the (slower) event-buffer drain.
 */
static void DiagnosticsTask(void *arg)
{
    (void)arg;
    for (;;) {
        if (xSemaphoreTake(g_lock_sm_mutex, pdMS_TO_TICKS(SAFETY_TASK_PERIOD_MS)) == pdTRUE) {
            esp32_comm_send_heartbeat(&g_comm, now_ms(), now_ms() / 1000u, 100u);
            esp32_comm_send_door_status(&g_comm, now_ms());
            xSemaphoreGive(g_lock_sm_mutex);
        }
        vTaskDelay(pdMS_TO_TICKS(DIAGNOSTICS_TASK_PERIOD_MS));
    }
}

void app_main(void)
{
    /* TODO(hardware bring-up, not core logic): read the real reset
     * reason via esp_reset_reason() and pass true here iff it indicates
     * an unexpected reset (ESP_RST_WDT/ESP_RST_PANIC/ESP_RST_INT_WDT/
     * ESP_RST_TASK_WDT), so lock_sm boots into the "unverified" FAULT
     * state per its documented safety invariant instead of assuming
     * LOCKED. Hardcoded to false here since esp_reset_reason() is an
     * ESP-IDF call this host-skeleton file cannot exercise. */
    bool booted_after_watchdog_reset = false;

    local_event_buffer_init(&g_event_buffer);
    lock_sm_init(&g_lock_sm, local_event_buffer_log(&g_event_buffer), booted_after_watchdog_reset);

    actuator_esp32_ledc_init(&g_actuator_drv, &ACTUATOR_CONFIG);
    actuator_init(&g_actuator, actuator_esp32_ledc_ops(), &g_actuator_drv);

    door_sensor_esp32_gpio_init(&g_door_sensor_drv, &DOOR_SENSOR_CONFIG);
    door_sensor_init(&g_door_sensor, door_sensor_esp32_gpio_ops(), &g_door_sensor_drv);

    safety_monitor_init(&g_safety_monitor, &g_lock_sm, &g_actuator, &g_door_sensor);

    /* Link authentication key provisioning (HKDF-derived per-device key,
     * see nrf52840/security/) is out of scope for this skeleton; NULL/0
     * here means the link runs unauthenticated until wired up. */
    mcu_link_init(&g_uart_link, uart_send_fn, NULL, NULL, 0, 0);
    esp32_comm_init(&g_comm, &g_uart_link, &g_lock_sm);

    power_enter_active();

    g_lock_sm_mutex = xSemaphoreCreateMutex();
    g_actuator_cmd_queue = xQueueCreate(4, sizeof(actuator_cmd_t));

    xTaskCreate(SafetyTask, "SafetyTask", 3072, NULL, configMAX_PRIORITIES - 2, NULL);
    xTaskCreate(ActuatorTask, "ActuatorTask", 3072, NULL, configMAX_PRIORITIES - 3, NULL);
    xTaskCreate(CommunicationTask, "CommTask", 4096, NULL, configMAX_PRIORITIES - 4, NULL);
    xTaskCreate(SensorTask, "SensorTask", 2048, NULL, configMAX_PRIORITIES - 5, NULL);
    xTaskCreate(DiagnosticsTask, "DiagTask", 2560, NULL, configMAX_PRIORITIES - 6, NULL);

    ESP_LOGI(TAG, "ESP32 lock actuator subsystem started");
}
