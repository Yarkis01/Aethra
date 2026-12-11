#ifndef AETHRA_PLATFORM_DESKTOP_INSTALL_DESKTOP_H
#define AETHRA_PLATFORM_DESKTOP_INSTALL_DESKTOP_H

/**
 * @brief Steps of the simulated installation that can be made to fail.
 */
typedef enum {
    INSTALL_DESKTOP_STEP_NONE,
    INSTALL_DESKTOP_STEP_CREATE,
    INSTALL_DESKTOP_STEP_WRITE,
    INSTALL_DESKTOP_STEP_REGISTER,
    INSTALL_DESKTOP_STEP_TICKET,
    INSTALL_DESKTOP_STEP_COMMIT
} InstallDesktopStep;

/**
 * @brief Makes a step of the simulated installation fail, so that the tests can check what an installation leaves
 * behind when the console refuses it. Not thread safe: meant for the tests only.
 * @param step Step that fails, INSTALL_DESKTOP_STEP_NONE to let every step succeed again.
 * @param successes Number of calls of the step that succeed first; the ones after fail.
 */
void install_desktop_fail_at(InstallDesktopStep step, int successes);

#endif
