#include "features/install/package_reader.h"

#include <stdlib.h>
#include <string.h>
#include <strings.h>

// Partition headers: PFS0 for an NSP, HFS0 for the partitions of an XCI
#define PARTITION_FIXED_SIZE 0x10
#define PFS0_MAGIC "PFS0"
#define HFS0_MAGIC "HFS0"
#define PFS0_ENTRY_SIZE 0x18
#define HFS0_ENTRY_SIZE 0x40
#define ENTRY_OFFSET 0x0
#define ENTRY_SIZE 0x8
#define ENTRY_NAME_OFFSET 0x10
#define PARTITION_FILE_COUNT 0x4
#define PARTITION_STRING_TABLE_SIZE 0x8
#define MAGIC_SIZE 4

/** Largest partition header accepted, far above the ones of real packages. */
#define MAX_HEADER_SIZE (1024 * 1024)

// Header of an XCI, after the optional key area some dumps keep in front of it
#define XCI_KEY_AREA_SIZE 0x1000
#define XCI_HEADER_MAGIC "HEAD"
#define XCI_HEADER_MAGIC_OFFSET 0x100
#define XCI_ROOT_OFFSET 0x130
#define XCI_HEADER_SIZE 0x200
#define XCI_SECURE_PARTITION "secure"

/**
 * @brief Steps of the reading. Each one but the last gathers a header, then reads it.
 */
typedef enum {
    STAGE_NSP_FIXED,
    STAGE_NSP_HEADER,
    STAGE_XCI_CARD,
    STAGE_XCI_ROOT_FIXED,
    STAGE_XCI_ROOT,
    STAGE_XCI_SECURE_FIXED,
    STAGE_XCI_SECURE,
    STAGE_FILES
} Stage;

/**
 * @brief Reads a little-endian 32-bit value.
 * @param data Bytes.
 * @return The value.
 */
