#include "features/install/ncz_reader.h"

#include <stdlib.h>
#include <string.h>

#include <zstd.h>

#include "shared/aes128_ctr.h"
#include "test.h"

// A made-up NCA: no game data, only bytes drawn by the test

/** Blocks of 1 MB, as nsz cuts them: a block fills the output of the reader exactly, which once broke it. */
#define BLOCK_EXPONENT 20
#define BLOCK_SIZE (1 << BLOCK_EXPONENT)
/** Size of the made-up NCA: its header, then three whole blocks and a last short one. */
#define NCA_SIZE (NCZ_HEADER_SIZE + 3 * BLOCK_SIZE + 0x6000)
/** Sections: one left in clear, then two encrypted, like the sections of a real NCA. */
#define SECTION_COUNT 3
#define CRYPTO_NONE 1
#define CRYPTO_CTR 3
#define SECTION_ENTRY_SIZE 0x40

/**
 * @brief Section of the made-up NCA.
 */
typedef struct {
    uint64_t offset;
    uint64_t size;
    uint64_t crypto_type;
    uint8_t key[AES128_KEY_SIZE];
    uint8_t counter[AES_BLOCK_SIZE];
} TestSection;

static TestSection s_sections[SECTION_COUNT];

/** NCA rebuilt by the reader. */
static uint8_t *s_rebuilt;
static size_t s_rebuilt_size;

/**
 * @brief Collects the NCA the reader rebuilds.
 * @param context Unused.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return true, or false past the size of the made-up NCA.
 */
static bool collect(void *context, const uint8_t *data, size_t size) {
    (void)context;
    if (s_rebuilt_size + size > NCA_SIZE) return false;

    memcpy(s_rebuilt + s_rebuilt_size, data, size);
    s_rebuilt_size += size;
    return true;
}

/**
 * @brief Writes a little endian number.
 * @param out Buffer.
 * @param value Number.
 * @param size Number of bytes.
 */
static void write_little_endian(uint8_t *out, uint64_t value, int size) {
    for (int index = 0; index < size; index++) out[index] = (uint8_t)(value >> (index * 8));
}

/**
 * @brief Draws the clear content of the made-up NCA: text that compresses well, and noise that does not, so that
 * the block mode keeps some blocks as they are.
 * @param plain Buffer of NCA_SIZE bytes.
 */
static void draw_plain(uint8_t *plain) {
    static const char TEXT[] = "Yet another homebrew menu, minus the menus. ";
    uint32_t noise = 12345;
    for (size_t index = 0; index < NCA_SIZE; index++) {
        noise = noise * 1103515245u + 12345u;
        // The second block is noise: it does not shrink, so the block mode keeps it as it is
        bool is_noise = index >= NCZ_HEADER_SIZE + BLOCK_SIZE && index < NCZ_HEADER_SIZE + 2 * BLOCK_SIZE;
        plain[index] = is_noise ? (uint8_t)(noise >> 16) : (uint8_t)TEXT[index % (sizeof(TEXT) - 1)];
    }
}

/**
 * @brief Sets the sections up and encrypts the made-up NCA, each encrypted section from its start in one go.
 * @param plain Clear content.
 * @param nca Buffer of NCA_SIZE bytes receiving the NCA.
 */
static void encrypt_nca(const uint8_t *plain, uint8_t *nca) {
    const uint64_t bounds[SECTION_COUNT + 1] = { NCZ_HEADER_SIZE, NCZ_HEADER_SIZE + 0x8000, NCZ_HEADER_SIZE + BLOCK_SIZE + 0x41000, NCA_SIZE };
    memcpy(nca, plain, NCA_SIZE);
    for (int index = 0; index < SECTION_COUNT; index++) {
        TestSection *section = &s_sections[index];
        section->offset = bounds[index];
        section->size = bounds[index + 1] - bounds[index];
        section->crypto_type = index == 0 ? CRYPTO_NONE : CRYPTO_CTR;
        for (int byte = 0; byte < AES128_KEY_SIZE; byte++) section->key[byte] = (uint8_t)(index * 31 + byte);
        memset(section->counter, 0, sizeof(section->counter));
        section->counter[3] = (uint8_t)index;
        if (section->crypto_type != CRYPTO_CTR) continue;

        uint8_t counter[AES_BLOCK_SIZE];
        memcpy(counter, section->counter, AES_BLOCK_SIZE / 2);
        uint64_t block = section->offset / AES_BLOCK_SIZE;
        for (int byte = AES_BLOCK_SIZE - 1; byte >= AES_BLOCK_SIZE / 2; byte--, block >>= 8) counter[byte] = (uint8_t)block;

        Aes128Ctr cipher;
        aes128_ctr_init(&cipher, section->key, counter);
        aes128_ctr_crypt(&cipher, nca + section->offset, (size_t)section->size);
    }
}

/**
 * @brief Builds an NCZ the way nsz does: the encrypted header, the sections, then the clear body compressed.
 * @param nca Encrypted NCA.
 * @param plain Clear content.
 * @param is_blocked true for the block mode, false for one solid stream.
 * @param size Receives the size of the NCZ.
 * @return The NCZ, to release with free().
 */
