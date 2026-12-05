// SDL.h must be included here: on Windows it renames main() to SDL_main()
#include <SDL.h>

#include "app/app.h"

/**
 * @brief Entry point of the application.
 * @param argc Number of command line arguments (unused).
 * @param argv Command line arguments (unused).
 * @return The exit code of the application.
 */
int main(int argc, char *argv[]) {
    (void)argc;
    (void)argv;

    return app_run();
}
