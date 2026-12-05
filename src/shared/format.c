#include "shared/format.h"

#include <stdio.h>
#include <string.h>

#include "shared/i18n/i18n.h"

#define KILOBYTE 1024.0
#define MEGABYTE (KILOBYTE * 1024.0)
#define GIGABYTE (MEGABYTE * 1024.0)

/** Below this value a size keeps one decimal. */
#define DECIMAL_LIMIT 10.0

#define NUMBER_LENGTH 32

void format_decimal(char *buffer, size_t length, double value) {
    char number[NUMBER_LENGTH];
    snprintf(number, sizeof(number), "%.1f", value);

    // printf always uses a dot, swap it for the separator of the language
    char *dot = strchr(number, '.');
    if (dot == NULL) {
        snprintf(buffer, length, "%s", number);
        return;
    }

    *dot = '\0';
    snprintf(buffer, length, "%s%s%s", number, i18n_get(STR_DECIMAL_SEPARATOR), dot + 1);
}

/**
 * @brief Picks the largest unit that keeps a size at 1 or more.
 * @param bytes Size, in bytes.
 * @param divisor Receives the number of bytes in the unit.
 * @return The name of the unit.
 */
static StringId pick_unit(uint64_t bytes, double *divisor) {
    double value = (double)bytes;
    if (value >= GIGABYTE) {
        *divisor = GIGABYTE;
        return STR_UNIT_GB;
    }

    if (value >= MEGABYTE) {
        *divisor = MEGABYTE;
        return STR_UNIT_MB;
    }

    *divisor = KILOBYTE;
    return STR_UNIT_KB;
}

/**
 * @brief Writes a number of units, with one decimal below 10.
 * @param buffer Buffer receiving the number.
 * @param length Size of the buffer.
 * @param value Number of units.
 */
static void format_amount(char *buffer, size_t length, double value) {
    if (value < DECIMAL_LIMIT) format_decimal(buffer, length, value);
    else snprintf(buffer, length, "%.0f", value);
}

void format_size(char *buffer, size_t length, uint64_t bytes) {
    double divisor = 1.0;
    StringId unit = pick_unit(bytes, &divisor);

    char number[NUMBER_LENGTH];
    format_amount(number, sizeof(number), bytes / divisor);
    snprintf(buffer, length, "%s %s", number, i18n_get(unit));
}

void format_size_ratio(char *buffer, size_t length, uint64_t used, uint64_t total) {
    double divisor = 1.0;
    StringId unit = pick_unit(total, &divisor);

    char used_number[NUMBER_LENGTH];
    char total_number[NUMBER_LENGTH];
    format_amount(used_number, sizeof(used_number), used / divisor);
    format_amount(total_number, sizeof(total_number), total / divisor);
    snprintf(buffer, length, "%s / %s %s", used_number, total_number, i18n_get(unit));
}
