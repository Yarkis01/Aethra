#ifndef AETHRA_FEATURES_TRANSFERS_FILE_WRITER_H
#define AETHRA_FEATURES_TRANSFERS_FILE_WRITER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/**
 * @brief Destination of the blocks other than a file, such as an installation.
 * @param context Context given to file_writer_start_sink().
 * @param data Bytes of the block.
 * @param size Number of bytes.
 * @return false when the destination refused them.
 */
typedef bool (*FileWriterSink)(void *context, const uint8_t *data, size_t size);

/**
 * @brief Writes blocks in a thread of their own, so that the next block is received while the previous one is written:
 * a slow write of the microSD would otherwise stop the PC and make the speed drop.
 */
typedef struct FileWriter FileWriter;

/**
 * @brief Starts writing a file. A file reaching the size of a part becomes a concatenation file, as the FAT32 of the
 * microSD stops at 4 GB.
 * @param file Open file, where the writes start. Closed by file_writer_finish(), unless the start fails.
 * @param path Path of the file, to turn it into a concatenation file; copied.
 * @param part_size Size past which the file becomes a concatenation file, 0 for none.
 * @param position Bytes already in the file before the writes.
 * @param block_size Size of each block.
 * @return The writer, NULL when the memory is short or the thread cannot start.
 */
FileWriter *file_writer_start_file(FILE *file, const char *path, uint64_t part_size, uint64_t position, size_t block_size);

/**
 * @brief Starts giving the blocks to a destination other than a file.
 * @param sink Destination, called from the thread of the writer.
 * @param context Context given to the destination.
 * @param block_size Size of each block.
 * @return The writer, NULL when the memory is short or the thread cannot start.
 */
FileWriter *file_writer_start_sink(FileWriterSink sink, void *context, size_t block_size);

/**
 * @brief Gets a free block to fill, waiting while both are being written.
 * @param writer Writer.
 * @return A block of the size given at the start.
 */
uint8_t *file_writer_acquire(FileWriter *writer);

/**
 * @brief Queues the block got from file_writer_acquire() for writing.
 * @param writer Writer.
 * @param size Bytes filled; 0 gives the block back without writing it.
 */
void file_writer_commit(FileWriter *writer, size_t size);

/**
 * @brief Tells whether a write failed. The blocks queued after it are dropped.
 * @param writer Writer.
 * @return true once a write failed.
 */
bool file_writer_is_failed(FileWriter *writer);

/**
 * @brief Drops the blocks still queued instead of writing them, for a transfer given up: file_writer_finish() then
 * returns false at once, after the block being written.
 * @param writer Writer.
 */
void file_writer_cancel(FileWriter *writer);

/**
 * @brief Writes the blocks still queued, waits for the thread and closes the file.
 * @param writer Writer, released. Safe on NULL.
 * @param write_seconds Receives the time spent writing; may be NULL.
 * @return true when every block was written and the file closed without error.
 */
bool file_writer_finish(FileWriter *writer, double *write_seconds);

#endif
