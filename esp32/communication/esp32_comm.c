#include "esp32_comm.h"
#include "mcu_messages.h"
#include "command_validator.h"
#include <stddef.h>

mcu_status_t esp32_comm_init(esp32_comm_t *comm, mcu_link_t *link, lock_sm_t *sm)
{
    if (comm == NULL || link == NULL || sm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    comm->link = link;
    comm->lock_sm = sm;
    return MCU_OK;
}

static mcu_status_t send_ack(esp32_comm_t *comm, uint32_t now_ms, uint16_t acked_seq)
{
    msg_ack_t ack = { .acked_seq = acked_seq };
    uint8_t buf[2];
    int len = mcu_pack_ack(&ack, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send(comm->link, now_ms, MSG_ACK, 0, buf, (uint8_t)len);
}

static mcu_status_t send_nack(esp32_comm_t *comm, uint32_t now_ms, uint16_t rejected_seq,
                               mcu_nack_reason_t reason)
{
    msg_nack_t nack = { .reason = (uint8_t)reason, .rejected_seq = rejected_seq };
    uint8_t buf[3];
    int len = mcu_pack_nack(&nack, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send(comm->link, now_ms, MSG_NACK, 0, buf, (uint8_t)len);
}

static mcu_status_t handle_command(esp32_comm_t *comm, uint32_t now_ms, const mcu_frame_t *frame)
{
    validated_command_t vc = {0};
    command_validation_result_t result =
        command_validator_check(frame, lock_sm_get_state(comm->lock_sm), &vc);

    if (result != CMD_VALID) {
        mcu_nack_reason_t reason = command_validation_result_to_nack_reason(result);
        return send_nack(comm, now_ms, frame->header.sequence, reason);
    }

    mcu_status_t rc = lock_sm_handle_event(comm->lock_sm, vc.event, now_ms, vc.request_id);
    if (rc != MCU_OK) {
        /* Defensive belt-and-braces: command_validator.c's semantic
         * checks are written to mirror lock_sm.c's transition table
         * exactly, so this should not happen in normal operation. If it
         * ever does (e.g. the two drift out of sync in a future change),
         * fail safe by rejecting rather than silently doing nothing or
         * crashing. */
        return send_nack(comm, now_ms, frame->header.sequence, NACK_REASON_INTERNAL_FAULT);
    }

    mcu_status_t ack_rc = send_ack(comm, now_ms, frame->header.sequence);
    mcu_status_t status_rc = esp32_comm_send_lock_status(comm, now_ms);
    return (ack_rc != MCU_OK) ? ack_rc : status_rc;
}

mcu_status_t esp32_comm_handle_frame(esp32_comm_t *comm, uint32_t now_ms, const mcu_frame_t *frame)
{
    if (comm == NULL || frame == NULL) {
        return MCU_ERR_INVALID_ARG;
    }

    switch ((mcu_msg_type_t)frame->header.msg_type) {
    case MSG_ACK: {
        msg_ack_t ack;
        if (mcu_unpack_ack(frame->payload, frame->header.payload_len, &ack) >= 0) {
            mcu_link_on_ack(comm->link, ack.acked_seq);
        }
        return MCU_OK;
    }
    case MSG_NACK: {
        msg_nack_t nack;
        if (mcu_unpack_nack(frame->payload, frame->header.payload_len, &nack) >= 0) {
            mcu_link_on_nack(comm->link, nack.rejected_seq);
        }
        return MCU_OK;
    }
    case MSG_LOCK_COMMAND:
    case MSG_UNLOCK_COMMAND:
        return handle_command(comm, now_ms, frame);
    default:
        /* Every message type ESP32 must *act* on (lock/unlock commands)
         * is validated above; anything else (MSG_HELLO, MSG_CONFIGURATION,
         * a peer's own MSG_HEARTBEAT, ...) is outside the scope of the
         * "never blindly execute a command" requirement -- there is no
         * command here to execute, so it is safe to simply ignore it at
         * this layer rather than growing a speculative dispatch table. */
        return MCU_OK;
    }
}

mcu_status_t esp32_comm_tick(esp32_comm_t *comm, uint32_t now_ms)
{
    if (comm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    mcu_status_t rc = mcu_link_tick(comm->link, now_ms);
    if (rc == MCU_ERR_RETRY_EXHAUSTED) {
        /* Safety invariant: this can never result in LOCK_STATE_UNLOCKED,
         * see safety/lock_sm.h and test_lock_sm.c. */
        (void)lock_sm_handle_event(comm->lock_sm, LOCK_EVT_COMM_TIMEOUT, now_ms, 0);
    }
    return rc;
}

mcu_status_t esp32_comm_send_lock_status(esp32_comm_t *comm, uint32_t now_ms)
{
    if (comm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    msg_lock_status_t status = {
        .state = (uint8_t)lock_sm_get_state(comm->lock_sm),
        .reason = (uint8_t)lock_sm_get_last_reason(comm->lock_sm),
        .request_id = lock_sm_get_pending_request_id(comm->lock_sm),
    };
    uint8_t buf[6];
    int len = mcu_pack_lock_status(&status, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send_reliable(comm->link, now_ms, MSG_LOCK_STATUS, buf, (uint8_t)len);
}

mcu_status_t esp32_comm_send_door_status(esp32_comm_t *comm, uint32_t now_ms)
{
    if (comm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    msg_door_status_t status = {
        .door_state = (uint8_t)lock_sm_get_door_position(comm->lock_sm),
    };
    uint8_t buf[1];
    int len = mcu_pack_door_status(&status, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send(comm->link, now_ms, MSG_DOOR_STATUS, 0, buf, (uint8_t)len);
}

mcu_status_t esp32_comm_send_heartbeat(esp32_comm_t *comm, uint32_t now_ms, uint32_t uptime_seconds,
                                        uint8_t free_resource_percent)
{
    if (comm == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    msg_heartbeat_t hb = {
        .uptime_seconds = uptime_seconds,
        .free_resource_percent = free_resource_percent,
    };
    uint8_t buf[5];
    int len = mcu_pack_heartbeat(&hb, buf, sizeof(buf));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send(comm->link, now_ms, MSG_HEARTBEAT, 0, buf, (uint8_t)len);
}
