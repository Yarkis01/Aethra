#include "shared/sha256.h"

#include <string.h>

/**
 * @brief State of a hash computed in C, kept in the room of a Sha256Hasher.
 */
typedef struct {
    uint32_t state[8];
    uint64_t length;
    uint8_t block[SHA256_BLOCK_BYTES];
    size_t block_length;
} SoftwareHasher;

_Static_assert(sizeof(SoftwareHasher) <= sizeof(Sha256Hasher), "Sha256Hasher is too small for the hash in C");

// Fractional parts of the cube roots of the first 64 primes (FIPS 180-4)
static const uint32_t ROUND_CONSTANTS[64] = {
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

// Fractional parts of the square roots of the first 8 primes
static const uint32_t INITIAL_STATE[8] = {
    0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A, 0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19,
};

/**
 * @brief Rotates a word to the right.
 * @param value Word to rotate.
 * @param count Number of bits, between 1 and 31.
 * @return The rotated word.
 */
static uint32_t rotate_right(uint32_t value, int count) {
    return (value >> count) | (value << (32 - count));
}

/**
 * @brief Reads a big-endian word.
 * @param bytes First of the 4 bytes.
 * @return The word.
 */
static uint32_t read_big_endian(const uint8_t *bytes) {
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) | ((uint32_t)bytes[2] << 8) | bytes[3];
}

/**
 * @brief Mixes one 64-byte block into the state.
 * @param state State of the hash.
 * @param block Block to process.
 */
static void process_block(uint32_t *state, const uint8_t *block) {
    uint32_t words[64];
    for (int index = 0; index < 16; index++) words[index] = read_big_endian(block + index * 4);
    for (int index = 16; index < 64; index++) {
        uint32_t sigma0 = rotate_right(words[index - 15], 7) ^ rotate_right(words[index - 15], 18) ^ (words[index - 15] >> 3);
        uint32_t sigma1 = rotate_right(words[index - 2], 17) ^ rotate_right(words[index - 2], 19) ^ (words[index - 2] >> 10);
        words[index] = words[index - 16] + sigma0 + words[index - 7] + sigma1;
    }

    uint32_t a = state[0], b = state[1], c = state[2], d = state[3];
    uint32_t e = state[4], f = state[5], g = state[6], h = state[7];
    for (int index = 0; index < 64; index++) {
        uint32_t sum1 = rotate_right(e, 6) ^ rotate_right(e, 11) ^ rotate_right(e, 25);
        uint32_t choice = (e & f) ^ (~e & g);
        uint32_t temporary1 = h + sum1 + choice + ROUND_CONSTANTS[index] + words[index];
        uint32_t sum0 = rotate_right(a, 2) ^ rotate_right(a, 13) ^ rotate_right(a, 22);
        uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        uint32_t temporary2 = sum0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + temporary1;
        d = c;
        c = b;
        b = a;
        a = temporary1 + temporary2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
}

void sha256_init(Sha256Hasher *context) {
    SoftwareHasher *hasher = (SoftwareHasher *)context;
    memcpy(hasher->state, INITIAL_STATE, sizeof(INITIAL_STATE));
    hasher->length = 0;
    hasher->block_length = 0;
}

void sha256_update(Sha256Hasher *context, const void *data, size_t size) {
    SoftwareHasher *hasher = (SoftwareHasher *)context;
    const uint8_t *bytes = data;
    hasher->length += size;

    while (size > 0) {
        size_t count = SHA256_BLOCK_BYTES - hasher->block_length;
        if (count > size) count = size;

        memcpy(hasher->block + hasher->block_length, bytes, count);
        hasher->block_length += count;
        bytes += count;
        size -= count;

        if (hasher->block_length == SHA256_BLOCK_BYTES) {
            process_block(hasher->state, hasher->block);
            hasher->block_length = 0;
        }
    }
}

void sha256_final(Sha256Hasher *context, uint8_t *hash) {
    SoftwareHasher *hasher = (SoftwareHasher *)context;
    uint64_t bit_length = hasher->length * 8;

    // A 1 bit, zeros up to 8 bytes before the end of a block, then the length in bits
    uint8_t padding[SHA256_BLOCK_BYTES] = { 0x80 };
    size_t padding_length = hasher->block_length < 56 ? 56 - hasher->block_length : 120 - hasher->block_length;
    sha256_update(context, padding, padding_length);

    uint8_t length_bytes[8];
    for (int index = 0; index < 8; index++) length_bytes[index] = (uint8_t)(bit_length >> (56 - index * 8));
    sha256_update(context, length_bytes, sizeof(length_bytes));

    for (int index = 0; index < 8; index++) {
        hash[index * 4] = (uint8_t)(hasher->state[index] >> 24);
        hash[index * 4 + 1] = (uint8_t)(hasher->state[index] >> 16);
        hash[index * 4 + 2] = (uint8_t)(hasher->state[index] >> 8);
        hash[index * 4 + 3] = (uint8_t)hasher->state[index];
    }
}

void sha256_calculate(const void *data, size_t size, uint8_t *hash) {
    Sha256Hasher context;
    sha256_init(&context);
    sha256_update(&context, data, size);
    sha256_final(&context, hash);
}
