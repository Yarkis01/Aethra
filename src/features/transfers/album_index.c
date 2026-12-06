#include "features/transfers/album_index.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/install.h"
#include "shared/logger.h"

#define SECONDS_PER_DAY 86400
/** Room kept after the name of a game for the id added when two games share it. */
#define ID_SUFFIX_LENGTH 20

/**
 * @brief Writes a name the PC can use for a file: the characters Windows refuses become dashes.
 * @param name Name, changed in place.
 */
static void clean_file_name(char *name) {
    for (char *character = name; *character != '\0'; character++) {
        if (strchr("\\/:*?\"<>|", *character) != NULL) *character = '-';
    }
}

/**
 * @brief Finds the game of an album file, adding it the first time with its name.
 * @param index Index.
 * @param file File.
 * @return Index of the game, -1 when the memory is short.
 */
static int find_or_add_game(AlbumIndex *index, const PlatformAlbumFile *file) {
    for (int game_index = 0; game_index < index->game_count; game_index++) {
        if (index->games[game_index].application_id == file->application_id) return game_index;
    }

    AlbumGame *games = realloc(index->games, (size_t)(index->game_count + 1) * sizeof(AlbumGame));
    if (games == NULL) return -1;

    index->games = games;
    AlbumGame *game = &games[index->game_count];
    *game = (AlbumGame){ .application_id = file->application_id };

    // The name of the game when it is installed, its id otherwise; two games of the same name get their ids
    char name[PLATFORM_TITLE_NAME_LENGTH] = "";
    char version[PLATFORM_TITLE_VERSION_LENGTH];
    if (!platform_install_read_name(file->application_id, name, version) || name[0] == '\0')
        snprintf(name, sizeof(name), "%016llX", (unsigned long long)file->application_id);
    snprintf(game->name, sizeof(game->name), "%.*s", ALBUM_NAME_LENGTH - ID_SUFFIX_LENGTH, name);
    clean_file_name(game->name);
    for (int game_index = 0; game_index < index->game_count; game_index++) {
        if (strcmp(games[game_index].name, game->name) != 0) continue;

        size_t length = strlen(game->name);
        snprintf(game->name + length, sizeof(game->name) - length, " %016llX", (unsigned long long)file->application_id);
        break;
    }

    return index->game_count++;
}

void album_index_build(AlbumIndex *index) {
    album_index_free(index);
    index->file_count = platform_album_list(&index->files);

    for (int file_index = 0; file_index < index->file_count; file_index++) {
        int game = find_or_add_game(index, &index->files[file_index]);
        time_t date = album_get_date(&index->files[file_index]);
        if (game >= 0 && date > index->games[game].newest) index->games[game].newest = date;
    }

    LOG_INFO("Album: %d file(s) from %d game(s)", index->file_count, index->game_count);
}

void album_index_free(AlbumIndex *index) {
    free(index->files);
    free(index->games);
    *index = (AlbumIndex){ 0 };
}

int album_index_find_game(const AlbumIndex *index, const char *name) {
    for (int game_index = 0; game_index < index->game_count; game_index++) {
        if (strcmp(index->games[game_index].name, name) == 0) return game_index;
    }

    return -1;
}

int album_index_find_file(const AlbumIndex *index, int game, const char *name) {
    if (game < 0 || game >= index->game_count) return -1;

    uint64_t application_id = index->games[game].application_id;
    for (int file_index = 0; file_index < index->file_count; file_index++) {
        const PlatformAlbumFile *file = &index->files[file_index];
        if (file->application_id != application_id) continue;

        char file_name[ALBUM_NAME_LENGTH];
        album_format_file_name(file, file_name, sizeof(file_name));
        if (strcmp(file_name, name) == 0) return file_index;
    }

    return -1;
}

time_t album_get_date(const PlatformAlbumFile *file) {
    // A civil date to days since 1970, counted in eras of 400 years starting in March
    int64_t year = (int64_t)file->year - (file->month <= 2 ? 1 : 0);
    int64_t era = (year >= 0 ? year : year - 399) / 400;
    int64_t year_of_era = year - era * 400;
    int64_t month = file->month;
    int64_t day_of_year = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + file->day - 1;
    int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    int64_t days = era * 146097 + day_of_era - 719468;
    return (time_t)(days * SECONDS_PER_DAY + file->hour * 3600 + file->minute * 60 + file->second);
}

void album_format_file_name(const PlatformAlbumFile *file, char *out, size_t length) {
    char number[8] = "";
    if (file->index > 0) snprintf(number, sizeof(number), " (%u)", (unsigned int)file->index + 1);
    snprintf(
        out,
        length,
        "%04u-%02u-%02u %02u-%02u-%02u%s.%s",
        (unsigned int)file->year % 10000u,
        (unsigned int)file->month % 100u,
        (unsigned int)file->day % 100u,
        (unsigned int)file->hour % 100u,
        (unsigned int)file->minute % 100u,
        (unsigned int)file->second % 100u,
        number,
        file->is_video ? "mp4" : "jpg"
    );
}
