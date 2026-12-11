#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <zstd.h>

#include "features/install/content_meta.h"
#include "features/install/installer.h"
#include "features/install/ncz_reader.h"
#include "features/install/package_reader.h"
#include "platform/desktop/install_desktop.h"
#include "shared/sha256.h"
#include "test.h"

/** Simulated microSD of the tests, inside the folder they run in. */
#define SD_ROOT "test_install_sd"

/** Folder where the simulated install writes the contents. */
#define CONTENT_FOLDER SD_ROOT "/aethra_install"

#define MAX_TEST_FILES 8
#define MAX_TEST_DATA 4096
#define PACKAGE_CAPACITY (64 * 1024)
#define CNMT_CAPACITY 1024

/**
 * @brief Stands in for the platform: the simulated install writes in the test folder.
 * @return The simulated microSD.
 */
const char *platform_get_sd_root(void) {
    return SD_ROOT;
}

/**
 * @brief File given back by the reader, to check against the package.
 */
typedef struct {
    char name[PACKAGE_NAME_LENGTH];
    uint64_t size;
    uint8_t data[MAX_TEST_DATA];
    size_t used;
    bool is_ended;
} ReadFile;

/**
 * @brief What the callbacks of the reader received.
 */
typedef struct {
    ReadFile files[MAX_TEST_FILES];
    int count;
} ReadResult;

static bool record_begin(void *context, const char *name, uint64_t size) {
    ReadResult *result = context;
    if (result->count >= MAX_TEST_FILES) return false;

    ReadFile *file = &result->files[result->count++];
    memset(file, 0, sizeof(*file));
    snprintf(file->name, sizeof(file->name), "%s", name);
    file->size = size;
    return true;
}

static bool record_data(void *context, const uint8_t *data, size_t size) {
    ReadResult *result = context;
    ReadFile *file = &result->files[result->count - 1];
    if (file->used + size > sizeof(file->data)) return false;

    memcpy(file->data + file->used, data, size);
    file->used += size;
    return true;
}

static bool record_end(void *context) {
    ReadResult *result = context;
    result->files[result->count - 1].is_ended = true;
    return true;
}

/**
 * @brief Writes a little-endian value.
 * @param out Bytes.
 * @param value Value.
 * @param count Number of bytes.
 */
static void put_le(uint8_t *out, uint64_t value, int count) {
    for (int index = 0; index < count; index++) out[index] = (uint8_t)(value >> (8 * index));
}

/**
 * @brief File to put in a test partition.
 */
typedef struct {
    const char *name;
    const uint8_t *data;
    size_t size;
} TestFile;

/**
 * @brief Writes a PFS0 or HFS0 partition: its header, then its files, with a gap before the first one.
 * @param out Buffer.
 * @param is_hfs0 true for an HFS0.
 * @param files Files.
 * @param count Number of files.
 * @param gap Bytes left between the header and the first file.
 * @return Size of the partition.
 */
static size_t build_partition(uint8_t *out, bool is_hfs0, const TestFile *files, int count, size_t gap) {
    size_t entry_size = is_hfs0 ? 0x40 : 0x18;
    size_t strings_size = 0;
    for (int index = 0; index < count; index++) strings_size += strlen(files[index].name) + 1;

    size_t header_size = 0x10 + count * entry_size + strings_size;
    memset(out, 0, header_size + gap);
    memcpy(out, is_hfs0 ? "HFS0" : "PFS0", 4);
    put_le(out + 4, (uint64_t)count, 4);
    put_le(out + 8, strings_size, 4);

    size_t data_offset = gap;
    size_t name_offset = 0;
    for (int index = 0; index < count; index++) {
        uint8_t *entry = out + 0x10 + index * entry_size;
        put_le(entry, data_offset, 8);
        put_le(entry + 8, files[index].size, 8);
        put_le(entry + 0x10, name_offset, 4);
        memcpy(out + 0x10 + count * entry_size + name_offset, files[index].name, strlen(files[index].name) + 1);
        memcpy(out + header_size + data_offset, files[index].data, files[index].size);
        name_offset += strlen(files[index].name) + 1;
        data_offset += files[index].size;
    }

    return header_size + data_offset;
}

/**
 * @brief Feeds a package by pieces of growing sizes, so that every boundary falls inside a piece once.
 * @param reader Reader.
 * @param data Package.
 * @param size Size of the package.
 * @return true when every piece was accepted.
 */
