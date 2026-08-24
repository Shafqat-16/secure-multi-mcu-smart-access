/**
 * @file session.h
 * @brief nRF52840 secure session layer: mutual challenge/response
 *        authentication, per-session key derivation, replay protection
 *        and authenticated command framing.
 *
 * This module deliberately separates four concerns that are easy to
 * conflate in a naive BLE lock implementation (see
 * docs/security_architecture.md for the full rationale):
 *
 *   - Authentication : proof-of-possession of a provisioned pairing key,
 *                       via HMAC-SHA256 challenge/response (this file).
 *   - Authorization   : whether a credential is currently permitted to
 *                       operate the lock (credential_store.h).
 *   - Integrity       : per-frame HMAC tag, replay-window sequence
 *                       numbers (mcu_protocol.h / mcu_sequence.h).
 *   - Credential mgmt : provisioning/revocation storage
 *                       (credential_store.h).
 *
 * Threat model and assumptions are documented in
 * docs/security_architecture.md and docs/threat_model.md. In short: this
 * assumes the BLE link itself may be observed/replayed by an attacker
 * (i.e. it does NOT rely solely on BLE Link Layer encryption for
 * security), and provides its own authenticated, replay-protected
 * application-layer channel on top of whatever BLE security mode is
 * negotiated.
 *
 * Authentication flow (see docs/communication_protocol.md "Authentication
 * Flow" for the wire sequence diagram):
 *
 *   1. Peer -> Device : MSG_AUTH_REQUEST  { credential_id, peer_nonce }
 *   2. Device -> Peer : MSG_AUTH_RESPONSE { device_nonce,
 *                                           HMAC(session_key, peer_nonce||device_nonce) }
 *   3. Peer -> Device : MSG_AUTH_RESPONSE { peer_nonce (echoed),
 *                                           HMAC(session_key, device_nonce||peer_nonce) }
 *
 * Step 2 lets the peer verify the device is genuine before it reveals
 * its own proof; step 3's byte order is reversed relative to step 2's so
 * a naive reflection of the device's own message can never satisfy it.
 * session_key is derived fresh per attempt via HKDF-SHA256 over both
 * nonces, so a leaked session_key from one session never exposes the
 * long-lived pairing key or other sessions.
 */
#ifndef SESSION_H
#define SESSION_H

#include "mcu_types.h"
#include "mcu_protocol.h"
#include "mcu_sequence.h"
#include "credential_store.h"
#include "sha256.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum session_state {
    SESSION_STATE_IDLE = 0,
    SESSION_STATE_CHALLENGE_ISSUED,
    SESSION_STATE_ESTABLISHED,
    SESSION_STATE_EXPIRED,
} session_state_t;

/** Platform RNG hook. MUST be a cryptographically secure RNG on target
 *  hardware (nRF52840: on-board TRNG via the RNG peripheral / PSA Crypto
 *  API; host tests inject a deterministic stub). */
typedef void (*session_random_fn)(uint8_t *out, size_t len);

typedef struct session_context {
    session_state_t state;
    uint32_t credential_id;
    bool     credential_valid;

    uint8_t  pairing_key[CREDENTIAL_KEY_LEN];
    uint8_t  session_key[SESSION_KEY_LEN];
    uint8_t  device_nonce[SESSION_NONCE_LEN];
    uint8_t  peer_nonce[SESSION_NONCE_LEN];

    uint32_t established_at_ms;

    mcu_sequence_tracker_t   rx_seq;
    mcu_sequence_generator_t tx_seq;

    session_random_fn random_fn;
} session_context_t;

void session_init(session_context_t *ctx, session_random_fn random_fn);

/** Explicitly drop back to SESSION_STATE_IDLE (e.g. on BLE disconnect). */
void session_reset(session_context_t *ctx);

/**
 * @brief Step 1->2 of the authentication flow: process an inbound
 *        MSG_AUTH_REQUEST and produce the device's challenge + proof.
 *
 * Looks up `credential_id` in `store`; if missing or revoked, the
 * exchange still proceeds using a synthetic key so that credential
 * existence cannot be inferred from early-exit timing, but
 * session_complete_auth() will unconditionally fail for it later.
 */
mcu_status_t session_begin_auth(session_context_t *ctx, const credential_store_t *store,
                                 uint32_t credential_id,
                                 const uint8_t peer_nonce[SESSION_NONCE_LEN],
                                 uint32_t now_ms,
                                 uint8_t out_device_nonce[SESSION_NONCE_LEN],
                                 uint8_t out_device_proof[SHA256_DIGEST_LEN]);

/**
 * @brief Step 3 of the authentication flow: verify the peer's return
 *        proof and, if valid, establish the session.
 *
 * @return MCU_OK and session established; MCU_ERR_AUTH_FAILED (proof
 *         mismatch) or MCU_ERR_NOT_AUTHORIZED (credential revoked/unknown)
 *         otherwise, with the session reset to IDLE.
 */
mcu_status_t session_complete_auth(session_context_t *ctx, uint32_t now_ms,
                                    const uint8_t peer_nonce_echo[SESSION_NONCE_LEN],
                                    const uint8_t proof[SHA256_DIGEST_LEN]);

bool session_is_valid(const session_context_t *ctx, uint32_t now_ms);

/** Call periodically; transitions ESTABLISHED -> EXPIRED past SESSION_TIMEOUT_MS. */
void session_check_timeout(session_context_t *ctx, uint32_t now_ms);

/** Encode an authenticated, sequenced command frame using the session key. */
mcu_status_t session_encode_command(session_context_t *ctx, mcu_msg_type_t type,
                                     const uint8_t *payload, uint8_t payload_len,
                                     uint8_t *out_buf, size_t out_cap, size_t *out_len);

/**
 * @brief Decode and fully validate an inbound authenticated frame:
 *        session must be ESTABLISHED and unexpired, HMAC tag must
 *        verify, and the sequence number must pass replay-window
 *        validation.
 */
mcu_status_t session_decode_command(session_context_t *ctx, uint32_t now_ms,
                                     const uint8_t *in_buf, size_t in_len,
                                     mcu_frame_t *out_frame);

#ifdef __cplusplus
}
#endif

#endif /* SESSION_H */
