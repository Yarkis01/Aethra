#ifndef AETHRA_PLATFORM_DESKTOP_INPUT_SCRIPT_H
#define AETHRA_PLATFORM_DESKTOP_INPUT_SCRIPT_H

#include <SDL.h>

#include "platform/platform.h"

/**
 * @brief Reads the test script of the simulator from the AETHRA_SCRIPT environment variable.
 *
 * The script is a list of steps separated by spaces, run one after the other:
 * button names (up, down, left, right, a, b, x, y, l, r, minus, plus), "tap:X,Y",
 * "wait:FRAMES", "shot:PATH" to save a screenshot as BMP, and "quit".
 * It lets the screens be checked without a person at the keyboard.
 */
void input_script_init(void);

/**
 * @brief Adds the input of the current step of the script to the frame.
 * @param input Input state of the frame.
 */
void input_script_poll(PlatformInput *input);

/**
 * @brief Saves the screenshot asked by the current step, once the frame is drawn.
 * @param renderer Renderer holding the frame.
 */
void input_script_capture(SDL_Renderer *renderer);

#endif
