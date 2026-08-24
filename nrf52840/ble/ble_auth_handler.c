#include "ble_auth_handler.h"
#include "mcu_messages.h"
#include <string.h>

void ble_auth_handler_init(ble_auth_handler_t *h, session_context_t *session,
                            const credential_store_t *store, const ble_server_ops_t *server)
{
    h->session = session;
    h->store = store;
    h->server = server;
}

mcu_status_t ble_auth_handler_on_authentication_write(ble_auth_handler_t *h, uint32_t now_ms,
                                                        const uint8_t *data, size_t len)
{
    msg_auth_request_t req;
    int n = mcu_unpack_auth_request(data, len, &req);
    if (n < 0) {
        return (mcu_status_t)n;
    }

    uint8_t device_nonce[SESSION_NONCE_LEN];
    uint8_t device_proof[SHA256_DIGEST_LEN];
    mcu_status_t rc = session_begin_auth(h->session, h->store, req.credential_id, req.nonce,
                                          now_ms, device_nonce, device_proof);
    if (rc != MCU_OK) {
        return rc;
    }

    msg_auth_response_t resp;
    memcpy(resp.nonce_echo, device_nonce, SESSION_NONCE_LEN);
    memcpy(resp.proof, device_proof, SHA256_DIGEST_LEN);

    uint8_t payload[SESSION_NONCE_LEN + SHA256_DIGEST_LEN];
    int payload_len = mcu_pack_auth_response(&resp, payload, sizeof(payload));
    if (payload_len < 0) {
        return (mcu_status_t)payload_len;
    }

    return ble_server_notify(h->server, BLE_CHAR_CHALLENGE, payload, (size_t)payload_len);
}

mcu_status_t ble_auth_handler_on_auth_response_write(ble_auth_handler_t *h, uint32_t now_ms,
                                                       const uint8_t *data, size_t len)
{
    msg_auth_response_t resp;
    int n = mcu_unpack_auth_response(data, len, &resp);
    if (n < 0) {
        return (mcu_status_t)n;
    }
    return session_complete_auth(h->session, now_ms, resp.nonce_echo, resp.proof);
}