static bool feed_by_pieces(PackageReader *reader, const uint8_t *data, size_t size) {
    size_t offset = 0;
    size_t piece = 1;
    while (offset < size) {
        size_t length = piece < size - offset ? piece : size - offset;
        if (!package_reader_feed(reader, data + offset, length)) return false;

        offset += length;
        piece = piece % 13 + 1;
    }

    return true;
}

static const uint8_t NCA_DATA[] = "nca bytes of the test";
static const uint8_t TICKET_DATA[] = "ticket";
static const uint8_t EMPTY_DATA[] = "";

/**
 * @brief Checks the files read from a package.
 * @param result What the callbacks received.
 */
static void check_read_files(const ReadResult *result) {
    CHECK_INT_EQ(result->count, 3);
    CHECK_STR_EQ(result->files[0].name, "a.nca");
    CHECK_INT_EQ(result->files[0].used, sizeof(NCA_DATA));
    CHECK(memcmp(result->files[0].data, NCA_DATA, sizeof(NCA_DATA)) == 0);
    CHECK(result->files[0].is_ended);
    CHECK_STR_EQ(result->files[1].name, "b.tik");
    CHECK(memcmp(result->files[1].data, TICKET_DATA, sizeof(TICKET_DATA)) == 0);
    CHECK_STR_EQ(result->files[2].name, "empty.xml");
    CHECK_INT_EQ(result->files[2].used, 0);
    CHECK(result->files[2].is_ended);
}

static const TestFile TEST_FILES[] = {
    { "a.nca", NCA_DATA, sizeof(NCA_DATA) },
    { "b.tik", TICKET_DATA, sizeof(TICKET_DATA) },
    { "empty.xml", EMPTY_DATA, 0 },
};

/**
 * @brief Checks the reading of an NSP fed by small pieces.
 */
static void test_read_nsp(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    size_t size = build_partition(package, false, TEST_FILES, 3, 7);

    ReadResult result = { 0 };
    PackageCallbacks callbacks = { record_begin, record_data, record_end };
    PackageReader reader;
    package_reader_init(&reader, PACKAGE_FORMAT_NSP, &callbacks, &result);
    CHECK(feed_by_pieces(&reader, package, size));
    CHECK(package_reader_is_complete(&reader));
    check_read_files(&result);
    package_reader_free(&reader);

    // A package cut before its end is not complete
    memset(&result, 0, sizeof(result));
    package_reader_init(&reader, PACKAGE_FORMAT_NSP, &callbacks, &result);
    CHECK(feed_by_pieces(&reader, package, size - 20));
    CHECK(!package_reader_is_complete(&reader));
    package_reader_free(&reader);

    // Bytes of another kind of file are refused
    memset(package, 0xAB, 64);
    package_reader_init(&reader, PACKAGE_FORMAT_NSP, &callbacks, &result);
    CHECK(!package_reader_feed(&reader, package, 64));
    package_reader_free(&reader);
    free(package);
}

/**
 * @brief Builds an XCI whose secure partition holds the test files, after an update partition.
 * @param out Buffer.
 * @param key_area Bytes some dumps keep in front of the header.
 * @return Size of the XCI.
 */
static size_t build_xci(uint8_t *out, size_t key_area) {
    uint8_t *secure = calloc(1, PACKAGE_CAPACITY);
    size_t secure_size = build_partition(secure, true, TEST_FILES, 3, 0);
    static const uint8_t UPDATE_DATA[300] = { 1 };
    TestFile partitions[] = {
        { "update", UPDATE_DATA, sizeof(UPDATE_DATA) },
        { "secure", secure, secure_size },
    };

    const size_t root_offset = 0x400;
    memset(out, 0, key_area + root_offset);
    uint8_t *header = out + key_area;
    memcpy(header + 0x100, "HEAD", 4);
    put_le(header + 0x130, root_offset, 8);
    size_t root_size = build_partition(out + key_area + root_offset, true, partitions, 2, 16);
    free(secure);
    return key_area + root_offset + root_size;
}

/**
 * @brief Checks the reading of an XCI, with and without the key area in front.
 */
static void test_read_xci(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    PackageCallbacks callbacks = { record_begin, record_data, record_end };
    const size_t key_areas[] = { 0, 0x1000 };
    for (int index = 0; index < 2; index++) {
        size_t size = build_xci(package, key_areas[index]);
        ReadResult result = { 0 };
        PackageReader reader;
        package_reader_init(&reader, PACKAGE_FORMAT_XCI, &callbacks, &result);
        CHECK(feed_by_pieces(&reader, package, size));
        CHECK(package_reader_is_complete(&reader));
        check_read_files(&result);
        package_reader_free(&reader);
    }

    free(package);
}

