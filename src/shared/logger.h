#ifndef AETHRA_SHARED_LOGGER_H
#define AETHRA_SHARED_LOGGER_H

#include <stdbool.h>

#include <SDL.h>

/** File of the log, in the folder given to logger_init(). */
#define LOGGER_FILE_NAME "logs.txt"

/** Log of the previous run, kept to look into a crash after restarting. */
#define LOGGER_PREVIOUS_FILE_NAME "logs.old.txt"

/** Something worth knowing happened: a choice of the user, a step of the startup. */
#define LOG_INFO(...) SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)

/** Something is missing or odd, but Aethra goes on without it. */
#define LOG_WARN(...) SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)

/** Something failed. */
#define LOG_ERROR(...) SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, __VA_ARGS__)

/**
 * @brief Writes every SDL_Log() message to a file, with the time since the start, on top of the usual output.
 *
 * The log of the previous run is kept under LOGGER_PREVIOUS_FILE_NAME, the new one starts empty.
 *
 * @param directory Folder of the log, created if needed.
 * @return true if the file could be opened, false when messages only go to the usual output.
 */
bool logger_init(const char *directory);

/**
 * @brief Closes the file and puts back the usual output.
 */
void logger_shutdown(void);

#endif
