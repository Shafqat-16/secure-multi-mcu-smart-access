#include "hkdf.h"
#include "sha256.h"
#include <string.h>

void hkdf_sha256(const uint8_t *salt, size_t salt_len,
                  const uint8_t *ikm, size_t ikm_len,
                  const uint8_t *info, size_t info_len,
                  uint8_t *okm, size_t okm_len)
{
    uint8_t prk[SHA256_DIGEST_LEN];
    static const uint8_t zero_salt[SHA256_DIGEST_LEN] = {0};

    /* Extract */
    if (salt == NULL || salt_len == 0) {
        hmac_sha256(zero_salt, sizeof(zero_salt), ikm, ikm_len, prk);
    } else {
        hmac_sha256(salt, salt_len, ikm, ikm_len, prk);
    }

    /* Expand: T(0) = empty; T(n) = HMAC(PRK, T(n-1) | info | n) */
    uint8_t t[SHA256_DIGEST_LEN];
    size_t t_len = 0;
    size_t generated = 0;
    uint8_t counter = 1;
    uint8_t buf[SHA256_DIGEST_LEN + 256 + 1];

    while (generated < okm_len) {
        size_t buf_len = 0;
        memcpy(&buf[buf_len], t, t_len);
        buf_len += t_len;
        if (info_len > 0) {
            memcpy(&buf[buf_len], info, info_len);
            buf_len += info_len;
        }
        buf[buf_len++] = counter;

        hmac_sha256(prk, sizeof(prk), buf, buf_len, t);
        t_len = SHA256_DIGEST_LEN;

        size_t take = (okm_len - generated < SHA256_DIGEST_LEN) ? (okm_len - generated) : SHA256_DIGEST_LEN;
        memcpy(&okm[generated], t, take);
        generated += take;
        counter++;
    }
}
