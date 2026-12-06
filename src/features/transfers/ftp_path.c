#include "features/transfers/ftp_path.h"

#include <stdio.h>
#include <string.h>

/**
 * @brief Removes the last part of a path being built, never the root.
 * @param out Path being built, starting with '/'.
 * @param used Length of the path.
 * @return The new length.
 */
static size_t remove_last_part(char *out, size_t used) {
    while (used > 1 && out[used - 1] != '/') used--;
    if (used > 1) used--;
    out[used] = '\0';
    return used;
}

/**
 * @brief Adds the parts of a path to the path being built, applying "." and "..".
 * @param out Path being built, starting with '/'.
 * @param used Length of the path, updated.
 * @param length Size of the buffer.
 * @param parts Parts to add, separated by '/'.
 * @return false when the result does not fit.
 */
static bool append_parts(char *out, size_t *used, size_t length, const char *parts) {
    const char *part = parts;
    while (*part != '\0') {
        size_t part_length = strcspn(part, "/");
        const char *next = part + part_length + (part[part_length] == '/' ? 1 : 0);

        bool is_current = part_length == 1 && part[0] == '.';
        bool is_parent = part_length == 2 && part[0] == '.' && part[1] == '.';
        if (part_length == 0 || is_current) {
            part = next;
            continue;
        }

        if (is_parent) {
            *used = remove_last_part(out, *used);
            part = next;
            continue;
        }

        size_t separator = *used > 1 ? 1 : 0;
        if (*used + separator + part_length >= length) return false;

        if (separator == 1) out[(*used)++] = '/';
        memcpy(out + *used, part, part_length);
        *used += part_length;
        out[*used] = '\0';
        part = next;
    }

    return true;
}

bool ftp_path_resolve(const char *current, const char *argument, char *out, size_t length) {
    if (length < 2) return false;

    out[0] = '/';
    out[1] = '\0';
    size_t used = 1;

    if (argument[0] != '/' && !append_parts(out, &used, length, current)) return false;

    return append_parts(out, &used, length, argument);
}

const char *ftp_path_get_name(const char *path) {
    const char *slash = strrchr(path, '/');
    if (slash == NULL) return path;

    return slash[1] != '\0' ? slash + 1 : path;
}

void ftp_path_get_parent(const char *path, char *out, size_t length) {
    const char *slash = strrchr(path, '/');

    // The parent of a child of the root is the root itself
    if (slash == NULL || slash == path) {
        snprintf(out, length, "/");
        return;
    }

    snprintf(out, length, "%.*s", (int)(slash - path), path);
}
