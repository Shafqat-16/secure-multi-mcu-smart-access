#include "command_validator.h"
#include <stddef.h>

static command_validation_result_t check_lock_command(lock_state_t state)
{
    switch (state) {
    case LOCK_STATE_LOCKED:
    case LOCK_STATE_LOCKING:
        return CMD_REJECT_REDUNDANT; /* already locked / already locking */
    case LOCK_STATE_UNLOCKING:
    case LOCK_STATE_JAMMED:  /* only an UNLOCK is accepted as a jam-recovery path */
    case LOCK_STATE_FAULT:   /* needs FAULT_CLEARED/boot-confirm first, not a plain command */
        return CMD_REJECT_BUSY;
    case LOCK_STATE_UNLOCKED:
    default:
        return CMD_VALID;
    }
}

static command_validation_result_t check_unlock_command(lock_state_t state)
{
    switch (state) {
    case LOCK_STATE_UNLOCKED:
    case LOCK_STATE_UNLOCKING:
        return CMD_REJECT_REDUNDANT; /* already unlocked / already unlocking */
    case LOCK_STATE_LOCKING:
    case LOCK_STATE_FAULT:
        return CMD_REJECT_BUSY;
    case LOCK_STATE_JAMMED: /* UNLOCK is the sanctioned jam-recovery path, see lock_sm.c */
    case LOCK_STATE_LOCKED:
    default:
        return CMD_VALID;
    }
}

command_validation_result_t command_validator_check(const mcu_frame_t *frame,
                                                      lock_state_t current_lock_state,
                                                      validated_command_t *out_cmd)
{
    if (frame == NULL || out_cmd == NULL) {
        return CMD_REJECT_BAD_PAYLOAD;
    }

    bool is_lock = (frame->header.msg_type == (uint8_t)MSG_LOCK_COMMAND);
    bool is_unlock = (frame->header.msg_type == (uint8_t)MSG_UNLOCK_COMMAND);
    if (!is_lock && !is_unlock) {
        return CMD_REJECT_UNKNOWN_TYPE;
    }

    msg_lock_command_t cmd;
    int rc = mcu_unpack_lock_command(frame->payload, frame->header.payload_len, &cmd);
    if (rc < 0) {
        return CMD_REJECT_BAD_PAYLOAD;
    }

    command_validation_result_t semantic = is_lock ? check_lock_command(current_lock_state)
                                                     : check_unlock_command(current_lock_state);
    if (semantic != CMD_VALID) {
        return semantic;
    }

    out_cmd->event = is_lock ? LOCK_EVT_CMD_LOCK : LOCK_EVT_CMD_UNLOCK;
    out_cmd->request_id = cmd.request_id;
    return CMD_VALID;
}

mcu_nack_reason_t command_validation_result_to_nack_reason(command_validation_result_t result)
{
    switch (result) {
    case CMD_REJECT_UNKNOWN_TYPE: return NACK_REASON_UNKNOWN_TYPE;
    case CMD_REJECT_BAD_PAYLOAD:  return NACK_REASON_BAD_PAYLOAD;
    case CMD_REJECT_REDUNDANT:    /* fall through: no dedicated "redundant" wire reason exists;
                                     BUSY best captures "well-formed command, not actionable
                                     given the current state" for both cases. */
    case CMD_REJECT_BUSY:         return NACK_REASON_BUSY;
    case CMD_VALID:
    default:
        return NACK_REASON_INTERNAL_FAULT; /* should never be requested for CMD_VALID */
    }
}
