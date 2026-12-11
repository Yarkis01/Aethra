#include "app/settings.h"

#include <stdio.h>

#include "platform/platform.h"
#include "test.h"

/** Config folder of the tests, inside the folder they run in. */
#define CONFIG_DIRECTORY "test_settings_config"

#define SETTINGS_PATH CONFIG_DIRECTORY "/" SETTINGS_FILE_NAME
#define FAVORITES_PATH CONFIG_DIRECTORY "/" SETTINGS_FAVORITES_FILE_NAME
#define HIDDEN_PATH CONFIG_DIRECTORY "/" SETTINGS_HIDDEN_FILE_NAME

/**
 * @brief Stands in for the platform, so that the settings are read and written in the test folder.
 * @return The config folder of the tests.
 */
const char *platform_get_config_directory(void) {
    return CONFIG_DIRECTORY;
}

/**
 * @brief Removes the files a previous test left.
 */
static void remove_files(void) {
    remove(SETTINGS_PATH);
    remove(FAVORITES_PATH);
    remove(HIDDEN_PATH);
}

/**
 * @brief Writes a file of the config folder.
 * @param path Path of the file.
 * @param content Content of the file.
 */
static void write_file(const char *path, const char *content) {
    FILE *file = fopen(path, "w");
    if (file == NULL) {
        test_report_failure(__FILE__, __LINE__, "cannot write a test file");
        return;
    }

    fputs(content, file);
    fclose(file);
}

/**
 * @brief Checks that loading without any file reports it and keeps the defaults.
 */
static void test_load_without_file(void) {
    remove_files();

    Settings settings;
    Settings defaults;
    settings_set_defaults(&settings);
    settings_set_defaults(&defaults);
    CHECK(!settings_load(&settings));
    CHECK(settings_equals(&settings, &defaults));
}

/**
 * @brief Saves settings that all differ from the defaults, then reads them back.
 */
static void test_save_and_load(void) {
    remove_files();

    Settings saved;
    settings_set_defaults(&saved);
    saved.theme = THEME_MODE_LIGHT;
    saved.language = SETTINGS_LANGUAGE_FRENCH;
    saved.is_animations_enabled = false;
    saved.is_sound_effects_enabled = false;
    saved.startup_tab = APP_TAB_SYSTEM;
    saved.screen_off_delay = 60;
    saved.ftp_port = 2121;
    snprintf(saved.ftp_user, sizeof(saved.ftp_user), "switch");
    snprintf(saved.ftp_password, sizeof(saved.ftp_password), "p=ss word");
    saved.is_ftp_read_only = true;
    saved.is_mtp_install_enabled = false;
    saved.install_target = SETTINGS_INSTALL_CONSOLE;
    settings_toggle_favorite(&saved, "sdmc:/switch/first.nro");
    settings_toggle_favorite(&saved, "sdmc:/switch/second folder/second.nro");
    CHECK(settings_save(&saved));

    Settings loaded;
    settings_set_defaults(&loaded);
    CHECK(settings_load(&loaded));
    CHECK(settings_equals(&loaded, &saved));
}

/**
 * @brief Checks that unknown or invalid values keep their defaults, and that valid ones around them are read.
 */
static void test_load_invalid_values(void) {
    remove_files();
    write_file(
        SETTINGS_PATH,
        "[interface]\n"
        "theme = purple\n"
        "language = fr\n"
        "animations = maybe\n"
        "unknown = value\n"
        "[general]\n"
        "startup_tab = games\n"
        "screen_off_delay = 99999\n"
    );

    Settings settings;
    Settings defaults;
    settings_set_defaults(&settings);
    settings_set_defaults(&defaults);
    CHECK(settings_load(&settings));
    CHECK_INT_EQ(settings.theme, defaults.theme);
    CHECK_INT_EQ(settings.language, SETTINGS_LANGUAGE_FRENCH);
    CHECK_INT_EQ(settings.is_animations_enabled, defaults.is_animations_enabled);
    CHECK_INT_EQ(settings.startup_tab, defaults.startup_tab);
    CHECK_INT_EQ(settings.screen_off_delay, defaults.screen_off_delay);

    write_file(SETTINGS_PATH, "[general]\nscreen_off_delay = 12abc\n");
    settings_set_defaults(&settings);
    settings_load(&settings);
    CHECK_INT_EQ(settings.screen_off_delay, defaults.screen_off_delay);

    write_file(SETTINGS_PATH, "[general]\nscreen_off_delay = 0\n");
    settings_load(&settings);
    CHECK_INT_EQ(settings.screen_off_delay, 0);
}

