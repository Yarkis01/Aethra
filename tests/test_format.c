#include "shared/format.h"

#include "shared/i18n/i18n.h"
#include "test.h"

#define BUFFER_LENGTH 64

/** No-break space, in UTF-8, that keeps a number on the same line as its unit. */
#define NBSP "\xC2\xA0"

#define KILOBYTE 1024ULL
#define MEGABYTE (KILOBYTE * 1024ULL)
#define GIGABYTE (MEGABYTE * 1024ULL)

/**
 * @brief Checks that every language translates every string.
 */
static void test_translations_complete(void) {
    for (int language = 0; language < LANGUAGE_COUNT; language++) CHECK_INT_EQ(i18n_count_missing((Language)language), 0);
}

/**
 * @brief Checks the units and the decimal below 10 units, in English.
 */
static void test_size_english(void) {
    char buffer[BUFFER_LENGTH];
    i18n_set_language(LANGUAGE_EN);

    format_size(buffer, sizeof(buffer), 512);
    CHECK_STR_EQ(buffer, "0.5" NBSP "KB");
    format_size(buffer, sizeof(buffer), 3 * MEGABYTE / 2);
    CHECK_STR_EQ(buffer, "1.5" NBSP "MB");
    format_size(buffer, sizeof(buffer), 412 * GIGABYTE);
    CHECK_STR_EQ(buffer, "412" NBSP "GB");
    format_size(buffer, sizeof(buffer), 21 * GIGABYTE / 10);
    CHECK_STR_EQ(buffer, "2.1" NBSP "GB");
}

/**
 * @brief Checks the French units and decimal separator.
 */
static void test_size_french(void) {
    char buffer[BUFFER_LENGTH];
    i18n_set_language(LANGUAGE_FR);

    format_size(buffer, sizeof(buffer), 21 * GIGABYTE / 10);
    CHECK_STR_EQ(buffer, "2,1" NBSP "Go");
    format_size(buffer, sizeof(buffer), 15 * MEGABYTE);
    CHECK_STR_EQ(buffer, "15" NBSP "Mo");
    format_decimal(buffer, sizeof(buffer), 1.24);
    CHECK_STR_EQ(buffer, "1,2");
}

/**
 * @brief Checks that both sides of a ratio use the unit of the total.
 */
static void test_size_ratio(void) {
    char buffer[BUFFER_LENGTH];
    i18n_set_language(LANGUAGE_FR);

    format_size_ratio(buffer, sizeof(buffer), 412 * GIGABYTE, 512 * GIGABYTE);
    CHECK_STR_EQ(buffer, "412 / 512" NBSP "Go");
    format_size_ratio(buffer, sizeof(buffer), 11 * GIGABYTE / 2, 32 * GIGABYTE);
    CHECK_STR_EQ(buffer, "5,5 / 32" NBSP "Go");
}

int main(void) {
    test_translations_complete();
    test_size_english();
    test_size_french();
    test_size_ratio();
    return TEST_RESULT();
}
