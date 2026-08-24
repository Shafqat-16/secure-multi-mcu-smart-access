#include "test_framework.h"
#include "command_validator.h"

static mcu_frame_t make_command_frame(mcu_msg_type_t type, uint32_t request_id, uint8_t actor_id)
{
    mcu_frame_t frame = {0};
    frame.header.msg_type = (uint8_t)type;
    msg_lock_command_t cmd = { .request_id = request_id, .actor_id = actor_id };
    int len = mcu_pack_lock_command(&cmd, frame.payload, sizeof(frame.payload));
    TEST_ASSERT(len > 0);
    frame.header.payload_len = (uint8_t)len;
    return frame;
}

static void test_valid_lock_command_while_unlocked(void)
{
    mcu_frame_t frame = make_command_frame(MSG_LOCK_COMMAND, 77, 3);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKED, &out), CMD_VALID);
    TEST_ASSERT_EQ(out.event, LOCK_EVT_CMD_LOCK);
    TEST_ASSERT_EQ(out.request_id, 77u);
}

static void test_valid_unlock_command_while_locked(void)
{
    mcu_frame_t frame = make_command_frame(MSG_UNLOCK_COMMAND, 5, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_LOCKED, &out), CMD_VALID);
    TEST_ASSERT_EQ(out.event, LOCK_EVT_CMD_UNLOCK);
    TEST_ASSERT_EQ(out.request_id, 5u);
}

static void test_redundant_lock_rejected(void)
{
    mcu_frame_t frame = make_command_frame(MSG_LOCK_COMMAND, 1, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_LOCKED, &out), CMD_REJECT_REDUNDANT);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_LOCKING, &out), CMD_REJECT_REDUNDANT);
}

static void test_lock_busy_states_rejected(void)
{
    mcu_frame_t frame = make_command_frame(MSG_LOCK_COMMAND, 1, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKING, &out), CMD_REJECT_BUSY);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_JAMMED, &out), CMD_REJECT_BUSY);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_FAULT, &out), CMD_REJECT_BUSY);
}

static void test_redundant_unlock_rejected(void)
{
    mcu_frame_t frame = make_command_frame(MSG_UNLOCK_COMMAND, 1, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKED, &out), CMD_REJECT_REDUNDANT);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKING, &out), CMD_REJECT_REDUNDANT);
}

static void test_unlock_busy_states_rejected(void)
{
    mcu_frame_t frame = make_command_frame(MSG_UNLOCK_COMMAND, 1, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_LOCKING, &out), CMD_REJECT_BUSY);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_FAULT, &out), CMD_REJECT_BUSY);
}

static void test_unlock_allowed_as_jam_recovery(void)
{
    mcu_frame_t frame = make_command_frame(MSG_UNLOCK_COMMAND, 9, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_JAMMED, &out), CMD_VALID);
    TEST_ASSERT_EQ(out.event, LOCK_EVT_CMD_UNLOCK);
}

static void test_unknown_message_type_rejected(void)
{
    mcu_frame_t frame = make_command_frame(MSG_HEARTBEAT, 1, 1);
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_LOCKED, &out), CMD_REJECT_UNKNOWN_TYPE);
}

static void test_malformed_payload_rejected(void)
{
    mcu_frame_t frame = {0};
    frame.header.msg_type = (uint8_t)MSG_LOCK_COMMAND;
    frame.header.payload_len = 2; /* msg_lock_command_t needs 5 bytes */
    validated_command_t out;
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKED, &out), CMD_REJECT_BAD_PAYLOAD);
}

static void test_null_arguments_rejected_not_crashed(void)
{
    mcu_frame_t frame = make_command_frame(MSG_LOCK_COMMAND, 1, 1);
    TEST_ASSERT_EQ(command_validator_check(NULL, LOCK_STATE_UNLOCKED, NULL), CMD_REJECT_BAD_PAYLOAD);
    TEST_ASSERT_EQ(command_validator_check(&frame, LOCK_STATE_UNLOCKED, NULL), CMD_REJECT_BAD_PAYLOAD);
}

static void test_nack_reason_mapping(void)
{
    TEST_ASSERT_EQ(command_validation_result_to_nack_reason(CMD_REJECT_UNKNOWN_TYPE), NACK_REASON_UNKNOWN_TYPE);
    TEST_ASSERT_EQ(command_validation_result_to_nack_reason(CMD_REJECT_BAD_PAYLOAD), NACK_REASON_BAD_PAYLOAD);
    TEST_ASSERT_EQ(command_validation_result_to_nack_reason(CMD_REJECT_REDUNDANT), NACK_REASON_BUSY);
    TEST_ASSERT_EQ(command_validation_result_to_nack_reason(CMD_REJECT_BUSY), NACK_REASON_BUSY);
}

int main(void)
{
    RUN_TEST(test_valid_lock_command_while_unlocked);
    RUN_TEST(test_valid_unlock_command_while_locked);
    RUN_TEST(test_redundant_lock_rejected);
    RUN_TEST(test_lock_busy_states_rejected);
    RUN_TEST(test_redundant_unlock_rejected);
    RUN_TEST(test_unlock_busy_states_rejected);
    RUN_TEST(test_unlock_allowed_as_jam_recovery);
    RUN_TEST(test_unknown_message_type_rejected);
    RUN_TEST(test_malformed_payload_rejected);
    RUN_TEST(test_null_arguments_rejected_not_crashed);
    RUN_TEST(test_nack_reason_mapping);
    TEST_SUMMARY();
}
