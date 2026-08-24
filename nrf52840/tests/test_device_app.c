#include "test_framework.h"
#include "device_app.h"
#include "mcu_messages.h"
#include "hkdf.h"
#include <string.h>

/* ---- Test doubles -------------------------------------------------- */

static uint8_t g_rng_seed;
static void fake_random(uint8_t *out, size_t len)
{
    for (size_t i = 0; i < len; i++) out[i] = (uint8_t)(g_rng_seed + i * 7);
    g_rng_seed += 0x13;
}

typedef struct fake_esp32_transport {
    uint8_t last_frame[MCU_PROTO_MAX_FRAME_LEN];
    size_t  last_len;
    int     send_count;
} fake_esp32_transport_t;

static mcu_status_t fake_esp32_send(void *ctx, const uint8_t *data, size_t len)
{
    fake_esp32_transport_t *t = (fake_esp32_transport_t *)ctx;
    memcpy(t->last_frame, data, len);
    t->last_len = len;
    t->send_count++;
    return MCU_OK;
}

typedef struct fake_ble {
    uint8_t last_notify[MCU_PROTO_MAX_FRAME_LEN];
    size_t  last_len;
    ble_char_id_t last_char;
    int notify_count;
} fake_ble_t;

static mcu_status_t fake_ble_notify(void *ctx, ble_char_id_t id, const uint8_t *data, size_t len)
{
    fake_ble_t *b = (fake_ble_t *)ctx;
    memcpy(b->last_notify, data, len);
    b->last_len = len;
    b->last_char = id;
    b->notify_count++;
    return MCU_OK;
}

/* Mirrors the peer (mobile app) side of the 3-way handshake purely with
 * library primitives, independent of session.c, the way a real mobile
 * client implementation would. */
static mcu_status_t peer_complete_handshake(device_app_t *app, fake_ble_t *ble, uint32_t credential_id,
                                             const uint8_t pairing_key[CREDENTIAL_KEY_LEN], uint32_t now_ms,
                                             uint8_t out_session_key[SESSION_KEY_LEN])
{
    uint8_t peer_nonce[SESSION_NONCE_LEN];
    memset(peer_nonce, 0x55, sizeof(peer_nonce));

    msg_auth_request_t req = { .credential_id = credential_id };
    memcpy(req.nonce, peer_nonce, SESSION_NONCE_LEN);
    uint8_t req_buf[24];
    int req_len = mcu_pack_auth_request(&req, req_buf, sizeof(req_buf));

    TEST_ASSERT_EQ(device_app_ble_write(app, BLE_CHAR_AUTHENTICATION, now_ms, req_buf, (size_t)req_len), MCU_OK);
    TEST_ASSERT_EQ(ble->last_char, BLE_CHAR_CHALLENGE);

    msg_auth_response_t device_resp;
    mcu_unpack_auth_response(ble->last_notify, ble->last_len, &device_resp);
    const uint8_t *device_nonce = device_resp.nonce_echo;

    uint8_t salt[SESSION_NONCE_LEN * 2];
    memcpy(salt, peer_nonce, SESSION_NONCE_LEN);
    memcpy(salt + SESSION_NONCE_LEN, device_nonce, SESSION_NONCE_LEN);
    uint8_t session_key[SESSION_KEY_LEN];
    hkdf_sha256(salt, sizeof(salt), pairing_key, CREDENTIAL_KEY_LEN,
                (const uint8_t *)"mcu-session-v1", 14, session_key, sizeof(session_key));
    memcpy(out_session_key, session_key, SESSION_KEY_LEN);

    uint8_t peer_proof_input[SESSION_NONCE_LEN * 2];
    memcpy(peer_proof_input, device_nonce, SESSION_NONCE_LEN);
    memcpy(peer_proof_input + SESSION_NONCE_LEN, peer_nonce, SESSION_NONCE_LEN);
    uint8_t peer_proof[SHA256_DIGEST_LEN];
    hmac_sha256(session_key, SESSION_KEY_LEN, peer_proof_input, sizeof(peer_proof_input), peer_proof);

    msg_auth_response_t peer_resp;
    memcpy(peer_resp.nonce_echo, peer_nonce, SESSION_NONCE_LEN);
    memcpy(peer_resp.proof, peer_proof, SHA256_DIGEST_LEN);
    uint8_t resp_buf[48];
    int resp_len = mcu_pack_auth_response(&peer_resp, resp_buf, sizeof(resp_buf));

    return device_app_ble_write(app, BLE_CHAR_AUTH_RESPONSE, now_ms, resp_buf, (size_t)resp_len);
}

