#ifndef AETHRA_FEATURES_TRANSFERS_TRANSFERS_TAB_H
#define AETHRA_FEATURES_TRANSFERS_TRANSFERS_TAB_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "platform/system_info.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/** Lines at the bottom of the UMS card: drive and Hekate version. */
#define TRANSFERS_UMS_LINE_COUNT 2

/**
 * @brief Text of a label and its value.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
} TransfersLine;

/**
 * @brief Transfers tab: ways to reach the microSD from a PC. Only UMS for now, which restarts into Hekate.
 */
typedef struct {
    bool is_hekate_available;
    /** Version of Hekate read from its payload, empty when unknown. */
    char hekate_version[SYSTEM_INFO_TEXT_LENGTH];
    Dialog ums_dialog;

    TextTexture ums_title;
    TextTexture ums_subtitle;
    TextTexture ums_description;
    TextTexture ums_closes;
    TextTexture missing_title;
    TextTexture missing_message;
    TransfersLine ums_lines[TRANSFERS_UMS_LINE_COUNT];
} TransfersTab;

/**
 * @brief Looks for Hekate and renders the texts.
 * @param tab Tab to initialize.
 * @param context Shared resources and settings.
 */
void transfers_tab_init(TransfersTab *tab, TabContext *context);

/**
 * @brief Releases the texts and closes the dialog.
 * @param tab Tab to release.
 */
void transfers_tab_destroy(TransfersTab *tab);

/**
 * @brief Renders every text again, after a language change.
 * @param tab Tab to refresh.
 * @param context Shared resources and settings.
 */
void transfers_tab_refresh_texts(TransfersTab *tab, TabContext *context);

/**
 * @brief Handles the buttons: A asks to restart into UMS, then the confirmation answers.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param actions Bit mask of the triggered actions.
 * @return TAB_REQUEST_QUIT once the console is restarting.
 */
TabRequest transfers_tab_handle_actions(TransfersTab *tab, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap on the UMS card or on the confirmation.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return TAB_REQUEST_QUIT once the console is restarting.
 */
TabRequest transfers_tab_handle_tap(TransfersTab *tab, TabContext *context, float x, float y);

/**
 * @brief Tells whether the confirmation is open.
 * @param tab Tab.
 * @return true while the confirmation is open.
 */
bool transfers_tab_is_modal(const TransfersTab *tab);

/**
 * @brief Gets the buttons of the tab.
 * @param tab Tab.
 * @return The labels to show in the footer.
 */
FooterLabels transfers_tab_get_footer_labels(const TransfersTab *tab);

/**
 * @brief Draws the cards.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void transfers_tab_draw(const TransfersTab *tab, TabContext *context);

/**
 * @brief Draws the confirmation, when it is open.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void transfers_tab_draw_dialog(const TransfersTab *tab, TabContext *context);

#endif
