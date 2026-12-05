#include "shared/sha256.h"

#include <stdio.h>
#include <string.h>

#include "test.h"

/**
 * @brief Writes a hash as lowercase hexadecimal.
 * @param hash Hash of SHA256_SIZE bytes.
 * @param text Buffer of SHA256_SIZE * 2 + 1 characters.
 */
static void format_hash(const uint8_t *hash, char *text) {
    for (int index = 0; index < SHA256_SIZE; index++) sprintf(text + index * 2, "%02x", hash[index]);
}

/**
 * @brief Checks the hash of a text against its known value.
 * @param data Text to hash.
 * @param expected Expected hash, in hexadecimal.
 */
static void check_hash(const char *data, const char *expected) {
    uint8_t hash[SHA256_SIZE];
    char text[SHA256_SIZE * 2 + 1];
    sha256_calculate(data, strlen(data), hash);
    format_hash(hash, text);
    CHECK_STR_EQ(text, expected);
}

/**
 * @brief Checks the test vectors of FIPS 180-2.
 */
static void test_known_vectors(void) {
    check_hash("", "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    check_hash("abc", "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    check_hash(
        "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"
    );
}

/**
 * @brief Checks that a hash fed in several parts matches the hash in one call, across block boundaries.
 */
static void test_parts_match_one_call(void) {
    uint8_t data[1000];
    for (int index = 0; index < (int)sizeof(data); index++) data[index] = (uint8_t)(index * 7);

    uint8_t whole[SHA256_SIZE];
    sha256_calculate(data, sizeof(data), whole);

    Sha256Context context;
    sha256_init(&context);
    sha256_update(&context, data, 1);
    sha256_update(&context, data + 1, 63);
    sha256_update(&context, data + 64, 500);
    sha256_update(&context, data + 564, sizeof(data) - 564);
    uint8_t parts[SHA256_SIZE];
    sha256_final(&context, parts);

    CHECK(memcmp(whole, parts, SHA256_SIZE) == 0);
}

int main(void) {
    test_known_vectors();
    test_parts_match_one_call();
    return TEST_RESULT();
}
