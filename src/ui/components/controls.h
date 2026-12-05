#ifndef AETHRA_UI_COMPONENTS_CONTROLS_H
#define AETHRA_UI_COMPONENTS_CONTROLS_H

#include <stdbool.h>

#include <SDL.h>

#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Width of a switch. */
#define CONTROLS_SWITCH_WIDTH 48

/** Size of a segmented selector or a combobox, the same so that they line up. */
#define CONTROLS_FIELD_WIDTH 260
#define CONTROLS_FIELD_HEIGHT 38

/**
 * @brief Draws an on/off switch, ending at a right edge.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param right Right edge of the switch.
 * @param center_y Vertical center of the switch.
 * @param is_on State of the switch.
 */
void controls_draw_switch(Skin *skin, const Theme *theme, float right, float center_y, bool is_on);

/**
 * @brief Draws a segmented selector: one option per segment, the selected one filled with the accent.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param rect Area of the selector.
 * @param regular_labels Labels of the options, regular weight.
 * @param bold_labels Labels of the options, bold weight, used for the selected one.
 * @param count Number of options.
 * @param selected Index of the selected option.
 */
void controls_draw_segmented(
    Skin *skin,
    const Theme *theme,
    SDL_FRect rect,
    const TextTexture *regular_labels,
    const TextTexture *bold_labels,
    int count,
    int selected
);

/**
 * @brief Gets the option of a segmented selector under a point.
 * @param rect Area of the selector.
 * @param count Number of options.
 * @param x Horizontal position.
 * @return Index of the option, -1 outside the selector.
 */
int controls_hit_segmented(SDL_FRect rect, int count, float x);

/**
 * @brief Draws a combobox: the current value and a chevron that tells a list opens.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param rect Area of the combobox.
 * @param value Rendered current value.
 */
void controls_draw_combobox(Skin *skin, const Theme *theme, SDL_FRect rect, const TextTexture *value);

/**
 * @brief Draws a value between two chevrons, changed with left and right, ending at a right edge.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 * @param right Right edge of the control.
 * @param center_y Vertical center of the control.
 * @param value Rendered current value.
 */
void controls_draw_stepper(Skin *skin, const Theme *theme, float right, float center_y, const TextTexture *value);

#endif
