#include <stdlib.h>
#include <string.h>

#include "features/forwarder/forwarder_builder.h"
#include "features/forwarder/nca.h"
#include "features/forwarder/pfs0.h"
#include "features/forwarder/romfs.h"
#include "features/forwarder/title_files.h"
#include "shared/sha256.h"
#include "test.h"

/*
 * The readers below follow the formats as documented, independently of the builders,
 * so that a mistake in a builder shows up as a file these readers cannot read.
 */

#define NRO_PATH "sdmc:/switch/aethra/aethra.nro"
/** Little-endian first 8 bytes of SHA-256(NRO_PATH), masked and prefixed. */
#define NRO_TITLE_ID 0x0502A617DA434000ull

#define IVFC_BLOCK_SIZE 0x4000
#define HEADER_XOR 0x5A

/**
 * @brief Finds a file in a PFS0.
 * @param pfs0 Bytes of the PFS0.
 * @param name Name of the file.
 * @param size Receives the size of the file.
 * @return The data of the file, NULL when it is missing.
 */
static const uint8_t *find_pfs0_file(const uint8_t *pfs0, const char *name, uint64_t *size) {
    if (memcmp(pfs0, "PFS0", 4) != 0) return NULL;

    uint32_t count = byte_read_u32(pfs0 + 4);
    uint32_t string_table_size = byte_read_u32(pfs0 + 8);
    const uint8_t *entries = pfs0 + 0x10;
    const char *strings = (const char *)(entries + count * 0x18);
    const uint8_t *data = (const uint8_t *)strings + string_table_size;
    for (uint32_t index = 0; index < count; index++) {
        const uint8_t *entry = entries + index * 0x18;
        if (strcmp(strings + byte_read_u32(entry + 0x10), name) != 0) continue;

        *size = byte_read_u64(entry + 8);
        return data + byte_read_u64(entry);
    }

    return NULL;
}

/**
 * @brief Finds a file of the root folder of a RomFS through its hash table, as the console does.
 * @param romfs Bytes of the RomFS.
 * @param name Name of the file.
 * @param size Receives the size of the file.
 * @return The data of the file, NULL when it is missing.
 */
static const uint8_t *find_romfs_file(const uint8_t *romfs, const char *name, uint64_t *size) {
    uint64_t hash_table = byte_read_u64(romfs + 0x28);
    uint32_t bucket_count = (uint32_t)(byte_read_u64(romfs + 0x30) / 4);
    uint64_t file_table = byte_read_u64(romfs + 0x38);
    uint64_t data = byte_read_u64(romfs + 0x48);

    uint32_t bucket = romfs_hash_name(0, name) % bucket_count;
    uint32_t offset = byte_read_u32(romfs + hash_table + bucket * 4);
    while (offset != ROMFS_NO_ENTRY) {
        const uint8_t *entry = romfs + file_table + offset;
        uint32_t name_length = byte_read_u32(entry + 0x1C);
        if (byte_read_u32(entry) == 0 && name_length == strlen(name) && memcmp(entry + 0x20, name, name_length) == 0) {
            *size = byte_read_u64(entry + 0x10);
            return romfs + data + byte_read_u64(entry + 0x08);
        }
        offset = byte_read_u32(entry + 0x18);
    }

    return NULL;
}

/**
 * @brief Checks the hash table of a PFS0 section and returns the PFS0.
 * @param section Start of the section.
 * @param hash_data Hash data of its file system header.
 * @return The PFS0.
 */
static const uint8_t *check_pfs0_section(const uint8_t *section, const uint8_t *hash_data) {
    uint32_t block_size = byte_read_u32(hash_data + 0x20);
    CHECK_INT_EQ(byte_read_u32(hash_data + 0x24), 2);
    uint64_t table_size = byte_read_u64(hash_data + 0x30);
    uint64_t pfs0_offset = byte_read_u64(hash_data + 0x38);
    uint64_t pfs0_size = byte_read_u64(hash_data + 0x40);

    uint8_t hash[SHA256_SIZE];
    sha256_calculate(section, table_size, hash);
    CHECK(memcmp(hash, hash_data, SHA256_SIZE) == 0);

    int bad_block_count = 0;
    for (uint64_t offset = 0; offset < pfs0_size; offset += block_size) {
        uint64_t size = pfs0_size - offset < block_size ? pfs0_size - offset : block_size;
        sha256_calculate(section + pfs0_offset + offset, size, hash);
        if (memcmp(hash, section + offset / block_size * SHA256_SIZE, SHA256_SIZE) != 0) bad_block_count++;
    }
    CHECK_INT_EQ(bad_block_count, 0);
    return section + pfs0_offset;
}

