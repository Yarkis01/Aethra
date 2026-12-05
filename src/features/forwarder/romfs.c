#include "features/forwarder/romfs.h"

#include <string.h>

/** The file data starts after the header, padded to this size. */
#define ROMFS_DATA_OFFSET 0x200

/** Alignment of each file in the data. */
#define ROMFS_FILE_ALIGNMENT 0x10

#define ROMFS_DIRECTORY_ENTRY_SIZE 0x18
#define ROMFS_FILE_ENTRY_SIZE 0x20

/** Starting value of the name hash. */
#define ROMFS_HASH_SEED 123456789u

/** The root folder is the first entry of the folder table. */
#define ROOT_DIRECTORY_OFFSET 0

uint32_t romfs_hash_name(uint32_t parent, const char *name) {
    uint32_t hash = parent ^ ROMFS_HASH_SEED;
    for (const unsigned char *character = (const unsigned char *)name; *character != '\0'; character++) {
        hash = (hash >> 5) | (hash << 27);
        hash ^= *character;
    }

    return hash;
}

uint32_t romfs_get_bucket_count(uint32_t entry_count) {
    if (entry_count < 3) return 3;
    if (entry_count < 19) return entry_count | 1;

    // Larger tables use a count that no small prime divides
    static const uint32_t SMALL_PRIMES[] = { 2, 3, 5, 7, 11, 13, 17 };
    uint32_t count = entry_count;
    for (;;) {
        bool is_divisible = false;
        for (size_t index = 0; index < sizeof(SMALL_PRIMES) / sizeof(SMALL_PRIMES[0]); index++) {
            if (count % SMALL_PRIMES[index] == 0) is_divisible = true;
        }
        if (!is_divisible) return count;
        count++;
    }
}

/**
 * @brief Gets the size of the entry of a file in the file table.
 * @param name Name of the file.
 * @return The size, its name padded to 4 bytes.
 */
static size_t get_file_entry_size(const char *name) {
    return ROMFS_FILE_ENTRY_SIZE + byte_align(strlen(name), 4);
}

/**
 * @brief Writes the hash table and the folder table, which only hold the root folder.
 * @param out Buffer to write to.
 * @param file_count Number of files in the root folder.
 */
static void write_directory_tables(ByteBuffer *out, int file_count) {
    uint32_t bucket_count = romfs_get_bucket_count(1);
    uint32_t root_bucket = romfs_hash_name(ROOT_DIRECTORY_OFFSET, "") % bucket_count;
    for (uint32_t bucket = 0; bucket < bucket_count; bucket++) {
        byte_buffer_append_u32(out, bucket == root_bucket ? ROOT_DIRECTORY_OFFSET : ROMFS_NO_ENTRY);
    }

    // The root folder is its own parent, has no name and no subfolder
    byte_buffer_append_u32(out, ROOT_DIRECTORY_OFFSET);
    byte_buffer_append_u32(out, ROMFS_NO_ENTRY);
    byte_buffer_append_u32(out, ROMFS_NO_ENTRY);
    byte_buffer_append_u32(out, file_count > 0 ? 0 : ROMFS_NO_ENTRY);
    byte_buffer_append_u32(out, ROMFS_NO_ENTRY);
    byte_buffer_append_u32(out, 0);
}

bool romfs_build(const ArchiveFile *files, int count, ByteBuffer *out) {
    size_t start = out->size;

    // Header, filled once the positions of the tables are known
    byte_buffer_append_zeros(out, ROMFS_DATA_OFFSET);

    uint64_t data_offsets[count > 0 ? count : 1];
    for (int index = 0; index < count; index++) {
        byte_buffer_align(out, ROMFS_FILE_ALIGNMENT);
        data_offsets[index] = out->size - start - ROMFS_DATA_OFFSET;
        byte_buffer_append(out, files[index].data, files[index].size);
    }
    byte_buffer_align(out, 4);

    size_t directory_hash_offset = out->size - start;
    write_directory_tables(out, count);
    size_t directory_hash_size = romfs_get_bucket_count(1) * 4;
    size_t directory_table_size = ROMFS_DIRECTORY_ENTRY_SIZE;

    // Offsets of the file entries, which link to each other
    uint32_t entry_offsets[count > 0 ? count : 1];
    uint32_t file_table_size = 0;
    for (int index = 0; index < count; index++) {
        entry_offsets[index] = file_table_size;
        file_table_size += (uint32_t)get_file_entry_size(files[index].name);
    }

    // Each bucket holds the first entry of its chain; each entry links to the next one of the same bucket
    uint32_t bucket_count = romfs_get_bucket_count((uint32_t)count);
    uint32_t buckets[bucket_count];
    uint32_t hash_next[count > 0 ? count : 1];
    for (uint32_t bucket = 0; bucket < bucket_count; bucket++) buckets[bucket] = ROMFS_NO_ENTRY;
    for (int index = 0; index < count; index++) {
        uint32_t bucket = romfs_hash_name(ROOT_DIRECTORY_OFFSET, files[index].name) % bucket_count;
        hash_next[index] = buckets[bucket];
        buckets[bucket] = entry_offsets[index];
    }

    size_t file_hash_offset = out->size - start;
    for (uint32_t bucket = 0; bucket < bucket_count; bucket++) byte_buffer_append_u32(out, buckets[bucket]);

    size_t file_table_offset = out->size - start;
    for (int index = 0; index < count; index++) {
        size_t name_length = strlen(files[index].name);
        byte_buffer_append_u32(out, ROOT_DIRECTORY_OFFSET);
        byte_buffer_append_u32(out, index + 1 < count ? entry_offsets[index + 1] : ROMFS_NO_ENTRY);
        byte_buffer_append_u64(out, data_offsets[index]);
        byte_buffer_append_u64(out, files[index].size);
        byte_buffer_append_u32(out, hash_next[index]);
        byte_buffer_append_u32(out, (uint32_t)name_length);
        byte_buffer_append(out, files[index].name, name_length);
        byte_buffer_append_zeros(out, byte_align(name_length, 4) - name_length);
    }

    if (out->is_failed) return false;

    uint8_t *header = out->data + start;
    byte_write_u64(header + 0x00, ROMFS_HEADER_SIZE);
    byte_write_u64(header + 0x08, directory_hash_offset);
    byte_write_u64(header + 0x10, directory_hash_size);
    byte_write_u64(header + 0x18, directory_hash_offset + directory_hash_size);
    byte_write_u64(header + 0x20, directory_table_size);
    byte_write_u64(header + 0x28, file_hash_offset);
    byte_write_u64(header + 0x30, (uint64_t)bucket_count * 4);
    byte_write_u64(header + 0x38, file_table_offset);
    byte_write_u64(header + 0x40, file_table_size);
    byte_write_u64(header + 0x48, ROMFS_DATA_OFFSET);
    return true;
}
