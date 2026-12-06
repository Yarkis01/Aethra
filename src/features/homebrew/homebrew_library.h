#ifndef AETHRA_FEATURES_HOMEBREW_HOMEBREW_LIBRARY_H
#define AETHRA_FEATURES_HOMEBREW_HOMEBREW_LIBRARY_H

#include <stdbool.h>
#include <stdint.h>

#include <SDL.h>

#include "shared/i18n/i18n.h"

/** Most homebrews listed. */
#define HOMEBREW_MAX_APPS 256

/** Longest path of a homebrew, terminator included. */
#define HOMEBREW_PATH_LENGTH 256

#define HOMEBREW_NAME_LENGTH 128
#define HOMEBREW_AUTHOR_LENGTH 64
#define HOMEBREW_VERSION_LENGTH 32

/**
 * @brief A homebrew found on the microSD, described by the metadata of its .nro file.
 */
typedef struct {
    /** Path to open the file on this platform. */
    char path[HOMEBREW_PATH_LENGTH];
    /** Path as the user knows it ("sdmc:/switch/…"), also used to remember favorites. */
    char display_path[HOMEBREW_PATH_LENGTH];
    char name[HOMEBREW_NAME_LENGTH];
    char author[HOMEBREW_AUTHOR_LENGTH];
    char version[HOMEBREW_VERSION_LENGTH];
    uint64_t size;
    /** Position and size of the JPEG icon in the file, 0 when it has none. */
    uint64_t icon_offset;
    uint32_t icon_size;
    /** Position of the NACP (0x4000 bytes) in the file, 0 when it has none. */
    uint64_t nacp_offset;
} HomebrewApp;

/**
 * @brief Every homebrew of the switch folder of the microSD.
 */
typedef struct {
    HomebrewApp *apps;
    int count;
} HomebrewLibrary;

/**
 * @brief Lists the .nro files of the switch folder and of its direct subfolders, and reads their metadata.
 * @param library Library to fill; must be freed with homebrew_library_free().
 * @param language Language in which the names are read when the homebrew is translated.
 * @return true if the folder could be read, false otherwise (the library is then empty).
 */
bool homebrew_library_scan(HomebrewLibrary *library, Language language);

/**
 * @brief Releases the list. Safe on an empty library.
 * @param library Library to release.
 */
void homebrew_library_free(HomebrewLibrary *library);

/**
 * @brief Deletes the .nro file of a homebrew, then its folder when it is left empty.
 * The switch folder itself is never deleted, and a folder holding anything else is kept.
 * @param app Homebrew to delete.
 * @return true if the .nro file was deleted, false otherwise.
 */
bool homebrew_library_delete_app(const HomebrewApp *app);

/**
 * @brief Reads a part of the file of a homebrew, such as its icon or its NACP.
 * @param app Homebrew to read.
 * @param offset Position of the part in the file.
 * @param size Size of the part.
 * @return The bytes, to free with free(), or NULL when the file cannot be read.
 */
uint8_t *homebrew_library_read_part(const HomebrewApp *app, uint64_t offset, size_t size);

/**
 * @brief Decodes the icon of a homebrew, scales it to a square and rounds its corners.
 * @param app Homebrew whose icon is decoded.
 * @param size Side of the icon, in pixels.
 * @param radius Radius of the corners, in pixels.
 * @return The icon, or NULL when the homebrew has none. Must be freed with SDL_FreeSurface().
 */
SDL_Surface *homebrew_library_load_icon(const HomebrewApp *app, int size, int radius);

#endif
