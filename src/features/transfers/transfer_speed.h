#ifndef AETHRA_FEATURES_TRANSFERS_TRANSFER_SPEED_H
#define AETHRA_FEATURES_TRANSFERS_TRANSFER_SPEED_H

#include <stddef.h>
#include <stdint.h>

/** Speed below which nothing is moving anymore, in bytes per second: no speed is shown then. */
#define TRANSFER_SPEED_FLOOR 1024.0

/**
 * @brief Measures a speed from two readings of the bytes copied, smoothed with the previous one. It falls to 0 once
 * nothing moves. Shared by the FTP and MTP pages.
 * @param speed Speed, in bytes per second, updated.
 * @param previous Bytes at the previous reading.
 * @param current Bytes now.
 * @param seconds Time between the two readings.
 */
void transfer_speed_update(double *speed, uint64_t previous, uint64_t current, double seconds);

/**
 * @brief Writes an amount followed by a speed, such as "8,1 Go, 31,5 Mo/s", or the amount alone when nothing moves.
 * @param amount Amount, already written.
 * @param speed Speed, in bytes per second.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
void transfer_speed_format(const char *amount, double speed, char *out, size_t length);

#endif