/**
 * @brief Hashes a block of an IVFC level, zero padded.
 * @param data Start of the block.
 * @param size Bytes of the level left from this block.
 * @param hash Receives the hash.
 */
static void hash_ivfc_block(const uint8_t *data, uint64_t size, uint8_t *hash) {
    static uint8_t block[IVFC_BLOCK_SIZE];
    uint64_t length = size < IVFC_BLOCK_SIZE ? size : IVFC_BLOCK_SIZE;
    memset(block, 0, sizeof(block));
    memcpy(block, data, length);
    sha256_calculate(block, IVFC_BLOCK_SIZE, hash);
}

/**
 * @brief Checks every level of the hash tree of a RomFS section and returns the RomFS.
 * @param section Start of the section.
 * @param hash_data Hash data of its file system header.
 * @return The RomFS.
 */
static const uint8_t *check_romfs_section(const uint8_t *section, const uint8_t *hash_data) {
    CHECK(memcmp(hash_data, "IVFC", 4) == 0);
    CHECK_INT_EQ(byte_read_u32(hash_data + 0x0C), 7);

    uint64_t offsets[6];
    uint64_t sizes[6];
    for (int level = 0; level < 6; level++) {
        offsets[level] = byte_read_u64(hash_data + 0x10 + level * 0x18);
        sizes[level] = byte_read_u64(hash_data + 0x18 + level * 0x18);
        CHECK_INT_EQ(byte_read_u32(hash_data + 0x20 + level * 0x18), 14);
    }

    uint8_t hash[SHA256_SIZE];
    hash_ivfc_block(section + offsets[0], sizes[0], hash);
    CHECK(memcmp(hash, hash_data + 0xC0, SHA256_SIZE) == 0);

    int bad_block_count = 0;
    for (int level = 1; level < 6; level++) {
        for (uint64_t offset = 0; offset < sizes[level]; offset += IVFC_BLOCK_SIZE) {
            hash_ivfc_block(section + offsets[level] + offset, sizes[level] - offset, hash);
            const uint8_t *stored = section + offsets[level - 1] + offset / IVFC_BLOCK_SIZE * SHA256_SIZE;
            if (memcmp(hash, stored, SHA256_SIZE) != 0) bad_block_count++;
        }
    }
    CHECK_INT_EQ(bad_block_count, 0);
    return section + offsets[5];
}

/**
 * @brief Checks the header of an NCA in clear and returns the file system of one section.
 * @param nca Bytes of the NCA, header in clear.
 * @param size Size of the NCA.
 * @param type Expected content type.
 * @param index Section to return.
 * @return The PFS0 or RomFS of the section.
 */
static const uint8_t *check_nca(const uint8_t *nca, size_t size, int type, int index) {
    CHECK(memcmp(nca + 0x200, "NCA3", 4) == 0);
    CHECK_INT_EQ(nca[0x205], type);
    CHECK_INT_EQ(byte_read_u64(nca + 0x208), size);

    const uint8_t *fs_header = nca + 0x400 + index * 0x200;
    uint8_t hash[SHA256_SIZE];
    sha256_calculate(fs_header, 0x200, hash);
    CHECK(memcmp(hash, nca + 0x280 + index * SHA256_SIZE, SHA256_SIZE) == 0);
    CHECK_INT_EQ(fs_header[0x4], 1);

    uint64_t start = (uint64_t)byte_read_u32(nca + 0x240 + index * 0x10) * 0x200;
    uint64_t end = (uint64_t)byte_read_u32(nca + 0x244 + index * 0x10) * 0x200;
    CHECK(start >= 0xC00 && end <= size && start < end);
    CHECK_INT_EQ(nca[0x248 + index * 0x10], 1);

    if (fs_header[0x2] == 1) return check_pfs0_section(nca + start, fs_header + 0x8);
    return check_romfs_section(nca + start, fs_header + 0x8);
}