/**
 * @brief Writes one content entry of a packaged .cnmt.
 * @param entry Entry of 0x38 bytes.
 * @param data Bytes of the NCA.
 * @param size Size of the NCA.
 * @param type Kind of content.
 */
static void put_cnmt_content(uint8_t *entry, const uint8_t *data, size_t size, uint8_t type) {
    memset(entry, 0, 0x38);
    sha256_calculate(data, size, entry);
    memcpy(entry + 0x20, entry, CONTENT_ID_SIZE);
    put_le(entry + 0x30, size, 6);
    entry[0x36] = type;
}

/**
 * @brief Builds a .cnmt.
 * @param out Buffer of CNMT_CAPACITY bytes.
 * @param type Kind of title.
 * @param contents Bytes of each content.
 * @param sizes Size of each content.
 * @param types Kind of each content.
 * @param count Number of contents.
 * @return Size of the file.
 */
static size_t build_cnmt(uint8_t *out, uint8_t type, const uint8_t **contents, const size_t *sizes, const uint8_t *types, int count) {
    size_t extended_size = type == CONTENT_META_PATCH ? 0x18 : 0x10;
    memset(out, 0, CNMT_CAPACITY);
    put_le(out, 0x0100000000001800ull, 8);
    put_le(out + 0x8, 65536, 4);
    out[0xC] = type;
    put_le(out + 0xE, extended_size, 2);
    put_le(out + 0x10, (uint64_t)count, 2);
    // The extended header of an update names its game and the size of its extended data
    put_le(out + 0x20, 0x0100000000001000ull, 8);
    if (type == CONTENT_META_PATCH) put_le(out + 0x20 + 0xC, 0x40, 4);

    for (int index = 0; index < count; index++) {
        put_cnmt_content(out + 0x20 + extended_size + index * 0x38, contents[index], sizes[index], types[index]);
    }

    return 0x20 + extended_size + count * 0x38 + 0x20;
}

static const uint8_t PROGRAM_DATA[] = "program NCA of the test title";
static const uint8_t CONTROL_DATA[] = "control NCA of the test title";
static const uint8_t DELTA_DATA[] = "delta fragment";

/**
 * @brief Checks the reading of a .cnmt and the record built for ncm.
 */
static void test_content_meta(void) {
    const uint8_t *contents[] = { PROGRAM_DATA, DELTA_DATA, CONTROL_DATA };
    const size_t sizes[] = { sizeof(PROGRAM_DATA), sizeof(DELTA_DATA), sizeof(CONTROL_DATA) };
    const uint8_t types[] = { CONTENT_TYPE_PROGRAM, CONTENT_TYPE_DELTA_FRAGMENT, CONTENT_TYPE_CONTROL };
    uint8_t cnmt[CNMT_CAPACITY];
    size_t size = build_cnmt(cnmt, CONTENT_META_PATCH, contents, sizes, types, 3);

    ContentMeta meta;
    CHECK(content_meta_parse(cnmt, size, &meta));
    CHECK(meta.title_id == 0x0100000000001800ull);
    CHECK(meta.application_id == 0x0100000000001000ull);
    CHECK_INT_EQ(meta.version, 65536);
    CHECK_INT_EQ(meta.content_count, 3);
    CHECK_INT_EQ(meta.contents[1].type, CONTENT_TYPE_DELTA_FRAGMENT);
    CHECK_INT_EQ(meta.contents[2].size, sizeof(CONTROL_DATA));

    uint8_t meta_id[CONTENT_ID_SIZE] = { 0xAA };
    uint8_t record[512];
    size_t record_size = content_meta_build_record(&meta, meta_id, 1234, record, sizeof(record));
    // The meta NCA, the program and the control: the delta fragment is left out
    CHECK_INT_EQ(record_size, 8 + 0x18 + 3 * 0x18);
    CHECK_INT_EQ(record[2], 3);
    CHECK_INT_EQ(record[8 + 0xC], 0);
    CHECK_INT_EQ(record[8 + 0x18], 0xAA);
    CHECK_INT_EQ(record[8 + 0x18 + 16], 1234 & 0xFF);
    CHECK_INT_EQ(record[8 + 0x18 + 0x18 + 22], CONTENT_TYPE_PROGRAM);
    CHECK_INT_EQ(record[8 + 0x18 + 0x30 + 22], CONTENT_TYPE_CONTROL);

    // System titles are not installed from a package
    cnmt[0xC] = 0x01;
    CHECK(!content_meta_parse(cnmt, size, &meta));
    CHECK(!content_meta_parse(cnmt, 10, &meta));
}

