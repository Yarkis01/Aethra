#ifndef AETHRA_UI_NAVIGATION_H
#define AETHRA_UI_NAVIGATION_H

#include <stdint.h>

#include "platform/platform.h"

/**
 * @brief Turns held actions into triggered actions, with auto-repeat on the directions.
 */
typedef struct {
    uint32_t previous_held_actions;
    float repeat_timers[ACTION_COUNT];
} Navigation;

/**
 * @brief Initializes the navigation state.
 * @param navigation Navigation state to initialize.
 */
void navigation_init(Navigation *navigation);

/**
 * @brief Computes the actions triggered during this frame.
 * An action triggers when it is pressed; a held direction triggers again after a delay, then at a regular pace.
 * @param navigation Navigation state.
 * @param held_actions Bit mask of the actions currently held.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @return Bit mask of the triggered actions.
 */
uint32_t navigation_update(Navigation *navigation, uint32_t held_actions, float delta_time);

#endif
