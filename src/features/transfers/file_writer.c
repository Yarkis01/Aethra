// Sizes and offsets of files past 2 GB, on Windows as well
#define _FILE_OFFSET_BITS 64

#include "features/transfers/file_writer.h"

#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif

#include <SDL.h>

#include "platform/platform.h"
#include "shared/logger.h"

/** One block is filled while the other is written. */
#define BLOCK_COUNT 2
#define THREAD_STACK_SIZE (64 * 1024)
/** Name of the first part of a concatenation file. */
#define FIRST_PART_NAME "00"
#define TEMPORARY_SUFFIX ".part"

struct FileWriter {
    FILE *file;
    /** Path of the file, NULL for a destination other than a file. */
    char *path;
    FileWriterSink sink;
    void *sink_context;
    /** Size past which the file becomes a concatenation file, 0 for none. */
    uint64_t part_size;
    /** Bytes in the file so far. */
    uint64_t position;
    /** true once the file is a concatenation file: the system then writes its parts. */
    bool is_split;

    uint8_t *blocks[BLOCK_COUNT];
    size_t sizes[BLOCK_COUNT];
    /** Next block given to the caller. */
    int next_block;
    /** Blocks the caller may fill. */
    SDL_sem *free_blocks;
    /** Blocks waiting to be written; a block of size 0 ends the thread. */
    SDL_sem *filled_blocks;
    SDL_atomic_t is_failed;
    /** Time spent writing, in performance counter ticks; read once the thread ended. */
    Uint64 write_ticks;
    SDL_Thread *thread;
};

/**
 * @brief Makes a folder.
 * @param path Path of the folder.
 * @return false when it cannot be made.
 */
static bool make_directory(const char *path) {
#ifdef _WIN32
    return _mkdir(path) == 0;
#else
    return mkdir(path, 0777) == 0;
#endif
}

/**
 * @brief Turns the file, full up to the size of a part, into a concatenation file: a folder holding it as its
 * first part "00", which the system reads as one file and grows by itself with the next parts.
 * @param writer Writer, whose file is closed then opened again at its end.
 * @return false when the file cannot be turned or opened again.
 */
static bool convert_to_concatenation(FileWriter *writer) {
    size_t length = strlen(writer->path) + sizeof(TEMPORARY_SUFFIX) + sizeof(FIRST_PART_NAME) + 1;
    char *temporary_path = malloc(length);
    char *part_path = malloc(length);
    bool is_converted = temporary_path != NULL && part_path != NULL;
    if (is_converted) {
        snprintf(temporary_path, length, "%s" TEMPORARY_SUFFIX, writer->path);
        snprintf(part_path, length, "%s/" FIRST_PART_NAME, writer->path);
    }

    bool is_closed = fclose(writer->file) == 0;
    writer->file = NULL;
    is_converted = is_converted
        && is_closed
        && rename(writer->path, temporary_path) == 0
        && make_directory(writer->path)
        && rename(temporary_path, part_path) == 0
        && platform_set_concatenation_file(writer->path);
    free(temporary_path);
    free(part_path);
    if (!is_converted) {
        LOG_ERROR("Files: %s cannot become a concatenation file", writer->path);
        return false;
    }

    writer->file = fopen(writer->path, "r+b");
    if (writer->file == NULL || fseeko(writer->file, 0, SEEK_END) != 0) {
        LOG_ERROR("Files: %s cannot be opened again as a concatenation file", writer->path);
        return false;
    }

    LOG_INFO("Files: %s goes past 4 GB, written as a concatenation file", writer->path);
    writer->is_split = true;
    return true;
}

/**
 * @brief Writes one block to the file, turning it into a concatenation file when it reaches the size of a part.
 * @param writer Writer.
 * @param data Bytes of the block.
 * @param size Number of bytes.
 * @return false when the microSD refused a write.
 */
static bool write_to_file(FileWriter *writer, const uint8_t *data, size_t size) {
    while (size > 0) {
        bool is_limited = writer->part_size > 0 && !writer->is_split;
        size_t chunk = size;
        if (is_limited && chunk > writer->part_size - writer->position) chunk = (size_t)(writer->part_size - writer->position);

        if (fwrite(data, 1, chunk, writer->file) != chunk) return false;

        writer->position += chunk;
        data += chunk;
        size -= chunk;
        if (is_limited && writer->position == writer->part_size && !convert_to_concatenation(writer)) return false;
    }

    return true;
}

/**
 * @brief Thread of the writer: writes the blocks in the order they were filled, until the block that ends it.
 * @param data Writer.
 * @return 0.
 */
