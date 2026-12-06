#include "features/system/hekate_boot_entries.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "shared/logger.h"

#define MAIN_FILE_NAME "hekate_ipl.ini"
#define INI_FOLDER_NAME "ini"
#define INI_EXTENSION ".ini"
#define CONFIG_SECTION "config"

/** Longest line read at once; longer lines are cut and their end is skipped. */
#define LINE_LENGTH 512
#define FOLDER_LENGTH 384

/** Most files of the ini folder read. */
#define MAX_INI_FILES 32
#define INI_FILE_NAME_LENGTH 56

#define PATH_LENGTH (FOLDER_LENGTH + INI_FILE_NAME_LENGTH + 1)

/**
 * @brief Receives the name of each section of a file, in file order.
 * @param context Pointer given to read_sections().
 * @param name Name of the section.
 */
typedef void (*SectionHandler)(void *context, const char *name);

/**
 * @brief State of the reading of hekate_ipl.ini.
 */
typedef struct {
    HekateBootEntries *entries;
    /** Sections met so far, [config] included: the number of the next one. */
    int section_count;
    bool is_config_found;
} MainFileReading;

/**
 * @brief State of the reading of the ini folder.
 */
typedef struct {
    HekateBootEntries *entries;
    /** Name of the file being read, relative to the bootloader folder. */
    char file[HEKATE_ENTRY_FILE_LENGTH];
    int next_index;
} IniFolderReading;

/**
 * @brief Adds an entry, when there is room left.
 * @param entries Entries to fill.
 * @param name Name of the section.
 * @param file File holding the section.
 * @param index Number Hekate gives the entry.
 * @param is_in_ini_folder true for an entry of the ini folder.
 */
static void add_entry(HekateBootEntries *entries, const char *name, const char *file, int index, bool is_in_ini_folder) {
    if (entries->count >= HEKATE_MAX_BOOT_ENTRIES) {
        LOG_WARN("Hekate: entry %s of %s left out, %d entries at most", name, file, HEKATE_MAX_BOOT_ENTRIES);
        return;
    }

    HekateBootEntry *entry = &entries->entries[entries->count++];
    snprintf(entry->name, sizeof(entry->name), "%s", name);
    snprintf(entry->file, sizeof(entry->file), "%s", file);
    entry->index = index;
    entry->is_in_ini_folder = is_in_ini_folder;
}

/**
 * @brief Reads the sections of a file the way Hekate does: a line starting with '[' and longer than two
 * characters, named up to its first ']', with nothing trimmed.
 * @param path Path of the file.
 * @param handler Function called for each section.
 * @param context Pointer passed to the handler as is.
 * @return true if the file was read.
 */
static bool read_sections(const char *path, SectionHandler handler, void *context) {
    FILE *file = fopen(path, "r");
    if (file == NULL) return false;

    char line[LINE_LENGTH];
    while (fgets(line, sizeof(line), file) != NULL) {
        // A line longer than the buffer: drop its remaining part
        if (strchr(line, '\n') == NULL && !feof(file)) {
            int character;
            while ((character = fgetc(file)) != '\n' && character != EOF) continue;
        }

        line[strcspn(line, "\r\n")] = '\0';
        if (line[0] != '[' || strlen(line) <= 2) continue;

        char *name = line + 1;
        name[strcspn(name, "]")] = '\0';
        handler(context, name);
    }

    fclose(file);
    return true;
}

/**
 * @brief Numbers a section of hekate_ipl.ini. The first [config] is number 0; a section can only be
 * started when it comes after it.
 * @param context MainFileReading.
 * @param name Name of the section.
 */
static void handle_main_section(void *context, const char *name) {
    MainFileReading *reading = context;
    bool is_config = strcmp(name, CONFIG_SECTION) == 0;
    if (!reading->is_config_found && is_config) {
        reading->is_config_found = true;
        reading->section_count++;
        return;
    }

    int index = reading->section_count++;
    // A second [config] is counted by Hekate, but it is no system to start
    if (reading->is_config_found && !is_config) add_entry(reading->entries, name, MAIN_FILE_NAME, index, false);
}

/**
 * @brief Numbers a section of a file of the ini folder; [config] sections are not counted.
 * @param context IniFolderReading.
 * @param name Name of the section.
 */
static void handle_ini_folder_section(void *context, const char *name) {
    IniFolderReading *reading = context;
    if (strcmp(name, CONFIG_SECTION) == 0) return;

    add_entry(reading->entries, name, reading->file, reading->next_index++, true);
}

/**
 * @brief Tells whether a file name ends with .ini, in any case.
 * @param name Name of the file.
 * @return true for an .ini file.
 */
static bool is_ini_name(const char *name) {
    size_t length = strlen(name);
    size_t extension_length = strlen(INI_EXTENSION);
    return length > extension_length && strcasecmp(name + length - extension_length, INI_EXTENSION) == 0;
}

/**
 * @brief Compares two file names in byte order, like Hekate sorts the ini folder.
 * @param first First name.
 * @param second Second name.
 * @return Negative, zero or positive, as strcmp().
 */
static int compare_file_names(const void *first, const void *second) {
    return strcmp(first, second);
}

/**
 * @brief Lists the .ini files of a folder, sorted in byte order. Hidden files and folders are left out.
 * @param folder Path of the folder.
 * @param names Buffer receiving the names.
 * @return Number of names listed.
 */
static int list_ini_files(const char *folder, char names[MAX_INI_FILES][INI_FILE_NAME_LENGTH]) {
    DIR *directory = opendir(folder);
    if (directory == NULL) return 0;

    int count = 0;
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL && count < MAX_INI_FILES) {
        if (entry->d_name[0] == '.' || !is_ini_name(entry->d_name)) continue;
        if (strlen(entry->d_name) >= INI_FILE_NAME_LENGTH) continue;

        char path[PATH_LENGTH];
        struct stat info;
        snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        if (stat(path, &info) != 0 || S_ISDIR(info.st_mode)) continue;

        memcpy(names[count++], entry->d_name, strlen(entry->d_name) + 1);
    }

    closedir(directory);
    qsort(names, count, INI_FILE_NAME_LENGTH, compare_file_names);
    return count;
}

void hekate_boot_entries_read(HekateBootEntries *entries, const char *bootloader_folder) {
    entries->count = 0;

    char path[PATH_LENGTH];
    snprintf(path, sizeof(path), "%s/%s", bootloader_folder, MAIN_FILE_NAME);
    MainFileReading main_reading = { entries, 0, false };
    read_sections(path, handle_main_section, &main_reading);

    char folder[FOLDER_LENGTH];
    snprintf(folder, sizeof(folder), "%s/%s", bootloader_folder, INI_FOLDER_NAME);
    char names[MAX_INI_FILES][INI_FILE_NAME_LENGTH];
    int file_count = list_ini_files(folder, names);

    IniFolderReading folder_reading = { .entries = entries, .next_index = 1 };
    for (int index = 0; index < file_count; index++) {
        // The precision tells the compiler how long a name can be
        int name_length = INI_FILE_NAME_LENGTH - 1;
        snprintf(folder_reading.file, sizeof(folder_reading.file), "%s/%.*s", INI_FOLDER_NAME, name_length, names[index]);
        snprintf(path, sizeof(path), "%s/%.*s", folder, name_length, names[index]);
        read_sections(path, handle_ini_folder_section, &folder_reading);
    }
}