/**
 * @brief Writes the name of an NCA from its hash: its content id in hexadecimal, then its extension.
 * @param data Bytes of the NCA.
 * @param size Size of the NCA.
 * @param extension Extension.
 * @param out Buffer of 64 bytes.
 */
static void name_nca(const uint8_t *data, size_t size, const char *extension, char *out) {
    uint8_t hash[SHA256_SIZE];
    sha256_calculate(data, size, hash);
    for (int index = 0; index < CONTENT_ID_SIZE; index++) snprintf(out + index * 2, 3, "%02x", hash[index]);
    snprintf(out + CONTENT_ID_SIZE * 2, 64 - CONTENT_ID_SIZE * 2, "%s", extension);
}

/**
 * @brief Builds an NSP of a test title: its program, its meta NCA, a ticket and its certificate.
 * In the simulation, the meta NCA holds its .cnmt as it is.
 * @param out Buffer of PACKAGE_CAPACITY bytes.
 * @param program Bytes put in the package as the program.
 * @param listed_program Bytes the .cnmt lists for the program.
 * @param has_certificate false to leave the certificate of the ticket out.
 * @return Size of the NSP.
 */
static size_t build_test_nsp(uint8_t *out, const uint8_t *program, const uint8_t *listed_program, bool has_certificate) {
    const uint8_t *contents[] = { listed_program };
    const size_t sizes[] = { sizeof(PROGRAM_DATA) };
    const uint8_t types[] = { CONTENT_TYPE_PROGRAM };
    static uint8_t cnmt[CNMT_CAPACITY];
    size_t cnmt_size = build_cnmt(cnmt, CONTENT_META_APPLICATION, contents, sizes, types, 1);

    static char program_name[64];
    static char meta_name[64];
    name_nca(program, sizeof(PROGRAM_DATA), ".nca", program_name);
    name_nca(cnmt, cnmt_size, ".cnmt.nca", meta_name);
    TestFile files[] = {
        { program_name, program, sizeof(PROGRAM_DATA) },
        { meta_name, cnmt, cnmt_size },
        { "0100000000001000000000000000000a.tik", TICKET_DATA, sizeof(TICKET_DATA) },
        { "0100000000001000000000000000000a.cert", TICKET_DATA, sizeof(TICKET_DATA) },
    };
    return build_partition(out, false, files, has_certificate ? 4 : 3, 0);
}

/**
 * @brief Installs a package fed by small pieces.
 * @param package Package.
 * @param size Size of the package.
 * @param error Receives why it failed.
 * @return true when the title is installed.
 */
static bool install_package(const uint8_t *package, size_t size, InstallError *error) {
    Installer *installer = installer_begin(PACKAGE_FORMAT_NSP, INSTALL_STORAGE_SD_CARD);
    if (installer == NULL) return false;

    size_t offset = 0;
    bool is_fed = true;
    while (offset < size && is_fed) {
        size_t length = size - offset < 9 ? size - offset : 9;
        is_fed = installer_feed(installer, package + offset, length);
        offset += length;
    }

    bool is_installed = is_fed && installer_finish(installer);
    *error = installer_get_error(installer);
    installer_free(installer);
    return is_installed;
}

/**
 * @brief Checks whole installations: a valid NSP, a damaged one, and one missing a content.
 */
static void test_installer(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    InstallError error = INSTALL_ERROR_NONE;

    size_t size = build_test_nsp(package, PROGRAM_DATA, PROGRAM_DATA, true);
    CHECK(install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_NONE);

    // A byte changed in the program no longer matches the content id it is named after
    uint8_t damaged[sizeof(PROGRAM_DATA)];
    memcpy(damaged, PROGRAM_DATA, sizeof(damaged));
    size = build_test_nsp(package, PROGRAM_DATA, PROGRAM_DATA, true);
    for (size_t index = 0; index + sizeof(PROGRAM_DATA) <= size; index++) {
        if (memcmp(package + index, PROGRAM_DATA, sizeof(PROGRAM_DATA)) != 0) continue;

        package[index] ^= 0xFF;
        break;
    }

    CHECK(!install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_CORRUPT);

    // The .cnmt lists a program the package does not hold
    damaged[0] ^= 0xFF;
    size = build_test_nsp(package, PROGRAM_DATA, damaged, true);
    CHECK(!install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_META);
    free(package);
}

