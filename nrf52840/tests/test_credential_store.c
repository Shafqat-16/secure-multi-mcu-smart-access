#include "test_framework.h"
#include "credential_store.h"

static void test_add_and_find(void)
{
    credential_store_t store;
    credential_store_init(&store);
    uint8_t key[CREDENTIAL_KEY_LEN]; for (unsigned i = 0; i < CREDENTIAL_KEY_LEN; i++) key[i] = (uint8_t)i;

    TEST_ASSERT_EQ(credential_store_add(&store, 42, key), MCU_OK);

    credential_t out;
    TEST_ASSERT_EQ(credential_store_find(&store, 42, &out), MCU_OK);
    TEST_ASSERT_EQ(out.credential_id, 42u);
    TEST_ASSERT(!out.revoked);
}

static void test_find_missing_fails(void)
{
    credential_store_t store;
    credential_store_init(&store);
    credential_t out;
    TEST_ASSERT_EQ(credential_store_find(&store, 1, &out), MCU_ERR_INVALID_ARG);
}

static void test_revoke_disables_authorization(void)
{
    credential_store_t store;
    credential_store_init(&store);
    uint8_t key[CREDENTIAL_KEY_LEN] = {0};
    credential_store_add(&store, 7, key);

    TEST_ASSERT(credential_store_is_authorized(&store, 7));
    TEST_ASSERT_EQ(credential_store_revoke(&store, 7), MCU_OK);
    TEST_ASSERT(!credential_store_is_authorized(&store, 7));
}

static void test_store_full(void)
{
    credential_store_t store;
    credential_store_init(&store);
    uint8_t key[CREDENTIAL_KEY_LEN] = {0};
    for (uint32_t i = 0; i < CREDENTIAL_STORE_MAX_ENTRIES; i++) {
        TEST_ASSERT_EQ(credential_store_add(&store, i, key), MCU_OK);
    }
    TEST_ASSERT_EQ(credential_store_add(&store, 999, key), MCU_ERR_QUEUE_FULL);
}

int main(void)
{
    RUN_TEST(test_add_and_find);
    RUN_TEST(test_find_missing_fails);
    RUN_TEST(test_revoke_disables_authorization);
    RUN_TEST(test_store_full);
    TEST_SUMMARY();
}