static uint8_t *build_ncz(const uint8_t *nca, const uint8_t *plain, bool is_blocked, size_t *size) {
    size_t body_size = NCA_SIZE - NCZ_HEADER_SIZE;
    size_t block_count = (body_size + BLOCK_SIZE - 1) / BLOCK_SIZE;
    size_t capacity = NCZ_HEADER_SIZE + 16 + SECTION_COUNT * SECTION_ENTRY_SIZE + 24 + block_count * 4 + ZSTD_compressBound(body_size) + block_count * 64;
    uint8_t *ncz = calloc(1, capacity);
    size_t used = 0;

    memcpy(ncz, nca, NCZ_HEADER_SIZE);
    used = NCZ_HEADER_SIZE;
    memcpy(ncz + used, "NCZSECTN", 8);
    write_little_endian(ncz + used + 8, SECTION_COUNT, 8);
    used += 16;
    for (int index = 0; index < SECTION_COUNT; index++) {
        const TestSection *section = &s_sections[index];
        write_little_endian(ncz + used, section->offset, 8);
        write_little_endian(ncz + used + 8, section->size, 8);
        write_little_endian(ncz + used + 16, section->crypto_type, 8);
        memcpy(ncz + used + 32, section->key, AES128_KEY_SIZE);
        memcpy(ncz + used + 48, section->counter, AES_BLOCK_SIZE);
        used += SECTION_ENTRY_SIZE;
    }

    const uint8_t *body = plain + NCZ_HEADER_SIZE;
    if (!is_blocked) {
        used += ZSTD_compress(ncz + used, capacity - used, body, body_size, 3);
        *size = used;
        return ncz;
    }

    memcpy(ncz + used, "NCZBLOCK", 8);
    ncz[used + 8] = 2;
    ncz[used + 9] = 1;
    ncz[used + 11] = BLOCK_EXPONENT;
    write_little_endian(ncz + used + 12, block_count, 4);
    write_little_endian(ncz + used + 16, body_size, 8);
    used += 24;
    uint8_t *sizes = ncz + used;
    used += block_count * 4;
    for (size_t index = 0; index < block_count; index++) {
        size_t block_size = body_size - index * BLOCK_SIZE < BLOCK_SIZE ? body_size - index * BLOCK_SIZE : BLOCK_SIZE;
        const uint8_t *block = body + index * BLOCK_SIZE;
        size_t compressed = ZSTD_compress(ncz + used, capacity - used, block, block_size, 3);
        // Like nsz, a block that does not shrink is kept as it is
        if (compressed >= block_size) {
            memcpy(ncz + used, block, block_size);
            compressed = block_size;
        }

        write_little_endian(sizes + index * 4, compressed, 4);
        used += compressed;
    }

    *size = used;
    return ncz;
}

/**
 * @brief Feeds an NCZ to a new reader by uneven parts.
 * @param ncz NCZ.
 * @param size Size of the NCZ.
 * @param is_complete Receives whether the whole NCA was rebuilt.
 * @return false when the reader refused it.
 */
static bool read_ncz(const uint8_t *ncz, size_t size, bool *is_complete) {
    static const size_t PARTS[] = { 1, 7, 4093, 16, 65536, 333, 100000 };
    s_rebuilt_size = 0;
    NczReader *reader = ncz_reader_create(collect, NULL);
    if (reader == NULL) return false;

    bool is_read = true;
    size_t done = 0;
    for (int index = 0; done < size && is_read; index++) {
        size_t part = PARTS[index % (sizeof(PARTS) / sizeof(PARTS[0]))];
        if (part > size - done) part = size - done;
        is_read = ncz_reader_feed(reader, ncz + done, part);
        done += part;
    }

    *is_complete = ncz_reader_is_complete(reader);
    if (is_read) CHECK_INT_EQ(ncz_reader_get_size(reader), NCA_SIZE);
    ncz_reader_free(reader);
    return is_read;
}

/**
 * @brief Checks that an NCZ gives back the exact NCA, whole or damaged.
 * @param nca Encrypted NCA expected.
 * @param plain Clear content.
 * @param is_blocked Mode of the NCZ.
 */
static void check_mode(const uint8_t *nca, const uint8_t *plain, bool is_blocked) {
    size_t size = 0;
    uint8_t *ncz = build_ncz(nca, plain, is_blocked, &size);
    bool is_complete = false;
    CHECK(read_ncz(ncz, size, &is_complete));
    CHECK(is_complete);
    CHECK_INT_EQ(s_rebuilt_size, NCA_SIZE);
    CHECK(memcmp(s_rebuilt, nca, NCA_SIZE) == 0);

    // A cut NCZ is never complete
    read_ncz(ncz, size - 100, &is_complete);
    CHECK(!is_complete);

    // A wrong section table is refused before anything is written
    memcpy(ncz + NCZ_HEADER_SIZE, "NCZWRONG", 8);
    CHECK(!read_ncz(ncz, size, &is_complete));
    CHECK_INT_EQ(s_rebuilt_size, 0);
    free(ncz);
}

int main(void) {
    uint8_t *plain = malloc(NCA_SIZE);
    uint8_t *nca = malloc(NCA_SIZE);
    s_rebuilt = malloc(NCA_SIZE);
    if (plain == NULL || nca == NULL || s_rebuilt == NULL) return 1;

    draw_plain(plain);
    encrypt_nca(plain, nca);
    check_mode(nca, plain, false);
    check_mode(nca, plain, true);

    free(plain);
    free(nca);
    free(s_rebuilt);
    return TEST_RESULT();
}
