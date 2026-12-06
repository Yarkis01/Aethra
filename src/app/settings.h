#ifndef AETHRA_APP_SETTINGS_H
#define AETHRA_APP_SETTINGS_H

#include <stdbool.h>

#include "ui/theme.h"

/** Name of the settings file, inside the config directory of the platform. */
#define SETTINGS_FILE_NAME "settings.ini"

/** File of the config folder holding the favorite homebrews. */
#define SETTINGS_FAVORITES_FILE_NAME "favorites.ini"

/** File of the config folder holding the homebrews hidden from the grid. */
#define SETTINGS_HIDDEN_FILE_NAME "hidden.ini"

/** Longest delay accepted before the screen turns off, in seconds. */
#define SETTINGS_MAX_SCREEN_OFF_DELAY 3600

/** Most homebrews that can be marked as favorites. */
#define SETTINGS_MAX_FAVORITES 64

/** Longest path of a favorite homebrew, terminator included. */
#define SETTINGS_FAVORITE_PATH_LENGTH 256

/** Most homebrews that can be hidden. */
#define SETTINGS_MAX_HIDDEN 64

/** Longest path of a hidden homebrew, terminator included. */
#define SETTINGS_HIDDEN_PATH_LENGTH 256

/** Longest FTP user name or password, terminator included. */
#define SETTINGS_FTP_TEXT_LENGTH 64

/** Port of the FTP server until the user picks another. The standard 21 cannot be opened on the console. */
#define SETTINGS_DEFAULT_FTP_PORT 5000

/**
 * @brief Language chosen by the user.
 */
typedef enum {
    /** Follow the language of the console, English when it is not supported. */
    SETTINGS_LANGUAGE_SYSTEM,
    SETTINGS_LANGUAGE_ENGLISH,
    SETTINGS_LANGUAGE_FRENCH,
    SETTINGS_LANGUAGE_COUNT
} SettingsLanguage;

/**
 * @brief Tabs of the main screen, in carousel order.
 */
typedef enum {
    APP_TAB_SETTINGS,
    APP_TAB_SYSTEM,
    APP_TAB_HOMEBREW,
    APP_TAB_TRANSFERS,
    APP_TAB_COUNT
} AppTab;

/**
 * @brief Where the games sent to the install drive of MTP go.
 */
typedef enum {
    SETTINGS_INSTALL_SD_CARD,
    /** Memory of the console. */
    SETTINGS_INSTALL_CONSOLE,
    SETTINGS_INSTALL_TARGET_COUNT
} SettingsInstallTarget;

/**
 * @brief Preferences of the user, kept between launches.
 */
typedef struct {
    ThemeMode theme;
    SettingsLanguage language;
    bool is_animations_enabled;
    bool is_sound_effects_enabled;
    /** Tab shown when Aethra starts. */
    AppTab startup_tab;
    /** Idle time before the screen turns off, in seconds. 0 keeps it on. */
    int screen_off_delay;
    /** Paths of the favorite homebrews, in the order they were added. */
    char favorites[SETTINGS_MAX_FAVORITES][SETTINGS_FAVORITE_PATH_LENGTH];
    int favorite_count;
    /** Paths of the homebrews hidden from the grid, in the order they were hidden. */
    char hidden[SETTINGS_MAX_HIDDEN][SETTINGS_HIDDEN_PATH_LENGTH];
    int hidden_count;
    /** Port of the FTP server, from 1 to 65535. */
    int ftp_port;
    /** Empty for an anonymous access. */
    char ftp_user[SETTINGS_FTP_TEXT_LENGTH];
    char ftp_password[SETTINGS_FTP_TEXT_LENGTH];
    /** The PC can copy files from the microSD, but cannot change anything. */
    bool is_ftp_read_only;
    /** MTP shows a drive whose NSP and XCI files are installed as they come. */
    bool is_mtp_install_enabled;
    SettingsInstallTarget mtp_install_target;
    /** MTP shows the screenshots and videos of the album, read only. */
    bool is_mtp_album_shown;
} Settings;

/**
 * @brief Fills the settings with their default values.
 * @param settings Settings to fill.
 */
void settings_set_defaults(Settings *settings);

/**
 * @brief Puts every setting back to its default value, keeping the favorite and hidden homebrews.
 * @param settings Settings to reset.
 */
void settings_reset_keeping_homebrews(Settings *settings);

/**
 * @brief Compares two sets of settings.
 * @param first First set.
 * @param second Second set.
 * @return true if every setting, favorite and hidden homebrew is the same.
 */
bool settings_equals(const Settings *first, const Settings *second);

/**
 * @brief Checks whether a homebrew is a favorite.
 * @param settings Settings holding the favorites.
 * @param path Path of the homebrew.
 * @return true if the homebrew is a favorite.
 */
bool settings_is_favorite(const Settings *settings, const char *path);

/**
 * @brief Adds a homebrew to the favorites, or removes it when it already is one.
 * @param settings Settings holding the favorites.
 * @param path Path of the homebrew.
 * @return true if the homebrew is a favorite afterwards.
 */
bool settings_toggle_favorite(Settings *settings, const char *path);

/**
 * @brief Checks whether a homebrew is hidden from the grid.
 * @param settings Settings holding the hidden homebrews.
 * @param path Path of the homebrew.
 * @return true if the homebrew is hidden.
 */
bool settings_is_hidden(const Settings *settings, const char *path);

/**
 * @brief Hides a homebrew from the grid, or shows it again when it already is hidden.
 * @param settings Settings holding the hidden homebrews.
 * @param path Path of the homebrew.
 * @return true if the homebrew is hidden afterwards.
 */
bool settings_toggle_hidden(Settings *settings, const char *path);

/**
 * @brief Gets the name of a tab, as written in the settings file.
 * @param tab Tab.
 * @return The name.
 */
const char *settings_get_tab_name(AppTab tab);

/**
 * @brief Writes every setting to the log, on one line.
 * @param settings Settings to write.
 */
void settings_log(const Settings *settings);

/**
 * @brief Writes to the log each setting that differs, favorite and hidden homebrews excepted (the homebrew tab logs them).
 * @param before Settings before the change.
 * @param after Settings after the change.
 */
void settings_log_changes(const Settings *before, const Settings *after);

/**
 * @brief Reads the settings file, the favorites file and the hidden file. Missing or invalid values keep their defaults.
 * @param settings Settings to fill.
 * @return true if the file was read, false if it does not exist yet or cannot be opened.
 */
bool settings_load(Settings *settings);

/**
 * @brief Writes the settings file, the favorites file and the hidden file, creating their folder if needed.
 *
 * Each file is first written next to the old one, then swapped in, so that a crash never leaves it half written.
 *
 * @param settings Settings to write.
 * @return true on success, false otherwise.
 */
bool settings_save(const Settings *settings);

#endif
