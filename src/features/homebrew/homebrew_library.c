#include "features/homebrew/homebrew_library.h"

#include <ctype.h>
#include <math.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL_image.h>

#include "platform/platform.h"
#include "shared/logger.h"

#define HOMEBREW_FOLDER "/switch"
#define NRO_EXTENSION ".nro"
#define DISPLAY_ROOT "sdmc:"

// Layout of a .nro file: a header, the program, then an asset section with the icon and the metadata
#define NRO_HEADER_OFFSET 0x10
#define NRO_MAGIC "NRO0"
#define ASSET_MAGIC "ASET"
#define NACP_LANGUAGE_COUNT 16
#define NACP_LANGUAGE_ENTRY_SIZE 0x300
#define NACP_NAME_SIZE 0x200
#define NACP_AUTHOR_SIZE 0x100
#define NACP_VERSION_OFFSET 0x3060
#define NACP_VERSION_SIZE 0x10
#define NACP_SIZE 0x4000

// Language entries of the metadata
#define NACP_LANGUAGE_AMERICAN_ENGLISH 0
#define NACP_LANGUAGE_FRENCH 3

/** Largest icon accepted, a homebrew icon is a 256x256 JPEG of a few tens of kilobytes. */
#define MAX_ICON_SIZE (512 * 1024)

/**
 * @brief Header of a .nro file, after its first 16 bytes.
 */
typedef struct {
    char magic[4];
    uint32_t version;
    uint32_t size;
    uint32_t flags;
} NroHeader;

/**
 * @brief Position of a part of the asset section, relative to its start.
 */
typedef struct {
    uint64_t offset;
    uint64_t size;
} AssetSection;

/**
 * @brief Header of the asset section that follows the program in a .nro file.
 */
typedef struct {
    char magic[4];
    uint32_t version;
    AssetSection icon;
    AssetSection nacp;
    AssetSection romfs;
} AssetHeader;

/**
 * @brief Checks whether a file name ends with the .nro extension, whatever its case.
 * @param name File name.
 * @return true for a .nro file.
 */
static bool is_nro_name(const char *name) {
    size_t length = strlen(name);
    size_t extension_length = strlen(NRO_EXTENSION);
    if (length <= extension_length) return false;

    const char *extension = name + length - extension_length;
    for (size_t index = 0; index < extension_length; index++) {
        if (tolower((unsigned char)extension[index]) != NRO_EXTENSION[index]) return false;
    }

    return true;
}

/**
 * @brief Copies a fixed-size text of the metadata, which may lack its terminator.
 * @param target Buffer receiving the text.
 * @param target_size Size of the buffer.
 * @param source Text of the metadata.
 * @param source_size Size of the field in the metadata.
 */
static void copy_field(char *target, size_t target_size, const char *source, size_t source_size) {
    size_t length = strnlen(source, source_size);
    if (length >= target_size) length = target_size - 1;

    memcpy(target, source, length);
    target[length] = '\0';
}

/**
 * @brief Picks the language entry of the metadata to read: the language of Aethra, else English, else any filled one.
 * @param nacp Metadata.
 * @param language Language of Aethra.
 * @return Index of the entry.
 */
static int pick_language_entry(const char *nacp, Language language) {
    int preferred = language == LANGUAGE_FR ? NACP_LANGUAGE_FRENCH : NACP_LANGUAGE_AMERICAN_ENGLISH;
    if (nacp[preferred * NACP_LANGUAGE_ENTRY_SIZE] != '\0') return preferred;
    if (nacp[NACP_LANGUAGE_AMERICAN_ENGLISH * NACP_LANGUAGE_ENTRY_SIZE] != '\0') return NACP_LANGUAGE_AMERICAN_ENGLISH;

    for (int entry = 0; entry < NACP_LANGUAGE_COUNT; entry++) {
        if (nacp[entry * NACP_LANGUAGE_ENTRY_SIZE] != '\0') return entry;
    }

    return NACP_LANGUAGE_AMERICAN_ENGLISH;
}

/**
 * @brief Uses the file name, without its extension, as the name of a homebrew that has no metadata.
 * @param app Homebrew to name.
 * @param file_name Name of its file.
 */
static void name_from_file(HomebrewApp *app, const char *file_name) {
    snprintf(app->name, sizeof(app->name), "%s", file_name);
    size_t length = strlen(app->name);
    size_t extension_length = strlen(NRO_EXTENSION);
    if (length > extension_length) app->name[length - extension_length] = '\0';
}

/**
 * @brief Reads the name, author, version and icon position of a .nro file.
 * @param app Homebrew to fill; its path and file name are already set.
 * @param file Open file.
 * @param language Language of Aethra.
 */