/**
 * @brief Checks that a PFS0 gives back its files.
 */
static void test_pfs0(void) {
    const ArchiveFile files[] = {
        { "main", (const uint8_t *)"0123456789", 10 },
        { "main.npdm", (const uint8_t *)"npdm", 4 },
    };
    ByteBuffer pfs0;
    byte_buffer_init(&pfs0);
    CHECK(pfs0_build(files, 2, &pfs0));

    // The data starts aligned to 0x20
    CHECK_INT_EQ((0x10 + 2 * 0x18 + byte_read_u32(pfs0.data + 8)) % 0x20, 0);

    uint64_t size = 0;
    const uint8_t *data = find_pfs0_file(pfs0.data, "main.npdm", &size);
    CHECK(data != NULL && size == 4 && memcmp(data, "npdm", 4) == 0);
    data = find_pfs0_file(pfs0.data, "main", &size);
    CHECK(data != NULL && size == 10 && memcmp(data, "0123456789", 10) == 0);
    byte_buffer_free(&pfs0);
}

/**
 * @brief Checks the name hash against known values, then that a RomFS gives back its files.
 */
static void test_romfs(void) {
    CHECK_INT_EQ(romfs_hash_name(0, ""), 0x075BCD15);
    CHECK_INT_EQ(romfs_hash_name(0, "nextNroPath"), 0xF44F6253);
    CHECK_INT_EQ(romfs_hash_name(0, "control.nacp"), 0x42490091);
    CHECK_INT_EQ(romfs_get_bucket_count(1), 3);
    CHECK_INT_EQ(romfs_get_bucket_count(4), 5);
    CHECK_INT_EQ(romfs_get_bucket_count(20), 23);

    const ArchiveFile files[] = {
        { "nextArgv", (const uint8_t *)"\"" NRO_PATH "\"", strlen(NRO_PATH) + 2 },
        { "nextNroPath", (const uint8_t *)NRO_PATH, strlen(NRO_PATH) },
        { "a", (const uint8_t *)"x", 1 },
    };
    ByteBuffer romfs;
    byte_buffer_init(&romfs);
    CHECK(romfs_build(files, 3, &romfs));
    CHECK_INT_EQ(byte_read_u64(romfs.data), ROMFS_HEADER_SIZE);

    for (int index = 0; index < 3; index++) {
        uint64_t size = 0;
        const uint8_t *data = find_romfs_file(romfs.data, files[index].name, &size);
        CHECK(data != NULL && size == files[index].size && memcmp(data, files[index].data, size) == 0);
    }
    uint64_t size = 0;
    CHECK(find_romfs_file(romfs.data, "missing", &size) == NULL);
    byte_buffer_free(&romfs);
}

/**
 * @brief Builds an NCA with a PFS0 of several hash blocks and a RomFS, then checks every hash.
 */
