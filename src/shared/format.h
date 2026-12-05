#ifndef AETHRA_SHARED_FORMAT_H
#define AETHRA_SHARED_FORMAT_H

#include <stddef.h>
#include <stdint.h>

/**
 * @brief Writes a size in the largest fitting unit, with the decimal separator of the current language.
 *
 * Sizes below 10 units keep one decimal ("2,1 Go"), larger ones are rounded ("412 Go").
 *
 * @param buffer Buffer receiving the text.
 * @param length Size of the buffer.
 * @param bytes Size to write, in bytes.
 */
void format_size(char *buffer, size_t length, uint64_t bytes);

/**
 * @brief Writes a used size over a total size, both in the unit of the total ("412 / 512 Go").
 * @param buffer Buffer receiving the text.
 * @param length Size of the buffer.
 * @param used Used size, in bytes.
 * @param total Total size, in bytes.
 */
void format_size_ratio(char *buffer, size_t length, uint64_t used, uint64_t total);

/**
 * @brief Writes a number with one decimal, using the decimal separator of the current language.
 * @param buffer Buffer receiving the text.
 * @param length Size of the buffer.
 * @param value Number to write.
 */
void format_decimal(char *buffer, size_t length, double value);

#endif