static uint32_t read_u32(const uint8_t *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 | (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

/**
 * @brief Reads a little-endian 64-bit value.
 * @param data Bytes.
 * @return The value.
 */
static uint64_t read_u64(const uint8_t *data) {
    return (uint64_t)read_u32(data) | (uint64_t)read_u32(data + 4) << 32;
}

/**
 * @brief Starts gathering a header. A header starting where the last one did extends it: its first bytes are kept.
 * @param reader Reader.
 * @param stage Step that reads the header once gathered.
 * @param offset Start of the header in the package.
 * @param size Size of the header.
 * @return false when the header is too large or already behind.
 */
static bool gather(PackageReader *reader, Stage stage, uint64_t offset, size_t size) {
    bool is_extension = reader->header != NULL && offset == reader->header_offset && size >= reader->header_used;
    if (size == 0 || size > MAX_HEADER_SIZE || (!is_extension && offset < reader->position)) return false;

    uint8_t *header = realloc(reader->header, size);
    if (header == NULL) return false;

    reader->header = header;
    reader->header_size = size;
    if (!is_extension) reader->header_used = 0;
    reader->header_offset = offset;
    reader->stage = stage;
    return true;
}

/**
 * @brief Reads the fixed part of a partition header, which gives the size of the whole header.
 * @param header Fixed part.
 * @param magic Expected magic.
 * @param entry_size Size of an entry.
 * @param size Receives the size of the whole header.
 * @return false when it is no such partition.
 */
static bool read_partition_size(const uint8_t *header, const char *magic, size_t entry_size, size_t *size) {
    if (memcmp(header, magic, MAGIC_SIZE) != 0) return false;

    uint64_t count = read_u32(header + PARTITION_FILE_COUNT);
    uint64_t strings = read_u32(header + PARTITION_STRING_TABLE_SIZE);
    uint64_t total = PARTITION_FIXED_SIZE + count * entry_size + strings;
    if (count > PACKAGE_MAX_FILES || total > MAX_HEADER_SIZE) return false;

    *size = (size_t)total;
    return true;
}

/**
 * @brief Compares two files by their offset.
 * @param first First file.
 * @param second Second file.
 * @return Negative, zero or positive.
 */
static int compare_files(const void *first, const void *second) {
    const PackageFile *a = first;
    const PackageFile *b = second;
    return a->offset < b->offset ? -1 : a->offset > b->offset;
}

/**
 * @brief Reads the entries of a whole partition header.
 * @param header Whole header.
 * @param size Size of the header.
 * @param entry_size Size of an entry.
 * @param base Offset of the partition in the package: the data of its files starts after its header.
 * @param files Receives the files.
 * @param count Receives the number of files.
 * @return false when the header is not valid.
 */
static bool read_partition(const uint8_t *header, size_t size, size_t entry_size, uint64_t base, PackageFile *files, int *count) {
    uint32_t file_count = read_u32(header + PARTITION_FILE_COUNT);
    size_t strings_offset = PARTITION_FIXED_SIZE + file_count * entry_size;
    size_t strings_size = size - strings_offset;
    uint64_t data_offset = base + size;

    for (uint32_t index = 0; index < file_count; index++) {
        const uint8_t *entry = header + PARTITION_FIXED_SIZE + index * entry_size;
        uint32_t name_offset = read_u32(entry + ENTRY_NAME_OFFSET);
        if (name_offset >= strings_size) return false;

        const char *name = (const char *)header + strings_offset + name_offset;
        size_t name_length = strnlen(name, strings_size - name_offset);
        if (name_length == strings_size - name_offset || name_length >= PACKAGE_NAME_LENGTH) return false;

        PackageFile *file = &files[index];
        memcpy(file->name, name, name_length + 1);
        file->offset = data_offset + read_u64(entry + ENTRY_OFFSET);
        file->size = read_u64(entry + ENTRY_SIZE);
    }

    qsort(files, file_count, sizeof(PackageFile), compare_files);
    for (uint32_t index = 1; index < file_count; index++) {
        if (files[index].offset < files[index - 1].offset + files[index - 1].size) return false;
    }

    *count = (int)file_count;
    return true;
}

/**
 * @brief Reads the header of an XCI and goes to its root partition. Some dumps keep the key area in front.
 * @param reader Reader, with the first bytes gathered.
 * @return false when it is no XCI.
 */
static bool read_card_header(PackageReader *reader) {
    uint64_t base = 0;
    if (memcmp(reader->header + XCI_HEADER_MAGIC_OFFSET, XCI_HEADER_MAGIC, MAGIC_SIZE) != 0) {
        // Not at the start: the header may come after a key area, so the bytes up to it are gathered
        if (reader->header_size == XCI_HEADER_SIZE) return gather(reader, STAGE_XCI_CARD, 0, XCI_KEY_AREA_SIZE + XCI_HEADER_SIZE);
        if (memcmp(reader->header + XCI_KEY_AREA_SIZE + XCI_HEADER_MAGIC_OFFSET, XCI_HEADER_MAGIC, MAGIC_SIZE) != 0) return false;

        base = XCI_KEY_AREA_SIZE;
    }

    uint64_t root_offset = base + read_u64(reader->header + base + XCI_ROOT_OFFSET);
    return gather(reader, STAGE_XCI_ROOT_FIXED, root_offset, PARTITION_FIXED_SIZE);
}

/**
 * @brief Finds the secure partition among the partitions of the root of an XCI.
 * @param reader Reader, with the root header gathered.
 * @return false when the XCI has none.
 */
static bool find_secure_partition(PackageReader *reader) {
    PackageFile *partitions = calloc(PACKAGE_MAX_FILES, sizeof(PackageFile));
    int count = 0;
    bool is_read = partitions != NULL
        && read_partition(reader->header, reader->header_size, HFS0_ENTRY_SIZE, reader->header_offset, partitions, &count);

    bool is_found = false;
    for (int index = 0; is_read && index < count && !is_found; index++) {
        if (strcmp(partitions[index].name, XCI_SECURE_PARTITION) != 0) continue;

        reader->partition_offset = partitions[index].offset;
        is_found = true;
    }

    free(partitions);
    return is_found && gather(reader, STAGE_XCI_SECURE_FIXED, reader->partition_offset, PARTITION_FIXED_SIZE);
}

/**
 * @brief Reads a gathered header, then sets the next step.
 * @param reader Reader.
 * @return false when the header is not valid.
 */
static bool read_header(PackageReader *reader) {
    size_t size = 0;
    switch ((Stage)reader->stage) {
    case STAGE_NSP_FIXED:
        return read_partition_size(reader->header, PFS0_MAGIC, PFS0_ENTRY_SIZE, &size)
            && gather(reader, STAGE_NSP_HEADER, 0, size);

    case STAGE_XCI_ROOT_FIXED:
        return read_partition_size(reader->header, HFS0_MAGIC, HFS0_ENTRY_SIZE, &size)
            && gather(reader, STAGE_XCI_ROOT, reader->header_offset, size);

    case STAGE_XCI_SECURE_FIXED:
        return read_partition_size(reader->header, HFS0_MAGIC, HFS0_ENTRY_SIZE, &size)
            && gather(reader, STAGE_XCI_SECURE, reader->header_offset, size);

    case STAGE_XCI_CARD: return read_card_header(reader);
    case STAGE_XCI_ROOT: return find_secure_partition(reader);

    case STAGE_NSP_HEADER:
    case STAGE_XCI_SECURE: {
        size_t entry_size = reader->stage == STAGE_NSP_HEADER ? PFS0_ENTRY_SIZE : HFS0_ENTRY_SIZE;
        if (!read_partition(reader->header, reader->header_size, entry_size, reader->header_offset, reader->files, &reader->file_count)) return false;

        reader->stage = STAGE_FILES;
        return true;
    }

    default: return false;
    }
}

/**
 * @brief Takes the bytes of the header being gathered, skipping the ones in front of it.
 * @param reader Reader.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return Number of bytes used.
 */
static size_t take_header_bytes(PackageReader *reader, const uint8_t *data, size_t size) {
    if (reader->position < reader->header_offset) {
        uint64_t gap = reader->header_offset - reader->position;
        return gap < size ? (size_t)gap : size;
    }

    size_t missing = reader->header_size - reader->header_used;
    size_t taken = missing < size ? missing : size;
    memcpy(reader->header + reader->header_used, data, taken);
    reader->header_used += taken;
    return taken;
}

/**
 * @brief Hands the bytes of the files to the callbacks, skipping what lies between them.
 * @param reader Reader.
 * @param data Bytes.
 * @param size Number of bytes.
 * @param used Receives the number of bytes used.
 * @return false when a callback stopped the reading.
 */
static bool take_file_bytes(PackageReader *reader, const uint8_t *data, size_t size, size_t *used) {
    // What follows the last file is of no use
    if (reader->file_index >= reader->file_count) {
        *used = size;
        return true;
    }

    const PackageFile *file = &reader->files[reader->file_index];
    if (!reader->is_in_file && reader->position < file->offset) {
        uint64_t gap = file->offset - reader->position;
        *used = gap < size ? (size_t)gap : size;
        return true;
    }

    if (!reader->is_in_file) {
        if (!reader->callbacks.on_file_begin(reader->context, file->name, file->size)) return false;

        reader->is_in_file = true;
    }

    uint64_t remaining = file->offset + file->size - reader->position;
    *used = remaining < size ? (size_t)remaining : size;
    if (*used > 0 && !reader->callbacks.on_file_data(reader->context, data, *used)) return false;

    if (*used == remaining) {
        reader->is_in_file = false;
        reader->file_index++;
        if (!reader->callbacks.on_file_end(reader->context)) return false;
    }

    return true;
}

void package_reader_init(PackageReader *reader, PackageFormat format, const PackageCallbacks *callbacks, void *context) {
    memset(reader, 0, sizeof(*reader));
    reader->format = format;
    reader->callbacks = *callbacks;
    reader->context = context;
    bool is_nsp = format == PACKAGE_FORMAT_NSP;
    reader->is_failed = !gather(reader, is_nsp ? STAGE_NSP_FIXED : STAGE_XCI_CARD, 0, is_nsp ? PARTITION_FIXED_SIZE : XCI_HEADER_SIZE);
}

bool package_reader_feed(PackageReader *reader, const uint8_t *data, size_t size) {
    while (size > 0 && !reader->is_failed) {
        size_t used = 0;
        if (reader->stage == STAGE_FILES) {
            reader->is_failed = !take_file_bytes(reader, data, size, &used);
        } else {
            used = take_header_bytes(reader, data, size);
            if (reader->header_used == reader->header_size) reader->is_failed = !read_header(reader);
        }

        reader->position += used;
        data += used;
        size -= used;
    }

    // Files of size zero end without any byte
    while (!reader->is_failed && reader->stage == STAGE_FILES && reader->file_index < reader->file_count) {
        const PackageFile *file = &reader->files[reader->file_index];
        if (file->size != 0 || reader->position < file->offset) break;

        size_t used = 0;
        reader->is_failed = !take_file_bytes(reader, data, 0, &used);
    }

    return !reader->is_failed;
}

bool package_reader_is_complete(const PackageReader *reader) {
    return !reader->is_failed && reader->stage == STAGE_FILES && reader->file_index == reader->file_count;
}

void package_reader_free(PackageReader *reader) {
    free(reader->header);
    reader->header = NULL;
}

bool package_get_format(const char *name, PackageFormat *format) {
    const char *extension = strrchr(name, '.');
    if (extension == NULL) return false;

    // NSZ and XCZ are the same packages, holding NCZs: compressed NCAs
    if (strcasecmp(extension, ".nsp") == 0 || strcasecmp(extension, ".nsz") == 0) *format = PACKAGE_FORMAT_NSP;
    else if (strcasecmp(extension, ".xci") == 0 || strcasecmp(extension, ".xcz") == 0) *format = PACKAGE_FORMAT_XCI;
    else return false;

    return true;
}