/**
 * @brief Checks that favorites left in the settings file by the first version are still read, without duplicates.
 */
static void test_load_old_favorites(void) {
    remove_files();
    write_file(SETTINGS_PATH, "[homebrew]\nfavorite = sdmc:/switch/old.nro\n");
    write_file(FAVORITES_PATH, "[homebrew]\nfavorite = sdmc:/switch/old.nro\nfavorite = sdmc:/switch/new.nro\n");

    Settings settings;
    settings_set_defaults(&settings);
    CHECK(settings_load(&settings));
    CHECK_INT_EQ(settings.favorite_count, 2);
    CHECK(settings_is_favorite(&settings, "sdmc:/switch/old.nro"));
    CHECK(settings_is_favorite(&settings, "sdmc:/switch/new.nro"));
}

/**
 * @brief Adds and removes favorites, checking that the order of the others is kept.
 */
static void test_toggle_favorites(void) {
    Settings settings;
    settings_set_defaults(&settings);

    CHECK(settings_toggle_favorite(&settings, "a.nro"));
    CHECK(settings_toggle_favorite(&settings, "b.nro"));
    CHECK(settings_toggle_favorite(&settings, "c.nro"));
    CHECK(!settings_toggle_favorite(&settings, "a.nro"));
    CHECK_INT_EQ(settings.favorite_count, 2);
    CHECK_STR_EQ(settings.favorites[0], "b.nro");
    CHECK_STR_EQ(settings.favorites[1], "c.nro");
    CHECK(!settings_is_favorite(&settings, "a.nro"));

    // An empty path is never a favorite
    CHECK(!settings_toggle_favorite(&settings, ""));
    CHECK_INT_EQ(settings.favorite_count, 2);
}

/**
 * @brief Checks that the list of favorites stops at its limit.
 */
static void test_favorites_limit(void) {
    Settings settings;
    settings_set_defaults(&settings);

    char path[32];
    for (int index = 0; index < SETTINGS_MAX_FAVORITES; index++) {
        snprintf(path, sizeof(path), "%d.nro", index);
        settings_toggle_favorite(&settings, path);
    }
    CHECK_INT_EQ(settings.favorite_count, SETTINGS_MAX_FAVORITES);
    CHECK(!settings_toggle_favorite(&settings, "one too many.nro"));
    CHECK_INT_EQ(settings.favorite_count, SETTINGS_MAX_FAVORITES);
}

/**
 * @brief Hides and shows homebrews, checking that the order of the others is kept and that favorites stay apart.
 */
static void test_toggle_hidden(void) {
    Settings settings;
    settings_set_defaults(&settings);

    CHECK(settings_toggle_hidden(&settings, "a.nro"));
    CHECK(settings_toggle_hidden(&settings, "b.nro"));
    CHECK(settings_toggle_hidden(&settings, "c.nro"));
    CHECK(!settings_toggle_hidden(&settings, "b.nro"));
    CHECK_INT_EQ(settings.hidden_count, 2);
    CHECK_STR_EQ(settings.hidden[0], "a.nro");
    CHECK_STR_EQ(settings.hidden[1], "c.nro");
    CHECK(settings_is_hidden(&settings, "c.nro"));
    CHECK(!settings_is_hidden(&settings, "b.nro"));
    CHECK(!settings_is_favorite(&settings, "a.nro"));
    CHECK(!settings_toggle_hidden(&settings, ""));
}