static void test_nca(void) {
    // A file larger than one hash block of each kind
    size_t big_size = 0x9000;
    uint8_t *big = malloc(big_size);
    for (size_t index = 0; index < big_size; index++) big[index] = (uint8_t)(index * 13);

    const ArchiveFile file = { "big", big, big_size };
    ByteBuffer pfs0;
    ByteBuffer romfs;
    ByteBuffer nca;
    byte_buffer_init(&pfs0);
    byte_buffer_init(&romfs);
    byte_buffer_init(&nca);
    CHECK(pfs0_build(&file, 1, &pfs0));
    CHECK(romfs_build(&file, 1, &romfs));

    const NcaSection sections[] = {
        { NCA_SECTION_PFS0, pfs0.data, pfs0.size, 0x4000 },
        { NCA_SECTION_ROMFS, romfs.data, romfs.size, 0 },
    };
    CHECK(nca_build(NCA_CONTENT_PROGRAM, NRO_TITLE_ID, sections, 2, &nca));
    CHECK_INT_EQ(nca.size % 0x200, 0);
    CHECK_INT_EQ(byte_read_u64(nca.data + 0x210), NRO_TITLE_ID);

    uint64_t size = 0;
    const uint8_t *data = find_pfs0_file(check_nca(nca.data, nca.size, NCA_CONTENT_PROGRAM, 0), "big", &size);
    CHECK(data != NULL && size == big_size && memcmp(data, big, big_size) == 0);
    data = find_romfs_file(check_nca(nca.data, nca.size, NCA_CONTENT_PROGRAM, 1), "big", &size);
    CHECK(data != NULL && size == big_size && memcmp(data, big, big_size) == 0);

    byte_buffer_free(&pfs0);
    byte_buffer_free(&romfs);
    byte_buffer_free(&nca);
    free(big);
}

/**
 * @brief Builds a minimal NPDM: the META header, an ACI0 at 0x80 and an ACID at 0x100.
 * @param npdm Buffer of 0x400 bytes.
 */
static void make_npdm(uint8_t *npdm) {
    memset(npdm, 0, 0x400);
    memcpy(npdm, "META", 4);
    byte_write_u32(npdm + 0x70, 0x80);
    byte_write_u32(npdm + 0x78, 0x100);
    memcpy(npdm + 0x80, "ACI0", 4);
    memcpy(npdm + 0x300, "ACID", 4);
}

/**
 * @brief Checks that the program id lands in the ACI0 and in both bounds of the ACID, and that bad files are refused.
 */
static void test_npdm(void) {
    uint8_t npdm[0x400];
    make_npdm(npdm);
    CHECK(npdm_set_program_id(npdm, sizeof(npdm), NRO_TITLE_ID));
    CHECK_INT_EQ(byte_read_u64(npdm + 0x90), NRO_TITLE_ID);
    CHECK_INT_EQ(byte_read_u64(npdm + 0x310), NRO_TITLE_ID);
    CHECK_INT_EQ(byte_read_u64(npdm + 0x318), NRO_TITLE_ID);

    CHECK(!npdm_set_program_id(npdm, 0x200, NRO_TITLE_ID));
    npdm[0x80] = 'X';
    CHECK(!npdm_set_program_id(npdm, sizeof(npdm), NRO_TITLE_ID));
}

/**
 * @brief Checks the changes made to the NACP of a homebrew whose only name is in French.
 */
static void test_nacp(void) {
    uint8_t *nacp = calloc(1, NACP_SIZE);
    // French is entry 3
    strcpy((char *)nacp + 3 * NACP_LANGUAGE_ENTRY_SIZE, "Mon jeu");
    strcpy((char *)nacp + 3 * NACP_LANGUAGE_ENTRY_SIZE + NACP_NAME_LENGTH, "Moi");
    byte_write_u64(nacp + 0x3080, 0x100000);
    nacp[0x3025] = 1;

    nacp_prepare_for_forwarder(nacp, NRO_TITLE_ID, NULL, false, false);
    CHECK_STR_EQ((const char *)nacp, "Mon jeu");
    CHECK_STR_EQ((const char *)nacp + NACP_NAME_LENGTH, "Moi");
    CHECK_INT_EQ(byte_read_u32(nacp + 0x302C), 1);
    CHECK_INT_EQ(nacp[0x3025], 0);
    CHECK_INT_EQ(nacp[0x30F1], 1);
    CHECK_INT_EQ(byte_read_u64(nacp + 0x3038), NRO_TITLE_ID);
    CHECK_INT_EQ(byte_read_u64(nacp + 0x3078), NRO_TITLE_ID);
    CHECK_INT_EQ(byte_read_u64(nacp + 0x3080), 0);
    free(nacp);
}

/**
 * @brief Checks the name and user choices of a customized forwarder, and that a long name is cut.
 */
