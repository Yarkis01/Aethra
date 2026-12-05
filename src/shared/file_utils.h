#ifndef AETHRA_SHARED_FILE_UTILS_H
#define AETHRA_SHARED_FILE_UTILS_H

#include <stdbool.h>

/**
 * @brief Creates a folder and all its missing parents.
 * @param path Path of the folder, with '/' separators.
 * @return true if the folder exists afterwards, false otherwise.
 */
bool file_create_directories(const char *path);

#endif
