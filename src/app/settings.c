#include "app/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"
#include "shared/file_utils.h"
#include "shared/ini.h"
#include "shared/logger.h"

#define SECTION_INTERFACE "interface"
#define SECTION_GENERAL "general"
#define SECTION_HOMEBREW "homebrew"
#define SECTION_FTP "ftp"
#define SECTION_MTP "mtp"
#define SECTION_INSTALL "install"

#define KEY_THEME "theme"
#define KEY_LANGUAGE "language"
#define KEY_ANIMATIONS "animations"
#define KEY_SOUND_EFFECTS "sound_effects"
#define KEY_STARTUP_TAB "startup_tab"
#define KEY_SCREEN_OFF_DELAY "screen_off_delay"
#define KEY_FAVORITE "favorite"
#define KEY_HIDDEN "hidden"
#define KEY_PORT "port"
#define KEY_USER "user"
#define KEY_PASSWORD "password"
#define KEY_READ_ONLY "read_only"
#define KEY_INSTALL "install"
#define KEY_TARGET "target"
// Place of the install target in the [mtp] section of version 0.2.0, before FTP could install on the console
#define KEY_OLD_INSTALL_TARGET "install_target"

#define VALUE_TRUE "true"
#define VALUE_FALSE "false"

#define SETTINGS_PATH_LENGTH 512

#define DEFAULT_SCREEN_OFF_DELAY 300
#define MAX_PORT 65535

// Names written in the file, indexed by their enum value
static const char *const INSTALL_TARGET_NAMES[SETTINGS_INSTALL_TARGET_COUNT] = { "sd_card", "console" };

static const char *const THEME_NAMES[THEME_MODE_COUNT] = {
    [THEME_MODE_DARK] = "dark",
    [THEME_MODE_OLED] = "oled",
    [THEME_MODE_LIGHT] = "light",
};

static const char *const LANGUAGE_NAMES[SETTINGS_LANGUAGE_COUNT] = {
    [SETTINGS_LANGUAGE_SYSTEM] = "system",
    [SETTINGS_LANGUAGE_ENGLISH] = "en",
    [SETTINGS_LANGUAGE_FRENCH] = "fr",
};

static const char *const TAB_NAMES[APP_TAB_COUNT] = {
    [APP_TAB_SETTINGS] = "settings",
    [APP_TAB_SYSTEM] = "system",
    [APP_TAB_HOMEBREW] = "homebrew",
    [APP_TAB_TRANSFERS] = "transfers",
};

/**
 * @brief Builds the full path of a file of the config directory.
 * @param buffer Buffer of SETTINGS_PATH_LENGTH bytes receiving the path.
 * @param file_name Name of the file.
 */
static void build_config_path(char *buffer, const char *file_name) {
    snprintf(buffer, SETTINGS_PATH_LENGTH, "%s/%s", platform_get_config_directory(), file_name);
}

/**
 * @brief Finds the index of a name in a table of names.
 * @param names Table of names.
 * @param count Number of names in the table.
 * @param value Name to look for.
 * @return The index, or -1 when the name is unknown.
 */
static int find_name(const char *const *names, int count, const char *value) {
    for (int index = 0; index < count; index++) {
        if (strcmp(names[index], value) == 0) return index;
    }

    return -1;
}

/**
 * @brief Reads a boolean value, keeping the current one when the text is not a boolean.
 * @param target Value to update.
 * @param value Text read from the file.
 */
static void read_bool(bool *target, const char *value) {
    if (strcmp(value, VALUE_TRUE) == 0) *target = true;
    else if (strcmp(value, VALUE_FALSE) == 0) *target = false;
}

/**
 * @brief Reads the screen off delay, keeping the current one when the text is not a valid number of seconds.
 * @param target Value to update.
 * @param value Text read from the file.
 */
static void read_screen_off_delay(int *target, const char *value) {
    char *end = NULL;
    long delay = strtol(value, &end, 10);
    if (end == value || *end != '\0') return;
    if (delay < 0 || delay > SETTINGS_MAX_SCREEN_OFF_DELAY) return;

    *target = (int)delay;
}

/**
 * @brief Reads a port, keeping the current one when the text is not a valid port.
 * @param target Value to update.
 * @param value Text read from the file.
 */
static void read_port(int *target, const char *value) {
    char *end = NULL;
    long port = strtol(value, &end, 10);
    if (end == value || *end != '\0') return;
    if (port < 1 || port > MAX_PORT) return;

    *target = (int)port;
}

