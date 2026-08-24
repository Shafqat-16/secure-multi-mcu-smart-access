/**
 * @file sha256.c
 * @brief Straightforward, unoptimized FIPS 180-4 SHA-256 implementation.
 *
 * Written directly from the published specification (FIPS 180-4, section
 * 6.2). No external code was copied. Prioritizes clarity and portability
 * (no unaligned access assumptions, no platform intrinsics) over speed,
 * which is appropriate for its role: host tests, tooling, and a
 * correctness-reference fallback for targets without hardware crypto.
 */
#include "sha256.h"
#include <string.h>

static const uint32_t K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static uint32_t rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

static void sha256_process_block(sha256_ctx_t *ctx, const uint8_t block[SHA256_BLOCK_LEN])
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++) {
        w[i] = ((uint32_t)block[i * 4] << 24) | ((uint32_t)block[i * 4 + 1] << 16) |
               ((uint32_t)block[i * 4 + 2] << 8) | ((uint32_t)block[i * 4 + 3]);
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = ctx->state[0], b = ctx->state[1], c = ctx->state[2], d = ctx->state[3];
    uint32_t e = ctx->state[4], f = ctx->state[5], g = ctx->state[6], h = ctx->state[7];

    for (int i = 0; i < 64; i++) {
        uint32_t s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t temp1 = h + s1 + ch + K[i] + w[i];
        uint32_t s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temp2 = s0 + maj;

        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }

    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void sha256_init(sha256_ctx_t *ctx)
{
    static const uint32_t iv[8] = {
        0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,
        0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u
    };
    memcpy(ctx->state, iv, sizeof(iv));
    ctx->bitlen = 0;
    ctx->buffer_len = 0;
}

void sha256_update(sha256_ctx_t *ctx, const uint8_t *data, size_t len)
{
    if (data == NULL || len == 0) {
        return;
    }
    ctx->bitlen += (uint64_t)len * 8u;

    while (len > 0) {
        size_t take = SHA256_BLOCK_LEN - ctx->buffer_len;
        if (take > len) {
            take = len;
        }
        memcpy(&ctx->buffer[ctx->buffer_len], data, take);
        ctx->buffer_len += take;
        data += take;
        len -= take;

        if (ctx->buffer_len == SHA256_BLOCK_LEN) {
            sha256_process_block(ctx, ctx->buffer);
            ctx->buffer_len = 0;
        }
    }
}

void sha256_final(sha256_ctx_t *ctx, uint8_t out_digest[SHA256_DIGEST_LEN])
{
    uint64_t bitlen = ctx->bitlen;
    uint8_t pad = 0x80u;
    sha256_update(ctx, &pad, 1);

    uint8_t zero = 0x00u;
    while (ctx->buffer_len != 56) {
        sha256_update(ctx, &zero, 1);
    }

    uint8_t len_bytes[8];
    for (int i = 0; i < 8; i++) {
        len_bytes[i] = (uint8_t)(bitlen >> (56 - 8 * i));
    }
    /* Bypass sha256_update's bitlen accounting for the length field itself. */
    memcpy(&ctx->buffer[56], len_bytes, 8);
    sha256_process_block(ctx, ctx->buffer);

    for (int i = 0; i < 8; i++) {
        out_digest[i * 4]     = (uint8_t)(ctx->state[i] >> 24);
        out_digest[i * 4 + 1] = (uint8_t)(ctx->state[i] >> 16);
        out_digest[i * 4 + 2] = (uint8_t)(ctx->state[i] >> 8);
        out_digest[i * 4 + 3] = (uint8_t)(ctx->state[i]);
    }
}

void sha256(const uint8_t *data, size_t len, uint8_t out_digest[SHA256_DIGEST_LEN])
{
    sha256_ctx_t ctx;
    sha256_init(&ctx);
    sha256_update(&ctx, data, len);
    sha256_final(&ctx, out_digest);
}

void hmac_sha256(const uint8_t *key, size_t key_len,
                  const uint8_t *data, size_t data_len,
                  uint8_t out_mac[SHA256_DIGEST_LEN])
{
    uint8_t k_ipad[SHA256_BLOCK_LEN];
    uint8_t k_opad[SHA256_BLOCK_LEN];
    uint8_t key_block[SHA256_BLOCK_LEN];

    memset(key_block, 0, sizeof(key_block));

    if (key_len > SHA256_BLOCK_LEN) {
        sha256(key, key_len, key_block); /* digest is 32 bytes, rest stays 0 */
    } else {
        memcpy(key_block, key, key_len);
    }

    for (size_t i = 0; i < SHA256_BLOCK_LEN; i++) {
        k_ipad[i] = (uint8_t)(key_block[i] ^ 0x36u);
        k_opad[i] = (uint8_t)(key_block[i] ^ 0x5cu);
    }

    sha256_ctx_t ctx;
    uint8_t inner_digest[SHA256_DIGEST_LEN];

    sha256_init(&ctx);
    sha256_update(&ctx, k_ipad, SHA256_BLOCK_LEN);
    sha256_update(&ctx, data, data_len);
    sha256_final(&ctx, inner_digest);

    sha256_init(&ctx);
    sha256_update(&ctx, k_opad, SHA256_BLOCK_LEN);
    sha256_update(&ctx, inner_digest, SHA256_DIGEST_LEN);
    sha256_final(&ctx, out_mac);
}