static int run_writer(void *data) {
    FileWriter *writer = data;
    for (int index = 0;; index = (index + 1) % BLOCK_COUNT) {
        SDL_SemWait(writer->filled_blocks);
        size_t size = writer->sizes[index];
        if (size == 0) return 0;

        // After a failed write the blocks are only given back, so that the caller never waits forever
        if (SDL_AtomicGet(&writer->is_failed) == 0) {
            Uint64 start = SDL_GetPerformanceCounter();
            bool is_written = writer->sink != NULL
                ? writer->sink(writer->sink_context, writer->blocks[index], size)
                : write_to_file(writer, writer->blocks[index], size);
            if (!is_written) SDL_AtomicSet(&writer->is_failed, 1);
            writer->write_ticks += SDL_GetPerformanceCounter() - start;
        }

        SDL_SemPost(writer->free_blocks);
    }
}

/**
 * @brief Releases a writer, whose thread ended or never started. The file is left open.
 * @param writer Writer.
 */
static void destroy_writer(FileWriter *writer) {
    for (int index = 0; index < BLOCK_COUNT; index++) free(writer->blocks[index]);
    if (writer->free_blocks != NULL) SDL_DestroySemaphore(writer->free_blocks);
    if (writer->filled_blocks != NULL) SDL_DestroySemaphore(writer->filled_blocks);
    free(writer->path);
    free(writer);
}

/**
 * @brief Creates the blocks, the semaphores and the thread of a writer filled by the caller.
 * @param writer Writer, released on failure.
 * @param block_size Size of each block.
 * @return The writer, NULL on failure.
 */
static FileWriter *start_writer(FileWriter *writer, size_t block_size) {
    bool is_ready = true;
    for (int index = 0; index < BLOCK_COUNT; index++) {
        writer->blocks[index] = malloc(block_size);
        is_ready = is_ready && writer->blocks[index] != NULL;
    }

    writer->free_blocks = SDL_CreateSemaphore(BLOCK_COUNT);
    writer->filled_blocks = SDL_CreateSemaphore(0);
    is_ready = is_ready && writer->free_blocks != NULL && writer->filled_blocks != NULL;
    if (is_ready) writer->thread = SDL_CreateThreadWithStackSize(run_writer, "file_writer", THREAD_STACK_SIZE, writer);

    if (writer->thread == NULL) {
        if (is_ready) LOG_ERROR("Files: cannot start the writer: %s", SDL_GetError());
        destroy_writer(writer);
        return NULL;
    }

    return writer;
}

FileWriter *file_writer_start_file(FILE *file, const char *path, uint64_t part_size, uint64_t position, size_t block_size) {
    FileWriter *writer = calloc(1, sizeof(FileWriter));
    if (writer == NULL) return NULL;

    writer->file = file;
    writer->path = strdup(path);
    writer->part_size = part_size;
    writer->position = position;
    // Past the size of a part, the file already is a concatenation file
    writer->is_split = part_size > 0 && position > part_size;
    if (writer->path == NULL) {
        destroy_writer(writer);
        return NULL;
    }

    return start_writer(writer, block_size);
}

FileWriter *file_writer_start_sink(FileWriterSink sink, void *context, size_t block_size) {
    FileWriter *writer = calloc(1, sizeof(FileWriter));
    if (writer == NULL) return NULL;

    writer->sink = sink;
    writer->sink_context = context;
    return start_writer(writer, block_size);
}

uint8_t *file_writer_acquire(FileWriter *writer) {
    SDL_SemWait(writer->free_blocks);
    return writer->blocks[writer->next_block];
}

void file_writer_commit(FileWriter *writer, size_t size) {
    if (size == 0) {
        SDL_SemPost(writer->free_blocks);
        return;
    }

    writer->sizes[writer->next_block] = size;
    writer->next_block = (writer->next_block + 1) % BLOCK_COUNT;
    SDL_SemPost(writer->filled_blocks);
}

bool file_writer_is_failed(FileWriter *writer) {
    return SDL_AtomicGet(&writer->is_failed) != 0;
}

void file_writer_cancel(FileWriter *writer) {
    // The thread gives the blocks back without writing them once a write is marked as failed
    SDL_AtomicSet(&writer->is_failed, 1);
}

bool file_writer_finish(FileWriter *writer, double *write_seconds) {
    if (writer == NULL) return false;

    // An empty block ends the thread, once the blocks before it are written
    file_writer_acquire(writer);
    writer->sizes[writer->next_block] = 0;
    SDL_SemPost(writer->filled_blocks);
    SDL_WaitThread(writer->thread, NULL);

    bool is_done = SDL_AtomicGet(&writer->is_failed) == 0;
    // fclose writes what the library still holds, so it can fail as well; the writer may have opened the file again
    if (writer->file != NULL) is_done = fclose(writer->file) == 0 && is_done;
    if (write_seconds != NULL) *write_seconds = (double)writer->write_ticks / (double)SDL_GetPerformanceFrequency();

    destroy_writer(writer);
    return is_done;
}
