#ifndef AETHRA_UI_COMPONENTS_DIALOG_H
#define AETHRA_UI_COMPONENTS_DIALOG_H

#include <stdbool.h>
#include <stdint.h>

#include "shared/i18n/i18n.h"
#include "ui/icons.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Most choices a dialog can list. */
#define DIALOG_MAX_ITEMS 6

/** Value of an icon field that shows no icon. */
#define DIALOG_NO_ICON ICON_COUNT

/** Value of a text field that shows no text. */
#define DIALOG_NO_TEXT STR_COUNT

/**
 * @brief One choice of a dialog.
 */
typedef struct {
    IconId icon;
    StringId title;
    StringId subtitle;
    /** A disabled choice is shown dimmed and cannot be focused. */
    bool is_enabled;
    /** Marks the current value of a setting with a check. */
    bool is_checked;
} DialogItem;

/**
 * @brief Content of a dialog. Every dialog only answers to A and B.
 */
typedef struct {
    StringId title;
    StringId message;
    DialogItem items[DIALOG_MAX_ITEMS];
    int item_count;
    StringId confirm_label;
    StringId cancel_label;
    float width;
} DialogContent;

/**
 * @brief What the user did with the dialog during a frame.
 */
typedef enum {
    DIALOG_RESULT_NONE,
    /** A was pressed: on a list, dialog_get_focused() gives the chosen item. */
    DIALOG_RESULT_CONFIRMED,
    DIALOG_RESULT_CANCELLED
} DialogResult;

/**
 * @brief Rendered text of a choice.
 */
typedef struct {
    TextTexture title;
    TextTexture subtitle;
} DialogItemTexts;

/**
 * @brief Modal popup drawn over the screen: a message or a list of choices, confirmed with A, dismissed with B.
 */
typedef struct {
    bool is_open;
    DialogContent content;
    int focused_index;
    TextTexture title;
    TextTexture message;
    DialogItemTexts item_texts[DIALOG_MAX_ITEMS];
    TextTexture confirm_glyph;
    TextTexture cancel_glyph;
    TextTexture confirm_label;
    TextTexture cancel_label;
    /** Rectangle of the panel, computed when the texts are rendered. */
    SDL_FRect panel;
} Dialog;

/**
 * @brief Opens a dialog. Its content is copied.
 * @param dialog Dialog to open.
 * @param skin Skin providing the fonts.
 * @param content What the dialog shows.
 * @param focused_index Choice focused first; moved to the next enabled one if needed.
 */
void dialog_open(Dialog *dialog, Skin *skin, const DialogContent *content, int focused_index);

/**
 * @brief Closes the dialog and releases its texts. Safe on a closed dialog.
 * @param dialog Dialog to close.
 */
void dialog_close(Dialog *dialog);

/**
 * @brief Renders the texts again, after a language change.
 * @param dialog Dialog to refresh.
 * @param skin Skin providing the fonts.
 */
void dialog_refresh_texts(Dialog *dialog, Skin *skin);

/**
 * @brief Moves the focus with up and down, and reports A and B.
 * @param dialog Open dialog.
 * @param actions Bit mask of the triggered actions.
 * @return What the user did.
 */
DialogResult dialog_handle_actions(Dialog *dialog, uint32_t actions);

/**
 * @brief Handles a tap: a choice or the A hint confirms, the B hint or outside the panel cancels.
 * @param dialog Open dialog.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the user did.
 */
DialogResult dialog_handle_tap(Dialog *dialog, float x, float y);

/**
 * @brief Gets the focused choice.
 * @param dialog Dialog.
 * @return Index of the focused choice, -1 for a dialog without choices.
 */
int dialog_get_focused(const Dialog *dialog);

/**
 * @brief Draws the dimmed background and the panel, when the dialog is open.
 * @param dialog Dialog to draw.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
void dialog_draw(const Dialog *dialog, Skin *skin, const Theme *theme);

#endif