/**
 * @brief Calls a function on each content the simulated install holds.
 * @param action Function given the path of the content, NULL to only count them.
 * @return Number of contents.
 */
static int visit_installed_contents(void (*action)(const char *path)) {
    DIR *folder = opendir(CONTENT_FOLDER);
    if (folder == NULL) return 0;

    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(folder)) != NULL) {
        if (strstr(entry->d_name, ".nca") == NULL) continue;

        char path[512];
        snprintf(path, sizeof(path), "%s/%s", CONTENT_FOLDER, entry->d_name);
        if (action != NULL) action(path);
        count++;
    }

    closedir(folder);
    return count;
}

/**
 * @brief Removes a file, as an action of visit_installed_contents().
 * @param path Path of the file.
 */
static void remove_content(const char *path) {
    remove(path);
}

/**
 * @brief Empties the simulated install, so that a test only sees what it wrote.
 */
static void clear_installed_contents(void) {
    visit_installed_contents(remove_content);
}

/**
 * @brief Step of the simulated install made to fail, and the reason the installer must give.
 */
typedef struct {
    InstallDesktopStep step;
    int successes;
    InstallError error;
} FailureCase;

/**
 * The program is created, written by pieces of 9 bytes at most and registered before the meta NCA, then the ticket is
 * imported, then the title recorded. Each case fails once the program is registered, so that the installer must
 * remove it.
 */
static const FailureCase FAILURE_CASES[] = {
    { INSTALL_DESKTOP_STEP_CREATE, 1, INSTALL_ERROR_WRITE },
    { INSTALL_DESKTOP_STEP_WRITE, 8, INSTALL_ERROR_WRITE },
    { INSTALL_DESKTOP_STEP_REGISTER, 1, INSTALL_ERROR_WRITE },
    { INSTALL_DESKTOP_STEP_TICKET, 0, INSTALL_ERROR_TICKET },
    { INSTALL_DESKTOP_STEP_COMMIT, 0, INSTALL_ERROR_RECORD },
};

/**
 * @brief Checks that a step the console refuses fails the installation with its reason, and leaves no content behind.
 */
static void test_installer_refused_steps(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    size_t size = build_test_nsp(package, PROGRAM_DATA, PROGRAM_DATA, true);
    int case_count = (int)(sizeof(FAILURE_CASES) / sizeof(FAILURE_CASES[0]));
    for (int index = 0; index < case_count; index++) {
        const FailureCase *failure = &FAILURE_CASES[index];
        clear_installed_contents();
        install_desktop_fail_at(failure->step, failure->successes);
        InstallError error = INSTALL_ERROR_NONE;
        CHECK(!install_package(package, size, &error));
        CHECK_INT_EQ(error, failure->error);
        CHECK_INT_EQ(visit_installed_contents(NULL), 0);
    }

    install_desktop_fail_at(INSTALL_DESKTOP_STEP_NONE, 0);
    free(package);
}

/**
 * @brief Checks that a package cut before its end, or an installation dropped before it finished, leaves no content
 * behind.
 */
