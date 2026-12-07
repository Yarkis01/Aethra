#include "shared/aes128_ctr.h"

#include <string.h>

/** Rounds of AES-128, each with its own key, plus the first key. */
#define ROUND_COUNT 10
#define ROUND_KEYS_SIZE ((ROUND_COUNT + 1) * AES_BLOCK_SIZE)

/**
 * @brief State of a cipher computed in C, kept in the room of an Aes128Ctr.
 */
typedef struct {
    uint8_t round_keys[ROUND_KEYS_SIZE];
    uint8_t counter[AES_BLOCK_SIZE];
    /** Key stream of the current counter. */
    uint8_t stream[AES_BLOCK_SIZE];
    /** Bytes of the key stream already used, AES_BLOCK_SIZE when a new one is needed. */
    size_t stream_used;
} SoftwareCipher;

_Static_assert(sizeof(SoftwareCipher) <= sizeof(Aes128Ctr), "Aes128Ctr is too small for the cipher in C");

// Substitution box of AES (FIPS 197)
static const uint8_t SBOX[256] = {
    0x63, 0x7C, 0x77, 0x7B, 0xF2, 0x6B, 0x6F, 0xC5, 0x30, 0x01, 0x67, 0x2B, 0xFE, 0xD7, 0xAB, 0x76,
    0xCA, 0x82, 0xC9, 0x7D, 0xFA, 0x59, 0x47, 0xF0, 0xAD, 0xD4, 0xA2, 0xAF, 0x9C, 0xA4, 0x72, 0xC0,
    0xB7, 0xFD, 0x93, 0x26, 0x36, 0x3F, 0xF7, 0xCC, 0x34, 0xA5, 0xE5, 0xF1, 0x71, 0xD8, 0x31, 0x15,
    0x04, 0xC7, 0x23, 0xC3, 0x18, 0x96, 0x05, 0x9A, 0x07, 0x12, 0x80, 0xE2, 0xEB, 0x27, 0xB2, 0x75,
    0x09, 0x83, 0x2C, 0x1A, 0x1B, 0x6E, 0x5A, 0xA0, 0x52, 0x3B, 0xD6, 0xB3, 0x29, 0xE3, 0x2F, 0x84,
    0x53, 0xD1, 0x00, 0xED, 0x20, 0xFC, 0xB1, 0x5B, 0x6A, 0xCB, 0xBE, 0x39, 0x4A, 0x4C, 0x58, 0xCF,
    0xD0, 0xEF, 0xAA, 0xFB, 0x43, 0x4D, 0x33, 0x85, 0x45, 0xF9, 0x02, 0x7F, 0x50, 0x3C, 0x9F, 0xA8,
    0x51, 0xA3, 0x40, 0x8F, 0x92, 0x9D, 0x38, 0xF5, 0xBC, 0xB6, 0xDA, 0x21, 0x10, 0xFF, 0xF3, 0xD2,
    0xCD, 0x0C, 0x13, 0xEC, 0x5F, 0x97, 0x44, 0x17, 0xC4, 0xA7, 0x7E, 0x3D, 0x64, 0x5D, 0x19, 0x73,
    0x60, 0x81, 0x4F, 0xDC, 0x22, 0x2A, 0x90, 0x88, 0x46, 0xEE, 0xB8, 0x14, 0xDE, 0x5E, 0x0B, 0xDB,
    0xE0, 0x32, 0x3A, 0x0A, 0x49, 0x06, 0x24, 0x5C, 0xC2, 0xD3, 0xAC, 0x62, 0x91, 0x95, 0xE4, 0x79,
    0xE7, 0xC8, 0x37, 0x6D, 0x8D, 0xD5, 0x4E, 0xA9, 0x6C, 0x56, 0xF4, 0xEA, 0x65, 0x7A, 0xAE, 0x08,
    0xBA, 0x78, 0x25, 0x2E, 0x1C, 0xA6, 0xB4, 0xC6, 0xE8, 0xDD, 0x74, 0x1F, 0x4B, 0xBD, 0x8B, 0x8A,
    0x70, 0x3E, 0xB5, 0x66, 0x48, 0x03, 0xF6, 0x0E, 0x61, 0x35, 0x57, 0xB9, 0x86, 0xC1, 0x1D, 0x9E,
    0xE1, 0xF8, 0x98, 0x11, 0x69, 0xD9, 0x8E, 0x94, 0x9B, 0x1E, 0x87, 0xE9, 0xCE, 0x55, 0x28, 0xDF,
    0x8C, 0xA1, 0x89, 0x0D, 0xBF, 0xE6, 0x42, 0x68, 0x41, 0x99, 0x2D, 0x0F, 0xB0, 0x54, 0xBB, 0x16,
};

// Round constants of the key expansion
static const uint8_t ROUND_CONSTANTS[ROUND_COUNT] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x1B, 0x36 };

/**
 * @brief Multiplies a byte by 2 in the field of AES.
 * @param value Byte.
 * @return The product.
 */
