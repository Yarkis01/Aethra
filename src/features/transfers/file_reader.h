#ifndef AETHRA_FEATURES_TRANSFERS_FILE_READER_H
#define AETHRA_FEATURES_TRANSFERS_FILE_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/** Reads until the end of the file. */
#define FILE_READER_TO_END UINT64_MAX

/**
 * @brief Reads a file ahead in a thread of its own, so that the next block is read while the previous one is sent.
 */
typedef struct FileReader FileReader;

/**
 * @brief Starts reading a file.
 * @param file Open file, at the offset to start from. It stays the caller's: closed after file_reader_stop().
 * @param length Bytes to read, FILE_READER_TO_END for all that is left.
 * @param block_size Size of each block.
 * @return The reader, NULL when the memory is short or the thread cannot start.
 */
FileReader *file_reader_start(FILE *file, uint64_t length, size_t block_size);

/**
 * @brief Gives the next block, waiting for it when it is not read yet. The previous block is given back.
 * @param reader Reader.
 * @param data Receives the bytes, valid until the next call.
 * @param size Receives the number of bytes.
 * @return false once the end is reached or the file failed: file_reader_is_failed() tells which.
 */
bool file_reader_next(FileReader *reader, const uint8_t **data, size_t *size);

/**
 * @brief Tells whether the file could not be read up to the length asked for.
 * @param reader Reader, which gave its last block.
 * @return true when the file failed or ended too soon.
 */
bool file_reader_is_failed(const FileReader *reader);

/**
 * @brief Stops the reader, even before the end, and waits for its thread.
 * @param reader Reader, released. Safe on NULL.
 */
void file_reader_stop(FileReader *reader);

#endif