static void test_nacp_customized(void) {
    uint8_t *nacp = calloc(1, NACP_SIZE);
    strcpy((char *)nacp, "Original");
    strcpy((char *)nacp + NACP_NAME_LENGTH, "Auteur");

    nacp_prepare_for_forwarder(nacp, NRO_TITLE_ID, "Mon raccourci", true, true);
    CHECK_STR_EQ((const char *)nacp, "Mon raccourci");
    CHECK_STR_EQ((const char *)nacp + NACP_NAME_LENGTH, "Auteur");
    CHECK_INT_EQ(nacp[0x3025], 1);
    CHECK_INT_EQ(nacp[0x30F0], 2);
    CHECK_INT_EQ(nacp[0x30F1], 0);

    char long_name[NACP_NAME_LENGTH + 50];
    memset(long_name, 'n', sizeof(long_name) - 1);
    long_name[sizeof(long_name) - 1] = '\0';
    nacp_prepare_for_forwarder(nacp, NRO_TITLE_ID, long_name, false, false);
    CHECK_INT_EQ(strlen((const char *)nacp), NACP_NAME_LENGTH - 1);
    CHECK_STR_EQ((const char *)nacp + NACP_NAME_LENGTH, "Auteur");
    CHECK_INT_EQ(nacp[0x3025], 0);
    free(nacp);
}

/**
 * @brief Stands in for the AES-XTS encryption of the console: any change of the header will do for the tests.
 * @param header Header to change.
 * @param context Unused.
 */
static void xor_header(uint8_t *header, void *context) {
    (void)context;
    for (int index = 0; index < NCA_HEADER_SIZE; index++) header[index] ^= HEADER_XOR;
}

/**
 * @brief Copies an NCA and decrypts the header of the copy.
 * @param nca NCA to copy.
 * @return The copy, to free.
 */
static uint8_t *decrypt_copy(const ByteBuffer *nca) {
    uint8_t *copy = malloc(nca->size);
    memcpy(copy, nca->data, nca->size);
    xor_header(copy, NULL);
    return copy;
}

/**
 * @brief Builds a whole forwarder and reads it back: loader, target path, NACP, icon and content metadata.
 */
