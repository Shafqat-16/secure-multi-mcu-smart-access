#include "session.h"
#include "hkdf.h"
#include <string.h>

static const uint8_t HKDF_INFO[] = "mcu-session-v1";

void session_init(session_context_t *ctx, session_random_fn random_fn)
{
    memset(ctx, 0, sizeof(*ctx));
    ctx->state = SESSION_STATE_IDLE;
    ctx->random_fn = random_fn;
}

void session_reset(session_context_t *ctx)
{
    session_random_fn keep = ctx->random_fn;
    memset(ctx, 0, sizeof(*ctx));
    ctx->state = SESSION_STATE_IDLE;
    ctx->random_fn = keep;
}

static void derive_session_key(const uint8_t *pairing_key,
                                const uint8_t *nonce_a, const uint8_t *nonce_b,
                                uint8_t out_key[SESSION_KEY_LEN])
{
    uint8_t salt[SESSION_NONCE_LEN * 2];
    memcpy(salt, nonce_a, SESSION_NONCE_LEN);
    memcpy(salt + SESSION_NONCE_LEN, nonce_b, SESSION_NONCE_LEN);
    hkdf_sha256(salt, sizeof(salt), pairing_key, CREDENTIAL_KEY_LEN,
                HKDF_INFO, sizeof(HKDF_INFO) - 1, out_key, SESSION_KEY_LEN);
}