static uint8_t multiply_by_two(uint8_t value) {
    return (uint8_t)((value << 1) ^ ((value & 0x80) != 0 ? 0x1B : 0x00));
}

/**
 * @brief Derives the key of each round from the key.
 * @param key Key of AES128_KEY_SIZE bytes.
 * @param round_keys Buffer of ROUND_KEYS_SIZE bytes.
 */
static void expand_key(const uint8_t *key, uint8_t *round_keys) {
    memcpy(round_keys, key, AES128_KEY_SIZE);
    for (int index = AES128_KEY_SIZE; index < ROUND_KEYS_SIZE; index += 4) {
        uint8_t word[4];
        memcpy(word, round_keys + index - 4, sizeof(word));
        // Each key starts with the last word of the previous one, rotated, substituted and mixed with a constant
        if (index % AES128_KEY_SIZE == 0) {
            uint8_t first = word[0];
            word[0] = (uint8_t)(SBOX[word[1]] ^ ROUND_CONSTANTS[index / AES128_KEY_SIZE - 1]);
            word[1] = SBOX[word[2]];
            word[2] = SBOX[word[3]];
            word[3] = SBOX[first];
        }

        for (int byte = 0; byte < 4; byte++) round_keys[index + byte] = round_keys[index - AES128_KEY_SIZE + byte] ^ word[byte];
    }
}

/**
 * @brief Mixes each column of the state.
 * @param state State of AES_BLOCK_SIZE bytes, column after column.
 */
static void mix_columns(uint8_t *state) {
    for (int column = 0; column < 4; column++) {
        uint8_t *bytes = state + column * 4;
        uint8_t all = bytes[0] ^ bytes[1] ^ bytes[2] ^ bytes[3];
        uint8_t first = bytes[0];
        bytes[0] ^= all ^ multiply_by_two(bytes[0] ^ bytes[1]);
        bytes[1] ^= all ^ multiply_by_two(bytes[1] ^ bytes[2]);
        bytes[2] ^= all ^ multiply_by_two(bytes[2] ^ bytes[3]);
        bytes[3] ^= all ^ multiply_by_two(bytes[3] ^ first);
    }
}

/**
 * @brief Substitutes each byte of the state, then shifts its rows.
 * @param state State of AES_BLOCK_SIZE bytes, column after column.
 */
static void substitute_and_shift(uint8_t *state) {
    uint8_t substituted[AES_BLOCK_SIZE];
    for (int index = 0; index < AES_BLOCK_SIZE; index++) substituted[index] = SBOX[state[index]];

    // Row r moves r columns to the left
    for (int column = 0; column < 4; column++) {
        for (int row = 0; row < 4; row++) state[column * 4 + row] = substituted[((column + row) % 4) * 4 + row];
    }
}

/**
 * @brief Encrypts one block.
 * @param round_keys Keys of the rounds.
 * @param input Block of AES_BLOCK_SIZE bytes.
 * @param output Buffer of AES_BLOCK_SIZE bytes, which may be the input.
 */
static void encrypt_block(const uint8_t *round_keys, const uint8_t *input, uint8_t *output) {
    uint8_t state[AES_BLOCK_SIZE];
    for (int index = 0; index < AES_BLOCK_SIZE; index++) state[index] = input[index] ^ round_keys[index];

    for (int round = 1; round <= ROUND_COUNT; round++) {
        substitute_and_shift(state);
        // The last round mixes no columns
        if (round < ROUND_COUNT) mix_columns(state);
        for (int index = 0; index < AES_BLOCK_SIZE; index++) state[index] ^= round_keys[round * AES_BLOCK_SIZE + index];
    }

    memcpy(output, state, AES_BLOCK_SIZE);
}

/**
 * @brief Adds one to a counter, big endian.
 * @param counter Counter of AES_BLOCK_SIZE bytes.
 */
static void increment_counter(uint8_t *counter) {
    for (int index = AES_BLOCK_SIZE - 1; index >= 0; index--) {
        if (++counter[index] != 0) break;
    }
}

void aes128_ctr_init(Aes128Ctr *cipher, const uint8_t *key, const uint8_t *counter) {
    SoftwareCipher *state = (SoftwareCipher *)cipher;
    expand_key(key, state->round_keys);
    memcpy(state->counter, counter, AES_BLOCK_SIZE);
    state->stream_used = AES_BLOCK_SIZE;
}

void aes128_ctr_crypt(Aes128Ctr *cipher, uint8_t *data, size_t size) {
    SoftwareCipher *state = (SoftwareCipher *)cipher;
    for (size_t index = 0; index < size; index++) {
        if (state->stream_used == AES_BLOCK_SIZE) {
            encrypt_block(state->round_keys, state->counter, state->stream);
            increment_counter(state->counter);
            state->stream_used = 0;
        }

        data[index] ^= state->stream[state->stream_used++];
    }
}
