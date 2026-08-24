#include "ble_command_handler.h"
#include "mcu_messages.h"

void ble_command_handler_init(ble_command_handler_t *h, session_context_t *session,
                               const credential_store_t *store, access_control_t *ac,
                               actuator_request_fn send_fn, void *send_ctx)
{
    h->session = session;
    h->store = store;
    h->ac = ac;
    h->send_fn = send_fn;
    h->send_ctx = send_ctx;
}

/** Shared validation: session HMAC/sequence check + live revocation
 *  check + msg_type check. On any failure the caller decides how (or
 *  whether) to feed the access-control FSM. */
static mcu_status_t validate_command(ble_command_handler_t *h, uint32_t now_ms,
                                      const uint8_t *data, size_t len,
                                      mcu_msg_type_t expected_type,
                                      msg_lock_command_t *out_cmd)
{
    mcu_frame_t frame;
    mcu_status_t rc = session_decode_command(h->session, now_ms, data, len, &frame);
    if (rc != MCU_OK) {
        return rc;
    }
    if (frame.header.msg_type != (uint8_t)expected_type) {
        return MCU_ERR_UNKNOWN_MSG_TYPE;
    }
    if (!credential_store_is_authorized(h->store, h->session->credential_id)) {
        return MCU_ERR_NOT_AUTHORIZED; /* covers revocation that happened mid-session */
    }
    int n = mcu_unpack_lock_command(frame.payload, frame.header.payload_len, out_cmd);
    if (n < 0) {
        return (mcu_status_t)n;
    }
    return MCU_OK;
}

mcu_status_t ble_command_handler_on_unlock_write(ble_command_handler_t *h, uint32_t now_ms,
                                                  const uint8_t *data, size_t len)
{
    mcu_status_t rc = access_control_handle_event(h->ac, AC_EVT_UNLOCK_REQUEST, now_ms, 0);
    if (rc != MCU_OK) {
        return rc; /* locked out, or a workflow is already in progress */
    }
    access_control_handle_event(h->ac, AC_EVT_AUTH_START, now_ms, 0);

    msg_lock_command_t cmd;
    rc = validate_command(h, now_ms, data, len, MSG_UNLOCK_COMMAND, &cmd);
    if (rc != MCU_OK) {
        access_control_handle_event(h->ac, AC_EVT_AUTH_FAILURE, now_ms, 0);
        return rc;
    }

    access_control_handle_event(h->ac, AC_EVT_AUTH_SUCCESS, now_ms, cmd.request_id);
    access_control_handle_event(h->ac, AC_EVT_ACTUATOR_CMD_SENT, now_ms, cmd.request_id);
    return h->send_fn(h->send_ctx, true, cmd.request_id);
}

mcu_status_t ble_command_handler_on_lock_write(ble_command_handler_t *h, uint32_t now_ms,
                                                const uint8_t *data, size_t len)
{
    /* Validate first: a forged/expired lock command should not be able
     * to nudge the FSM even into a harmless-looking transition attempt. */
    msg_lock_command_t cmd;
    mcu_status_t rc = validate_command(h, now_ms, data, len, MSG_LOCK_COMMAND, &cmd);
    if (rc != MCU_OK) {
        return rc;
    }

    rc = access_control_handle_event(h->ac, AC_EVT_LOCK_REQUEST, now_ms, cmd.request_id);
    if (rc != MCU_OK) {
        return rc; /* e.g. already LOCKED, or mid-workflow -- not an error, just a no-op */
    }

    access_control_handle_event(h->ac, AC_EVT_ACTUATOR_CMD_SENT, now_ms, cmd.request_id);
    return h->send_fn(h->send_ctx, false, cmd.request_id);
}
