#include "mcu_link.h"
#include <string.h>

void mcu_link_init(mcu_link_t *link, mcu_link_send_fn send_fn, void *send_ctx,
                    const uint8_t *auth_key, size_t auth_key_len, uint16_t tx_seq_start)
{
    memset(link, 0, sizeof(*link));
    mcu_sequence_generator_init(&link->tx_seq, tx_seq_start);
    mcu_sequence_reset(&link->rx_seq);
    link->send_fn = send_fn;
    link->send_ctx = send_ctx;
    link->auth_key = auth_key;
    link->auth_key_len = auth_key_len;
}

static mcu_status_t build_and_send(mcu_link_t *link, uint16_t seq, mcu_msg_type_t msg_type,
                                    uint8_t flags, const uint8_t *payload, uint8_t payload_len,
                                    uint8_t *encoded_out, size_t *encoded_len_out)
{
    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = (uint8_t)msg_type;
    frame.header.flags = flags;
    frame.header.sequence = seq;
    frame.header.payload_len = payload_len;
    if (payload_len > 0) {
        memcpy(frame.payload, payload, payload_len);
    }

    mcu_status_t rc = mcu_frame_encode(&frame, link->auth_key, link->auth_key_len,
                                        encoded_out, MCU_PROTO_MAX_FRAME_LEN, encoded_len_out);
    if (rc != MCU_OK) {
        return rc;
    }
    return link->send_fn(link->send_ctx, encoded_out, *encoded_len_out);
}

mcu_status_t mcu_link_send(mcu_link_t *link, uint32_t now_ms, mcu_msg_type_t msg_type,
                            uint8_t flags, const uint8_t *payload, uint8_t payload_len)
{
    if (link == NULL || (payload_len > 0 && payload == NULL)) {
        return MCU_ERR_INVALID_ARG;
    }
    if (link->auth_key_len > 0) {
        flags |= MCU_FLAG_AUTHENTICATED;
    }

    bool reliable = (flags & MCU_FLAG_REQUIRES_ACK) != 0u;
    if (reliable && link->awaiting_ack) {
        return MCU_ERR_QUEUE_FULL; /* stop-and-wait: one outstanding frame at a time */
    }

    uint16_t seq = mcu_sequence_generator_next(&link->tx_seq);
    size_t encoded_len = 0;
    uint8_t encoded[MCU_PROTO_MAX_FRAME_LEN];

    mcu_status_t rc = build_and_send(link, seq, msg_type, flags, payload, payload_len,
                                      encoded, &encoded_len);
    if (rc != MCU_OK) {
        return rc;
    }
    link->stat_frames_sent++;

    if (reliable) {
        memcpy(link->pending_frame, encoded, encoded_len);
        link->pending_len = encoded_len;
        link->pending_seq = seq;
        link->retry_count = 0;
        link->last_send_ms = now_ms;
        link->awaiting_ack = true;
    }
    return MCU_OK;
}

mcu_status_t mcu_link_send_reliable(mcu_link_t *link, uint32_t now_ms, mcu_msg_type_t msg_type,
                                     const uint8_t *payload, uint8_t payload_len)
{
    return mcu_link_send(link, now_ms, msg_type, MCU_FLAG_REQUIRES_ACK, payload, payload_len);
}

mcu_status_t mcu_link_tick(mcu_link_t *link, uint32_t now_ms)
{
    if (link == NULL || !link->awaiting_ack) {
        return MCU_OK;
    }

    uint32_t backoff = MCU_PROTO_ACK_TIMEOUT_MS + (uint32_t)link->retry_count * MCU_PROTO_RETRY_BACKOFF_MS;
    if ((now_ms - link->last_send_ms) < backoff) {
        return MCU_OK; /* still within the timeout window */
    }

    if (link->retry_count >= MCU_PROTO_MAX_RETRIES) {
        link->awaiting_ack = false;
        link->stat_link_failures++;
        return MCU_ERR_RETRY_EXHAUSTED;
    }

    /* Resend the exact original wire bytes. The FLAGS byte is covered by
     * the header CRC, so an MCU_FLAG_RETRANSMIT marker can't be patched
     * in after the fact without recomputing the CRC; the receiver's
     * dedup relies solely on the (unchanged) sequence number anyway, so
     * a retransmit marker isn't required for correctness. */
    link->retry_count++;
    link->last_send_ms = now_ms;
    link->stat_frames_retried++;
    return link->send_fn(link->send_ctx, link->pending_frame, link->pending_len);
}

mcu_status_t mcu_link_receive(mcu_link_t *link, const uint8_t *raw, size_t raw_len,
                               mcu_frame_t *out_frame)
{
    if (link == NULL || raw == NULL || out_frame == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    mcu_status_t rc = mcu_frame_decode(raw, raw_len, link->auth_key, link->auth_key_len, out_frame);
    if (rc != MCU_OK) {
        link->stat_frames_rejected++;
        return rc;
    }

    mcu_seq_result_t seq_result = mcu_sequence_validate(&link->rx_seq, out_frame->header.sequence);
    if (seq_result == MCU_SEQ_REJECT_DUPLICATE) {
        link->stat_frames_rejected++;
        return MCU_ERR_SEQUENCE_DUPLICATE;
    }
    if (seq_result == MCU_SEQ_REJECT_TOO_OLD) {
        link->stat_frames_rejected++;
        return MCU_ERR_SEQUENCE_OLD;
    }

    link->stat_frames_received++;
    return MCU_OK;
}

void mcu_link_on_ack(mcu_link_t *link, uint16_t acked_seq)
{
    if (link->awaiting_ack && link->pending_seq == acked_seq) {
        link->awaiting_ack = false;
        link->retry_count = 0;
    }
}

void mcu_link_on_nack(mcu_link_t *link, uint16_t rejected_seq)
{
    if (link->awaiting_ack && link->pending_seq == rejected_seq) {
        /* Force the next tick() to retry immediately rather than waiting
         * out the backoff window. */
        link->last_send_ms = 0;
    }
}

bool mcu_link_is_awaiting_ack(const mcu_link_t *link)
{
    return link->awaiting_ack;
}
