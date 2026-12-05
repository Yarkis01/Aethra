#ifndef AETHRA_UI_COMPONENTS_FOOTER_H
#define AETHRA_UI_COMPONENTS_FOOTER_H

#include <stdbool.h>

#include <SDL.h>

#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Height of the footer, at the bottom of every screen. */
#define FOOTER_HEIGHT 64

/** Value of a label that hides its button. */
#define FOOTER_NO_LABEL STR_COUNT

/** Buttons that can be listed: A, B, X and Y, then minus and plus which are always shown. */
#define FOOTER_HINT_COUNT 6

/**
 * @brief Labels of the buttons that change from one screen to another.
 */
typedef struct {
    StringId confirm;
    StringId back;
    StringId menu;
    StringId quick;
} FooterLabels;

/**
 * @brief One button of the footer: its glyph, its label and the area that reacts to a touch.
 */
typedef struct {
    Action action;
    bool is_visible;
    TextTexture glyph;
    TextTexture label;
    SDL_FRect touch_area;
} FooterHint;

/**
 * @brief Bottom bar listing what each button does on the current screen.
 */
typedef struct {
    FooterLabels labels;
    FooterHint hints[FOOTER_HINT_COUNT];
} Footer;

/**
 * @brief Initializes the footer with a set of labels.
 * @param footer Footer to initialize.
 * @param skin Skin providing the fonts.
 * @param labels Labels of the changing buttons.
 */
void footer_init(Footer *footer, Skin *skin, const FooterLabels *labels);

/**
 * @brief Releases the texts.
 * @param footer Footer to release.
 */
void footer_destroy(Footer *footer);

/**
 * @brief Changes the labels of the changing buttons; does nothing when they are the same.
 * @param footer Footer to change.
 * @param skin Skin providing the fonts.
 * @param labels New labels.
 */
void footer_set_labels(Footer *footer, Skin *skin, const FooterLabels *labels);

/**
 * @brief Renders the texts again, after a language change.
 * @param footer Footer to refresh.
 * @param skin Skin providing the fonts.
 */
void footer_refresh_texts(Footer *footer, Skin *skin);

/**
 * @brief Finds the button under a touch.
 * @param footer Footer to test.
 * @param x Horizontal position of the touch.
 * @param y Vertical position of the touch.
 * @return The action of the touched button, ACTION_COUNT when no button is touched.
 */
Action footer_hit_test(const Footer *footer, float x, float y);

/**
 * @brief Draws the footer at the bottom of the screen.
 * @param footer Footer to draw.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
void footer_draw(const Footer *footer, Skin *skin, const Theme *theme);

#endif