static uint8_t esp32_frame_buf[MCU_PROTO_MAX_FRAME_LEN];
static size_t build_esp32_lock_status(device_app_t *app, uint16_t seq, actuator_result_t reason,
                                       uint32_t request_id)
{
    msg_lock_status_t status = { .state = 0, .reason = (uint8_t)reason, .request_id = request_id };
    uint8_t payload[6];
    int payload_len = mcu_pack_lock_status(&status, payload, sizeof(payload));

    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = MSG_LOCK_STATUS;
    frame.header.flags = MCU_FLAG_AUTHENTICATED;
    frame.header.sequence = seq;
    frame.header.payload_len = (uint8_t)payload_len;
    memcpy(frame.payload, payload, (size_t)payload_len);

    size_t out_len;
    mcu_frame_encode(&frame, app->esp32_link_key, ESP32_LINK_KEY_LEN, esp32_frame_buf,
                      sizeof(esp32_frame_buf), &out_len);
    return out_len;
}

/* ---- Tests ----------------------------------------------------------- */

static void test_full_unlock_cycle_end_to_end(void)
{
    fake_esp32_transport_t esp32 = {0};
    fake_ble_t ble = {0};
    device_app_t app;
    uint8_t esp32_key[ESP32_LINK_KEY_LEN]; memset(esp32_key, 0x22, sizeof(esp32_key));
    g_rng_seed = 0;
    device_app_init(&app, fake_random, fake_esp32_send, &esp32, esp32_key, fake_ble_notify, &ble);

    uint8_t pairing_key[CREDENTIAL_KEY_LEN]; memset(pairing_key, 0x99, sizeof(pairing_key));
    credential_store_add(&app.credentials, 42, pairing_key);

    uint8_t session_key[SESSION_KEY_LEN];
    TEST_ASSERT_EQ(peer_complete_handshake(&app, &ble, 42, pairing_key, 1000, session_key), MCU_OK);
    TEST_ASSERT_EQ(app.session.state, SESSION_STATE_ESTABLISHED);

    /* Peer builds an authenticated UNLOCK_COMMAND using the just-derived
     * session key at sequence 0 (fresh session -> fresh rx window). */
    msg_lock_command_t cmd = { .request_id = 777, .actor_id = 1 };
    uint8_t cmd_payload[5];
    int cmd_len = mcu_pack_lock_command(&cmd, cmd_payload, sizeof(cmd_payload));

    mcu_frame_t cmd_frame = {0};
    cmd_frame.header.version = MCU_PROTO_VERSION;
    cmd_frame.header.msg_type = MSG_UNLOCK_COMMAND;
    cmd_frame.header.flags = MCU_FLAG_AUTHENTICATED;
    cmd_frame.header.sequence = 0;
    cmd_frame.header.payload_len = (uint8_t)cmd_len;
    memcpy(cmd_frame.payload, cmd_payload, (size_t)cmd_len);
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t wire_len;
    mcu_frame_encode(&cmd_frame, session_key, SESSION_KEY_LEN, wire, sizeof(wire), &wire_len);

    TEST_ASSERT_EQ(device_app_ble_write(&app, BLE_CHAR_UNLOCK_COMMAND, 1001, wire, wire_len), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&app.ac), AC_STATE_UNLOCKING);
    TEST_ASSERT_EQ(esp32.send_count, 1);

    /* ESP32 confirms the unlock. */
    size_t status_len = build_esp32_lock_status(&app, 0, ACTUATOR_RESULT_SUCCESS, 777);
    TEST_ASSERT_EQ(device_app_esp32_receive(&app, 1002, esp32_frame_buf, status_len), MCU_OK);
    TEST_ASSERT_EQ(access_control_get_state(&app.ac), AC_STATE_UNLOCKED);
}

