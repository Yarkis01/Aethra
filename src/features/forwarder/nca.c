#include "features/forwarder/nca.h"

#include <stdlib.h>
#include <string.h>

#include "shared/sha256.h"

#define NCA_MAGIC "NCA3"

/** SDK version written in the header; the console refuses NCAs older than 0x000B0000. */
#define NCA_SDK_ADDON_VERSION 0x000C1100

#define FS_HEADER_VERSION 2
#define FS_TYPE_ROMFS 0
#define FS_TYPE_PFS0 1
#define HASH_TYPE_HIERARCHICAL_SHA256 2
#define HASH_TYPE_HIERARCHICAL_INTEGRITY 3
#define ENCRYPTION_TYPE_NONE 1

/** Default block size of the hash table of a PFS0 section. */
#define PFS0_HASH_BLOCK_SIZE 0x1000

/** Alignment of the PFS0 after its hash table. */
#define PFS0_HASH_TABLE_ALIGNMENT 0x200

#define IVFC_MAGIC "IVFC"
#define IVFC_VERSION 0x20000

/** Levels of hashes above the RomFS, which is the last level. */
#define IVFC_LEVEL_COUNT 6

/** Block size of every level, as a power of two (0x4000 bytes). */
#define IVFC_BLOCK_SIZE_LOG2 14
#define IVFC_BLOCK_SIZE (1u << IVFC_BLOCK_SIZE_LOG2)

// Offsets in the NCA header
#define HEADER_MAGIC 0x200
#define HEADER_CONTENT_TYPE 0x205
#define HEADER_CONTENT_SIZE 0x208
#define HEADER_PROGRAM_ID 0x210
#define HEADER_SDK_ADDON_VERSION 0x21C
#define HEADER_FS_ENTRIES 0x240
#define HEADER_FS_HEADER_HASHES 0x280

// Offsets in a file system header
#define FS_VERSION 0x0
#define FS_TYPE 0x2
#define FS_HASH_TYPE 0x3
#define FS_ENCRYPTION_TYPE 0x4
#define FS_HASH_DATA 0x8

/**
 * @brief Adds a PFS0 section: a table of the hashes of its blocks, then the PFS0.
 * @param section PFS0 to add.
 * @param out Buffer of the NCA.
 * @param fs_header File system header to fill.
 */
static void append_pfs0_section(const NcaSection *section, ByteBuffer *out, uint8_t *fs_header) {
    size_t block_size = section->hash_block_size != 0 ? section->hash_block_size : PFS0_HASH_BLOCK_SIZE;
    size_t block_count = (section->size + block_size - 1) / block_size;
    size_t hash_table_size = block_count * SHA256_SIZE;
    size_t pfs0_offset = byte_align(hash_table_size, PFS0_HASH_TABLE_ALIGNMENT);

    size_t table_start = out->size;
    for (size_t block = 0; block < block_count; block++) {
        // The last block is hashed with its real size
        size_t offset = block * block_size;
        size_t size = section->size - offset < block_size ? section->size - offset : block_size;
        uint8_t hash[SHA256_SIZE];
        sha256_calculate(section->data + offset, size, hash);
        byte_buffer_append(out, hash, sizeof(hash));
    }
    byte_buffer_append_zeros(out, pfs0_offset - hash_table_size);
    byte_buffer_append(out, section->data, section->size);
    if (out->is_failed) return;

    fs_header[FS_TYPE] = FS_TYPE_PFS0;
    fs_header[FS_HASH_TYPE] = HASH_TYPE_HIERARCHICAL_SHA256;

    uint8_t *hash_data = fs_header + FS_HASH_DATA;
    sha256_calculate(out->data + table_start, hash_table_size, hash_data);
    byte_write_u32(hash_data + 0x20, (uint32_t)block_size);
    byte_write_u32(hash_data + 0x24, 2);
    // Layer 0 is the hash table, layer 1 the PFS0
    byte_write_u64(hash_data + 0x28, 0);
    byte_write_u64(hash_data + 0x30, hash_table_size);
    byte_write_u64(hash_data + 0x38, pfs0_offset);
    byte_write_u64(hash_data + 0x40, section->size);
}

/**
 * @brief Hashes each block of a level, zero padded to a full block.
 * @param level Data of the level.
 * @param size Size of the data.
 * @param hashes Buffer receiving one hash per block.
 */
static void hash_ivfc_level(const uint8_t *level, size_t size, uint8_t *hashes) {
    uint8_t block[IVFC_BLOCK_SIZE];
    for (size_t offset = 0; offset < size; offset += IVFC_BLOCK_SIZE) {
        size_t length = size - offset < IVFC_BLOCK_SIZE ? size - offset : IVFC_BLOCK_SIZE;
        memcpy(block, level + offset, length);
        memset(block + length, 0, IVFC_BLOCK_SIZE - length);
        sha256_calculate(block, IVFC_BLOCK_SIZE, hashes);
        hashes += SHA256_SIZE;
    }
}

