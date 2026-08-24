/**
 * @file ble_command_handler.h
 * @brief Glues GATT writes on the Lock Command / Unlock Command
 *        characteristics to the security layer (session validation +
 *        credential authorization) and the access-control state
 *        machine, then hands off to the device communication layer to
 *        actually talk to the ESP32.
 *
 * Design note (see docs/state_machines.md for the full rationale):
 * authentication/authorization is validated HERE, once, for both lock
 * and unlock commands, via session_decode_command() (HMAC integrity +
 * replay-window sequence + session-not-expired) plus a live credential
 * revocation check. Only the UNLOCK path additionally routes through the
 * access-control FSM's explicit AC_STATE_AUTHENTICATING state with its
 * own timeout -- unlocking is the higher-risk operation and gets a
 * visible, auditable state of its own; re-locking is the fail-safe
 * direction and is gated by the same upstream validation without a
 * dedicated FSM state, keeping the state machine's shape aligned with
 * where the actual risk is.
 */
#ifndef BLE_COMMAND_HANDLER_H
#define BLE_COMMAND_HANDLER_H

#include "mcu_types.h"
#include "session.h"
#include "access_control_sm.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Forwards a validated command to the ESP32 via the device communication
 *  layer. `unlock` selects direction; `request_id` correlates the later
 *  MSG_LOCK_STATUS response back to this command. */
typedef mcu_status_t (*actuator_request_fn)(void *ctx, bool unlock, uint32_t request_id);

typedef struct ble_command_handler {
    session_context_t   *session;
    const credential_store_t *store;
    access_control_t    *ac;
    actuator_request_fn  send_fn;
    void                *send_ctx;
} ble_command_handler_t;

void ble_command_handler_init(ble_command_handler_t *h, session_context_t *session,
                               const credential_store_t *store, access_control_t *ac,
                               actuator_request_fn send_fn, void *send_ctx);

mcu_status_t ble_command_handler_on_unlock_write(ble_command_handler_t *h, uint32_t now_ms,
                                                  const uint8_t *data, size_t len);

mcu_status_t ble_command_handler_on_lock_write(ble_command_handler_t *h, uint32_t now_ms,
                                                const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BLE_COMMAND_HANDLER_H */
