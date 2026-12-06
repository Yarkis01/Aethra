#ifndef AETHRA_FEATURES_TRANSFERS_FTP_PATH_H
#define AETHRA_FEATURES_TRANSFERS_FTP_PATH_H

#include <stdbool.h>
#include <stddef.h>

/** Longest path seen by an FTP client, terminator included. */
#define FTP_PATH_LENGTH 512

/**
 * @brief Resolves a path sent by a client against its current folder.
 *
 * The result always starts with '/', never ends with one (except the root), and has no "." nor "..":
 * a client cannot leave the root, however many ".." it sends.
 *
 * @param current Current folder of the client, already resolved.
 * @param argument Path sent by the client, absolute or relative; empty for the current folder.
 * @param out Buffer receiving the resolved path.
 * @param length Size of the buffer.
 * @return false when the result does not fit.
 */
bool ftp_path_resolve(const char *current, const char *argument, char *out, size_t length);

/**
 * @brief Gets the last part of a resolved path.
 * @param path Resolved path.
 * @return The name, inside the path; "/" for the root.
 */
const char *ftp_path_get_name(const char *path);

/**
 * @brief Gets the folder holding a resolved path.
 * @param path Resolved path.
 * @param out Buffer receiving the folder, "/" for the root and its children.
 * @param length Size of the buffer.
 */
void ftp_path_get_parent(const char *path, char *out, size_t length);

#endif
