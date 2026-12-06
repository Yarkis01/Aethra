#ifndef AETHRA_FEATURES_TRANSFERS_MTP_PAGE_H
#define AETHRA_FEATURES_TRANSFERS_MTP_PAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "features/transfers/mtp_server.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/** Lines at the bottom of the state card: drives shown, bytes received, bytes sent. */
#define MTP_PAGE_FACT_COUNT 3

/**
 * @brief Text of a label and its value.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
} MtpPageFact;

/**
 * @brief Texts of one transfer.
 */
typedef struct {
    /** Letters of the tile of a game, for an installation. */
    TextTexture initials;
    TextTexture name;
    /** What an installation held, such as "Update 1.1.3"; empty before it ends. */
    TextTexture pill;
    TextTexture state;
    TextTexture detail;
} MtpPageRow;

/**
 * @brief Page shown while the MTP server runs, in place of the cards of the tab: whether the PC is there, the files
 * it copies and the games it installs.
 *
 * The page owns the server: opening the page starts it, leaving the page stops it.
 */
typedef struct {
    bool is_open;
    MtpServer *server;
    /** Whether the install drive is shown. */
    bool is_install_enabled;
    /** Whether the album drive is shown. */
    bool is_album_shown;

    MtpServerStatus status;
    /** Revision and connection the texts show. */
    uint32_t shown_revision;
    bool is_shown_connected;
    /** Time since the status was last read, in seconds. */
    float poll_time;
    /** Time since the texts were last rendered, in seconds: the "ago" times change even when the status does not. */
    float render_time;
    /** Bytes received and sent at the previous reading, and the speeds measured from them, in bytes per second. */
    uint64_t last_received;
    uint64_t last_sent;
    double received_speed;
    double sent_speed;
    Dialog stop_dialog;

    TextTexture breadcrumb_root;
    TextTexture breadcrumb_page;
    TextTexture title;
    TextTexture hint;
    TextTexture activity_title;
    TextTexture empty_title;
    TextTexture empty_text;
    TextTexture info;
    MtpPageFact facts[MTP_PAGE_FACT_COUNT];
    MtpPageRow rows[MTP_MAX_ACTIVITIES];
} MtpPage;

/**
 * @brief Starts the server and opens the page.
 * @param page Page to open.
 * @param context Shared resources and settings, which tell whether games are installed and where.
 * @return false when the server cannot start, always on desktop; the page then stays closed.
 */
bool mtp_page_open(MtpPage *page, TabContext *context);

/**
 * @brief Stops the server and closes the page. Safe on a closed page.
 * @param page Page to close.
 */
void mtp_page_close(MtpPage *page);

/**
 * @brief Renders every text again, after a language change.
 * @param page Open page.
 * @param context Shared resources and settings.
 */
void mtp_page_refresh_texts(MtpPage *page, TabContext *context);

/**
 * @brief Reads what the server does, a few times a second, and renders the texts again when it changed.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void mtp_page_update(MtpPage *page, TabContext *context, float delta_time);

/**
 * @brief Handles the buttons: B stops the server, after a confirmation when a file is being copied.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param actions Bit mask of the triggered actions.
 */
void mtp_page_handle_actions(MtpPage *page, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap on the confirmation.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 */
void mtp_page_handle_tap(MtpPage *page, TabContext *context, float x, float y);

/**
 * @brief Tells whether the confirmation is open.
 * @param page Page.
 * @return true while the confirmation is open.
 */
bool mtp_page_is_modal(const MtpPage *page);

/**
 * @brief Gets the buttons of the page.
 * @return The labels to show in the footer.
 */
FooterLabels mtp_page_get_footer_labels(void);

/**
 * @brief Draws the page.
 * @param page Open page.
 * @param context Shared resources and settings.
 */
void mtp_page_draw(const MtpPage *page, TabContext *context);

/**
 * @brief Draws the confirmation, when it is open.
 * @param page Page.
 * @param context Shared resources and settings.
 */
void mtp_page_draw_dialog(const MtpPage *page, TabContext *context);

#endif
