#include "shared/logger.h"

#include <stdio.h>

#include <SDL.h>

#include "shared/file_utils.h"

#define PATH_LENGTH 512

static FILE *s_file = NULL;
static SDL_LogOutputFunction s_default_output = NULL;
static void *s_default_user_data = NULL;

// Names of the priorities, indexed by SDL_LogPriority
static const char *const PRIORITY_NAMES[SDL_NUM_LOG_PRIORITIES] = {
    [SDL_LOG_PRIORITY_VERBOSE] = "VERBOSE",
    [SDL_LOG_PRIORITY_DEBUG] = "DEBUG",
    [SDL_LOG_PRIORITY_INFO] = "INFO",
    [SDL_LOG_PRIORITY_WARN] = "WARN",
    [SDL_LOG_PRIORITY_ERROR] = "ERROR",
    [SDL_LOG_PRIORITY_CRITICAL] = "CRITICAL",
};

/**
 * @brief Writes a message to the file, then gives it to the usual output.
 * @param user_data Unused.
 * @param category Category of the message.
 * @param priority Priority of the message.
 * @param message Message.
 */
static void write_message(void *user_data, int category, SDL_LogPriority priority, const char *message) {
    (void)user_data;
    if (s_file != NULL) {
        Uint32 ticks = SDL_GetTicks();
        const char *name = priority > 0 && priority < SDL_NUM_LOG_PRIORITIES ? PRIORITY_NAMES[priority] : "?";
        fprintf(s_file, "[%5u.%03u] %-5s %s\n", ticks / 1000, ticks % 1000, name, message);
        // Flushed at once, so that the last lines are there even after a crash
        fflush(s_file);
    }

    if (s_default_output != NULL) s_default_output(s_default_user_data, category, priority, message);
}

bool logger_init(const char *directory) {
    SDL_LogGetOutputFunction(&s_default_output, &s_default_user_data);
    SDL_LogSetOutputFunction(write_message, NULL);
    if (!file_create_directories(directory)) return false;

    char path[PATH_LENGTH];
    char previous_path[PATH_LENGTH];
    snprintf(path, sizeof(path), "%s/%s", directory, LOGGER_FILE_NAME);
    snprintf(previous_path, sizeof(previous_path), "%s/%s", directory, LOGGER_PREVIOUS_FILE_NAME);

    // rename does not replace an existing file on Windows nor on the Switch
    remove(previous_path);
    rename(path, previous_path);
    s_file = fopen(path, "w");
    return s_file != NULL;
}

void logger_shutdown(void) {
    SDL_LogSetOutputFunction(s_default_output, s_default_user_data);
    if (s_file != NULL) fclose(s_file);
    s_file = NULL;
}
