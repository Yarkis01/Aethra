#include "platform/album.h"

#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "shared/logger.h"

/** Videos are read by blocks of this size, at offsets aligned on it: the service takes nothing else. */
#define MOVIE_BLOCK_SIZE 0x40000

_Static_assert(sizeof(CapsAlbumFileId) == PLATFORM_ALBUM_ID_SIZE, "An album file id is 0x18 bytes");

/**
 * @brief Album file being read: a screenshot is loaded whole, a video read block by block from a stream.
 */
typedef struct {
    bool is_open;
    bool has_file;
    CapsAlbumFileId id;
    bool is_video;
    uint8_t *image;
    uint64_t image_size;
    u64 stream;
    uint8_t *block;
    /** Offset of the block read, -1 before the first. */
    int64_t block_offset;
} AlbumReader;

static AlbumReader s_album;

/**
 * @brief Releases the file being read.
 */
static void release_file(void) {
    if (s_album.has_file && s_album.is_video) capsaCloseAlbumMovieStream(s_album.stream);
    free(s_album.image);
    free(s_album.block);
    s_album.image = NULL;
    s_album.block = NULL;
    s_album.has_file = false;
}

/**
 * @brief Gets ready to read a file, unless it is the one being read.
 * @param file File.
 * @return false when it cannot be opened.
 */
static bool select_file(const PlatformAlbumFile *file) {
    if (s_album.has_file && memcmp(&s_album.id, file->id, sizeof(s_album.id)) == 0) return true;

    release_file();
    memcpy(&s_album.id, file->id, sizeof(s_album.id));
    s_album.is_video = file->is_video;

    Result result;
    if (file->is_video) {
        s_album.block = malloc(MOVIE_BLOCK_SIZE);
        s_album.block_offset = -1;
        result = s_album.block != NULL ? capsaOpenAlbumMovieStream(&s_album.stream, &s_album.id) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    } else {
        s_album.image = malloc(file->size);
        result = s_album.image != NULL ? capsaLoadAlbumFile(&s_album.id, &s_album.image_size, s_album.image, file->size) : MAKERESULT(Module_Libnx, LibnxError_OutOfMemory);
    }

    if (R_FAILED(result)) {
        LOG_ERROR("Album: cannot open a file (0x%X)", result);
        free(s_album.image);
        free(s_album.block);
        s_album.image = NULL;
        s_album.block = NULL;
        return false;
    }

    s_album.has_file = true;
    return true;
}

/**
 * @brief Reads a part of a video, through the blocks the service reads.
 * @param offset Where the part starts.
 * @param buffer Buffer receiving the bytes.
 * @param size Number of bytes.
 * @return false when a block cannot be read.
 */
static bool read_video(uint64_t offset, uint8_t *buffer, size_t size) {
    while (size > 0) {
        int64_t block_offset = (int64_t)(offset & ~(uint64_t)(MOVIE_BLOCK_SIZE - 1));
        if (block_offset != s_album.block_offset) {
            u64 read = 0;
            Result result = capsaReadMovieDataFromAlbumMovieReadStream(s_album.stream, block_offset, s_album.block, MOVIE_BLOCK_SIZE, &read);
            if (R_FAILED(result)) {
                LOG_ERROR("Album: cannot read a video (0x%X)", result);
                return false;
            }

            s_album.block_offset = block_offset;
        }

        size_t start = (size_t)(offset - (uint64_t)block_offset);
        size_t part = MOVIE_BLOCK_SIZE - start < size ? MOVIE_BLOCK_SIZE - start : size;
        memcpy(buffer, s_album.block + start, part);
        buffer += part;
        offset += part;
        size -= part;
    }

    return true;
}

/**
 * @brief Gets the size of a video: its MP4 alone, without the image the album adds at its end.
 * @param id File.
 * @param size Receives the size.
 * @return false when it cannot be read.
 */
static bool read_video_size(const CapsAlbumFileId *id, uint64_t *size) {
    u64 stream = 0;
    if (R_FAILED(capsaOpenAlbumMovieStream(&stream, id))) return false;

    u64 movie_size = 0;
    bool is_read = R_SUCCEEDED(capsaGetAlbumMovieStreamSize(stream, &movie_size));
    capsaCloseAlbumMovieStream(stream);
    *size = movie_size;
    return is_read;
}

/**
 * @brief Appends the screenshots and videos of one storage.
 * @param storage Storage.
 * @param files List, grown.
 * @param count Number of files in the list, updated.
 */
static void list_storage(CapsAlbumStorage storage, PlatformAlbumFile **files, int *count) {
    u8 flags = CapsAlbumFileContentsFlag_ScreenShot | CapsAlbumFileContentsFlag_Movie;
    u64 total = 0;
    if (R_FAILED(capsaGetAlbumFileCountEx0(storage, flags, &total)) || total == 0) return;

    CapsAlbumEntry *entries = malloc(total * sizeof(CapsAlbumEntry));
    PlatformAlbumFile *grown = realloc(*files, ((size_t)*count + total) * sizeof(PlatformAlbumFile));
    u64 listed = 0;
    if (grown != NULL) *files = grown;
    if (entries == NULL || grown == NULL || R_FAILED(capsaGetAlbumFileListEx0(storage, flags, &listed, entries, total))) {
        free(entries);
        return;
    }

    for (u64 index = 0; index < listed; index++) {
        const CapsAlbumEntry *entry = &entries[index];
        bool is_video = entry->file_id.content == CapsAlbumFileContents_Movie;
        if (!is_video && entry->file_id.content != CapsAlbumFileContents_ScreenShot) continue;

        PlatformAlbumFile *file = &(*files)[*count];
        uint64_t size = entry->size;
        if (is_video && !read_video_size(&entry->file_id, &size)) continue;

        const CapsAlbumFileDateTime *date = &entry->file_id.datetime;
        *file = (PlatformAlbumFile){
            .application_id = entry->file_id.application_id,
            .size = size,
            .is_video = is_video,
            .year = date->year,
            .month = date->month,
            .day = date->day,
            .hour = date->hour,
            .minute = date->minute,
            .second = date->second,
            .index = date->id,
        };
        memcpy(file->id, &entry->file_id, PLATFORM_ALBUM_ID_SIZE);
        (*count)++;
    }

    free(entries);
}

bool platform_album_open(void) {
    if (s_album.is_open) return true;

    Result result = capsaInitialize();
    if (R_FAILED(result)) {
        LOG_ERROR("Album: cannot open the service (0x%X)", result);
        return false;
    }

    s_album = (AlbumReader){ .is_open = true };
    return true;
}

void platform_album_close(void) {
    if (!s_album.is_open) return;

    release_file();
    capsaExit();
    s_album = (AlbumReader){ 0 };
}

int platform_album_list(PlatformAlbumFile **files) {
    *files = NULL;
    if (!s_album.is_open) return 0;

    int count = 0;
    list_storage(CapsAlbumStorage_Nand, files, &count);
    list_storage(CapsAlbumStorage_Sd, files, &count);
    return count;
}

bool platform_album_read(const PlatformAlbumFile *file, uint64_t offset, void *buffer, size_t size) {
    if (!s_album.is_open || !select_file(file)) return false;

    if (s_album.is_video) return read_video(offset, buffer, size);

    if (offset + size > s_album.image_size) return false;
    memcpy(buffer, s_album.image + offset, size);
    return true;
}
