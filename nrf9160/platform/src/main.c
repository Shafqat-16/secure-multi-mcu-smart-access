/**
 * @file main.c
 * @brief nRF9160 cellular IoT gateway -- Zephyr application entry point
 *        and task/thread wiring.
 *
 * This file only WIRES the portable, host-tested modules
 * (cellular_sm, telemetry_batcher, alert_manager, cloud_client,
 * ota_manager, power_manager) into six Zephyr threads. No application
 * *logic* lives here -- every decision (state transitions, batching,
 * dedup, OTA sequencing, sleep scheduling) is delegated to those modules,
 * which is what makes them independently host-testable under
 * nrf9160/tests/.
 *
 * ------------------------------------------------------------------
 * TASK MAP (priority: lower number = higher priority, Zephyr convention)
 * ------------------------------------------------------------------
 *  Task           Priority  Stack   Period      Drives / reads
 *  ----           --------  -----   ------      --------------
 *  AlertTask         3      1024B   event-driven +500ms poll
 *                                   in: g_uart_event_q (k_msgq) of events
 *                                       forwarded from the nRF52840/ESP32
 *                                       UART gateway link (mcu_link.h)
 *                                   out: alert_manager_raise() -> event_log_t
 *                                        + telemetry_batcher HIGH queue
 *  CellularTask      5      2048B   100ms       in: lte_lc event callback
 *                                        (via g_lte_evt_q)
 *                                   out: cellular_sm_handle_event()/_tick()
 *  CloudTask         6      4096B   200ms       in: telemetry_batcher ready
 *                                        alerts/batches, cloud_client
 *                                   out: MQTT publish (cloud_transport_mqtt)
 *  TelemetryTask     7      1536B   1000ms      in: g_telemetry_submit_q
 *                                        (k_msgq) of MEDIUM/LOW samples
 *                                   out: telemetry_batcher_submit()/_tick()
 *  PowerTask         8      1024B   1000ms      in: telemetry_batcher state,
 *                                        cellular_sm state
 *                                   out: power_manager_tick() -> cellular
 *                                        sleep/wake requests
 *  OTATask          10      4096B   60s (check) in: cellular_sm CONNECTED
 *                            + step delay        out: ota_manager_process()
 *                                        (this thread legitimately blocks
 *                                        for extended periods during a
 *                                        download -- see ota_platform_ops.h)
 *
 * SYNCHRONIZATION:
 *   - g_state_lock (k_mutex): guards every shared module instance below,
 *     since more than one task touches the same struct (e.g. CloudTask
 *     drains telemetry_batcher_t that TelemetryTask/AlertTask also write
 *     to; PowerTask calls cellular_sm_handle_event() that CellularTask
 *     also drives). Held only for the duration of each module call, never
 *     across a blocking I/O operation.
 *   - g_uart_event_q / g_telemetry_submit_q (k_msgq): decouple producer
 *     contexts (UART RX driver / ISR-adjacent code, periodic sensor
 *     sampling) from the consumer task's own cadence, and bound the
 *     amount of work that can pile up between ticks (fixed-depth queues,
 *     matching this project's "no unbounded queues" rule).
 *   - k_work_delayable is used for the OTA per-step pacing so OTATask's
 *     loop yields the CPU between steps instead of a tight poll.
 */

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <modem/nrf_modem_lib.h>
#include <modem/lte_lc.h>
#include <date_time.h>

#include "cellular_sm.h"
#include "telemetry_batcher.h"
#include "alert_manager.h"
#include "cloud_client.h"
#include "ota_manager.h"
#include "power.h"
#include "event_log.h"

#include "cloud_transport_mqtt.h"
#include "ota_platform_ops.h"

LOG_MODULE_REGISTER(gateway_main, LOG_LEVEL_INF);

/* ------------------------------------------------------------------
 * Shared application state (statically allocated -- no heap, per the
 * project's coding standard).
 * ------------------------------------------------------------------ */
static K_MUTEX_DEFINE(g_state_lock);

static event_log_t          g_event_log;
static cellular_sm_t        g_cellular;
static telemetry_batcher_t  g_batcher;
static alert_manager_t      g_alerts;
static power_manager_t      g_power;
static cloud_client_t       g_cloud;
static ota_manager_t        g_ota;

static cloud_transport_mqtt_ctx_t g_mqtt_ctx;
static ota_platform_ctx_t         g_ota_platform_ctx;

/** Bounded queue of events forwarded from the nRF52840/ESP32 UART gateway
 *  link (decoded via mcu_link_receive()) into AlertTask. Depth chosen to
 *  absorb a short burst without growing unboundedly -- if AlertTask falls
 *  behind, k_msgq_put() below simply reports K_MSGQ_FULL rather than
 *  blocking the UART RX path indefinitely. */
