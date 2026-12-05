#ifndef AETHRA_UI_SOUND_H
#define AETHRA_UI_SOUND_H

#include <stdbool.h>

/**
 * @brief Sound effects of the interface.
 */
typedef enum {
    /** The focus moves to another tile of a grid. */
    SOUND_EFFECT_GRID_FOCUS,
    /** The focus cannot move further in a grid. */
    SOUND_EFFECT_GRID_LIMIT,
    /** The focus moves to another row of a list or a popup. */
    SOUND_EFFECT_LIST_FOCUS,
    /** The focus cannot move further in a list or a popup. */
    SOUND_EFFECT_LIST_LIMIT,
    /** A value steps to the next or previous one. */
    SOUND_EFFECT_VALUE,
    /** A switch is turned on. */
    SOUND_EFFECT_TOGGLE_ON,
    /** A switch is turned off. */
    SOUND_EFFECT_TOGGLE_OFF,
    /** Another tab is shown. */
    SOUND_EFFECT_TAB,
    /** A popup opens. */
    SOUND_EFFECT_POPUP,
    /** A choice is confirmed. */
    SOUND_EFFECT_CONFIRM,
    /** A popup is closed without choosing. */
    SOUND_EFFECT_BACK,
    /** A homebrew is added to the favorites. */
    SOUND_EFFECT_FAVORITE_ADD,
    /** A homebrew is removed from the favorites. */
    SOUND_EFFECT_FAVORITE_REMOVE,
    /** An action failed. */
    SOUND_EFFECT_ERROR,
    SOUND_EFFECT_COUNT
} SoundEffect;

/**
 * @brief Loads the sound effects of the console and opens the audio output.
 *
 * Nothing is shipped with Aethra: the sounds come from the system menu. When they cannot be read,
 * the interface simply stays silent; the log tells which ones are missing.
 */
void sound_init(void);

/**
 * @brief Closes the audio output and releases the sounds.
 */
void sound_shutdown(void);

/**
 * @brief Turns the sound effects on or off, following the setting.
 * @param is_enabled true to play the effects.
 */
void sound_set_enabled(bool is_enabled);

/**
 * @brief Plays an effect, restarting it if it is already playing. Does nothing when the effect is missing or sounds are off.
 * @param effect Effect to play.
 */
void sound_play(SoundEffect effect);

#endif
