#include "shared/aes128_ctr.h"

#include <stdio.h>
#include <string.h>

#include "test.h"

/**
 * @brief Reads hexadecimal digits into bytes.
 * @param text Digits, two per byte.
 * @param bytes Buffer receiving strlen(text) / 2 bytes.
 */
static void parse_hex(const char *text, uint8_t *bytes) {
    for (size_t index = 0; text[index * 2] != '\0'; index++) {
        unsigned int value = 0;
        sscanf(text + index * 2, "%2x", &value);
        bytes[index] = (uint8_t)value;
    }
}

/**
 * @brief Checks the block cipher with the example of FIPS 197: in CTR mode, a zero block encrypted with the
 * plaintext as counter gives the ciphertext of that plaintext.
 */
static void test_block_vector(void) {
    uint8_t key[AES128_KEY_SIZE];
    uint8_t plaintext[AES_BLOCK_SIZE];
    uint8_t expected[AES_BLOCK_SIZE];
    parse_hex("000102030405060708090a0b0c0d0e0f", key);
    parse_hex("00112233445566778899aabbccddeeff", plaintext);
    parse_hex("69c4e0d86a7b0430d8cdb78070b4c55a", expected);

    Aes128Ctr cipher;
    uint8_t block[AES_BLOCK_SIZE] = { 0 };
    aes128_ctr_init(&cipher, key, plaintext);
    aes128_ctr_crypt(&cipher, block, sizeof(block));
    CHECK(memcmp(block, expected, sizeof(block)) == 0);
}

/**
 * @brief Checks the CTR mode with the example of NIST SP 800-38A (F.5.1), in one call and in uneven parts.
 */
static void test_ctr_vector(void) {
    uint8_t key[AES128_KEY_SIZE];
    uint8_t counter[AES_BLOCK_SIZE];
    uint8_t plaintext[64];
    uint8_t expected[64];
    parse_hex("2b7e151628aed2a6abf7158809cf4f3c", key);
    parse_hex("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", counter);
    parse_hex(
        "6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e51"
        "30c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710",
        plaintext
    );
    parse_hex(
        "874d6191b620e3261bef6864990db6ce9806f66b7970fdff8617187bb9fffdff"
        "5ae4df3edbd5d35e5b4f09020db03eab1e031dda2fbe03d1792170a0f3009cee",
        expected
    );

    Aes128Ctr cipher;
    uint8_t data[64];
    memcpy(data, plaintext, sizeof(data));
    aes128_ctr_init(&cipher, key, counter);
    aes128_ctr_crypt(&cipher, data, sizeof(data));
    CHECK(memcmp(data, expected, sizeof(data)) == 0);

    // The stream goes on across calls that split the blocks anywhere, the counter included
    static const size_t PARTS[] = { 1, 15, 3, 29, 16 };
    memcpy(data, plaintext, sizeof(data));
    aes128_ctr_init(&cipher, key, counter);
    size_t done = 0;
    for (size_t index = 0; index < sizeof(PARTS) / sizeof(PARTS[0]); index++) {
        aes128_ctr_crypt(&cipher, data + done, PARTS[index]);
        done += PARTS[index];
    }

    CHECK_INT_EQ(done, sizeof(data));
    CHECK(memcmp(data, expected, sizeof(data)) == 0);
}

int main(void) {
    test_block_vector();
    test_ctr_vector();
    return TEST_RESULT();
}
