#include "features/system/hekate_boot_entries.h"

#include <stdio.h>
#include <string.h>

#include "shared/file_utils.h"
#include "test.h"

#define BOOTLOADER_FOLDER "test_hekate_bootloader"

/**
 * @brief Writes a file of the test bootloader folder.
 * @param name Path of the file inside the folder.
 * @param content Content of the file.
 */
static void write_file(const char *name, const char *content) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", BOOTLOADER_FOLDER, name);
    FILE *file = fopen(path, "w");
    if (file == NULL) return;

    fputs(content, file);
    fclose(file);
}

/**
 * @brief Removes a file of the test bootloader folder.
 * @param name Path of the file inside the folder.
 */
static void remove_file(const char *name) {
    char path[256];
    snprintf(path, sizeof(path), "%s/%s", BOOTLOADER_FOLDER, name);
    remove(path);
}

/**
 * @brief Checks one entry.
 * @param entry Entry read.
 * @param name Expected name.
 * @param file Expected file.
 * @param index Expected number.
 * @param is_in_ini_folder Expected list.
 */
static void check_entry(const HekateBootEntry *entry, const char *name, const char *file, int index, bool is_in_ini_folder) {
    CHECK_STR_EQ(entry->name, name);
    CHECK_STR_EQ(entry->file, file);
    CHECK_INT_EQ(entry->index, index);
    CHECK(entry->is_in_ini_folder == is_in_ini_folder);
}

/**
 * @brief Sections of hekate_ipl.ini count from [config]; captions, comments and keys do not count.
 */
static void test_main_file(void) {
    write_file(
        "hekate_ipl.ini",
        "[config]\r\n"
        "autoboot=0\r\n"
        "{------ Atmosphere ------}\r\n"
        "[CFW - emuMMC]\r\n"
        "fss0=bootloader/payloads/fusee.bin\r\n"
        "#[Commented]\r\n"
        "\r\n"
        "[CFW - sysMMC] extra text\r\n"
        "[]\r\n"
        " [Indented]\r\n"
        "[Stock]\r\n"
    );

    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, BOOTLOADER_FOLDER);
    CHECK_INT_EQ(entries.count, 3);
    check_entry(&entries.entries[0], "CFW - emuMMC", "hekate_ipl.ini", 1, false);
    check_entry(&entries.entries[1], "CFW - sysMMC", "hekate_ipl.ini", 2, false);
    check_entry(&entries.entries[2], "Stock", "hekate_ipl.ini", 3, false);
    remove_file("hekate_ipl.ini");
}

/**
 * @brief Sections above [config] are counted but cannot be started; a second [config] is counted too.
 */
static void test_sections_around_config(void) {
    write_file("hekate_ipl.ini", "[Before]\n[config]\n[First]\n[config]\n[Second]\n");

    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, BOOTLOADER_FOLDER);
    CHECK_INT_EQ(entries.count, 2);
    check_entry(&entries.entries[0], "First", "hekate_ipl.ini", 2, false);
    check_entry(&entries.entries[1], "Second", "hekate_ipl.ini", 4, false);
    remove_file("hekate_ipl.ini");
}

/**
 * @brief Without [config], no section of hekate_ipl.ini can be started.
 */
static void test_main_file_without_config(void) {
    write_file("hekate_ipl.ini", "[CFW]\n[Stock]\n");

    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, BOOTLOADER_FOLDER);
    CHECK_INT_EQ(entries.count, 0);
    remove_file("hekate_ipl.ini");
}

/**
 * @brief The .ini files of the ini folder are read in byte order, [config] skipped, numbered from 1 across files.
 */
static void test_ini_folder(void) {
    write_file("ini/ubuntu.ini", "[Ubuntu]\n");
    write_file("ini/Android.ini", "[config]\n[Android]\n[Android - Recovery]\n");
    write_file("ini/notes.txt", "[Not an entry]\n");
    write_file("ini/.hidden.ini", "[Hidden]\n");
    write_file("ini/lakka.INI", "[Lakka]\n");

    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, BOOTLOADER_FOLDER);
    CHECK_INT_EQ(entries.count, 4);
    check_entry(&entries.entries[0], "Android", "ini/Android.ini", 1, true);
    check_entry(&entries.entries[1], "Android - Recovery", "ini/Android.ini", 2, true);
    check_entry(&entries.entries[2], "Lakka", "ini/lakka.INI", 3, true);
    check_entry(&entries.entries[3], "Ubuntu", "ini/ubuntu.ini", 4, true);

    remove_file("ini/ubuntu.ini");
    remove_file("ini/Android.ini");
    remove_file("ini/notes.txt");
    remove_file("ini/.hidden.ini");
    remove_file("ini/lakka.INI");
}

/**
 * @brief Without a bootloader folder, there is no entry.
 */
static void test_missing_folder(void) {
    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, "test_hekate_missing_folder");
    CHECK_INT_EQ(entries.count, 0);
}

/**
 * @brief Entries past the limit are left out.
 */
static void test_limit(void) {
    char content[1024] = "[config]\n";
    for (int index = 0; index < HEKATE_MAX_BOOT_ENTRIES + 3; index++) {
        char line[32];
        snprintf(line, sizeof(line), "[Entry %d]\n", index + 1);
        strcat(content, line);
    }
    write_file("hekate_ipl.ini", content);

    HekateBootEntries entries;
    hekate_boot_entries_read(&entries, BOOTLOADER_FOLDER);
    CHECK_INT_EQ(entries.count, HEKATE_MAX_BOOT_ENTRIES);
    check_entry(&entries.entries[HEKATE_MAX_BOOT_ENTRIES - 1], "Entry 15", "hekate_ipl.ini", HEKATE_MAX_BOOT_ENTRIES, false);
    remove_file("hekate_ipl.ini");
}

int main(void) {
    file_create_directories(BOOTLOADER_FOLDER "/ini");

    test_main_file();
    test_sections_around_config();
    test_main_file_without_config();
    test_ini_folder();
    test_missing_folder();
    test_limit();
    return TEST_RESULT();
}
