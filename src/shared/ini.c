#include "shared/ini.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

/** Longest line read at once; longer lines are cut and their end is skipped. */
#define INI_MAX_LINE_LENGTH 512

#define INI_MAX_SECTION_LENGTH 64

/**
 * @brief Removes the white space around a string, in place.
 * @param text String to trim.
 * @return The trimmed string, inside the original buffer.
 */
static char *trim(char *text) {
    while (isspace((unsigned char)*text)) text++;

    char *end = text + strlen(text);
    while (end > text && isspace((unsigned char)end[-1])) end--;
    *end = '\0';

    return text;
}

/**
 * @brief Checks whether a trimmed line holds nothing to read.
 * @param line Trimmed line.
 * @return true for an empty line or a comment.
 */
static bool is_ignored_line(const char *line) {
    return line[0] == '\0' || line[0] == ';' || line[0] == '#';
}

/**
 * @brief Reads a "[section]" line into the current section name.
 * @param line Trimmed line starting with '['.
 * @param section Buffer of INI_MAX_SECTION_LENGTH bytes receiving the name.
 */
static void read_section(char *line, char *section) {
    char *closing = strchr(line, ']');
    if (closing == NULL) return;

    *closing = '\0';
    snprintf(section, INI_MAX_SECTION_LENGTH, "%s", trim(line + 1));
}

bool ini_parse_file(const char *path, IniEntryHandler handler, void *context) {
    FILE *file = fopen(path, "r");
    if (file == NULL) return false;

    char section[INI_MAX_SECTION_LENGTH] = "";
    char buffer[INI_MAX_LINE_LENGTH];
    while (fgets(buffer, sizeof(buffer), file) != NULL) {
        // A line longer than the buffer: drop its remaining part
        if (strchr(buffer, '\n') == NULL && !feof(file)) {
            int character;
            while ((character = fgetc(file)) != '\n' && character != EOF) continue;
        }

        char *line = trim(buffer);
        if (is_ignored_line(line)) continue;

        if (line[0] == '[') {
            read_section(line, section);
            continue;
        }

        char *separator = strchr(line, '=');
        if (separator == NULL) continue;

        *separator = '\0';
        char *key = trim(line);
        if (key[0] == '\0') continue;

        handler(context, section, key, trim(separator + 1));
    }

    fclose(file);
    return true;
}