static void read_metadata(HomebrewApp *app, FILE *file, Language language) {
    NroHeader header;
    if (fseek(file, NRO_HEADER_OFFSET, SEEK_SET) != 0 || fread(&header, sizeof(header), 1, file) != 1) return;
    if (memcmp(header.magic, NRO_MAGIC, sizeof(header.magic)) != 0) return;

    AssetHeader assets;
    if (fseek(file, header.size, SEEK_SET) != 0 || fread(&assets, sizeof(assets), 1, file) != 1) return;
    if (memcmp(assets.magic, ASSET_MAGIC, sizeof(assets.magic)) != 0) return;

    if (assets.icon.size > 0 && assets.icon.size <= MAX_ICON_SIZE) {
        app->icon_offset = header.size + assets.icon.offset;
        app->icon_size = (uint32_t)assets.icon.size;
    }

    if (assets.nacp.size < NACP_SIZE) return;
    app->nacp_offset = header.size + assets.nacp.offset;

    char *nacp = malloc(NACP_SIZE);
    if (nacp == NULL) return;

    if (fseek(file, (long)(header.size + assets.nacp.offset), SEEK_SET) == 0 && fread(nacp, NACP_SIZE, 1, file) == 1) {
        const char *entry = nacp + pick_language_entry(nacp, language) * NACP_LANGUAGE_ENTRY_SIZE;
        if (entry[0] != '\0') copy_field(app->name, sizeof(app->name), entry, NACP_NAME_SIZE);
        copy_field(app->author, sizeof(app->author), entry + NACP_NAME_SIZE, NACP_AUTHOR_SIZE);
        copy_field(app->version, sizeof(app->version), nacp + NACP_VERSION_OFFSET, NACP_VERSION_SIZE);
    }

    free(nacp);
}

/**
 * @brief Adds a .nro file to the library.
 * @param library Library to fill.
 * @param folder Path of its folder on this platform.
 * @param display_folder Path of its folder as the user knows it.
 * @param file_name Name of the file.
 * @param language Language of Aethra.
 */
static void add_app(HomebrewLibrary *library, const char *folder, const char *display_folder, const char *file_name, Language language) {
    if (library->count >= HOMEBREW_MAX_APPS) {
        LOG_WARN("More than %d homebrews, %s/%s is left out", HOMEBREW_MAX_APPS, display_folder, file_name);
        return;
    }

    HomebrewApp *app = &library->apps[library->count];
    memset(app, 0, sizeof(*app));
    int length = snprintf(app->path, sizeof(app->path), "%s/%s", folder, file_name);
    int display_length = snprintf(app->display_path, sizeof(app->display_path), "%s/%s", display_folder, file_name);
    if (length <= 0 || length >= (int)sizeof(app->path) || display_length >= (int)sizeof(app->display_path)) {
        LOG_WARN("Path too long, %s/%s is left out", display_folder, file_name);
        return;
    }

    FILE *file = fopen(app->path, "rb");
    if (file == NULL) {
        LOG_WARN("Cannot open %s", app->display_path);
        return;
    }

    if (fseek(file, 0, SEEK_END) == 0) {
        long size = ftell(file);
        app->size = size > 0 ? (uint64_t)size : 0;
    }

    name_from_file(app, file_name);
    read_metadata(app, file, language);
    fclose(file);
    library->count++;
}

/**
 * @brief Checks whether a path names a folder.
 * @param path Path to check.
 * @return true for a folder.
 */
static bool is_directory(const char *path) {
    struct stat info;
    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

/**
 * @brief Adds the .nro files of a folder; with is_recursive, also those of its direct subfolders.
 * @param library Library to fill.
 * @param folder Path of the folder on this platform.
 * @param display_folder Path of the folder as the user knows it.
 * @param is_recursive true to look into the subfolders, one level deep.
 * @param language Language of Aethra.
 * @return true if the folder could be opened.
 */
static bool scan_folder(HomebrewLibrary *library, const char *folder, const char *display_folder, bool is_recursive, Language language) {
    DIR *directory = opendir(folder);
    if (directory == NULL) return false;

    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        // Hidden entries, and "." and "..", are skipped
        if (entry->d_name[0] == '.') continue;

        if (is_nro_name(entry->d_name)) {
            add_app(library, folder, display_folder, entry->d_name, language);
            continue;
        }

        if (!is_recursive) continue;

        char subfolder[HOMEBREW_PATH_LENGTH];
        char display_subfolder[HOMEBREW_PATH_LENGTH];
        int length = snprintf(subfolder, sizeof(subfolder), "%s/%s", folder, entry->d_name);
        int display_length = snprintf(display_subfolder, sizeof(display_subfolder), "%s/%s", display_folder, entry->d_name);
        bool is_too_long = length <= 0 || length >= (int)sizeof(subfolder) || display_length >= (int)sizeof(display_subfolder);
        if (!is_too_long && is_directory(subfolder))
            scan_folder(library, subfolder, display_subfolder, false, language);
    }

    closedir(directory);
    return true;
}