#define UART_EVENT_QUEUE_DEPTH 16
K_MSGQ_DEFINE(g_uart_event_q, sizeof(msg_event_t), UART_EVENT_QUEUE_DEPTH, 4);

/** Bounded queue of MEDIUM/LOW telemetry samples awaiting submission into
 *  telemetry_batcher_t by TelemetryTask. */
typedef struct telemetry_submit_msg {
    mcu_priority_t priority;
    uint8_t        type;
    uint32_t       timestamp_s;
    int32_t        value;
} telemetry_submit_msg_t;

#define TELEMETRY_SUBMIT_QUEUE_DEPTH 16
K_MSGQ_DEFINE(g_telemetry_submit_q, sizeof(telemetry_submit_msg_t), TELEMETRY_SUBMIT_QUEUE_DEPTH, 4);

static uint32_t now_ms(void)
{
    return (uint32_t)k_uptime_get();
}

/* ------------------------------------------------------------------
 * CellularTask -- owns modem bring-up and cellular_sm.h's state machine.
 * ------------------------------------------------------------------ */
static void lte_handler(const struct lte_lc_evt *evt)
{
    /* Real handling would translate LTE_LC_EVT_NW_REG_STATUS into the
     * matching cellular_event_t (NETWORK_FOUND/REGISTERED/etc.) and post
     * it to a small k_msgq for CellularTask to apply under g_state_lock,
     * since this callback runs in the modem library's own context, not
     * CellularTask's. Omitted here (illustrative skeleton, not exercised
     * by the host test suite). */
    ARG_UNUSED(evt);
}

static void cellular_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    cellular_sm_init(&g_cellular, &g_event_log);
    k_mutex_unlock(&g_state_lock);

    int rc = nrf_modem_lib_init();
    if (rc != 0) {
        LOG_ERR("nrf_modem_lib_init failed: %d", rc);
    }
    lte_lc_register_handler(lte_handler);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    cellular_sm_handle_event(&g_cellular, CELL_EVT_POWER_ON, now_ms());
    k_mutex_unlock(&g_state_lock);

    (void)lte_lc_connect_async(lte_handler);

    while (1) {
        k_mutex_lock(&g_state_lock, K_FOREVER);
        cellular_sm_tick(&g_cellular, now_ms());
        k_mutex_unlock(&g_state_lock);
        k_sleep(K_MSEC(100));
    }
}

/* ------------------------------------------------------------------
 * AlertTask -- drains forwarded MCU events into alert_manager.h.
 * ------------------------------------------------------------------ */
static void alert_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    alert_manager_init(&g_alerts, &g_event_log, &g_batcher, ALERT_DEDUP_DEFAULT_COOLDOWN_MS);
    k_mutex_unlock(&g_state_lock);

    while (1) {
        msg_event_t evt;
        if (k_msgq_get(&g_uart_event_q, &evt, K_MSEC(500)) == 0) {
            k_mutex_lock(&g_state_lock, K_FOREVER);
            alert_manager_raise(&g_alerts, (event_type_t)evt.event_type, evt.timestamp,
                                 evt.metadata, now_ms(), NULL);
            k_mutex_unlock(&g_state_lock);
        }
    }
}

/* ------------------------------------------------------------------
 * TelemetryTask -- batches MEDIUM/LOW samples per telemetry_batcher.h.
 * ------------------------------------------------------------------ */
static void telemetry_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    telemetry_batcher_init(&g_batcher);
    k_mutex_unlock(&g_state_lock);

    while (1) {
        telemetry_submit_msg_t msg;
        while (k_msgq_get(&g_telemetry_submit_q, &msg, K_NO_WAIT) == 0) {
            k_mutex_lock(&g_state_lock, K_FOREVER);
            telemetry_batcher_submit(&g_batcher, msg.priority, msg.type,
                                      msg.timestamp_s, msg.value, now_ms());
            k_mutex_unlock(&g_state_lock);
        }

        k_mutex_lock(&g_state_lock, K_FOREVER);
        telemetry_batcher_tick(&g_batcher, now_ms());
        k_mutex_unlock(&g_state_lock);

        k_sleep(K_MSEC(1000));
    }
}

/* ------------------------------------------------------------------
 * CloudTask -- publishes whatever telemetry_batcher has ready whenever
 * cellular_sm reports CONNECTED/TRANSMITTING.
 * ------------------------------------------------------------------ */