/**
 * @brief Adds a RomFS section: 5 levels of hashes, each hashing the blocks of the next one, then the RomFS.
 * @param section RomFS to add.
 * @param out Buffer of the NCA.
 * @param fs_header File system header to fill.
 */
static void append_romfs_section(const NcaSection *section, ByteBuffer *out, uint8_t *fs_header) {
    // Sizes from the RomFS up: each level holds one hash per block of the level below it
    size_t sizes[IVFC_LEVEL_COUNT];
    sizes[IVFC_LEVEL_COUNT - 1] = section->size;
    for (int level = IVFC_LEVEL_COUNT - 2; level >= 0; level--) {
        sizes[level] = (sizes[level + 1] + IVFC_BLOCK_SIZE - 1) / IVFC_BLOCK_SIZE * SHA256_SIZE;
    }

    // Each level starts on a block boundary
    size_t offsets[IVFC_LEVEL_COUNT];
    size_t total_size = 0;
    for (int level = 0; level < IVFC_LEVEL_COUNT; level++) {
        offsets[level] = total_size;
        total_size = byte_align(total_size + sizes[level], IVFC_BLOCK_SIZE);
    }

    size_t start = out->size;
    byte_buffer_append_zeros(out, total_size);
    if (out->is_failed) return;

    uint8_t *data = out->data + start;
    memcpy(data + offsets[IVFC_LEVEL_COUNT - 1], section->data, section->size);
    for (int level = IVFC_LEVEL_COUNT - 2; level >= 0; level--) {
        hash_ivfc_level(data + offsets[level + 1], sizes[level + 1], data + offsets[level]);
    }

    fs_header[FS_TYPE] = FS_TYPE_ROMFS;
    fs_header[FS_HASH_TYPE] = HASH_TYPE_HIERARCHICAL_INTEGRITY;

    uint8_t *hash_data = fs_header + FS_HASH_DATA;
    memcpy(hash_data, IVFC_MAGIC, 4);
    byte_write_u32(hash_data + 0x04, IVFC_VERSION);
    byte_write_u32(hash_data + 0x08, SHA256_SIZE);
    // The master hash counts as one more layer
    byte_write_u32(hash_data + 0x0C, IVFC_LEVEL_COUNT + 1);
    for (int level = 0; level < IVFC_LEVEL_COUNT; level++) {
        uint8_t *info = hash_data + 0x10 + level * 0x18;
        byte_write_u64(info, offsets[level]);
        byte_write_u64(info + 0x08, sizes[level]);
        byte_write_u32(info + 0x10, IVFC_BLOCK_SIZE_LOG2);
    }
    hash_ivfc_level(data + offsets[0], sizes[0], hash_data + 0xC0);
}

bool nca_build(NcaContentType type, uint64_t program_id, const NcaSection *sections, int count, ByteBuffer *out) {
    if (count < 1 || count > NCA_MAX_SECTIONS) return false;

    byte_buffer_append_zeros(out, NCA_HEADER_SIZE);
    for (int index = 0; index < count; index++) {
        size_t section_start = out->size;
        // The header may move when the buffer grows: the file system header is filled in a copy
        uint8_t fs_header[NCA_HEADER_SECTOR_SIZE] = { 0 };
        byte_write_u16(fs_header + FS_VERSION, FS_HEADER_VERSION);
        fs_header[FS_ENCRYPTION_TYPE] = ENCRYPTION_TYPE_NONE;

        if (sections[index].type == NCA_SECTION_PFS0) append_pfs0_section(&sections[index], out, fs_header);
        else append_romfs_section(&sections[index], out, fs_header);

        byte_buffer_align(out, NCA_MEDIA_UNIT);
        if (out->is_failed) return false;

        uint8_t *header = out->data;
        memcpy(header + NCA_FS_HEADER_OFFSET + index * NCA_HEADER_SECTOR_SIZE, fs_header, sizeof(fs_header));
        uint8_t *entry = header + HEADER_FS_ENTRIES + index * 0x10;
        byte_write_u32(entry, (uint32_t)(section_start / NCA_MEDIA_UNIT));
        byte_write_u32(entry + 0x4, (uint32_t)(out->size / NCA_MEDIA_UNIT));
        // Marks the entry as used
        entry[0x8] = 1;
        sha256_calculate(fs_header, sizeof(fs_header), header + HEADER_FS_HEADER_HASHES + index * SHA256_SIZE);
    }

    uint8_t *header = out->data;
    memcpy(header + HEADER_MAGIC, NCA_MAGIC, 4);
    header[HEADER_CONTENT_TYPE] = (uint8_t)type;
    byte_write_u64(header + HEADER_CONTENT_SIZE, out->size);
    byte_write_u64(header + HEADER_PROGRAM_ID, program_id);
    byte_write_u32(header + HEADER_SDK_ADDON_VERSION, NCA_SDK_ADDON_VERSION);
    return true;
}
