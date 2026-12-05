#include "ui/navigation.h"

#define REPEAT_DELAY 0.35f
#define REPEAT_INTERVAL 0.09f

/**
 * @brief Tells whether an action repeats while held.
 * @param action Action to check.
 * @return true for the directions, false otherwise.
 */
static bool is_repeatable(Action action) {
    return action == ACTION_UP || action == ACTION_DOWN || action == ACTION_LEFT || action == ACTION_RIGHT;
}

void navigation_init(Navigation *navigation) {
    navigation->previous_held_actions = 0;
    for (int action = 0; action < ACTION_COUNT; action++) {
        navigation->repeat_timers[action] = 0.0f;
    }
}

uint32_t navigation_update(Navigation *navigation, uint32_t held_actions, float delta_time) {
    uint32_t triggered_actions = 0;

    for (int action = 0; action < ACTION_COUNT; action++) {
        uint32_t bit = 1u << action;
        if (!(held_actions & bit)) continue;

        bool is_new_press = !(navigation->previous_held_actions & bit);
        if (is_new_press) {
            triggered_actions |= bit;
            navigation->repeat_timers[action] = REPEAT_DELAY;
            continue;
        }

        if (!is_repeatable(action)) continue;

        navigation->repeat_timers[action] -= delta_time;
        if (navigation->repeat_timers[action] <= 0.0f) {
            triggered_actions |= bit;
            navigation->repeat_timers[action] += REPEAT_INTERVAL;
        }
    }

    navigation->previous_held_actions = held_actions;
    return triggered_actions;
}
