#include "test_framework.h"
#include "sha256.h"
#include <stdint.h>

static void bytes_to_hex(const uint8_t *b, size_t len, char *out)
{
    static const char hex[] = "0123456789abcdef";
    for (size_t i = 0; i < len; i++) {
        out[i * 2] = hex[(b[i] >> 4) & 0xF];
        out[i * 2 + 1] = hex[b[i] & 0xF];
    }
    out[len * 2] = '\0';
}

static void test_sha256_empty(void)
{
    uint8_t digest[SHA256_DIGEST_LEN];
    char hex[65];
    sha256((const uint8_t *)"", 0, digest);
    bytes_to_hex(digest, SHA256_DIGEST_LEN, hex);
    TEST_ASSERT(strcmp(hex, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855") == 0);
}

static void test_sha256_abc(void)
{
    uint8_t digest[SHA256_DIGEST_LEN];
    char hex[65];
    sha256((const uint8_t *)"abc", 3, digest);
    bytes_to_hex(digest, SHA256_DIGEST_LEN, hex);
    TEST_ASSERT(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
}

static void test_sha256_long_multiblock(void)
{
    /* NIST test vector: 56-byte message crosses the single-block boundary
     * once padding is added, exercising the two-block path. */
    const char *msg = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    uint8_t digest[SHA256_DIGEST_LEN];
    char hex[65];
    sha256((const uint8_t *)msg, strlen(msg), digest);
    bytes_to_hex(digest, SHA256_DIGEST_LEN, hex);
    TEST_ASSERT(strcmp(hex, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1") == 0);
}

static void test_hmac_sha256_rfc4231_case1(void)
{
    /* RFC 4231 test case 1 */
    uint8_t key[20];
    memset(key, 0x0b, sizeof(key));
    const char *data = "Hi There";
    uint8_t mac[SHA256_DIGEST_LEN];
    char hex[65];
    hmac_sha256(key, sizeof(key), (const uint8_t *)data, strlen(data), mac);
    bytes_to_hex(mac, SHA256_DIGEST_LEN, hex);
    TEST_ASSERT(strcmp(hex, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7") == 0);
}

static void test_hmac_sha256_key_longer_than_block(void)
{
    /* RFC 4231 test case 6: key length (131) > block size (64). */
    uint8_t key[131];
    memset(key, 0xaa, sizeof(key));
    const char *data = "Test Using Larger Than Block-Size Key - Hash Key First";
    uint8_t mac[SHA256_DIGEST_LEN];
    char hex[65];
    hmac_sha256(key, sizeof(key), (const uint8_t *)data, strlen(data), mac);
    bytes_to_hex(mac, SHA256_DIGEST_LEN, hex);
    TEST_ASSERT(strcmp(hex, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54") == 0);
}

int main(void)
{
    RUN_TEST(test_sha256_empty);
    RUN_TEST(test_sha256_abc);
    RUN_TEST(test_sha256_long_multiblock);
    RUN_TEST(test_hmac_sha256_rfc4231_case1);
    RUN_TEST(test_hmac_sha256_key_longer_than_block);
    TEST_SUMMARY();
}