/**
 * @brief Checks that hidden homebrews are saved in their own file and read back.
 */
static void test_save_and_load_hidden(void) {
    remove_files();

    Settings saved;
    settings_set_defaults(&saved);
    settings_toggle_favorite(&saved, "sdmc:/switch/both.nro");
    settings_toggle_hidden(&saved, "sdmc:/switch/both.nro");
    settings_toggle_hidden(&saved, "sdmc:/switch/hidden.nro");
    CHECK(settings_save(&saved));

    // The favorites file must not hold the hidden homebrews
    Settings favorites_only;
    settings_set_defaults(&favorites_only);
    remove(HIDDEN_PATH);
    CHECK(settings_load(&favorites_only));
    CHECK_INT_EQ(favorites_only.hidden_count, 0);
    CHECK_INT_EQ(favorites_only.favorite_count, 1);

    CHECK(settings_save(&saved));
    Settings loaded;
    settings_set_defaults(&loaded);
    CHECK(settings_load(&loaded));
    CHECK(settings_equals(&loaded, &saved));
    CHECK(settings_is_hidden(&loaded, "sdmc:/switch/hidden.nro"));
}

/**
 * @brief Checks that the list of hidden homebrews stops at its limit.
 */
static void test_hidden_limit(void) {
    Settings settings;
    settings_set_defaults(&settings);

    char path[32];
    for (int index = 0; index < SETTINGS_MAX_HIDDEN; index++) {
        snprintf(path, sizeof(path), "%d.nro", index);
        settings_toggle_hidden(&settings, path);
    }
    CHECK_INT_EQ(settings.hidden_count, SETTINGS_MAX_HIDDEN);
    CHECK(!settings_toggle_hidden(&settings, "one too many.nro"));
    CHECK_INT_EQ(settings.hidden_count, SETTINGS_MAX_HIDDEN);
}

/**
 * @brief Checks that a reset puts the settings back to their defaults but keeps the favorite and hidden homebrews.
 */
static void test_reset_keeps_homebrews(void) {
    Settings settings;
    settings_set_defaults(&settings);
    settings.theme = THEME_MODE_OLED;
    settings.screen_off_delay = 10;
    settings_toggle_favorite(&settings, "kept.nro");
    settings_toggle_hidden(&settings, "hidden.nro");
    settings_reset_keeping_homebrews(&settings);

    Settings expected;
    settings_set_defaults(&expected);
    settings_toggle_favorite(&expected, "kept.nro");
    settings_toggle_hidden(&expected, "hidden.nro");
    CHECK(settings_equals(&settings, &expected));
}

/**
 * @brief Checks that an FTP port out of range keeps the default one.
 */
static void test_load_invalid_ftp_port(void) {
    remove_files();
    write_file(SETTINGS_PATH, "[ftp]\nport = 70000\nread_only = true\n");

    Settings settings;
    settings_set_defaults(&settings);
    CHECK(settings_load(&settings));
    CHECK_INT_EQ(settings.ftp_port, SETTINGS_DEFAULT_FTP_PORT);
    CHECK(settings.is_ftp_read_only);
}

/**
 * @brief Checks that the install target written by version 0.2.0, in the [mtp] section, is still read.
 */
static void test_load_old_install_target(void) {
    remove_files();
    write_file(SETTINGS_PATH, "[mtp]\ninstall = true\ninstall_target = console\n");

    Settings settings;
    settings_set_defaults(&settings);
    CHECK(settings_load(&settings));
    CHECK_INT_EQ(settings.install_target, SETTINGS_INSTALL_CONSOLE);
}

int main(void) {
    test_load_without_file();
    test_save_and_load();
    test_load_invalid_values();
    test_load_old_favorites();
    test_toggle_favorites();
    test_favorites_limit();
    test_toggle_hidden();
    test_save_and_load_hidden();
    test_hidden_limit();
    test_reset_keeps_homebrews();
    test_load_invalid_ftp_port();
    test_load_old_install_target();
    remove_files();
    return TEST_RESULT();
}