static void test_wrong_credential_never_unlocks(void)
{
    fake_esp32_transport_t esp32 = {0};
    fake_ble_t ble = {0};
    device_app_t app;
    uint8_t esp32_key[ESP32_LINK_KEY_LEN]; memset(esp32_key, 0x22, sizeof(esp32_key));
    g_rng_seed = 0;
    device_app_init(&app, fake_random, fake_esp32_send, &esp32, esp32_key, fake_ble_notify, &ble);
    /* No credential provisioned at all -- store is empty. */

    /* From the peer's point of view, an unprovisioned credential_id is
     * indistinguishable from a wrong pairing key: the device derives its
     * session key from an internal synthetic fallback the peer cannot
     * know, so the peer's proof simply fails to verify (MCU_ERR_AUTH_FAILED).
     * The narrower "credential unknown but proof shape happens to match"
     * case is covered white-box in nrf52840/tests/test_session.c. */
    uint8_t bogus_key[CREDENTIAL_KEY_LEN]; memset(bogus_key, 0x11, sizeof(bogus_key));
    uint8_t session_key[SESSION_KEY_LEN];
    TEST_ASSERT_EQ(peer_complete_handshake(&app, &ble, 999, bogus_key, 1000, session_key), MCU_ERR_AUTH_FAILED);
    TEST_ASSERT_EQ(app.session.state, SESSION_STATE_IDLE); /* rejected: unauthorized */
    TEST_ASSERT_EQ(access_control_get_state(&app.ac), AC_STATE_LOCKED);
    TEST_ASSERT_EQ(esp32.send_count, 0);
}

static void test_esp32_comm_timeout_never_implies_unlock(void)
{
    fake_esp32_transport_t esp32 = {0};
    fake_ble_t ble = {0};
    device_app_t app;
    uint8_t esp32_key[ESP32_LINK_KEY_LEN]; memset(esp32_key, 0x22, sizeof(esp32_key));
    g_rng_seed = 0;
    device_app_init(&app, fake_random, fake_esp32_send, &esp32, esp32_key, fake_ble_notify, &ble);

    uint8_t pairing_key[CREDENTIAL_KEY_LEN]; memset(pairing_key, 0x99, sizeof(pairing_key));
    credential_store_add(&app.credentials, 1, pairing_key);
    uint8_t session_key[SESSION_KEY_LEN];
    TEST_ASSERT_EQ(peer_complete_handshake(&app, &ble, 1, pairing_key, 0, session_key), MCU_OK);

    msg_lock_command_t cmd = { .request_id = 5, .actor_id = 1 };
    uint8_t cmd_payload[5];
    int cmd_len = mcu_pack_lock_command(&cmd, cmd_payload, sizeof(cmd_payload));
    mcu_frame_t cmd_frame = {0};
    cmd_frame.header.version = MCU_PROTO_VERSION;
    cmd_frame.header.msg_type = MSG_UNLOCK_COMMAND;
    cmd_frame.header.flags = MCU_FLAG_AUTHENTICATED;
    cmd_frame.header.payload_len = (uint8_t)cmd_len;
    memcpy(cmd_frame.payload, cmd_payload, (size_t)cmd_len);
    uint8_t wire[MCU_PROTO_MAX_FRAME_LEN]; size_t wire_len;
    mcu_frame_encode(&cmd_frame, session_key, SESSION_KEY_LEN, wire, sizeof(wire), &wire_len);

    device_app_ble_write(&app, BLE_CHAR_UNLOCK_COMMAND, 10, wire, wire_len);
    TEST_ASSERT_EQ(access_control_get_state(&app.ac), AC_STATE_UNLOCKING);

    /* ESP32 never responds; drive ticks past the full retry budget. */
    uint32_t now = 10;
    for (unsigned i = 0; i <= MCU_PROTO_MAX_RETRIES; i++) {
        now += MCU_PROTO_ACK_TIMEOUT_MS + (uint32_t)i * MCU_PROTO_RETRY_BACKOFF_MS + 1;
        device_app_tick(&app, now);
    }

    TEST_ASSERT_EQ(access_control_get_state(&app.ac), AC_STATE_FAULT);
    TEST_ASSERT(access_control_get_state(&app.ac) != AC_STATE_UNLOCKED);
}

int main(void)
{
    RUN_TEST(test_full_unlock_cycle_end_to_end);
    RUN_TEST(test_wrong_credential_never_unlocks);
    RUN_TEST(test_esp32_comm_timeout_never_implies_unlock);
    TEST_SUMMARY();
}