/**
 * @brief Reads where the games are installed, keeping the current place when the name is unknown.
 * @param target Value to update.
 * @param value Text read from the file.
 */
static void read_install_target(SettingsInstallTarget *target, const char *value) {
    int found = find_name(INSTALL_TARGET_NAMES, SETTINGS_INSTALL_TARGET_COUNT, value);
    if (found >= 0) *target = (SettingsInstallTarget)found;
}

/**
 * @brief A list of homebrew paths of the settings, such as the favorites, seen as one type.
 */
typedef struct {
    /** First path; the paths follow each other every `length` bytes. */
    char *paths;
    int *count;
    int capacity;
    /** Size of each path, terminator included. */
    int length;
} PathList;

/**
 * @brief Gets the list of the favorite homebrews.
 * @param settings Settings holding the list.
 * @return The list.
 */
static PathList get_favorites(Settings *settings) {
    return (PathList){ settings->favorites[0], &settings->favorite_count, SETTINGS_MAX_FAVORITES, SETTINGS_FAVORITE_PATH_LENGTH };
}

/**
 * @brief Gets the list of the hidden homebrews.
 * @param settings Settings holding the list.
 * @return The list.
 */
static PathList get_hidden(Settings *settings) {
    return (PathList){ settings->hidden[0], &settings->hidden_count, SETTINGS_MAX_HIDDEN, SETTINGS_HIDDEN_PATH_LENGTH };
}

/**
 * @brief Finds a path in a list.
 * @param list List to search.
 * @param path Path of the homebrew.
 * @return Index of the path, -1 when the list does not hold it.
 */
static int find_path(PathList list, const char *path) {
    for (int index = 0; index < *list.count; index++) {
        if (strcmp(list.paths + (size_t)index * list.length, path) == 0) return index;
    }

    return -1;
}

/**
 * @brief Adds a path at the end of a list. Duplicates, empty or too long paths are ignored.
 * @param list List to extend.
 * @param path Path of the homebrew.
 * @return true if the path was added.
 */
static bool add_path(PathList list, const char *path) {
    if (path[0] == '\0' || strlen(path) >= (size_t)list.length) return false;
    if (*list.count >= list.capacity || find_path(list, path) >= 0) return false;

    snprintf(list.paths + (size_t)*list.count * list.length, list.length, "%s", path);
    (*list.count)++;
    return true;
}

/**
 * @brief Adds a path to a list, or removes it when the list already holds it.
 * @param list List to change.
 * @param path Path of the homebrew.
 * @return true if the list holds the path afterwards.
 */
static bool toggle_path(PathList list, const char *path) {
    int index = find_path(list, path);
    if (index < 0) return add_path(list, path);

    // Keep the order of the remaining paths
    char *removed = list.paths + (size_t)index * list.length;
    memmove(removed, removed + list.length, (size_t)(*list.count - index - 1) * list.length);
    (*list.count)--;
    return false;
}

/**
 * @brief Compares two lists of paths.
 * @param first First list.
 * @param second Second list.
 * @return true if both lists hold the same paths in the same order.
 */
static bool are_paths_equal(PathList first, PathList second) {
    if (*first.count != *second.count) return false;
    for (int index = 0; index < *first.count; index++) {
        if (strcmp(first.paths + (size_t)index * first.length, second.paths + (size_t)index * second.length) != 0) return false;
    }

    return true;
}

/**
 * @brief Applies one entry of the file to the settings. Unknown entries are ignored.
 * @param context Settings to fill.
 * @param section Section of the entry.
 * @param key Key of the entry.
 * @param value Value of the entry.
 */
