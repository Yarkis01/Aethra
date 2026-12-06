#ifndef AETHRA_FEATURES_TRANSFERS_TRANSFERS_TAB_H
#define AETHRA_FEATURES_TRANSFERS_TRANSFERS_TAB_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "features/transfers/ftp_page.h"
#include "features/transfers/mtp_page.h"
#include "platform/system_info.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/** Lines at the bottom of the UMS card: drive and Hekate version. */
#define TRANSFERS_UMS_LINE_COUNT 2

/** Lines at the bottom of the FTP card: address and user name. */
#define TRANSFERS_FTP_LINE_COUNT 2

#define TRANSFERS_MTP_LINE_COUNT 2

/**
 * @brief Cards of the tab, from left to right. MTP will come first, in the column left free.
 */
typedef enum {
    TRANSFERS_CARD_MTP,
    TRANSFERS_CARD_FTP,
    TRANSFERS_CARD_UMS,
    TRANSFERS_CARD_COUNT
} TransfersCard;

/**
 * @brief Text of a label and its value.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
} TransfersLine;

/**
 * @brief Transfers tab: ways to reach the microSD from a PC. FTP runs on a page of its own; UMS restarts into Hekate.
 */
typedef struct {
    TransfersCard focused_card;
    /** Connection, network name and address, read again now and then while the tab is shown. */
    SystemInfo network;
    float network_time;
    FtpPage ftp_page;
    /** Options of the FTP server, opened with X on its card. */
    Dialog ftp_options_dialog;
    /** Tells why the FTP server did not start. */
    Dialog message_dialog;
    /** Tells that the console has no network, and offers to look again or to connect. */
    Dialog network_dialog;
    /** Asks before quitting while a server runs. */
    Dialog quit_dialog;

    TextTexture ftp_title;
    TextTexture ftp_subtitle;
    TextTexture ftp_description;
    TransfersLine ftp_lines[TRANSFERS_FTP_LINE_COUNT];

    MtpPage mtp_page;
    /** Options of the MTP server, opened with X on its card. */
    Dialog mtp_options_dialog;
    TextTexture mtp_title;
    TextTexture mtp_subtitle;
    TextTexture mtp_description;
    TransfersLine mtp_lines[TRANSFERS_MTP_LINE_COUNT];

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
 * @brief Reads the network again now and then, and follows the FTP server while its page is open.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @param is_active true while the tab is shown.
 */
void transfers_tab_update(TransfersTab *tab, TabContext *context, float delta_time, bool is_active);

/**
 * @brief Checks whether the tab shows a page of its own in place of the cards, which hides the tab bar.
 * @param tab Tab.
 * @return true while the FTP page is open.
 */
bool transfers_tab_has_page(const TransfersTab *tab);

/**
 * @brief Handles the buttons: left and right move between the cards, A starts what the card offers, X opens its options.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param actions Bit mask of the triggered actions.
 * @return TAB_REQUEST_QUIT once the console is restarting.
 */
TabRequest transfers_tab_handle_actions(TransfersTab *tab, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap on a card or on a dialog.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return TAB_REQUEST_QUIT once the console is restarting.
 */
TabRequest transfers_tab_handle_tap(TransfersTab *tab, TabContext *context, float x, float y);

/**
 * @brief Tells whether a dialog is open.
 * @param tab Tab.
 * @return true while a dialog is open.
 */
bool transfers_tab_is_modal(const TransfersTab *tab);

/**
 * @brief Asks before quitting while a server runs, as quitting stops it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @return true when the tab asks: the application quits once confirmed, through the actions of the tab.
 */
bool transfers_tab_confirm_quit(TransfersTab *tab, TabContext *context);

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
 * @brief Draws the open dialog, if any.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void transfers_tab_draw_dialog(const TransfersTab *tab, TabContext *context);

#endif
