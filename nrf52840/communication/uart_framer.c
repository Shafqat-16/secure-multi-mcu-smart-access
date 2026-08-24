#include "uart_framer.h"
#include "mcu_protocol.h"
#include "crc16.h"

void uart_framer_init(uart_framer_t *framer, ring_buffer_t *rx_buffer)
{
    framer->rx = rx_buffer;
}

static uart_framer_result_t resync_one_byte(uart_framer_t *framer)
{
    uint8_t discard[1];
    size_t read;
    ring_buffer_pop(framer->rx, discard, 1, &read);
    return UART_FRAMER_RESYNCED;
}

uart_framer_result_t uart_framer_poll(uart_framer_t *framer, uint8_t *out_buf, size_t out_cap,
                                       size_t *out_len)
{
    ring_buffer_t *rx = framer->rx;

    if (ring_buffer_count(rx) == 0) {
        return UART_FRAMER_NEED_MORE_DATA;
    }

    uint8_t byte0;
    size_t read;
    ring_buffer_peek(rx, &byte0, 1, &read);
    if (byte0 != MCU_PROTO_SYNC_0) {
        return resync_one_byte(framer);
    }

    if (ring_buffer_count(rx) < 2) {
        return UART_FRAMER_NEED_MORE_DATA;
    }
    uint8_t first_two[2];
    ring_buffer_peek(rx, first_two, 2, &read);
    if (first_two[1] != MCU_PROTO_SYNC_1) {
        return resync_one_byte(framer);
    }

    if (ring_buffer_count(rx) < MCU_PROTO_HEADER_LEN) {
        return UART_FRAMER_NEED_MORE_DATA;
    }
    uint8_t header[MCU_PROTO_HEADER_LEN];
    ring_buffer_peek(rx, header, MCU_PROTO_HEADER_LEN, &read);

    uint16_t crc_calc = crc16_ccitt(header, MCU_PROTO_HEADER_LEN - 2u);
    uint16_t crc_rx = (uint16_t)(header[8] | ((uint16_t)header[9] << 8));
    if (crc_calc != crc_rx) {
        /* Coincidental SYNC match in random data -- slide the window by
         * one and let the caller retry rather than discarding a
         * possibly-genuine frame that merely hasn't fully arrived yet
         * (a real corrupted header would also land here, and will be
         * re-detected as garbage on every subsequent shift until the
         * stream re-aligns on the next genuine SYNC pair). */
        return resync_one_byte(framer);
    }

    uint8_t flags = header[4];
    uint8_t payload_len = header[7];
    bool authenticated = (flags & MCU_FLAG_AUTHENTICATED) != 0u;
    size_t total_len = mcu_frame_wire_size(payload_len, authenticated);

    if (total_len > out_cap || total_len > MCU_PROTO_MAX_FRAME_LEN) {
        return resync_one_byte(framer);
    }
    if (ring_buffer_count(rx) < total_len) {
        return UART_FRAMER_NEED_MORE_DATA;
    }

    ring_buffer_pop(rx, out_buf, total_len, out_len);
    return UART_FRAMER_FRAME_READY;
}
