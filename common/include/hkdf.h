/**
 * @file hkdf.h
 * @brief HKDF-SHA256 (RFC 5869) built on the portable HMAC-SHA256 in
 *        sha256.h. Used to derive a per-session key from the long-lived
 *        pairing key and the fresh nonce pair exchanged during
 *        authentication, so that a compromised session key from one
 *        session does not expose the long-lived credential or other
 *        sessions (see docs/security_architecture.md).
 */
#ifndef MCU_HKDF_H
#define MCU_HKDF_H

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief HKDF-SHA256 extract-and-expand.
 *
 * @param salt     Optional salt (may be NULL/0-length per RFC 5869).
 * @param info     Context/application-specific info string.
 * @param okm      Output keying material buffer.
 * @param okm_len  Requested output length (<= 255 * 32 bytes per RFC 5869;
 *                 this project only ever requests <= 32 bytes).
 */
void hkdf_sha256(const uint8_t *salt, size_t salt_len,
                  const uint8_t *ikm, size_t ikm_len,
                  const uint8_t *info, size_t info_len,
                  uint8_t *okm, size_t okm_len);

#ifdef __cplusplus
}
#endif

#endif /* MCU_HKDF_H */
