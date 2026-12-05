#ifndef AETHRA_FEATURES_FORWARDER_NCA_H
#define AETHRA_FEATURES_FORWARDER_NCA_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/byte_buffer.h"

/** Size of the header of an NCA, the only part that is encrypted in the NCAs Aethra builds. */
#define NCA_HEADER_SIZE 0xC00

/** Size of the sectors the header is encrypted by. */
#define NCA_HEADER_SECTOR_SIZE 0x200

/** Most file system sections of an NCA. */
#define NCA_MAX_SECTIONS 4

/** Positions and sizes in the header are counted in units of this size. */
#define NCA_MEDIA_UNIT 0x200

/** Offset of the first file system header, then one every NCA_HEADER_SECTOR_SIZE bytes. */
#define NCA_FS_HEADER_OFFSET 0x400

/**
 * @brief Kind of content an NCA holds, as written in its header.
 */
typedef enum {
    NCA_CONTENT_PROGRAM = 0,
    NCA_CONTENT_META = 1,
    NCA_CONTENT_CONTROL = 2,
} NcaContentType;

/**
 * @brief Kind of file system of a section.
 */
typedef enum {
    /** A PFS0, checked by a table of SHA-256 hashes. */
    NCA_SECTION_PFS0,
    /** A RomFS, checked by a tree of SHA-256 hashes (IVFC). */
    NCA_SECTION_ROMFS,
} NcaSectionType;

/**
 * @brief A file system to put in an NCA, already built.
 */
typedef struct {
    NcaSectionType type;
    const uint8_t *data;
    size_t size;
    /** Block size of the hash table of a PFS0, 0 for the default (0x1000). Unused for a RomFS. */
    uint32_t hash_block_size;
} NcaSection;

/**
 * @brief Builds an NCA, the container of every content installed on the Switch, with its header in clear.
 *
 * Sections are left unencrypted and checked by their hashes. The header still has to be encrypted
 * before the NCA is installed, and its signatures are left empty: the console only accepts it with sigpatches.
 *
 * @param type Kind of content.
 * @param program_id Title the content belongs to.
 * @param sections File systems of the NCA, in order.
 * @param count Number of sections, at most NCA_MAX_SECTIONS.
 * @param out Empty buffer receiving the NCA.
 * @return true on success, false when memory runs out or there are too many sections.
 */
bool nca_build(NcaContentType type, uint64_t program_id, const NcaSection *sections, int count, ByteBuffer *out);

#endif