static void handle_entry(void *context, const char *section, const char *key, const char *value) {
    Settings *settings = context;

    if (strcmp(section, SECTION_INTERFACE) == 0) {
        if (strcmp(key, KEY_THEME) == 0) {
            int theme = find_name(THEME_NAMES, THEME_MODE_COUNT, value);
            if (theme >= 0) settings->theme = (ThemeMode)theme;
        } else if (strcmp(key, KEY_LANGUAGE) == 0) {
            int language = find_name(LANGUAGE_NAMES, SETTINGS_LANGUAGE_COUNT, value);
            if (language >= 0) settings->language = (SettingsLanguage)language;
        } else if (strcmp(key, KEY_ANIMATIONS) == 0) {
            read_bool(&settings->is_animations_enabled, value);
        } else if (strcmp(key, KEY_SOUND_EFFECTS) == 0) {
            read_bool(&settings->is_sound_effects_enabled, value);
        }
        return;
    }

    if (strcmp(section, SECTION_GENERAL) == 0) {
        if (strcmp(key, KEY_STARTUP_TAB) == 0) {
            int tab = find_name(TAB_NAMES, APP_TAB_COUNT, value);
            if (tab >= 0) settings->startup_tab = (AppTab)tab;
        } else if (strcmp(key, KEY_SCREEN_OFF_DELAY) == 0) {
            read_screen_off_delay(&settings->screen_off_delay, value);
        }
        return;
    }

    if (strcmp(section, SECTION_FTP) == 0) {
        if (strcmp(key, KEY_PORT) == 0) read_port(&settings->ftp_port, value);
        else if (strcmp(key, KEY_USER) == 0) snprintf(settings->ftp_user, sizeof(settings->ftp_user), "%s", value);
        else if (strcmp(key, KEY_PASSWORD) == 0) snprintf(settings->ftp_password, sizeof(settings->ftp_password), "%s", value);
        else if (strcmp(key, KEY_READ_ONLY) == 0) read_bool(&settings->is_ftp_read_only, value);
        return;
    }

    if (strcmp(section, SECTION_MTP) == 0) {
        if (strcmp(key, KEY_INSTALL) == 0) read_bool(&settings->is_mtp_install_enabled, value);
        else if (strcmp(key, KEY_OLD_INSTALL_TARGET) == 0) read_install_target(&settings->install_target, value);
        return;
    }

    if (strcmp(section, SECTION_INSTALL) == 0) {
        if (strcmp(key, KEY_TARGET) == 0) read_install_target(&settings->install_target, value);
        return;
    }

    // Each favorite and each hidden homebrew is its own "favorite = path" or "hidden = path" line
    if (strcmp(section, SECTION_HOMEBREW) != 0) return;
    if (strcmp(key, KEY_FAVORITE) == 0) add_path(get_favorites(settings), value);
    else if (strcmp(key, KEY_HIDDEN) == 0) add_path(get_hidden(settings), value);
}

/**
 * @brief Writes the settings in INI format.
 * @param file Open file to write to.
 * @param settings Settings to write.
 * @return true if every write succeeded, false otherwise.
 */
static bool write_settings(FILE *file, const Settings *settings) {
    int written = fprintf(
        file,
        "; Aethra settings, rewritten each time a setting changes\n"
        "[" SECTION_INTERFACE "]\n"
        KEY_THEME " = %s\n"
        KEY_LANGUAGE " = %s\n"
        KEY_ANIMATIONS " = %s\n"
        KEY_SOUND_EFFECTS " = %s\n"
        "\n"
        "[" SECTION_GENERAL "]\n"
        KEY_STARTUP_TAB " = %s\n"
        KEY_SCREEN_OFF_DELAY " = %d\n"
        "\n"
        "[" SECTION_FTP "]\n"
        KEY_PORT " = %d\n"
        KEY_USER " = %s\n"
        KEY_PASSWORD " = %s\n"
        KEY_READ_ONLY " = %s\n"
        "\n"
        "[" SECTION_MTP "]\n"
        KEY_INSTALL " = %s\n"
        "\n"
        "[" SECTION_INSTALL "]\n"
        KEY_TARGET " = %s\n",
        THEME_NAMES[settings->theme],
        LANGUAGE_NAMES[settings->language],
        settings->is_animations_enabled ? VALUE_TRUE : VALUE_FALSE,
        settings->is_sound_effects_enabled ? VALUE_TRUE : VALUE_FALSE,
        TAB_NAMES[settings->startup_tab],
        settings->screen_off_delay,
        settings->ftp_port,
        settings->ftp_user,
        settings->ftp_password,
        settings->is_ftp_read_only ? VALUE_TRUE : VALUE_FALSE,
        settings->is_mtp_install_enabled ? VALUE_TRUE : VALUE_FALSE,
        INSTALL_TARGET_NAMES[settings->install_target]
    );

    return written > 0;
}

/**
 * @brief Writes the favorite homebrews in INI format, one "favorite = path" line each.
 * @param file Open file to write to.
 * @param settings Settings holding the favorites.
 * @return true if every write succeeded, false otherwise.
 */
static bool write_favorites(FILE *file, const Settings *settings) {
    if (fprintf(file, "; Aethra favorite homebrews\n[" SECTION_HOMEBREW "]\n") <= 0) return false;
    for (int index = 0; index < settings->favorite_count; index++) {
        if (fprintf(file, KEY_FAVORITE " = %s\n", settings->favorites[index]) <= 0) return false;
    }

    return true;
}