static void test_installer_interrupted(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    size_t size = build_test_nsp(package, PROGRAM_DATA, PROGRAM_DATA, true);
    InstallError error = INSTALL_ERROR_NONE;

    // Cut in the ticket, once both NCAs are registered: the ticket and its certificate take 14 bytes at the end
    clear_installed_contents();
    CHECK(!install_package(package, size - 10, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_PACKAGE);
    CHECK_INT_EQ(visit_installed_contents(NULL), 0);

    // Dropped while the meta NCA is written, as when the client goes away: the program is registered by then
    clear_installed_contents();
    Installer *installer = installer_begin(PACKAGE_FORMAT_NSP, INSTALL_STORAGE_SD_CARD);
    CHECK(installer != NULL);
    CHECK(installer_feed(installer, package, size - 40));
    installer_free(installer);
    CHECK_INT_EQ(visit_installed_contents(NULL), 0);
    free(package);
}

/**
 * @brief Checks the packages that are whole but cannot be installed: a ticket without its certificate, and no
 * metadata at all.
 */
static void test_installer_incomplete_package(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    InstallError error = INSTALL_ERROR_NONE;

    clear_installed_contents();
    size_t size = build_test_nsp(package, PROGRAM_DATA, PROGRAM_DATA, false);
    CHECK(!install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_TICKET);
    CHECK_INT_EQ(visit_installed_contents(NULL), 0);

    // A program alone, without the meta NCA that says which title it belongs to
    char program_name[64];
    name_nca(PROGRAM_DATA, sizeof(PROGRAM_DATA), ".nca", program_name);
    TestFile files[] = {
        { program_name, PROGRAM_DATA, sizeof(PROGRAM_DATA) },
    };
    clear_installed_contents();
    size = build_partition(package, false, files, 1, 0);
    CHECK(!install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_META);
    CHECK_INT_EQ(visit_installed_contents(NULL), 0);
    free(package);
}

/** Size of the made-up program NCA of the NSZ test: its header, then one section. */
#define COMPRESSED_NCA_SIZE (NCZ_HEADER_SIZE + 0x2000)

/**
 * @brief Builds an NSZ of a test title: its program stored as an NCZ, solid, with one section left in clear.
 * @param out Buffer of PACKAGE_CAPACITY bytes.
 * @param is_damaged true to damage the compressed stream.
 * @return Size of the NSZ.
 */
static size_t build_test_nsz(uint8_t *out, bool is_damaged) {
    static uint8_t program[COMPRESSED_NCA_SIZE];
    for (size_t index = 0; index < sizeof(program); index++) program[index] = (uint8_t)(index % 251);

    const uint8_t *contents[] = { program };
    const size_t sizes[] = { sizeof(program) };
    const uint8_t types[] = { CONTENT_TYPE_PROGRAM };
    static uint8_t cnmt[CNMT_CAPACITY];
    size_t cnmt_size = build_cnmt(cnmt, CONTENT_META_APPLICATION, contents, sizes, types, 1);

    // The header as it is, one section in clear covering the rest, then the rest compressed
    static uint8_t ncz[PACKAGE_CAPACITY / 2];
    memcpy(ncz, program, NCZ_HEADER_SIZE);
    size_t used = NCZ_HEADER_SIZE;
    memcpy(ncz + used, "NCZSECTN", 8);
    put_le(ncz + used + 8, 1, 8);
    used += 16;
    memset(ncz + used, 0, 0x40);
    put_le(ncz + used, NCZ_HEADER_SIZE, 8);
    put_le(ncz + used + 8, COMPRESSED_NCA_SIZE - NCZ_HEADER_SIZE, 8);
    put_le(ncz + used + 16, 1, 8);
    used += 0x40;
    size_t compressed = ZSTD_compress(ncz + used, sizeof(ncz) - used, program + NCZ_HEADER_SIZE, COMPRESSED_NCA_SIZE - NCZ_HEADER_SIZE, 3);
    if (is_damaged) ncz[used + compressed / 2] ^= 0x5A;
    used += compressed;

    static char program_name[64];
    static char meta_name[64];
    name_nca(program, sizeof(program), ".ncz", program_name);
    name_nca(cnmt, cnmt_size, ".cnmt.nca", meta_name);
    TestFile files[] = {
        { meta_name, cnmt, cnmt_size },
        { program_name, ncz, used },
        { "0100000000001000000000000000000a.tik", TICKET_DATA, sizeof(TICKET_DATA) },
        { "0100000000001000000000000000000a.cert", TICKET_DATA, sizeof(TICKET_DATA) },
    };
    return build_partition(out, false, files, 4, 0);
}

/**
 * @brief Checks the installation of an NSZ: the NCA is rebuilt from its NCZ and checked like any other, and a
 * damaged one is refused.
 */
static void test_compressed_installer(void) {
    uint8_t *package = calloc(1, PACKAGE_CAPACITY);
    InstallError error = INSTALL_ERROR_NONE;

    size_t size = build_test_nsz(package, false);
    CHECK(install_package(package, size, &error));
    CHECK_INT_EQ(error, INSTALL_ERROR_NONE);

    size = build_test_nsz(package, true);
    CHECK(!install_package(package, size, &error));
    CHECK(error == INSTALL_ERROR_COMPRESSED || error == INSTALL_ERROR_CORRUPT);
    free(package);
}

int main(void) {
    test_read_nsp();
    test_read_xci();
    test_content_meta();
    test_installer();
    test_installer_refused_steps();
    test_installer_interrupted();
    test_installer_incomplete_package();
    test_compressed_installer();
    return TEST_RESULT();
}
