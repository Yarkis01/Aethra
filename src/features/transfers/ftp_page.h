#ifndef AETHRA_FEATURES_TRANSFERS_FTP_PAGE_H
#define AETHRA_FEATURES_TRANSFERS_FTP_PAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "features/transfers/ftp_server.h"
#include "platform/system_info.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/** Lines at the bottom of the server card: user name, access, network, bytes received and sent. */
#define FTP_PAGE_FACT_COUNT 4

/**
 * @brief Text of a label and its value.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
} FtpPageFact;

/**
 * @brief Texts of one transfer of the activity.
 */
typedef struct {
    TextTexture name;
    /** What an installation held, such as "Update 1.1.3"; empty otherwise. */
    TextTexture pill;
    TextTexture state;
    TextTexture detail;
} FtpPageRow;

/**
 * @brief Page shown while the FTP server runs, in place of the cards of the tab: where to connect and what is copied.
 *
 * The page owns the server: opening the page starts it, leaving the page stops it.
 */
typedef struct {
    bool is_open;
    FtpServer *server;
    /** Address the client types, such as ftp://192.168.1.42, with the port when it is not the standard one. */
    char address[SYSTEM_INFO_TEXT_LENGTH + 16];
    char network_name[SYSTEM_INFO_TEXT_LENGTH];
    char user[FTP_CREDENTIAL_LENGTH];
    bool is_read_only;
    /** Where the games sent to the install folder go. */
    InstallStorage install_storage;

    FtpStatus status;
    /** Speed of each transfer of the status, in bytes per second, at the same index. */
    double speeds[FTP_MAX_ACTIVITIES];
    /** Transfers of the previous reading and their bytes, to measure the speeds. */
    uint32_t last_ids[FTP_MAX_ACTIVITIES];
    uint64_t last_transferred[FTP_MAX_ACTIVITIES];
    int last_count;
    /** Revision of the status the texts show. */
    uint32_t shown_revision;
    /** Time since the status was last read, in seconds. */
    float poll_time;
    /** Time since the texts were last rendered, in seconds: the "ago" times change even when the status does not. */
    float render_time;
    Dialog stop_dialog;

    TextTexture breadcrumb_root;
    TextTexture breadcrumb_page;
    TextTexture title;
    TextTexture hint;
    TextTexture address_text;
    TextTexture activity_title;
    TextTexture clients;
    TextTexture empty;
    TextTexture empty_install;
    TextTexture info;
    FtpPageFact facts[FTP_PAGE_FACT_COUNT];
    FtpPageRow rows[FTP_MAX_ACTIVITIES];
} FtpPage;

/**
 * @brief Starts the server and opens the page.
 * @param page Page to open.
 * @param context Shared resources and settings, which give the port, the credentials and the access.
 * @param network Network the console is connected to, for its address and name.
 * @return false when the server cannot start, such as when its port is taken; the page then stays closed.
 */
bool ftp_page_open(FtpPage *page, TabContext *context, const SystemInfo *network);

/**
 * @brief Stops the server and closes the page. Safe on a closed page.
 * @param page Page to close.
 */
void ftp_page_close(FtpPage *page);

/**
 * @brief Renders every text again, after a language change.
 * @param page Open page.
 * @param context Shared resources and settings.
 */
void ftp_page_refresh_texts(FtpPage *page, TabContext *context);

/**
 * @brief Reads what the server does, a few times a second, and renders the texts again when it changed.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void ftp_page_update(FtpPage *page, TabContext *context, float delta_time);

/**
 * @brief Handles the buttons: B stops the server, after a confirmation when a file is being copied.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param actions Bit mask of the triggered actions.
 */
void ftp_page_handle_actions(FtpPage *page, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap on the confirmation.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 */
void ftp_page_handle_tap(FtpPage *page, TabContext *context, float x, float y);

/**
 * @brief Tells whether the confirmation is open.
 * @param page Page.
 * @return true while the confirmation is open.
 */
bool ftp_page_is_modal(const FtpPage *page);

/**
 * @brief Gets the buttons of the page.
 * @return The labels to show in the footer.
 */
FooterLabels ftp_page_get_footer_labels(void);

/**
 * @brief Draws the page.
 * @param page Open page.
 * @param context Shared resources and settings.
 */
void ftp_page_draw(const FtpPage *page, TabContext *context);

/**
 * @brief Draws the confirmation, when it is open.
 * @param page Page.
 * @param context Shared resources and settings.
 */
void ftp_page_draw_dialog(const FtpPage *page, TabContext *context);

#endif