static void test_forwarder(void) {
    CHECK_INT_EQ(forwarder_get_title_id(NRO_PATH), NRO_TITLE_ID);

    uint8_t npdm[0x400];
    make_npdm(npdm);
    uint8_t *nacp = calloc(1, NACP_SIZE);
    strcpy((char *)nacp, "Aethra");
    static const uint8_t ICON[] = { 0xFF, 0xD8, 0xFF, 0xE0, 1, 2, 3 };
    static const uint8_t LOADER[] = { 'N', 'S', 'O', '0', 9, 9 };

    ForwarderInput input = {
        .nro_path = NRO_PATH,
        .nacp = nacp,
        .icon = ICON,
        .icon_size = sizeof(ICON),
        .loader_nso = LOADER,
        .loader_nso_size = sizeof(LOADER),
        .loader_npdm = npdm,
        .loader_npdm_size = sizeof(npdm),
        .encrypt_header = xor_header,
    };
    Forwarder forwarder;
    CHECK(forwarder_build(&input, &forwarder));
    CHECK_INT_EQ(forwarder.title_id, NRO_TITLE_ID);

    // Content ids come from the NCAs as installed, header encrypted
    for (int index = 0; index < FORWARDER_NCA_COUNT; index++) {
        uint8_t hash[SHA256_SIZE];
        sha256_calculate(forwarder.ncas[index].data, forwarder.ncas[index].size, hash);
        CHECK(memcmp(hash, forwarder.contents[index].content_id, CONTENT_ID_SIZE) == 0);
        CHECK_INT_EQ(forwarder.contents[index].size, forwarder.ncas[index].size);
    }

    uint64_t size = 0;
    uint8_t *program = decrypt_copy(&forwarder.ncas[FORWARDER_NCA_PROGRAM]);
    const uint8_t *exefs = check_nca(program, forwarder.ncas[FORWARDER_NCA_PROGRAM].size, NCA_CONTENT_PROGRAM, 0);
    const uint8_t *file = find_pfs0_file(exefs, "main", &size);
    CHECK(file != NULL && size == sizeof(LOADER) && memcmp(file, LOADER, size) == 0);
    file = find_pfs0_file(exefs, "main.npdm", &size);
    CHECK(file != NULL && byte_read_u64(file + 0x90) == NRO_TITLE_ID);
    const uint8_t *romfs = check_nca(program, forwarder.ncas[FORWARDER_NCA_PROGRAM].size, NCA_CONTENT_PROGRAM, 1);
    file = find_romfs_file(romfs, "nextNroPath", &size);
    CHECK(file != NULL && size == strlen(NRO_PATH) && memcmp(file, NRO_PATH, size) == 0);
    file = find_romfs_file(romfs, "nextArgv", &size);
    CHECK(file != NULL && size == strlen(NRO_PATH) + 2 && memcmp(file, "\"" NRO_PATH "\"", size) == 0);

    uint8_t *control = decrypt_copy(&forwarder.ncas[FORWARDER_NCA_CONTROL]);
    romfs = check_nca(control, forwarder.ncas[FORWARDER_NCA_CONTROL].size, NCA_CONTENT_CONTROL, 0);
    file = find_romfs_file(romfs, "control.nacp", &size);
    CHECK(file != NULL && size == NACP_SIZE && byte_read_u64(file + 0x3078) == NRO_TITLE_ID);
    file = find_romfs_file(romfs, "icon_AmericanEnglish.dat", &size);
    CHECK(file != NULL && size == sizeof(ICON) && memcmp(file, ICON, size) == 0);

    uint8_t *meta = decrypt_copy(&forwarder.ncas[FORWARDER_NCA_META]);
    const uint8_t *pfs0 = check_nca(meta, forwarder.ncas[FORWARDER_NCA_META].size, NCA_CONTENT_META, 0);
    const uint8_t *cnmt = find_pfs0_file(pfs0, "Application_0502a617da434000.cnmt", &size);
    CHECK(cnmt != NULL);
    if (cnmt != NULL) {
        CHECK_INT_EQ(byte_read_u64(cnmt), NRO_TITLE_ID);
        CHECK_INT_EQ(cnmt[0x0C], 0x80);
        CHECK_INT_EQ(byte_read_u32(cnmt + 0x0E) & 0xFFFF, 0x10);
        CHECK_INT_EQ(byte_read_u32(cnmt + 0x10) & 0xFFFF, 2);
        CHECK_INT_EQ(byte_read_u64(cnmt + 0x20), NRO_TITLE_ID | 0x800);

        // Program then control, each with the hash and id of its NCA
        for (int index = 0; index < 2; index++) {
            const uint8_t *info = cnmt + 0x30 + index * 0x38;
            CHECK(memcmp(info, forwarder.contents[index].hash, SHA256_SIZE) == 0);
            CHECK(memcmp(info + 0x20, forwarder.contents[index].content_id, CONTENT_ID_SIZE) == 0);
            CHECK_INT_EQ(byte_read_u32(info + 0x30), forwarder.contents[index].size);
            CHECK_INT_EQ(info[0x36], index == 0 ? CONTENT_TYPE_PROGRAM : CONTENT_TYPE_CONTROL);
        }
        CHECK_INT_EQ(size, 0x30 + 2 * 0x38 + SHA256_SIZE);
    }

    free(program);
    free(control);
    free(meta);
    forwarder_free(&forwarder);
    free(nacp);
}

/**
 * @brief Builds a customized forwarder and checks its arguments, name and user selection.
 */
