#ifndef AETHRA_PLATFORM_ALBUM_H
#define AETHRA_PLATFORM_ALBUM_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Size of the id the system gives an album file. */
#define PLATFORM_ALBUM_ID_SIZE 0x18

/**
 * @brief Screenshot or video of the album, on the microSD or in the console memory.
 */
typedef struct {
    /** Id of the file for the album service. */
    uint8_t id[PLATFORM_ALBUM_ID_SIZE];
    /** Game it was taken in. */
    uint64_t application_id;
    /** Size of the JPEG, or of the MP4 for a video. */
    uint64_t size;
    bool is_video;
    // When it was taken, as the console clock read it
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    /** Number of the file among those taken in the same second, 0 for the first. */
    uint8_t index;
} PlatformAlbumFile;

/**
 * @brief Opens the album service. Each call must be followed by platform_album_close().
 * @return false when it cannot be opened, always on desktop.
 */
bool platform_album_open(void);

/**
 * @brief Closes the album service, and the file it was reading.
 */
void platform_album_close(void);

/**
 * @brief Lists the screenshots and videos of the microSD and of the console memory.
 * @param files Receives the files, to release with free(); NULL when there are none.
 * @return Number of files.
 */
int platform_album_list(PlatformAlbumFile **files);

/**
 * @brief Reads a part of an album file.
 * @param file File.
 * @param offset Where the part starts.
 * @param buffer Buffer receiving the bytes.
 * @param size Number of bytes, within the size of the file.
 * @return false when it cannot be read.
 */
bool platform_album_read(const PlatformAlbumFile *file, uint64_t offset, void *buffer, size_t size);

#endif
