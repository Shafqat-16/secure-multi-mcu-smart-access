#include "test_framework.h"
#include "fsm.h"

enum { S_A = 0, S_B, S_C };
enum { E_GO = 0, E_BACK };

static const fsm_transition_t TABLE[] = {
    { S_A, E_GO, S_B },
    { S_B, E_GO, S_C },
    { S_B, E_BACK, S_A },
};
static const fsm_definition_t DEF = { TABLE, sizeof(TABLE) / sizeof(TABLE[0]) };

static void test_legal_transition(void)
{
    uint8_t next;
    TEST_ASSERT_EQ(fsm_step(&DEF, S_A, E_GO, &next), MCU_OK);
    TEST_ASSERT_EQ(next, S_B);
}

static void test_illegal_transition_rejected(void)
{
    uint8_t next = 0xFF;
    TEST_ASSERT_EQ(fsm_step(&DEF, S_A, E_BACK, &next), MCU_ERR_STATE_TRANSITION);
    TEST_ASSERT_EQ(next, 0xFF); /* untouched on rejection */
}

static void test_null_args_rejected(void)
{
    uint8_t next;
    TEST_ASSERT_EQ(fsm_step(NULL, S_A, E_GO, &next), MCU_ERR_INVALID_ARG);
    TEST_ASSERT_EQ(fsm_step(&DEF, S_A, E_GO, NULL), MCU_ERR_INVALID_ARG);
}

int main(void)
{
    RUN_TEST(test_legal_transition);
    RUN_TEST(test_illegal_transition_rejected);
    RUN_TEST(test_null_args_rejected);
    TEST_SUMMARY();
}