bool homebrew_library_scan(HomebrewLibrary *library, Language language) {
    library->count = 0;
    library->apps = malloc(sizeof(HomebrewApp) * HOMEBREW_MAX_APPS);
    if (library->apps == NULL) return false;

    char folder[HOMEBREW_PATH_LENGTH];
    snprintf(folder, sizeof(folder), "%s%s", platform_get_sd_root(), HOMEBREW_FOLDER);
    return scan_folder(library, folder, DISPLAY_ROOT HOMEBREW_FOLDER, true, language);
}

/**
 * @brief Deletes the folder of a homebrew when it is left empty, unless it is the switch folder itself.
 * @param app Homebrew whose .nro file was just deleted.
 */
static void delete_folder_if_empty(const HomebrewApp *app) {
    char folder[HOMEBREW_PATH_LENGTH];
    snprintf(folder, sizeof(folder), "%s", app->path);
    char *separator = strrchr(folder, '/');
    if (separator == NULL) return;

    *separator = '\0';
    char root_folder[HOMEBREW_PATH_LENGTH];
    snprintf(root_folder, sizeof(root_folder), "%s%s", platform_get_sd_root(), HOMEBREW_FOLDER);
    if (strcmp(folder, root_folder) == 0) return;

    // rmdir only removes an empty folder: one still holding a config or another file is kept
    if (rmdir(folder) == 0) LOG_INFO("Homebrew folder deleted: %s", folder);
}

bool homebrew_library_delete_app(const HomebrewApp *app) {
    if (remove(app->path) != 0) {
        LOG_ERROR("Cannot delete %s", app->display_path);
        return false;
    }

    LOG_INFO("Homebrew deleted: %s", app->display_path);
    delete_folder_if_empty(app);
    return true;
}

void homebrew_library_free(HomebrewLibrary *library) {
    free(library->apps);
    library->apps = NULL;
    library->count = 0;
}

/**
 * @brief Reads the JPEG of an icon from its .nro file.
 * @param app Homebrew whose icon is read.
 * @return The decoded image, or NULL. Must be freed with SDL_FreeSurface().
 */
static SDL_Surface *decode_icon(const HomebrewApp *app) {
    uint8_t *data = homebrew_library_read_part(app, app->icon_offset, app->icon_size);
    if (data == NULL) return NULL;

    SDL_Surface *image = NULL;
    SDL_RWops *stream = SDL_RWFromConstMem(data, (int)app->icon_size);
    if (stream != NULL) image = IMG_Load_RW(stream, 1);

    free(data);
    return image;
}

/**
 * @brief Makes the corners of a square image transparent, with anti-aliased edges.
 * @param icon Image in ARGB8888, changed in place.
 * @param radius Radius of the corners, in pixels.
 */
static void round_corners(SDL_Surface *icon, int radius) {
    int size = icon->w;
    for (int y = 0; y < size; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)icon->pixels + y * icon->pitch);
        for (int x = 0; x < size; x++) {
            // Distance from the center of the pixel to the nearest corner circle, outside the corners it is 0
            float dx = fmaxf(fmaxf(radius - (x + 0.5f), (x + 0.5f) - (size - radius)), 0.0f);
            float dy = fmaxf(fmaxf(radius - (y + 0.5f), (y + 0.5f) - (size - radius)), 0.0f);
            float coverage = radius + 0.5f - sqrtf(dx * dx + dy * dy);
            if (coverage >= 1.0f) continue;

            Uint32 alpha = (row[x] >> 24) & 0xFF;
            alpha = coverage <= 0.0f ? 0 : (Uint32)(alpha * coverage);
            row[x] = (row[x] & 0x00FFFFFFu) | (alpha << 24);
        }
    }
}

uint8_t *homebrew_library_read_part(const HomebrewApp *app, uint64_t offset, size_t size) {
    FILE *file = fopen(app->path, "rb");
    if (file == NULL) return NULL;

    uint8_t *data = malloc(size);
    bool is_read = data != NULL && fseek(file, (long)offset, SEEK_SET) == 0 && fread(data, size, 1, file) == 1;
    fclose(file);

    if (!is_read) {
        free(data);
        return NULL;
    }

    return data;
}

SDL_Surface *homebrew_library_load_icon(const HomebrewApp *app, int size, int radius) {
    if (app->icon_size == 0) return NULL;

    SDL_Surface *image = decode_icon(app);
    if (image == NULL) return NULL;

    // Smooth scaling needs both images in the same 32-bit format
    SDL_Surface *source = SDL_ConvertSurfaceFormat(image, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(image);
    if (source == NULL) return NULL;

    SDL_Surface *icon = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (icon != NULL && SDL_SoftStretchLinear(source, NULL, icon, NULL) != 0) {
        SDL_FreeSurface(icon);
        icon = NULL;
    }

    SDL_FreeSurface(source);
    if (icon != NULL) round_corners(icon, radius);

    return icon;
}
