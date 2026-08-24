#include "device_app.h"
#include "mcu_messages.h"
#include <string.h>

static mcu_status_t send_actuator_command(void *ctx, bool unlock, uint32_t request_id)
{
    device_app_t *app = (device_app_t *)ctx;
    app->pending_request_id = request_id;

    msg_lock_command_t cmd = { .request_id = request_id, .actor_id = 0 };
    uint8_t payload[5];
    int len = mcu_pack_lock_command(&cmd, payload, sizeof(payload));
    if (len < 0) {
        return (mcu_status_t)len;
    }
    return mcu_link_send_reliable(&app->esp32_link, 0, unlock ? MSG_UNLOCK_COMMAND : MSG_LOCK_COMMAND,
                                   payload, (uint8_t)len);
}

void device_app_init(device_app_t *app, session_random_fn random_fn,
                      mcu_link_send_fn esp32_send_fn, void *esp32_send_ctx,
                      const uint8_t esp32_link_key[ESP32_LINK_KEY_LEN],
                      ble_notify_fn ble_notify_fn_, void *ble_notify_ctx)
{
    memset(app, 0, sizeof(*app));

    credential_store_init(&app->credentials);
    session_init(&app->session, random_fn);
    event_log_init(&app->log);
    access_control_init(&app->ac, &app->log);

    memcpy(app->esp32_link_key, esp32_link_key, ESP32_LINK_KEY_LEN);
    mcu_link_init(&app->esp32_link, esp32_send_fn, esp32_send_ctx,
                  app->esp32_link_key, ESP32_LINK_KEY_LEN, 0);

    app->ble_ops.notify = ble_notify_fn_;
    app->ble_ops.ctx = ble_notify_ctx;

    ble_auth_handler_init(&app->auth_handler, &app->session, &app->credentials, &app->ble_ops);
    ble_command_handler_init(&app->cmd_handler, &app->session, &app->credentials, &app->ac,
                              send_actuator_command, app);
    ble_status_notifier_init(&app->notifier, &app->ble_ops);

    app->battery_percent = 0xFF; /* unknown until first report */
    app->door_state = 0;
}

mcu_status_t device_app_ble_write(device_app_t *app, ble_char_id_t id, uint32_t now_ms,
                                   const uint8_t *data, size_t len)
{
    mcu_status_t rc;
    switch (id) {
    case BLE_CHAR_AUTHENTICATION:
        return ble_auth_handler_on_authentication_write(&app->auth_handler, now_ms, data, len);
    case BLE_CHAR_AUTH_RESPONSE:
        rc = ble_auth_handler_on_auth_response_write(&app->auth_handler, now_ms, data, len);
        if (rc == MCU_OK) {
            event_log_push(&app->log, EVENT_SESSION_ESTABLISHED, now_ms, app->session.credential_id);
        }
        return rc;
    case BLE_CHAR_UNLOCK_COMMAND:
        rc = ble_command_handler_on_unlock_write(&app->cmd_handler, now_ms, data, len);
        break;
    case BLE_CHAR_LOCK_COMMAND:
        rc = ble_command_handler_on_lock_write(&app->cmd_handler, now_ms, data, len);
        break;
    default:
        return MCU_ERR_NOT_IMPLEMENTED; /* Configuration write: not yet exposed over BLE */
    }

    /* Only the lock/unlock command paths actually move the access-control
     * FSM, so only they warrant a fresh Lock Status notification. */
    if (rc == MCU_OK) {
        ble_status_notifier_lock_status(&app->notifier, access_control_get_state(&app->ac), 0,
                                         app->pending_request_id);
    }
    return rc;
}

