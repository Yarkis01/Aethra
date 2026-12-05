#include "shared/byte_buffer.h"

#include <stdlib.h>
#include <string.h>

#define MINIMUM_CAPACITY 256

void byte_buffer_init(ByteBuffer *buffer) {
    *buffer = (ByteBuffer){ 0 };
}

void byte_buffer_free(ByteBuffer *buffer) {
    free(buffer->data);
    byte_buffer_init(buffer);
}

/**
 * @brief Makes room for more bytes, doubling the capacity as needed.
 * @param buffer Buffer to grow.
 * @param count Number of bytes about to be added.
 * @return true if there is room, false if the buffer failed.
 */
static bool reserve(ByteBuffer *buffer, size_t count) {
    if (buffer->is_failed) return false;
    if (buffer->size + count <= buffer->capacity) return true;

    size_t capacity = buffer->capacity < MINIMUM_CAPACITY ? MINIMUM_CAPACITY : buffer->capacity;
    while (capacity < buffer->size + count) capacity *= 2;

    uint8_t *data = realloc(buffer->data, capacity);
    if (data == NULL) {
        buffer->is_failed = true;
        return false;
    }

    buffer->data = data;
    buffer->capacity = capacity;
    return true;
}

void byte_buffer_append(ByteBuffer *buffer, const void *data, size_t size) {
    if (size == 0 || !reserve(buffer, size)) return;

    memcpy(buffer->data + buffer->size, data, size);
    buffer->size += size;
}

void byte_buffer_append_zeros(ByteBuffer *buffer, size_t count) {
    if (count == 0 || !reserve(buffer, count)) return;

    memset(buffer->data + buffer->size, 0, count);
    buffer->size += count;
}

void byte_buffer_align(ByteBuffer *buffer, size_t alignment) {
    byte_buffer_append_zeros(buffer, byte_align(buffer->size, alignment) - buffer->size);
}

void byte_buffer_append_u16(ByteBuffer *buffer, uint16_t value) {
    uint8_t bytes[2];
    byte_write_u16(bytes, value);
    byte_buffer_append(buffer, bytes, sizeof(bytes));
}

void byte_buffer_append_u32(ByteBuffer *buffer, uint32_t value) {
    uint8_t bytes[4];
    byte_write_u32(bytes, value);
    byte_buffer_append(buffer, bytes, sizeof(bytes));
}

void byte_buffer_append_u64(ByteBuffer *buffer, uint64_t value) {
    uint8_t bytes[8];
    byte_write_u64(bytes, value);
    byte_buffer_append(buffer, bytes, sizeof(bytes));
}

size_t byte_align(size_t size, size_t alignment) {
    return (size + alignment - 1) & ~(alignment - 1);
}

void byte_write_u16(uint8_t *bytes, uint16_t value) {
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
}

void byte_write_u32(uint8_t *bytes, uint32_t value) {
    for (int index = 0; index < 4; index++) bytes[index] = (uint8_t)(value >> (index * 8));
}

void byte_write_u64(uint8_t *bytes, uint64_t value) {
    for (int index = 0; index < 8; index++) bytes[index] = (uint8_t)(value >> (index * 8));
}

uint32_t byte_read_u32(const uint8_t *bytes) {
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) | ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

uint64_t byte_read_u64(const uint8_t *bytes) {
    return (uint64_t)byte_read_u32(bytes) | ((uint64_t)byte_read_u32(bytes + 4) << 32);
}
