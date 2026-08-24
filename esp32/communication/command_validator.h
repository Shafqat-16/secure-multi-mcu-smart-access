/**
 * @file command_validator.h
 * @brief "The ESP32 must never blindly execute a command. Every command
 *        must be validated." -- this module is that validation gate.
 *
 * By the time a candidate command reaches this module it has already:
 *   (a) been decoded and passed frame integrity + sequence checks by
 *       mcu_link_receive() (sync bytes, header CRC, optional HMAC auth
 *       tag, replay/duplicate window) -- see communication/esp32_comm.c.
 * This module then additionally confirms:
 *   (b) the msg_type is one the ESP32 is allowed to act on at all
 *       (MSG_LOCK_COMMAND / MSG_UNLOCK_COMMAND -- anything else, however
 *       well-formed, is not a command this layer executes);
 *   (c) the payload actually unpacks to a well-formed msg_lock_command_t;
 *   (d) the command is semantically sane given the *current* lock state
 *       machine state (e.g. a LOCK command while already LOCKED/LOCKING
 *       is redundant; any command while JAMMED/FAULT needs a recovery
 *       action first, not a plain lock/unlock request).
 *
 * Only if all four checks pass does esp32_comm.c feed a lock_event_t
 * into lock_sm_handle_event(); otherwise it sends back MSG_NACK with the
 * matching mcu_nack_reason_t and the lock state machine is never touched.
 */
#ifndef COMMAND_VALIDATOR_H
#define COMMAND_VALIDATOR_H

#include "mcu_types.h"
#include "mcu_protocol.h"
#include "mcu_messages.h"
#include "lock_sm.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum command_validation_result {
    CMD_VALID = 0,
    CMD_REJECT_UNKNOWN_TYPE,   /**< msg_type is not one ESP32 acts on. */
    CMD_REJECT_BAD_PAYLOAD,    /**< Payload failed to unpack (wrong length/malformed). */
    CMD_REJECT_REDUNDANT,      /**< e.g. LOCK while already LOCKED/LOCKING. */
    CMD_REJECT_BUSY,           /**< e.g. UNLOCK while LOCKING, or any command while
                                 *   JAMMED/FAULT -- a recovery action is required first. */
} command_validation_result_t;

/** The subset of a validated command lock_sm actually needs. */
typedef struct validated_command {
    lock_event_t event;      /**< LOCK_EVT_CMD_LOCK or LOCK_EVT_CMD_UNLOCK. */
    uint32_t     request_id; /**< Echoed back in MSG_LOCK_STATUS/logs. */
} validated_command_t;

/**
 * @brief Validate a decoded frame as an actionable lock/unlock command.
 *
 * @param frame              Already frame/sequence-validated by mcu_link.
 * @param current_lock_state Current lock_sm_get_state() value.
 * @param out_cmd             On CMD_VALID, receives the event to feed into
 *                             lock_sm_handle_event() and the request id.
 * @return CMD_VALID, or the specific rejection reason.
 */
command_validation_result_t command_validator_check(const mcu_frame_t *frame,
                                                      lock_state_t current_lock_state,
                                                      validated_command_t *out_cmd);

/** Maps a rejection reason to the wire-level NACK reason code to send back. */
mcu_nack_reason_t command_validation_result_to_nack_reason(command_validation_result_t result);

#ifdef __cplusplus
}
#endif

#endif /* COMMAND_VALIDATOR_H */