static void handle_lock_status_from_esp32(device_app_t *app, uint32_t now_ms,
                                           const msg_lock_status_t *status)
{
    access_control_state_t before = access_control_get_state(&app->ac);
    bool was_unlocking = (before == AC_STATE_UNLOCKING);
    bool was_locking = (before == AC_STATE_LOCKING);

    switch ((actuator_result_t)status->reason) {
    case ACTUATOR_RESULT_SUCCESS:
        if (was_unlocking) {
            access_control_handle_event(&app->ac, AC_EVT_ACTUATOR_UNLOCKED, now_ms, status->request_id);
        } else if (was_locking) {
            access_control_handle_event(&app->ac, AC_EVT_ACTUATOR_LOCKED, now_ms, status->request_id);
        }
        break;
    case ACTUATOR_RESULT_TIMEOUT:
        access_control_handle_event(&app->ac, AC_EVT_ACTUATOR_TIMEOUT, now_ms, status->request_id);
        break;
    case ACTUATOR_RESULT_FAULT:
    case ACTUATOR_RESULT_JAMMED:
    case ACTUATOR_RESULT_REJECTED:
    default:
        access_control_handle_event(&app->ac, AC_EVT_ACTUATOR_FAULT, now_ms, status->request_id);
        break;
    }

    ble_status_notifier_lock_status(&app->notifier, access_control_get_state(&app->ac),
                                     status->reason, status->request_id);
}

mcu_status_t device_app_esp32_receive(device_app_t *app, uint32_t now_ms,
                                       const uint8_t *raw, size_t raw_len)
{
    mcu_frame_t frame;
    mcu_status_t rc = mcu_link_receive(&app->esp32_link, raw, raw_len, &frame);
    if (rc != MCU_OK) {
        if (rc == MCU_ERR_SEQUENCE_DUPLICATE || rc == MCU_ERR_SEQUENCE_OLD) {
            event_log_push(&app->log, EVENT_REPLAY_REJECTED, now_ms, (uint32_t)rc);
        } else {
            event_log_push(&app->log, EVENT_MALFORMED_PACKET, now_ms, (uint32_t)rc);
        }
        return rc;
    }

    switch (frame.header.msg_type) {
    case MSG_ACK: {
        msg_ack_t ack;
        mcu_unpack_ack(frame.payload, frame.header.payload_len, &ack);
        mcu_link_on_ack(&app->esp32_link, ack.acked_seq);
        break;
    }
    case MSG_NACK: {
        msg_nack_t nack;
        mcu_unpack_nack(frame.payload, frame.header.payload_len, &nack);
        mcu_link_on_nack(&app->esp32_link, nack.rejected_seq);
        break;
    }
    case MSG_LOCK_STATUS: {
        msg_lock_status_t status;
        if (mcu_unpack_lock_status(frame.payload, frame.header.payload_len, &status) > 0) {
            handle_lock_status_from_esp32(app, now_ms, &status);
        }
        break;
    }
    case MSG_DOOR_STATUS: {
        msg_door_status_t door;
        if (mcu_unpack_door_status(frame.payload, frame.header.payload_len, &door) > 0) {
            app->door_state = door.door_state;
            ble_status_notifier_door_status(&app->notifier, door.door_state);
        }
        break;
    }
    case MSG_DEVICE_STATUS: {
        msg_device_status_t status;
        if (mcu_unpack_device_status(frame.payload, frame.header.payload_len, &status) > 0) {
            app->battery_percent = status.battery_percent;
            ble_status_notifier_battery_status(&app->notifier, status.battery_percent);
        }
        break;
    }
    default:
        break; /* HEARTBEAT and others: liveness only, no state change */
    }

    return MCU_OK;
}

void device_app_tick(device_app_t *app, uint32_t now_ms)
{
    access_control_tick(&app->ac, now_ms);
    session_check_timeout(&app->session, now_ms);

    mcu_status_t link_rc = mcu_link_tick(&app->esp32_link, now_ms);
    if (link_rc == MCU_ERR_RETRY_EXHAUSTED) {
        event_log_push(&app->log, EVENT_COMMUNICATION_FAILURE, now_ms, 0);
        /* A dead link must never be interpreted as success in either
         * direction; route through the same fault path as an actuator
         * timeout so the FSM never lands on UNLOCKED by default. */
        access_control_state_t state = access_control_get_state(&app->ac);
        if (state == AC_STATE_UNLOCKING || state == AC_STATE_LOCKING) {
            access_control_handle_event(&app->ac, AC_EVT_ACTUATOR_TIMEOUT, now_ms, app->pending_request_id);
        }
    }
}
