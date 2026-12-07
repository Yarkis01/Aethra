#ifndef AETHRA_FEATURES_TRANSFERS_MTP_SERVER_H
#define AETHRA_FEATURES_TRANSFERS_MTP_SERVER_H

#include <stdbool.h>

#include "features/transfers/mtp_session.h"

/**
 * @brief How the server is set up, read when it starts.
 */
typedef struct {
    /** Folder shown as the microSD drive. */
    char sd_root[MTP_PATH_LENGTH];
    /** Shows a drive whose NSP, NSZ, XCI and XCZ files are installed as they come. */
    bool is_install_enabled;
    /** Where those files are installed. */
    InstallStorage install_storage;
    /** Shows a drive with the screenshots and videos of the album, read only. */
    bool is_album_shown;
} MtpConfig;

/**
 * @brief What the server is doing, copied for the screen.
 */
typedef struct {
    /** A PC has set the console up: the cable is in. */
    bool is_connected;
    MtpStatus session;
} MtpServerStatus;

/**
 * @brief MTP server answering the PC over USB, in a thread of its own.
 */
typedef struct MtpServer MtpServer;

/**
 * @brief Presents the console to the PC and starts answering it.
 * @param config How the server is set up; copied.
 * @return The server, NULL when the USB port cannot be used, always on desktop.
 */
MtpServer *mtp_server_start(const MtpConfig *config);

/**
 * @brief Stops the server: the console leaves the PC and the thread is waited for.
 * @param server Server to stop, released. Safe on NULL.
 */
void mtp_server_stop(MtpServer *server);

/**
 * @brief Copies what the server is doing.
 * @param server Running server.
 * @param status Status to fill.
 */
void mtp_server_get_status(MtpServer *server, MtpServerStatus *status);

#endif
