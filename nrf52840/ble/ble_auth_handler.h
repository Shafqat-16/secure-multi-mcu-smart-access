/**
 * @file ble_auth_handler.h
 * @brief Glues GATT writes on the Authentication / Authentication
 *        Response characteristics to the session security layer
 *        (nrf52840/security/session.h), and pushes the device's
 *        challenge out via a notification on the Challenge
 *        characteristic.
 *
 * This is deliberately a thin adapter: all cryptographic and state logic
 * lives in session.c, which is independently unit tested. This module's
 * only job is wire-format (un)packing and dispatch, which keeps it
 * trivial to reason about and keeps session.c reusable if the transport
 * ever changes (e.g. a future non-BLE local admin interface).
 */
#ifndef BLE_AUTH_HANDLER_H
#define BLE_AUTH_HANDLER_H

#include "mcu_types.h"
#include "session.h"
#include "ble_server.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ble_auth_handler {
    session_context_t *session;
    const credential_store_t *store;
    const ble_server_ops_t *server;
} ble_auth_handler_t;

void ble_auth_handler_init(ble_auth_handler_t *h, session_context_t *session,
                            const credential_store_t *store, const ble_server_ops_t *server);

/**
 * @brief Handle a write to the Authentication characteristic: unpacks
 *        {credential_id, peer_nonce}, begins the session, and notifies
 *        the Challenge characteristic with {device_nonce, device_proof}.
 */
mcu_status_t ble_auth_handler_on_authentication_write(ble_auth_handler_t *h, uint32_t now_ms,
                                                        const uint8_t *data, size_t len);

/**
 * @brief Handle a write to the Authentication Response characteristic:
 *        unpacks {peer_nonce_echo, peer_proof} and completes the session.
 */
mcu_status_t ble_auth_handler_on_auth_response_write(ble_auth_handler_t *h, uint32_t now_ms,
                                                       const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* BLE_AUTH_HANDLER_H */
