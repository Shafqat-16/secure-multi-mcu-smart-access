/**
 * @file test_framework.h
 * @brief Minimal, dependency-free unit test harness used by every host C
 *        test binary in this project (no Unity/CMock available in this
 *        build environment -- see docs/testing_strategy.md).
 */
#ifndef TEST_FRAMEWORK_H
#define TEST_FRAMEWORK_H

#include <stdio.h>
#include <string.h>

static int g_tf_pass_count = 0;
static int g_tf_fail_count = 0;

#define TEST_ASSERT(cond) do { \
    if (cond) { \
        g_tf_pass_count++; \
    } else { \
        g_tf_fail_count++; \
        printf("  [FAIL] %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define TEST_ASSERT_EQ(a, b) TEST_ASSERT((a) == (b))

#define RUN_TEST(fn) do { \
    printf("RUN  %s\n", #fn); \
    fn(); \
} while (0)

#define TEST_SUMMARY() do { \
    printf("\n%d passed, %d failed (%s)\n", g_tf_pass_count, g_tf_fail_count, __FILE__); \
    return g_tf_fail_count == 0 ? 0 : 1; \
} while (0)

#endif /* TEST_FRAMEWORK_H */
