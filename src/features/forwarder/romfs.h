#ifndef AETHRA_FEATURES_FORWARDER_ROMFS_H
#define AETHRA_FEATURES_FORWARDER_ROMFS_H

#include <stdbool.h>
#include <stdint.h>

#include "features/forwarder/pfs0.h"
#include "shared/byte_buffer.h"

/** Value of an empty link in the tables of a RomFS. */
#define ROMFS_NO_ENTRY 0xFFFFFFFFu

/** Size of the header of a RomFS. */
#define ROMFS_HEADER_SIZE 0x50

/**
 * @brief Computes the hash a RomFS uses to find an entry by its name.
 * @param parent Offset of the entry of the parent folder.
 * @param name Name of the entry.
 * @return The hash.
 */
uint32_t romfs_hash_name(uint32_t parent, const char *name);

/**
 * @brief Gets the number of buckets of a RomFS hash table for a number of entries.
 * @param entry_count Number of entries.
 * @return The number of buckets.
 */
uint32_t romfs_get_bucket_count(uint32_t entry_count);

/**
 * @brief Builds a RomFS, the read-only file system of the Switch, holding files in its root folder only.
 * @param files Files of the root folder, with names without any '/'.
 * @param count Number of files.
 * @param out Buffer receiving the file system, after what it already holds.
 * @return true on success, false when memory runs out.
 */
bool romfs_build(const ArchiveFile *files, int count, ByteBuffer *out);

#endif