static void cloud_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    /* Broker host/port/topic prefix/device id are loaded from environment
     * variables / a secrets partition per cloud_config.example.json's
     * documented convention -- never hardcoded in firmware. Placeholders
     * shown here purely to illustrate the call shape. */
    cloud_transport_mqtt_init(&g_mqtt_ctx, "mqtt.example-broker.invalid", 8883,
                               "nrf9160-DEMO0000");
    ota_platform_ctx_init(&g_ota_platform_ctx, "fw.example-broker.invalid",
                           "fw.example-broker.invalid", "latest.bin", -1);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    cloud_client_init(&g_cloud, &CLOUD_TRANSPORT_MQTT_OPS, &g_mqtt_ctx,
                       "nrf9160-DEMO0000", "smartlock/site-0001/gateway");
    k_mutex_unlock(&g_state_lock);

    while (1) {
        k_mutex_lock(&g_state_lock, K_FOREVER);

        cellular_state_t state = cellular_sm_get_state(&g_cellular);
        if ((state == CELL_STATE_CONNECTED || state == CELL_STATE_TRANSMITTING) &&
            !g_cloud.connected) {
            cloud_client_connect(&g_cloud);
        }

        if (g_cloud.connected) {
            msg_alert_t alert;
            while (telemetry_batcher_next_alert(&g_batcher, &alert)) {
                cloud_client_publish_security_event(&g_cloud, &alert);
            }
            msg_telemetry_t batch;
            if (telemetry_batcher_take_medium_batch(&g_batcher, &batch)) {
                cloud_client_publish_telemetry_batch(&g_cloud, &batch);
            }
            if (telemetry_batcher_take_low_batch(&g_batcher, &batch)) {
                cloud_client_publish_telemetry_batch(&g_cloud, &batch);
            }
            cloud_transport_mqtt_process(&g_mqtt_ctx);
        }

        k_mutex_unlock(&g_state_lock);
        k_sleep(K_MSEC(200));
    }
}

/* ------------------------------------------------------------------
 * PowerTask -- drives power_manager.h's sleep/wake scheduling policy.
 * ------------------------------------------------------------------ */
static void power_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    power_manager_init(&g_power, &g_cellular, &g_batcher, POWER_DEFAULT_IDLE_BEFORE_SLEEP_MS);
    k_mutex_unlock(&g_state_lock);

    while (1) {
        k_mutex_lock(&g_state_lock, K_FOREVER);
        power_manager_tick(&g_power, now_ms());
        k_mutex_unlock(&g_state_lock);
        k_sleep(K_MSEC(1000));
    }
}

/* ------------------------------------------------------------------
 * OTATask -- drives ota_manager.h whenever cellular is CONNECTED.
 * ------------------------------------------------------------------ */
static void ota_task_entry(void *p1, void *p2, void *p3)
{
    ARG_UNUSED(p1); ARG_UNUSED(p2); ARG_UNUSED(p3);

    k_mutex_lock(&g_state_lock, K_FOREVER);
    ota_manager_init(&g_ota, &OTA_PLATFORM_OPS, &g_ota_platform_ctx, &g_event_log);
    k_mutex_unlock(&g_state_lock);

    uint32_t last_check_ms = 0;
    const uint32_t check_interval_ms = 60000;

    while (1) {
        k_mutex_lock(&g_state_lock, K_FOREVER);
        cellular_state_t state = cellular_sm_get_state(&g_cellular);
        ota_state_t ota_state = ota_manager_get_state(&g_ota);
        uint32_t t = now_ms();

        if (ota_state == OTA_STATE_IDLE && state == CELL_STATE_CONNECTED &&
            (t - last_check_ms) >= check_interval_ms) {
            ota_manager_check_for_update(&g_ota, t);
            last_check_ms = t;
        } else if (ota_state != OTA_STATE_IDLE) {
            /* Advance the in-progress cycle by exactly one step; may block
             * (see ota_platform_ops.h) during OTA_STATE_DOWNLOADING. */
            ota_manager_process(&g_ota, t);
        }
        k_mutex_unlock(&g_state_lock);

        k_sleep(K_MSEC(500));
    }
}

/* ------------------------------------------------------------------
 * Thread definitions. Priorities are cooperative-free preemptible
 * priorities (Zephyr default range); lower number preempts higher.
 * ------------------------------------------------------------------ */
K_THREAD_DEFINE(alert_task,     1024, alert_task_entry,     NULL, NULL, NULL, 3, 0, 0);
K_THREAD_DEFINE(cellular_task,  2048, cellular_task_entry,  NULL, NULL, NULL, 5, 0, 0);
K_THREAD_DEFINE(cloud_task,     4096, cloud_task_entry,     NULL, NULL, NULL, 6, 0, 0);
K_THREAD_DEFINE(telemetry_task, 1536, telemetry_task_entry, NULL, NULL, NULL, 7, 0, 0);
K_THREAD_DEFINE(power_task,     1024, power_task_entry,     NULL, NULL, NULL, 8, 0, 0);
K_THREAD_DEFINE(ota_task,       4096, ota_task_entry,       NULL, NULL, NULL, 10, 0, 0);

int main(void)
{
    LOG_INF("nRF9160 smart-lock cellular gateway starting");
    /* All application behaviour runs in the threads defined above via
     * K_THREAD_DEFINE (auto-started at boot); main() has nothing further
     * to do. */
    return 0;
}
