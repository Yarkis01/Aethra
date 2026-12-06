#include "features/transfers/file_reader.h"

#include <stdlib.h>

#include <SDL.h>

#include "shared/logger.h"

/** One block is sent while the other is read. */
#define BLOCK_COUNT 2
#define THREAD_STACK_SIZE (64 * 1024)

/**
 * @brief Block read from the file.
 */
typedef struct {
    uint8_t *data;
    /** Bytes read; 0 marks the end. */
    size_t size;
} Block;

struct FileReader {
    FILE *file;
    uint64_t left;
    size_t block_size;
    Block blocks[BLOCK_COUNT];
    /** Blocks the thread may fill, and blocks filled for the caller. */
    SDL_sem *free_blocks;
    SDL_sem *filled_blocks;
    /** Next block given to the caller. */
    int next_block;
    /** The caller holds a block, given back by its next call. */
    bool is_block_held;
    /** The last block was given: the end or a failure. */
    bool is_ended;
    SDL_atomic_t is_failed;
    SDL_atomic_t is_stopping;
    SDL_Thread *thread;
};

/**
 * @brief Thread of the reader: fills the free blocks in turn until the end, a failure or a stop.
 * @param data Reader.
 * @return 0.
 */
static int run_reader(void *data) {
    FileReader *reader = data;
    bool is_to_end = reader->left == FILE_READER_TO_END;
    int index = 0;

    // The empty block that ends the reading is given like the others
    for (size_t size = 1; size > 0; index = (index + 1) % BLOCK_COUNT) {
        SDL_SemWait(reader->free_blocks);
        if (SDL_AtomicGet(&reader->is_stopping) != 0) break;

        Block *block = &reader->blocks[index];
        size_t wanted = !is_to_end && reader->left < reader->block_size ? (size_t)reader->left : reader->block_size;
        size = wanted > 0 ? fread(block->data, 1, wanted, reader->file) : 0;
        if (!is_to_end) reader->left -= size;

        // The file fails when it cannot be read, or ends before the length asked for
        bool is_too_short = !is_to_end && size < wanted;
        if (ferror(reader->file) || is_too_short) SDL_AtomicSet(&reader->is_failed, 1);

        block->size = size;
        SDL_SemPost(reader->filled_blocks);
    }

    return 0;
}

FileReader *file_reader_start(FILE *file, uint64_t length, size_t block_size) {
    FileReader *reader = calloc(1, sizeof(FileReader));
    if (reader == NULL) return NULL;

    reader->file = file;
    reader->left = length;
    reader->block_size = block_size;
    reader->free_blocks = SDL_CreateSemaphore(BLOCK_COUNT);
    reader->filled_blocks = SDL_CreateSemaphore(0);
    bool is_ready = reader->free_blocks != NULL && reader->filled_blocks != NULL;
    for (int index = 0; index < BLOCK_COUNT && is_ready; index++) {
        reader->blocks[index].data = malloc(block_size);
        is_ready = reader->blocks[index].data != NULL;
    }

    if (is_ready) reader->thread = SDL_CreateThreadWithStackSize(run_reader, "file_reader", THREAD_STACK_SIZE, reader);
    if (reader->thread == NULL) {
        if (is_ready) LOG_ERROR("Reader: cannot start the thread: %s", SDL_GetError());
        file_reader_stop(reader);
        return NULL;
    }

    return reader;
}

bool file_reader_next(FileReader *reader, const uint8_t **data, size_t *size) {
    if (reader->is_ended) return false;

    if (reader->is_block_held) SDL_SemPost(reader->free_blocks);
    reader->is_block_held = false;

    SDL_SemWait(reader->filled_blocks);
    Block *block = &reader->blocks[reader->next_block];
    reader->next_block = (reader->next_block + 1) % BLOCK_COUNT;

    if (block->size == 0) {
        reader->is_ended = true;
        return false;
    }

    reader->is_block_held = true;
    *data = block->data;
    *size = block->size;
    return true;
}

bool file_reader_is_failed(const FileReader *reader) {
    return SDL_AtomicGet((SDL_atomic_t *)&reader->is_failed) != 0;
}

void file_reader_stop(FileReader *reader) {
    if (reader == NULL) return;

    // The thread waits for a free block: one more lets it see the stop
    if (reader->thread != NULL) {
        SDL_AtomicSet(&reader->is_stopping, 1);
        SDL_SemPost(reader->free_blocks);
        SDL_WaitThread(reader->thread, NULL);
    }

    for (int index = 0; index < BLOCK_COUNT; index++) free(reader->blocks[index].data);
    if (reader->free_blocks != NULL) SDL_DestroySemaphore(reader->free_blocks);
    if (reader->filled_blocks != NULL) SDL_DestroySemaphore(reader->filled_blocks);
    free(reader);
}
