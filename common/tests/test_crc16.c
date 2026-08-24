#include "test_framework.h"
#include "crc16.h"

static void test_crc16_empty(void)
{
    TEST_ASSERT_EQ(crc16_ccitt(NULL, 0), 0xFFFF);
}

static void test_crc16_check_value(void)
{
    /* Standard CRC-16/CCITT-FALSE catalogue check value for "123456789". */
    const uint8_t data[] = "123456789";
    TEST_ASSERT_EQ(crc16_ccitt(data, 9), 0x29B1);
}

static void test_crc16_single_bit_error_detected(void)
{
    uint8_t a[] = { 0x5A, 0xA5, 0x01, 0x05, 0x00, 0x12, 0x00, 0x00 };
    uint8_t b[] = { 0x5A, 0xA5, 0x01, 0x05, 0x00, 0x12, 0x00, 0x01 }; /* one bit flipped */
    TEST_ASSERT(crc16_ccitt(a, sizeof(a)) != crc16_ccitt(b, sizeof(b)));
}

int main(void)
{
    RUN_TEST(test_crc16_empty);
    RUN_TEST(test_crc16_check_value);
    RUN_TEST(test_crc16_single_bit_error_detected);
    TEST_SUMMARY();
}
