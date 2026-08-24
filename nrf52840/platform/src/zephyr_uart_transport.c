/**
 * @file zephyr_uart_transport.c
 * @brief UART transport binding the portable uart_framer.c /
 *        mcu_link_t send callback to Zephyr's async UART driver API.
 *
 * NOT BUILD-VERIFIED (see nrf52840/README.md). Written against
 * `zephyr/drivers/uart.h`'s async API conventions (UART_RX_RDY event
 * delivering a buffer into the ISR-safe ring buffer, `uart_tx()` for
 * transmit) as used throughout Nordic's nRF Connect SDK samples.
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>

#include "ring_buffer.h"
#include "uart_framer.h"
#include "mcu_link.h"

#define UART_RX_STORAGE_LEN 512u

static const struct device *esp32_uart = DEVICE_DT_GET(DT_NODELABEL(uart1));
static uint8_t rx_storage[UART_RX_STORAGE_LEN];
static ring_buffer_t rx_ring;
static uart_framer_t framer;

static void uart_isr_callback(const struct device *dev, struct uart_event *evt, void *user_data)
{
    ARG_UNUSED(dev);
    ARG_UNUSED(user_data);

    if (evt->type == UART_RX_RDY) {
        /* ISR context: ring_buffer_push is O(n) memcpy-style work with no
         * blocking, safe to call here as long as CommunicationTask is the
         * only consumer (single-producer/single-consumer, matching
         * ring_buffer.h's stated non-reentrancy contract). */
        ring_buffer_push(&rx_ring, evt->data.rx.buf + evt->data.rx.offset, evt->data.rx.len);
    }
}

void zephyr_uart_transport_init(void)
{
    ring_buffer_init(&rx_ring, rx_storage, sizeof(rx_storage));
    uart_framer_init(&framer, &rx_ring);
    uart_callback_set(esp32_uart, uart_isr_callback, NULL);
    /* uart_rx_enable(...) with a driver-owned double-buffer would be
     * configured here in a real build. */
}

/** mcu_link_send_fn implementation: transmit encoded frame bytes. */
mcu_status_t zephyr_uart_send(void *ctx, const uint8_t *data, size_t len)
{
    ARG_UNUSED(ctx);
    int rc = uart_tx(esp32_uart, data, len, SYS_FOREVER_US);
    return (rc == 0) ? MCU_OK : MCU_ERR_HARDWARE_FAULT;
}

/** Called from CommunicationTask: drains as many complete frames out of
 *  the RX ring as are currently available. */
size_t zephyr_uart_poll_frame(uint8_t *out_buf, size_t out_cap)
{
    size_t out_len = 0;
    uart_framer_result_t rc = uart_framer_poll(&framer, out_buf, out_cap, &out_len);
    while (rc == UART_FRAMER_RESYNCED) {
        rc = uart_framer_poll(&framer, out_buf, out_cap, &out_len);
    }
    return (rc == UART_FRAMER_FRAME_READY) ? out_len : 0;
}