/**
 * @brief Writes the hidden homebrews in INI format, one "hidden = path" line each.
 * @param file Open file to write to.
 * @param settings Settings holding the hidden homebrews.
 * @return true if every write succeeded, false otherwise.
 */
static bool write_hidden(FILE *file, const Settings *settings) {
    if (fprintf(file, "; Aethra homebrews hidden from the grid\n[" SECTION_HOMEBREW "]\n") <= 0) return false;
    for (int index = 0; index < settings->hidden_count; index++) {
        if (fprintf(file, KEY_HIDDEN " = %s\n", settings->hidden[index]) <= 0) return false;
    }

    return true;
}

/**
 * @brief Writes a file of the config folder next to the old one, then swaps it in, so that a crash never leaves it half written.
 * @param file_name Name of the file in the config folder.
 * @param write Function writing the content.
 * @param settings Settings given to the function.
 * @return true on success, false otherwise.
 */
static bool save_file(const char *file_name, bool (*write)(FILE *, const Settings *), const Settings *settings) {
    char path[SETTINGS_PATH_LENGTH];
    char temporary_path[SETTINGS_PATH_LENGTH + 4];
    build_config_path(path, file_name);
    snprintf(temporary_path, sizeof(temporary_path), "%s.tmp", path);

    FILE *file = fopen(temporary_path, "w");
    if (file == NULL) {
        LOG_ERROR("Cannot write %s", temporary_path);
        return false;
    }

    bool is_written = write(file, settings);
    // fclose flushes the buffer, so its result matters as much as the writes
    is_written = fclose(file) == 0 && is_written;
    if (!is_written) {
        remove(temporary_path);
        LOG_ERROR("Cannot write %s", temporary_path);
        return false;
    }

    // rename does not replace an existing file on Windows nor on the Switch
    remove(path);
    if (rename(temporary_path, path) != 0) {
        LOG_ERROR("Cannot replace %s", path);
        return false;
    }

    return true;
}

void settings_set_defaults(Settings *settings) {
    settings->theme = THEME_MODE_DARK;
    settings->language = SETTINGS_LANGUAGE_SYSTEM;
    settings->is_animations_enabled = true;
    settings->is_sound_effects_enabled = true;
    settings->startup_tab = APP_TAB_HOMEBREW;
    settings->screen_off_delay = DEFAULT_SCREEN_OFF_DELAY;
    settings->favorite_count = 0;
    settings->hidden_count = 0;
    settings->ftp_port = SETTINGS_DEFAULT_FTP_PORT;
    settings->ftp_user[0] = '\0';
    settings->ftp_password[0] = '\0';
    settings->is_ftp_read_only = false;
    settings->is_mtp_install_enabled = true;
    settings->install_target = SETTINGS_INSTALL_SD_CARD;
}

void settings_reset_keeping_homebrews(Settings *settings) {
    int favorite_count = settings->favorite_count;
    int hidden_count = settings->hidden_count;
    settings_set_defaults(settings);
    settings->favorite_count = favorite_count;
    settings->hidden_count = hidden_count;
}

bool settings_equals(const Settings *first, const Settings *second) {
    if (first->theme != second->theme
        || first->language != second->language
        || first->is_animations_enabled != second->is_animations_enabled
        || first->is_sound_effects_enabled != second->is_sound_effects_enabled
        || first->startup_tab != second->startup_tab
        || first->screen_off_delay != second->screen_off_delay
        || first->ftp_port != second->ftp_port
        || strcmp(first->ftp_user, second->ftp_user) != 0
        || strcmp(first->ftp_password, second->ftp_password) != 0
        || first->is_ftp_read_only != second->is_ftp_read_only
        || first->is_mtp_install_enabled != second->is_mtp_install_enabled
        || first->install_target != second->install_target) {
        return false;
    }

    // The lists are only read: the casts let them share the PathList type
    Settings *first_lists = (Settings *)first;
    Settings *second_lists = (Settings *)second;
    return are_paths_equal(get_favorites(first_lists), get_favorites(second_lists))
        && are_paths_equal(get_hidden(first_lists), get_hidden(second_lists));
}

bool settings_is_favorite(const Settings *settings, const char *path) {
    return find_path(get_favorites((Settings *)settings), path) >= 0;
}

bool settings_toggle_favorite(Settings *settings, const char *path) {
    return toggle_path(get_favorites(settings), path);
}

bool settings_is_hidden(const Settings *settings, const char *path) {
    return find_path(get_hidden((Settings *)settings), path) >= 0;
}

