#ifndef AETHRA_SHARED_INI_H
#define AETHRA_SHARED_INI_H

#include <stdbool.h>

/**
 * @brief Receives one "key = value" entry read from an INI file.
 * @param context Pointer given to ini_parse_file().
 * @param section Name of the enclosing section, empty before the first section.
 * @param key Key of the entry, trimmed.
 * @param value Value of the entry, trimmed, possibly empty.
 */
typedef void (*IniEntryHandler)(void *context, const char *section, const char *key, const char *value);

/**
 * @brief Reads an INI file and calls the handler for each entry, in file order.
 *
 * Lines starting with ';' or '#' are comments. Malformed lines are skipped.
 *
 * @param path Path of the file.
 * @param handler Function called for each entry.
 * @param context Pointer passed to the handler as is.
 * @return true if the file was read, false if it could not be opened.
 */
bool ini_parse_file(const char *path, IniEntryHandler handler, void *context);

#endif
