#ifndef AETHRA_FEATURES_INSTALL_NCZ_READER_H
#define AETHRA_FEATURES_INSTALL_NCZ_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Bytes at the start of an NCA kept as they are in an NCZ: its header, still encrypted. */
#define NCZ_HEADER_SIZE 0x4000

/**
 * @brief Receives the bytes of the NCA rebuilt from an NCZ, in order.
 * @param context Pointer given to ncz_reader_create().
 * @param data Bytes of the NCA.
 * @param size Number of bytes.
 * @return false to stop the reading.
 */
typedef bool (*NczOutput)(void *context, const uint8_t *data, size_t size);

/**
 * @brief Rebuilds an NCA from an NCZ, the compressed NCA of an NSZ or an XCZ, as its bytes come: the header is kept,
 * the rest is decompressed with zstd, then encrypted again with the keys of its sections. The NCZ may be solid (one
 * zstd stream) or cut into blocks compressed apart.
 */
typedef struct NczReader NczReader;

/**
 * @brief Starts the reading of an NCZ.
 * @param output Function receiving the bytes of the NCA. The size of the NCA is known before the first call.
 * @param context Pointer handed to the output.
 * @return The reader, NULL when the memory is short.
 */
NczReader *ncz_reader_create(NczOutput output, void *context);

/**
 * @brief Reads the next bytes of the NCZ.
 * @param reader Reader.
 * @param data Bytes, following the ones given before.
 * @param size Number of bytes.
 * @return false when the NCZ is not valid, cannot be decompressed, or the output stopped the reading.
 */
bool ncz_reader_feed(NczReader *reader, const uint8_t *data, size_t size);

/**
 * @brief Gets the size of the NCA, given by the end of its last section.
 * @param reader Reader.
 * @return The size, 0 until the sections are read.
 */
uint64_t ncz_reader_get_size(const NczReader *reader);

/**
 * @brief Tells whether the whole NCA was rebuilt.
 * @param reader Reader.
 * @return true once every byte of the NCA went to the output.
 */
bool ncz_reader_is_complete(const NczReader *reader);

/**
 * @brief Releases the reader.
 * @param reader Reader, released. Safe on NULL.
 */
void ncz_reader_free(NczReader *reader);

#endif