bool settings_toggle_hidden(Settings *settings, const char *path) {
    return toggle_path(get_hidden(settings), path);
}

bool settings_load(Settings *settings) {
    char path[SETTINGS_PATH_LENGTH];
    build_config_path(path, SETTINGS_FILE_NAME);
    bool is_read = ini_parse_file(path, handle_entry, settings);

    // The first version kept the favorites in the settings file: they are still read from there, then saved apart
    build_config_path(path, SETTINGS_FAVORITES_FILE_NAME);
    ini_parse_file(path, handle_entry, settings);
    build_config_path(path, SETTINGS_HIDDEN_FILE_NAME);
    ini_parse_file(path, handle_entry, settings);
    return is_read;
}

bool settings_save(const Settings *settings) {
    if (!file_create_directories(platform_get_config_directory())) {
        LOG_ERROR("Cannot create the config directory %s", platform_get_config_directory());
        return false;
    }

    bool is_saved = save_file(SETTINGS_FILE_NAME, write_settings, settings);
    is_saved = save_file(SETTINGS_FAVORITES_FILE_NAME, write_favorites, settings) && is_saved;
    return save_file(SETTINGS_HIDDEN_FILE_NAME, write_hidden, settings) && is_saved;
}

/**
 * @brief Names a switch value for the log.
 * @param is_on Value.
 * @return "on" or "off".
 */
static const char *get_switch_name(bool is_on) {
    return is_on ? "on" : "off";
}

const char *settings_get_tab_name(AppTab tab) {
    return TAB_NAMES[tab];
}

void settings_log(const Settings *settings) {
    LOG_INFO(
        "Settings: theme %s, language %s, animations %s, sound effects %s, startup tab %s, screen off %d s, %d favorite(s), %d hidden homebrew(s), FTP port %d, %s, %s, MTP install %s, install to %s",
        THEME_NAMES[settings->theme],
        LANGUAGE_NAMES[settings->language],
        get_switch_name(settings->is_animations_enabled),
        get_switch_name(settings->is_sound_effects_enabled),
        TAB_NAMES[settings->startup_tab],
        settings->screen_off_delay,
        settings->favorite_count,
        settings->hidden_count,
        settings->ftp_port,
        settings->ftp_user[0] != '\0' ? "with a password" : "anonymous",
        settings->is_ftp_read_only ? "read only" : "read and write",
        get_switch_name(settings->is_mtp_install_enabled),
        INSTALL_TARGET_NAMES[settings->install_target]
    );
}

void settings_log_changes(const Settings *before, const Settings *after) {
    if (before->theme != after->theme)
        LOG_INFO("Setting theme: %s -> %s", THEME_NAMES[before->theme], THEME_NAMES[after->theme]);
    if (before->language != after->language)
        LOG_INFO("Setting language: %s -> %s", LANGUAGE_NAMES[before->language], LANGUAGE_NAMES[after->language]);
    if (before->is_animations_enabled != after->is_animations_enabled)
        LOG_INFO("Setting animations: %s", get_switch_name(after->is_animations_enabled));
    if (before->is_sound_effects_enabled != after->is_sound_effects_enabled)
        LOG_INFO("Setting sound effects: %s", get_switch_name(after->is_sound_effects_enabled));
    if (before->startup_tab != after->startup_tab)
        LOG_INFO("Setting startup tab: %s -> %s", TAB_NAMES[before->startup_tab], TAB_NAMES[after->startup_tab]);
    if (before->screen_off_delay != after->screen_off_delay)
        LOG_INFO("Setting screen off: %d s -> %d s", before->screen_off_delay, after->screen_off_delay);
    if (before->ftp_port != after->ftp_port) LOG_INFO("Setting FTP port: %d -> %d", before->ftp_port, after->ftp_port);
    // The user name and password stay out of the log
    if (strcmp(before->ftp_user, after->ftp_user) != 0) LOG_INFO("Setting FTP user name changed");
    if (strcmp(before->ftp_password, after->ftp_password) != 0) LOG_INFO("Setting FTP password changed");
    if (before->is_ftp_read_only != after->is_ftp_read_only)
        LOG_INFO("Setting FTP read only: %s", get_switch_name(after->is_ftp_read_only));
    if (before->is_mtp_install_enabled != after->is_mtp_install_enabled)
        LOG_INFO("Setting MTP install: %s", get_switch_name(after->is_mtp_install_enabled));
    if (before->install_target != after->install_target)
        LOG_INFO("Setting install target: %s", INSTALL_TARGET_NAMES[after->install_target]);
}
