#ifndef AETHRA_FEATURES_TRANSFERS_ALBUM_INDEX_H
#define AETHRA_FEATURES_TRANSFERS_ALBUM_INDEX_H

#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "platform/album.h"

/** Longest name of a game folder or of a file of the album, terminator included. */
#define ALBUM_NAME_LENGTH 128

/**
 * @brief Game of the album, shown as a folder named after it.
 */
typedef struct {
    uint64_t application_id;
    /** Name of the game, without the characters Windows refuses; its id when it is not installed. */
    char name[ALBUM_NAME_LENGTH];
    /** Newest screenshot or video, the date of the folder. */
    time_t newest;
} AlbumGame;

/**
 * @brief Screenshots and videos of the album, sorted into the games they were taken in. Shared by FTP and MTP, which
 * both show a folder per game.
 */
typedef struct {
    PlatformAlbumFile *files;
    int file_count;
    AlbumGame *games;
    int game_count;
} AlbumIndex;

/**
 * @brief Lists the album again, through the album service opened by the caller.
 * @param index Index, emptied first; filled with nothing when the album cannot be listed.
 */
void album_index_build(AlbumIndex *index);

/**
 * @brief Releases what the index holds, and empties it.
 * @param index Index.
 */
void album_index_free(AlbumIndex *index);

/**
 * @brief Finds a game from the name of its folder.
 * @param index Index.
 * @param name Name of the folder.
 * @return Index of the game, -1 when none has this name.
 */
int album_index_find_game(const AlbumIndex *index, const char *name);

/**
 * @brief Finds a file of a game from its name.
 * @param index Index.
 * @param game Index of the game.
 * @param name Name of the file, as album_format_file_name() writes it.
 * @return Index of the file, -1 when the game has none of this name.
 */
int album_index_find_file(const AlbumIndex *index, int game, const char *name);

/**
 * @brief Converts the date of an album file, read on the console clock, to seconds since 1970, counted as UTC like the
 * files of the microSD.
 * @param file Album file.
 * @return The date.
 */
time_t album_get_date(const PlatformAlbumFile *file);

/**
 * @brief Writes the name of an album file from its date, such as "2026-12-06 18-42-07.jpg".
 * @param file File.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
void album_format_file_name(const PlatformAlbumFile *file, char *out, size_t length);

#endif
