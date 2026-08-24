/**
 * @file mcu_link.h
 * @brief Transport-agnostic reliable link engine shared by every physical
 *        hop in the system (nRF52840 <-> ESP32 UART, ESP32/nRF52840 <->
 *        nRF9160 UART gateway link). Implements the bounded retry / ACK
 *        / NACK / duplicate-detection behaviour described in
 *        docs/communication_protocol.md on top of mcu_frame_encode/decode
 *        and mcu_sequence.
 *
 * Design: stop-and-wait with a single outstanding unacknowledged frame.
 * This is the correct choice for a point-to-point, low-MTU UART link
 * with only two participants -- a sliding window adds complexity with no
 * real benefit here, and stop-and-wait keeps RAM usage (one pending
 * frame buffer) and worst-case behaviour trivially analyzable, which
 * matters more than throughput for lock-control traffic.
 *
 * The engine does not own a byte transport itself: the caller supplies a
 * `send_fn` used to hand encoded bytes to the platform UART/queue driver,
 * and calls mcu_link_receive() whenever a candidate frame has been
 * extracted from the incoming byte stream (framing/resync of the raw
 * byte stream against MCU_PROTO_SYNC_0/1 is the platform driver's job,
 * since that is inherently stream-oriented and differs per RTOS).
 */
#ifndef MCU_LINK_H
#define MCU_LINK_H

#include "mcu_types.h"
#include "mcu_protocol.h"
#include "mcu_sequence.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef mcu_status_t (*mcu_link_send_fn)(void *user_ctx, const uint8_t *data, size_t len);

typedef struct mcu_link {
    mcu_sequence_generator_t tx_seq;
    mcu_sequence_tracker_t   rx_seq;

    const uint8_t *auth_key;
    size_t         auth_key_len; /* 0 => link does not authenticate frames */

    mcu_link_send_fn send_fn;
    void            *send_ctx;

    uint8_t  pending_frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t   pending_len;
    uint16_t pending_seq;
    uint8_t  retry_count;
    uint32_t last_send_ms;
    bool     awaiting_ack;

    uint32_t stat_frames_sent;
    uint32_t stat_frames_retried;
    uint32_t stat_frames_received;
    uint32_t stat_frames_rejected;
    uint32_t stat_link_failures; /* retry budget exhausted */
} mcu_link_t;

void mcu_link_init(mcu_link_t *link, mcu_link_send_fn send_fn, void *send_ctx,
                    const uint8_t *auth_key, size_t auth_key_len, uint16_t tx_seq_start);

/**
 * @brief Encode and send a message, tracking it for retry if
 *        MCU_FLAG_REQUIRES_ACK is set in flags.
 *
 * @return MCU_OK on success, MCU_ERR_QUEUE_FULL if a reliable frame is
 *         already awaiting acknowledgement (stop-and-wait), or a
 *         propagated mcu_frame_encode() error.
 */
mcu_status_t mcu_link_send(mcu_link_t *link, uint32_t now_ms, mcu_msg_type_t msg_type,
                            uint8_t flags, const uint8_t *payload, uint8_t payload_len);

/** Convenience: send with MCU_FLAG_REQUIRES_ACK (+ AUTHENTICATED if the link has a key). */
mcu_status_t mcu_link_send_reliable(mcu_link_t *link, uint32_t now_ms, mcu_msg_type_t msg_type,
                                     const uint8_t *payload, uint8_t payload_len);

/**
 * @brief Must be called periodically. Resends the pending frame after
 *        MCU_PROTO_ACK_TIMEOUT_MS * retry_count backoff if no ACK/NACK
 *        has arrived, up to MCU_PROTO_MAX_RETRIES.
 * @return MCU_OK (idle or retried), MCU_ERR_RETRY_EXHAUSTED once the
 *         retry budget is spent -- caller should treat the link as down
 *         (raise FAULT_COMM_LINK / EVENT_COMMUNICATION_FAILURE).
 */
mcu_status_t mcu_link_tick(mcu_link_t *link, uint32_t now_ms);

/** Feed one already-extracted candidate frame (raw bytes) from the wire. */
mcu_status_t mcu_link_receive(mcu_link_t *link, const uint8_t *raw, size_t raw_len,
                               mcu_frame_t *out_frame);

/** Notify the link that MSG_ACK for `acked_seq` was received. */
void mcu_link_on_ack(mcu_link_t *link, uint16_t acked_seq);

/** Notify the link that MSG_NACK was received; forces immediate retry (no backoff wait). */
void mcu_link_on_nack(mcu_link_t *link, uint16_t rejected_seq);

/** True while a reliable frame is outstanding (retry budget not yet exhausted). */
bool mcu_link_is_awaiting_ack(const mcu_link_t *link);

#ifdef __cplusplus
}
#endif

#endif /* MCU_LINK_H */
