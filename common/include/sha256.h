/**
 * @file sha256.h
 * @brief Portable reference implementation of SHA-256 (FIPS 180-4) and
 *        HMAC-SHA256 (RFC 2104 / FIPS 198-1).
 *
 * This is a software fallback used for host-side simulation, unit tests,
 * and any target build that lacks a hardware-accelerated crypto engine.
 * It implements the *standard* SHA-256/HMAC algorithms only -- no custom
 * cryptographic construction is introduced anywhere in this project.
 *
 * On production hardware this module SHOULD be replaced by the platform's
 * accelerated/attested implementation:
 *   - nRF52840 / nRF9160: PSA Crypto API backed by the Oberon / CryptoCell
 *     hardware crypto engine bundled with the nRF Connect SDK.
 *   - ESP32: mbedTLS as bundled with ESP-IDF (hardware SHA accelerator).
 * The call signatures below were deliberately kept close to a typical
 * PSA/mbedTLS one-shot HMAC API to make that swap mechanical.
 */
#ifndef MCU_SHA256_H
#define MCU_SHA256_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SHA256_DIGEST_LEN 32u
#define SHA256_BLOCK_LEN  64u

typedef struct sha256_ctx {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  buffer[SHA256_BLOCK_LEN];
    size_t   buffer_len;
} sha256_ctx_t;

void sha256_init(sha256_ctx_t *ctx);
void sha256_update(sha256_ctx_t *ctx, const uint8_t *data, size_t len);
void sha256_final(sha256_ctx_t *ctx, uint8_t out_digest[SHA256_DIGEST_LEN]);

/** One-shot convenience wrapper. */
void sha256(const uint8_t *data, size_t len, uint8_t out_digest[SHA256_DIGEST_LEN]);

/**
 * @brief One-shot HMAC-SHA256.
 *
 * @param key     Secret key bytes.
 * @param key_len Key length in bytes (any length is accepted, per RFC 2104).
 * @param data    Message to authenticate.
 * @param data_len Message length in bytes.
 * @param out_mac Receives the 32-byte HMAC-SHA256 tag.
 */
void hmac_sha256(const uint8_t *key, size_t key_len,
                  const uint8_t *data, size_t data_len,
                  uint8_t out_mac[SHA256_DIGEST_LEN]);

#ifdef __cplusplus
}
#endif

#endif /* MCU_SHA256_H */
