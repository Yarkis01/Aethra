#ifndef AETHRA_FEATURES_SETTINGS_SETTINGS_TAB_H
#define AETHRA_FEATURES_SETTINGS_SETTINGS_TAB_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/**
 * @brief Focusable rows of the settings tab, in navigation order.
 */
typedef enum {
    SETTINGS_ROW_THEME,
    SETTINGS_ROW_LANGUAGE,
    SETTINGS_ROW_ANIMATIONS,
    SETTINGS_ROW_SOUND_EFFECTS,
    SETTINGS_ROW_STARTUP_TAB,
    SETTINGS_ROW_SCREEN_OFF,
    SETTINGS_ROW_RESET,
    SETTINGS_ROW_COUNT
} SettingsRow;

/** Number of rows with a label in the two panels on the left. */
#define SETTINGS_LABELED_ROW_COUNT SETTINGS_ROW_RESET

/** Lines of the "About" panel. */
#define SETTINGS_ABOUT_LINE_COUNT 4

/**
 * @brief Which question the dialog of the tab asks.
 */
typedef enum {
    SETTINGS_DIALOG_LANGUAGE,
    SETTINGS_DIALOG_RESET
} SettingsDialogKind;

/**
 * @brief Settings tab: interface and general preferences on the left, information about Aethra on the right.
 */
typedef struct {
    SettingsRow focused_row;
    Dialog dialog;
    SettingsDialogKind dialog_kind;

    TextTexture interface_title;
    TextTexture general_title;
    TextTexture row_labels[SETTINGS_LABELED_ROW_COUNT];
    /** Bold labels, for the focused row. */
    TextTexture row_bold_labels[SETTINGS_LABELED_ROW_COUNT];
    TextTexture theme_regular[THEME_MODE_COUNT];
    TextTexture theme_bold[THEME_MODE_COUNT];
    TextTexture language_value;
    TextTexture startup_tab_value;
    TextTexture screen_off_value;

    TextTexture about_title;
    TextTexture about_name;
    TextTexture about_author;
    TextTexture about_labels[SETTINGS_ABOUT_LINE_COUNT];
    TextTexture about_values[SETTINGS_ABOUT_LINE_COUNT];
    TextTexture reset_label;
} SettingsTab;

/**
 * @brief Initializes the tab.
 * @param tab Tab to initialize.
 * @param context Shared resources and settings.
 */
void settings_tab_init(SettingsTab *tab, TabContext *context);

/**
 * @brief Releases the texts.
 * @param tab Tab to release.
 */
void settings_tab_destroy(SettingsTab *tab);

/**
 * @brief Renders the texts again, after a language change or a change of a value.
 * @param tab Tab to refresh.
 * @param context Shared resources and settings.
 */
void settings_tab_refresh_texts(SettingsTab *tab, TabContext *context);

/**
 * @brief Handles the buttons: move between rows, change values, open the dialogs.
 * @param tab Tab.
 * @param context Shared resources and settings, changed in place.
 * @param actions Bit mask of the triggered actions.
 * @return What the application must do next.
 */
TabRequest settings_tab_handle_actions(SettingsTab *tab, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap: a row is focused and changed like with A.
 * @param tab Tab.
 * @param context Shared resources and settings, changed in place.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the application must do next.
 */
TabRequest settings_tab_handle_tap(SettingsTab *tab, TabContext *context, float x, float y);

/**
 * @brief Tells whether a dialog is open, in which case the tabs cannot be switched.
 * @param tab Tab.
 * @return true while a dialog is open.
 */
bool settings_tab_is_modal(const SettingsTab *tab);

/**
 * @brief Gets the buttons to list in the footer.
 * @param tab Tab.
 * @return The labels.
 */
FooterLabels settings_tab_get_footer_labels(const SettingsTab *tab);

/**
 * @brief Draws the panels of the tab.
 * @param tab Tab to draw.
 * @param context Shared resources and settings.
 */
void settings_tab_draw(const SettingsTab *tab, TabContext *context);

/**
 * @brief Draws the dialog of the tab, above the footer.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void settings_tab_draw_dialog(const SettingsTab *tab, TabContext *context);

#endif
