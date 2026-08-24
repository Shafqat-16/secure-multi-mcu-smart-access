#include "test_framework.h"
#include "hkdf.h"
#include <string.h>

static void test_hkdf_deterministic(void)
{
    uint8_t ikm[] = "pairing-key-material";
    uint8_t salt[] = "device-nonce-mobile-nonce";
    uint8_t info[] = "session-key-v1";
    uint8_t out1[32], out2[32];

    hkdf_sha256(salt, sizeof(salt) - 1, ikm, sizeof(ikm) - 1, info, sizeof(info) - 1, out1, sizeof(out1));
    hkdf_sha256(salt, sizeof(salt) - 1, ikm, sizeof(ikm) - 1, info, sizeof(info) - 1, out2, sizeof(out2));
    TEST_ASSERT(memcmp(out1, out2, sizeof(out1)) == 0);
}

static void test_hkdf_different_salt_different_key(void)
{
    uint8_t ikm[] = "pairing-key-material";
    uint8_t salt_a[] = "nonce-A";
    uint8_t salt_b[] = "nonce-B";
    uint8_t info[] = "session-key-v1";
    uint8_t out_a[32], out_b[32];

    hkdf_sha256(salt_a, sizeof(salt_a) - 1, ikm, sizeof(ikm) - 1, info, sizeof(info) - 1, out_a, sizeof(out_a));
    hkdf_sha256(salt_b, sizeof(salt_b) - 1, ikm, sizeof(ikm) - 1, info, sizeof(info) - 1, out_b, sizeof(out_b));
    TEST_ASSERT(memcmp(out_a, out_b, sizeof(out_a)) != 0);
}

static void test_hkdf_output_length_respected(void)
{
    uint8_t ikm[] = "key";
    uint8_t out[16];
    memset(out, 0xAA, sizeof(out));
    hkdf_sha256(NULL, 0, ikm, sizeof(ikm) - 1, NULL, 0, out, sizeof(out));
    /* Extremely unlikely all 16 bytes remain 0xAA if derivation ran. */
    int all_same = 1;
    for (size_t i = 0; i < sizeof(out); i++) if (out[i] != 0xAA) all_same = 0;
    TEST_ASSERT(!all_same);
}

int main(void)
{
    RUN_TEST(test_hkdf_deterministic);
    RUN_TEST(test_hkdf_different_salt_different_key);
    RUN_TEST(test_hkdf_output_length_respected);
    TEST_SUMMARY();
}
