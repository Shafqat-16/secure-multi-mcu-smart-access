/**
 * @file uart_framer.h
 * @brief Extracts candidate mcu_frame_t wire frames from a raw, possibly
 *        noisy UART byte stream.
 *
 * mcu_link_receive() (common/include/mcu_link.h) validates one
 * already-extracted candidate frame; something has to first find where
 * that frame starts and ends inside a continuous byte stream that may
 * contain line noise, partial frames (still arriving), or garbage after
 * a UART framing error. That is this module's only job -- it never
 * inspects payload semantics, so it is shared verbatim by every UART
 * link in the project (nRF52840<->ESP32 here; the same approach applies
 * to the ESP32<->nRF9160 gateway link).
 *
 * Algorithm: scan for the two SYNC bytes, then require enough buffered
 * bytes to read the fixed 10-byte header (which reveals PAYLOAD_LENGTH
 * and the AUTHENTICATED flag, and hence the total frame length), then
 * wait for that many bytes to be available. A header CRC mismatch at
 * this stage almost always means the "SYNC" match was coincidental data
 * (or the resync point is wrong) rather than a corrupted real frame, so
 * on mismatch the framer discards just the first SYNC byte and
 * re-scans, rather than discarding the whole tentative frame -- this
 * gives fast recovery from noise without needing a dedicated
 * "corruption" fault path here (mcu_link_receive still separately
 * reports MCU_ERR_CRC_MISMATCH for a frame that DID have a valid header
 * CRC candidate but failed on the full body/auth tag).
 */
#ifndef UART_FRAMER_H
#define UART_FRAMER_H

#include "mcu_types.h"
#include "ring_buffer.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum uart_framer_result {
    UART_FRAMER_FRAME_READY = 0, /* out_frame_buf/out_frame_len populated */
    UART_FRAMER_NEED_MORE_DATA,  /* not an error -- wait for more bytes */
    UART_FRAMER_RESYNCED,        /* discarded a false SYNC match; caller may call again */
} uart_framer_result_t;

typedef struct uart_framer {
    ring_buffer_t *rx; /* not owned; caller feeds bytes into this via ring_buffer_push */
} uart_framer_t;

void uart_framer_init(uart_framer_t *framer, ring_buffer_t *rx_buffer);

/**
 * @brief Attempt to extract one complete candidate frame.
 *
 * Call repeatedly (e.g. once per received UART chunk, and again after
 * each UART_FRAMER_RESYNCED) until it returns UART_FRAMER_NEED_MORE_DATA.
 * On UART_FRAMER_FRAME_READY, the frame bytes have already been removed
 * from `rx` and copied into out_buf; hand them to mcu_link_receive().
 */
uart_framer_result_t uart_framer_poll(uart_framer_t *framer, uint8_t *out_buf, size_t out_cap,
                                       size_t *out_len);

#ifdef __cplusplus
}
#endif

#endif /* UART_FRAMER_H */
