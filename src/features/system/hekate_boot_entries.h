#ifndef AETHRA_FEATURES_SYSTEM_HEKATE_BOOT_ENTRIES_H
#define AETHRA_FEATURES_SYSTEM_HEKATE_BOOT_ENTRIES_H

#include <stdbool.h>

/** Most boot entries kept, both lists together. */
#define HEKATE_MAX_BOOT_ENTRIES 15

/** Highest index a Mariko can ask for: its reboot reason keeps the index on 4 bits. */
#define HEKATE_MARIKO_MAX_INDEX 15

#define HEKATE_ENTRY_NAME_LENGTH 64
#define HEKATE_ENTRY_FILE_LENGTH 64

/**
 * @brief Boot entry of Hekate: a section of hekate_ipl.ini or of a file of the ini folder.
 */
typedef struct {
    /** Name of the section, as Hekate shows it. */
    char name[HEKATE_ENTRY_NAME_LENGTH];
    /** File holding the section, relative to the bootloader folder ("hekate_ipl.ini", "ini/android.ini"). */
    char file[HEKATE_ENTRY_FILE_LENGTH];
    /** Number Hekate gives the entry in its list, from 1. */
    int index;
    /** true for an entry of the ini folder, which Hekate numbers in a list of its own. */
    bool is_in_ini_folder;
} HekateBootEntry;

/**
 * @brief Boot entries found on the microSD, in the order Hekate lists them.
 */
typedef struct {
    HekateBootEntry entries[HEKATE_MAX_BOOT_ENTRIES];
    int count;
} HekateBootEntries;

/**
 * @brief Reads the boot entries of hekate_ipl.ini, then those of the ini folder, numbered as Hekate does.
 *
 * In hekate_ipl.ini, every section counts from the [config] one, which is number 0; sections above it cannot
 * be started. In the ini folder, the .ini files are read in byte order of their names and every section but
 * [config] counts from 1, across the files.
 *
 * @param entries Entries to fill; empty when there is no Hekate configuration.
 * @param bootloader_folder Path of the bootloader folder of the microSD.
 */
void hekate_boot_entries_read(HekateBootEntries *entries, const char *bootloader_folder);

#endif
