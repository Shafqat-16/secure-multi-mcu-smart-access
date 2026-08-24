#include "test_framework.h"
#include "nvs_storage.h"
#include <string.h>

typedef struct fake_flash {
    uint8_t data[512];
    size_t  len;
    bool    has_data;
} fake_flash_t;

static mcu_status_t fake_write(void *ctx, uint32_t key, const uint8_t *data, size_t len)
{
    (void)key;
    fake_flash_t *f = (fake_flash_t *)ctx;
    memcpy(f->data, data, len);
    f->len = len;
    f->has_data = true;
    return MCU_OK;
}

static mcu_status_t fake_read(void *ctx, uint32_t key, uint8_t *out, size_t cap, size_t *out_len)
{
    (void)key;
    fake_flash_t *f = (fake_flash_t *)ctx;
    if (!f->has_data) {
        return MCU_ERR_STORAGE_CORRUPT;
    }
    if (f->len > cap) {
        return MCU_ERR_BUFFER_TOO_SMALL;
    }
    memcpy(out, f->data, f->len);
    *out_len = f->len;
    return MCU_OK;
}

static void test_save_and_load_roundtrip(void)
{
    fake_flash_t flash = {0};
    storage_ops_t ops = { .write = fake_write, .read = fake_read, .ctx = &flash };

    credential_store_t store;
    credential_store_init(&store);
    uint8_t key1[CREDENTIAL_KEY_LEN]; memset(key1, 0x11, sizeof(key1));
    uint8_t key2[CREDENTIAL_KEY_LEN]; memset(key2, 0x22, sizeof(key2));
    credential_store_add(&store, 100, key1);
    credential_store_add(&store, 200, key2);
    credential_store_revoke(&store, 200);

    TEST_ASSERT_EQ(storage_save_credentials(&ops, &store), MCU_OK);

    credential_store_t loaded;
    TEST_ASSERT_EQ(storage_load_credentials(&ops, &loaded), MCU_OK);
    TEST_ASSERT_EQ(loaded.count, 2u);

    credential_t out;
    credential_store_find(&loaded, 100, &out);
    TEST_ASSERT(memcmp(out.pairing_key, key1, CREDENTIAL_KEY_LEN) == 0);
    TEST_ASSERT(!credential_store_is_authorized(&loaded, 200)); /* revocation persisted */
    TEST_ASSERT(credential_store_is_authorized(&loaded, 100));
}

static void test_load_with_no_prior_save_fails_cleanly(void)
{
    fake_flash_t flash = {0};
    storage_ops_t ops = { .write = fake_write, .read = fake_read, .ctx = &flash };
    credential_store_t loaded;
    TEST_ASSERT_EQ(storage_load_credentials(&ops, &loaded), MCU_ERR_STORAGE_CORRUPT);
}

static void test_corrupted_blob_rejected(void)
{
    fake_flash_t flash = {0};
    flash.data[0] = 0xFF; flash.data[1] = 0xFF; flash.data[2] = 0xFF; flash.data[3] = 0xFF; /* huge bogus count */
    flash.len = 4;
    flash.has_data = true;
    storage_ops_t ops = { .write = fake_write, .read = fake_read, .ctx = &flash };

    credential_store_t loaded;
    TEST_ASSERT_EQ(storage_load_credentials(&ops, &loaded), MCU_ERR_STORAGE_CORRUPT);
}

int main(void)
{
    RUN_TEST(test_save_and_load_roundtrip);
    RUN_TEST(test_load_with_no_prior_save_fails_cleanly);
    RUN_TEST(test_corrupted_blob_rejected);
    TEST_SUMMARY();
}