mcu_status_t session_begin_auth(session_context_t *ctx, const credential_store_t *store,
                                 uint32_t credential_id,
                                 const uint8_t peer_nonce[SESSION_NONCE_LEN],
                                 uint32_t now_ms,
                                 uint8_t out_device_nonce[SESSION_NONCE_LEN],
                                 uint8_t out_device_proof[SHA256_DIGEST_LEN])
{
    if (ctx == NULL || store == NULL || peer_nonce == NULL ||
        out_device_nonce == NULL || out_device_proof == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    (void)now_ms;

    credential_t cred;
    mcu_status_t lookup_rc = credential_store_find(store, credential_id, &cred);
    ctx->credential_valid = (lookup_rc == MCU_OK) && !cred.revoked;
    ctx->credential_id = credential_id;

    if (ctx->credential_valid) {
        memcpy(ctx->pairing_key, cred.pairing_key, CREDENTIAL_KEY_LEN);
    } else {
        /* Synthetic, deterministic-but-unknown-to-the-peer key so the
         * exchange proceeds identically in shape whether or not the
         * credential exists -- avoids a trivial existence oracle. */
        memset(ctx->pairing_key, 0xA5, CREDENTIAL_KEY_LEN);
    }

    memcpy(ctx->peer_nonce, peer_nonce, SESSION_NONCE_LEN);
    ctx->random_fn(ctx->device_nonce, SESSION_NONCE_LEN);
    memcpy(out_device_nonce, ctx->device_nonce, SESSION_NONCE_LEN);

    derive_session_key(ctx->pairing_key, ctx->peer_nonce, ctx->device_nonce, ctx->session_key);

    uint8_t proof_input[SESSION_NONCE_LEN * 2];
    memcpy(proof_input, ctx->peer_nonce, SESSION_NONCE_LEN);
    memcpy(proof_input + SESSION_NONCE_LEN, ctx->device_nonce, SESSION_NONCE_LEN);
    hmac_sha256(ctx->session_key, SESSION_KEY_LEN, proof_input, sizeof(proof_input), out_device_proof);

    ctx->state = SESSION_STATE_CHALLENGE_ISSUED;
    return MCU_OK;
}

mcu_status_t session_complete_auth(session_context_t *ctx, uint32_t now_ms,
                                    const uint8_t peer_nonce_echo[SESSION_NONCE_LEN],
                                    const uint8_t proof[SHA256_DIGEST_LEN])
{
    if (ctx == NULL || peer_nonce_echo == NULL || proof == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (ctx->state != SESSION_STATE_CHALLENGE_ISSUED) {
        return MCU_ERR_SESSION_NOT_READY;
    }

    uint8_t diff = 0;
    for (size_t i = 0; i < SESSION_NONCE_LEN; i++) {
        diff |= (uint8_t)(peer_nonce_echo[i] ^ ctx->peer_nonce[i]);
    }

    uint8_t expected[SHA256_DIGEST_LEN];
    uint8_t proof_input[SESSION_NONCE_LEN * 2];
    memcpy(proof_input, ctx->device_nonce, SESSION_NONCE_LEN);
    memcpy(proof_input + SESSION_NONCE_LEN, ctx->peer_nonce, SESSION_NONCE_LEN);
    hmac_sha256(ctx->session_key, SESSION_KEY_LEN, proof_input, sizeof(proof_input), expected);

    for (size_t i = 0; i < SHA256_DIGEST_LEN; i++) {
        diff |= (uint8_t)(proof[i] ^ expected[i]);
    }

    if (diff != 0 || !ctx->credential_valid) {
        session_reset(ctx);
        return (diff != 0) ? MCU_ERR_AUTH_FAILED : MCU_ERR_NOT_AUTHORIZED;
    }

    ctx->state = SESSION_STATE_ESTABLISHED;
    ctx->established_at_ms = now_ms;
    mcu_sequence_reset(&ctx->rx_seq);
    mcu_sequence_generator_init(&ctx->tx_seq, 0);
    return MCU_OK;
}

bool session_is_valid(const session_context_t *ctx, uint32_t now_ms)
{
    if (ctx->state != SESSION_STATE_ESTABLISHED) {
        return false;
    }
    return (now_ms - ctx->established_at_ms) < SESSION_TIMEOUT_MS;
}

void session_check_timeout(session_context_t *ctx, uint32_t now_ms)
{
    if (ctx->state == SESSION_STATE_ESTABLISHED && !session_is_valid(ctx, now_ms)) {
        ctx->state = SESSION_STATE_EXPIRED;
    }
}

mcu_status_t session_encode_command(session_context_t *ctx, mcu_msg_type_t type,
                                     const uint8_t *payload, uint8_t payload_len,
                                     uint8_t *out_buf, size_t out_cap, size_t *out_len)
{
    if (ctx == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    if (ctx->state != SESSION_STATE_ESTABLISHED) {
        return MCU_ERR_SESSION_NOT_READY;
    }

    mcu_frame_t frame = {0};
    frame.header.version = MCU_PROTO_VERSION;
    frame.header.msg_type = (uint8_t)type;
    frame.header.flags = MCU_FLAG_AUTHENTICATED;
    frame.header.sequence = mcu_sequence_generator_next(&ctx->tx_seq);
    frame.header.payload_len = payload_len;
    if (payload_len > 0) {
        memcpy(frame.payload, payload, payload_len);
    }

    return mcu_frame_encode(&frame, ctx->session_key, SESSION_KEY_LEN, out_buf, out_cap, out_len);
}

mcu_status_t session_decode_command(session_context_t *ctx, uint32_t now_ms,
                                     const uint8_t *in_buf, size_t in_len,
                                     mcu_frame_t *out_frame)
{
    if (ctx == NULL) {
        return MCU_ERR_INVALID_ARG;
    }
    session_check_timeout(ctx, now_ms);
    if (ctx->state == SESSION_STATE_EXPIRED) {
        return MCU_ERR_SESSION_EXPIRED;
    }
    if (ctx->state != SESSION_STATE_ESTABLISHED) {
        return MCU_ERR_SESSION_NOT_READY;
    }

    mcu_status_t rc = mcu_frame_decode(in_buf, in_len, ctx->session_key, SESSION_KEY_LEN, out_frame);
    if (rc != MCU_OK) {
        return rc;
    }

    mcu_seq_result_t seq_rc = mcu_sequence_validate(&ctx->rx_seq, out_frame->header.sequence);
    if (seq_rc == MCU_SEQ_REJECT_DUPLICATE) {
        return MCU_ERR_SEQUENCE_DUPLICATE;
    }
    if (seq_rc == MCU_SEQ_REJECT_TOO_OLD) {
        return MCU_ERR_SEQUENCE_OLD;
    }
    return MCU_OK;
}
