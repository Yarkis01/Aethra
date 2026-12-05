#ifndef AETHRA_TESTS_TEST_H
#define AETHRA_TESTS_TEST_H

#include <stdio.h>
#include <string.h>

/*
 * Tiny test helpers, so that the tests need no external library.
 *
 * Each test program includes this header once, runs its checks from main() and returns TEST_RESULT().
 * A failed check prints where it failed and the test goes on, so that one run shows every failure.
 */

/** Number of failed checks of the program. */
static int test_failure_count = 0;

/**
 * @brief Writes a failed check to the error output and counts it.
 * @param file Source file of the check.
 * @param line Line of the check.
 * @param message Description of the failure.
 */
static void test_report_failure(const char *file, int line, const char *message) {
    fprintf(stderr, "%s:%d: %s\n", file, line, message);
    test_failure_count++;
}

/** Fails when the condition is false. */
#define CHECK(condition) \
    do { \
        if (!(condition)) test_report_failure(__FILE__, __LINE__, "CHECK(" #condition ") failed"); \
    } while (0)

/** Fails when two integers differ, printing both. */
#define CHECK_INT_EQ(actual, expected) \
    do { \
        long long actual_value = (long long)(actual); \
        long long expected_value = (long long)(expected); \
        if (actual_value != expected_value) { \
            char message[256]; \
            snprintf(message, sizeof(message), "%s is %lld, expected %lld", #actual, actual_value, expected_value); \
            test_report_failure(__FILE__, __LINE__, message); \
        } \
    } while (0)

/** Fails when two strings differ, printing both. */
#define CHECK_STR_EQ(actual, expected) \
    do { \
        const char *actual_text = (actual); \
        const char *expected_text = (expected); \
        if (strcmp(actual_text, expected_text) != 0) { \
            char message[512]; \
            snprintf(message, sizeof(message), "%s is \"%s\", expected \"%s\"", #actual, actual_text, expected_text); \
            test_report_failure(__FILE__, __LINE__, message); \
        } \
    } while (0)

/** Exit code of the program: 0 when every check passed. */
#define TEST_RESULT() (test_failure_count == 0 ? 0 : 1)

#endif
