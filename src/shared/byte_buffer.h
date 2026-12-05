#ifndef AETHRA_SHARED_BYTE_BUFFER_H
#define AETHRA_SHARED_BYTE_BUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief Block of bytes that grows as data is added, used to build binary files in memory.
 *
 * A failed allocation marks the buffer as failed: later writes do nothing, and the caller checks it once at the end.
 */
typedef struct {
    uint8_t *data;
    size_t size;
    size_t capacity;
    bool is_failed;
} ByteBuffer;

/**
 * @brief Starts an empty buffer.
 * @param buffer Buffer to initialize; must be freed with byte_buffer_free().
 */
void byte_buffer_init(ByteBuffer *buffer);

/**
 * @brief Releases the bytes of a buffer and empties it. Safe on an empty buffer.
 * @param buffer Buffer to release.
 */
void byte_buffer_free(ByteBuffer *buffer);

/**
 * @brief Adds bytes at the end.
 * @param buffer Buffer to write to.
 * @param data Bytes to add.
 * @param size Number of bytes.
 */
void byte_buffer_append(ByteBuffer *buffer, const void *data, size_t size);

/**
 * @brief Adds zeros at the end.
 * @param buffer Buffer to write to.
 * @param count Number of zeros.
 */
void byte_buffer_append_zeros(ByteBuffer *buffer, size_t count);

/**
 * @brief Adds zeros until the size is a multiple of the alignment.
 * @param buffer Buffer to write to.
 * @param alignment Alignment, a power of two.
 */
void byte_buffer_align(ByteBuffer *buffer, size_t alignment);

/**
 * @brief Adds a 16-bit little-endian number at the end.
 * @param buffer Buffer to write to.
 * @param value Number to add.
 */
void byte_buffer_append_u16(ByteBuffer *buffer, uint16_t value);

/**
 * @brief Adds a 32-bit little-endian number at the end.
 * @param buffer Buffer to write to.
 * @param value Number to add.
 */
void byte_buffer_append_u32(ByteBuffer *buffer, uint32_t value);

/**
 * @brief Adds a 64-bit little-endian number at the end.
 * @param buffer Buffer to write to.
 * @param value Number to add.
 */
void byte_buffer_append_u64(ByteBuffer *buffer, uint64_t value);

/**
 * @brief Rounds a size up to a multiple of an alignment.
 * @param size Size to round.
 * @param alignment Alignment, a power of two.
 * @return The rounded size.
 */
size_t byte_align(size_t size, size_t alignment);

/**
 * @brief Writes a 16-bit little-endian number into bytes.
 * @param bytes Where to write the 2 bytes.
 * @param value Number to write.
 */
void byte_write_u16(uint8_t *bytes, uint16_t value);

/**
 * @brief Writes a 32-bit little-endian number into bytes.
 * @param bytes Where to write the 4 bytes.
 * @param value Number to write.
 */
void byte_write_u32(uint8_t *bytes, uint32_t value);

/**
 * @brief Writes a 64-bit little-endian number into bytes.
 * @param bytes Where to write the 8 bytes.
 * @param value Number to write.
 */
void byte_write_u64(uint8_t *bytes, uint64_t value);

/**
 * @brief Reads a 32-bit little-endian number.
 * @param bytes The 4 bytes.
 * @return The number.
 */
uint32_t byte_read_u32(const uint8_t *bytes);

/**
 * @brief Reads a 64-bit little-endian number.
 * @param bytes The 8 bytes.
 * @return The number.
 */
uint64_t byte_read_u64(const uint8_t *bytes);

#endif
