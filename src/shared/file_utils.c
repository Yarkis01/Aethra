#include "shared/file_utils.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#endif

#define FILE_MAX_PATH_LENGTH 512

/**
 * @brief Creates one folder, its parent must already exist.
 * @param path Path of the folder.
 * @return true if the folder exists afterwards, false otherwise.
 */
static bool create_directory(const char *path) {
#ifdef _WIN32
    int result = _mkdir(path);
#else
    int result = mkdir(path, 0777);
#endif
    return result == 0 || errno == EEXIST;
}

bool file_create_directories(const char *path) {
    char buffer[FILE_MAX_PATH_LENGTH];
    int length = snprintf(buffer, sizeof(buffer), "%s", path);
    if (length <= 0 || length >= (int)sizeof(buffer)) return false;

    // Create each parent in turn, skipping the root ("sdmc:/", "C:/" or "/")
    char *separator = strchr(buffer, '/');
    if (separator == buffer) separator = strchr(buffer + 1, '/');
    if (separator != NULL && separator > buffer && separator[-1] == ':') separator = strchr(separator + 1, '/');

    while (separator != NULL) {
        *separator = '\0';
        if (!create_directory(buffer)) return false;

        *separator = '/';
        separator = strchr(separator + 1, '/');
    }

    return create_directory(buffer);
}