static void test_forwarder_customized(void) {
    uint8_t npdm[0x400];
    make_npdm(npdm);
    uint8_t *nacp = calloc(1, NACP_SIZE);
    strcpy((char *)nacp, "Aethra");
    static const uint8_t ICON[] = { 0xFF, 0xD8, 0xFF, 0xE0, 4, 5, 6 };
    static const uint8_t LOADER[] = { 'N', 'S', 'O', '0' };
    static const uint8_t LOGO_PNG[] = { 0x89, 'P', 'N', 'G' };
    static const uint8_t LOGO_GIF[] = { 'G', 'I', 'F', '8', '9', 'a' };

    ForwarderInput input = {
        .nro_path = NRO_PATH,
        .nacp = nacp,
        .icon = ICON,
        .icon_size = sizeof(ICON),
        .logo_png = LOGO_PNG,
        .logo_png_size = sizeof(LOGO_PNG),
        .logo_gif = LOGO_GIF,
        .logo_gif_size = sizeof(LOGO_GIF),
        .name = "Mon menu",
        .arguments = "--theme oled",
        .is_user_selected_at_launch = true,
        .loader_nso = LOADER,
        .loader_nso_size = sizeof(LOADER),
        .loader_npdm = npdm,
        .loader_npdm_size = sizeof(npdm),
        .encrypt_header = xor_header,
    };
    Forwarder forwarder;
    CHECK(forwarder_build(&input, &forwarder));
    // The title only depends on the path: customizing again replaces the same forwarder
    CHECK_INT_EQ(forwarder.title_id, NRO_TITLE_ID);

    uint64_t size = 0;
    uint8_t *program = decrypt_copy(&forwarder.ncas[FORWARDER_NCA_PROGRAM]);
    const uint8_t *romfs = check_nca(program, forwarder.ncas[FORWARDER_NCA_PROGRAM].size, NCA_CONTENT_PROGRAM, 1);
    const uint8_t *file = find_romfs_file(romfs, "nextArgv", &size);
    const char *expected = "\"" NRO_PATH "\" --theme oled";
    CHECK(file != NULL && size == strlen(expected) && memcmp(file, expected, size) == 0);

    // The logo is the third section, with both files
    const uint8_t *logo = check_nca(program, forwarder.ncas[FORWARDER_NCA_PROGRAM].size, NCA_CONTENT_PROGRAM, 2);
    file = find_pfs0_file(logo, "NintendoLogo.png", &size);
    CHECK(file != NULL && size == sizeof(LOGO_PNG) && memcmp(file, LOGO_PNG, size) == 0);
    file = find_pfs0_file(logo, "StartupMovie.gif", &size);
    CHECK(file != NULL && size == sizeof(LOGO_GIF) && memcmp(file, LOGO_GIF, size) == 0);

    uint8_t *control = decrypt_copy(&forwarder.ncas[FORWARDER_NCA_CONTROL]);
    romfs = check_nca(control, forwarder.ncas[FORWARDER_NCA_CONTROL].size, NCA_CONTENT_CONTROL, 0);
    file = find_romfs_file(romfs, "control.nacp", &size);
    CHECK(file != NULL && strcmp((const char *)file, "Mon menu") == 0 && file[0x3025] == 1 && file[0x30F1] == 0);

    free(program);
    free(control);
    forwarder_free(&forwarder);
    free(nacp);
}

/**
 * @brief Checks that a forwarder without a path or an icon is refused.
 */
static void test_forwarder_refuses_bad_input(void) {
    uint8_t npdm[0x400];
    make_npdm(npdm);
    static const uint8_t NACP[NACP_SIZE];
    static const uint8_t LOADER[] = { 1 };

    ForwarderInput input = {
        .nro_path = "",
        .nacp = NACP,
        .icon = LOADER,
        .icon_size = 1,
        .loader_nso = LOADER,
        .loader_nso_size = 1,
        .loader_npdm = npdm,
        .loader_npdm_size = sizeof(npdm),
        .encrypt_header = xor_header,
    };
    Forwarder forwarder;
    CHECK(!forwarder_build(&input, &forwarder));
    forwarder_free(&forwarder);

    input.nro_path = NRO_PATH;
    input.icon_size = 0;
    CHECK(!forwarder_build(&input, &forwarder));
    forwarder_free(&forwarder);
}

int main(void) {
    test_pfs0();
    test_romfs();
    test_nca();
    test_npdm();
    test_nacp();
    test_nacp_customized();
    test_forwarder_customized();
    test_forwarder();
    test_forwarder_refuses_bad_input();
    return TEST_RESULT();
}
