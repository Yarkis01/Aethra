#ifndef AETHRA_FEATURES_FORWARDER_PFS0_H
#define AETHRA_FEATURES_FORWARDER_PFS0_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/byte_buffer.h"

/**
 * @brief A file to put in an archive (PFS0 or RomFS).
 */
typedef struct {
    const char *name;
    const uint8_t *data;
    size_t size;
} ArchiveFile;

/**
 * @brief Builds a PFS0, the flat archive of the Switch used for executables and content metadata.
 * @param files Files of the archive, in order.
 * @param count Number of files.
 * @param out Buffer receiving the archive, after what it already holds.
 * @return true on success, false when memory runs out.
 */
bool pfs0_build(const ArchiveFile *files, int count, ByteBuffer *out);

#endif
