#include "features/transfers/mtp_server.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL.h>

#include "platform/album.h"
#include "platform/usb.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"

/** How often the thread looks at the cable and at the stop request, in milliseconds. */
#define POLL_MS 100
#define SD_STORAGE_ID 0x00010001
#define SD_STORAGE_NAME "microSD"
#define INSTALL_STORAGE_ID 0x00020001
/** Root of the install storage: a name only, nothing is read or written there. */
#define INSTALL_STORAGE_ROOT "install:"
#define ALBUM_STORAGE_ID 0x00030001
/** Root of the album storage: a name only, the album service gives the files. */
#define ALBUM_STORAGE_ROOT "album:"

struct MtpServer {
    MtpSession *session;
    /** Commands read from the PC, of PLATFORM_USB_BUFFER_SIZE bytes. */
    uint8_t *command_buffer;
    SDL_Thread *thread;
    SDL_atomic_t is_stopping;
    SDL_atomic_t is_connected;
    /** The album service is open, to close with the server. */
    bool is_album_open;
};

/**
 * @brief Follows the cable: the session is closed once the PC is gone.
 * @param server Server.
 * @param was_connected Whether the PC was there before; updated.
 * @return true while a PC is there.
 */
static bool follow_connection(MtpServer *server, bool *was_connected) {
    bool is_connected = platform_usb_is_configured();
    if (is_connected == *was_connected) return is_connected;

    LOG_INFO("MTP: PC %s", is_connected ? "connected" : "disconnected");
    if (!is_connected) mtp_session_reset(server->session);
    SDL_AtomicSet(&server->is_connected, is_connected ? 1 : 0);
    *was_connected = is_connected;
    return is_connected;
}

/**
 * @brief Thread of the server: reads the commands of the PC and answers them until asked to stop.
 * @param data Server.
 * @return 0.
 */
static int run_server(void *data) {
    MtpServer *server = data;
    bool was_connected = false;

    while (SDL_AtomicGet(&server->is_stopping) == 0) {
        if (!follow_connection(server, &was_connected)) {
            SDL_Delay(POLL_MS);
            continue;
        }

        int64_t size = platform_usb_read(server->command_buffer, PLATFORM_USB_BUFFER_SIZE, POLL_MS);
        if (size == 0) continue;

        // A cancel between two commands has nothing to drop: the device is ready again at once
        if (size < 0 && platform_usb_is_cancelled()) {
            platform_usb_end_cancel();
            continue;
        }

        // The PC went away during the read: the cable is looked at again after a pause
        if (size < 0) {
            SDL_Delay(POLL_MS);
            continue;
        }

        if (!mtp_session_handle_command(server->session, server->command_buffer, (size_t)size))
            LOG_WARN("MTP: the PC is gone");
    }

    return 0;
}

MtpServer *mtp_server_start(const MtpConfig *config) {
    MtpServer *server = calloc(1, sizeof(MtpServer));
    if (server == NULL) return NULL;

    // The microSD, a drive whose NSP, NSZ, XCI and XCZ files are installed as they come, and the album, as asked
    MtpStorage storages[MTP_MAX_STORAGES];
    int storage_count = 0;
    storages[storage_count] = (MtpStorage){ .id = SD_STORAGE_ID, .name = SD_STORAGE_NAME };
    snprintf(storages[storage_count++].root, sizeof(storages[0].root), "%s", config->sd_root);
    if (config->is_install_enabled) {
        storages[storage_count] = (MtpStorage){ .id = INSTALL_STORAGE_ID, .root = INSTALL_STORAGE_ROOT, .is_install = true, .install_storage = config->install_storage };
        snprintf(storages[storage_count++].name, sizeof(storages[0].name), "%s", i18n_get(STR_FTP_INSTALL_FOLDER));
    }

    // Without its service the album is left out, the rest still works
    server->is_album_open = config->is_album_shown && platform_album_open();
    if (server->is_album_open) {
        storages[storage_count] = (MtpStorage){ .id = ALBUM_STORAGE_ID, .root = ALBUM_STORAGE_ROOT, .is_read_only = true, .is_album = true };
        snprintf(storages[storage_count++].name, sizeof(storages[0].name), "%s", i18n_get(STR_MTP_ALBUM_DRIVE));
    }

    server->session = mtp_session_create(storages, storage_count);
    server->command_buffer = platform_usb_alloc();
    if (server->session == NULL || server->command_buffer == NULL || !platform_usb_open()) {
        mtp_session_destroy(server->session);
        platform_usb_free(server->command_buffer);
        if (server->is_album_open) platform_album_close();
        free(server);
        return NULL;
    }

    server->thread = SDL_CreateThread(run_server, "mtp_server", server);
    if (server->thread == NULL) {
        LOG_ERROR("MTP: cannot start the thread: %s", SDL_GetError());
        platform_usb_close();
        mtp_session_destroy(server->session);
        platform_usb_free(server->command_buffer);
        if (server->is_album_open) platform_album_close();
        free(server);
        return NULL;
    }

    LOG_INFO("MTP: started");
    return server;
}

void mtp_server_stop(MtpServer *server) {
    if (server == NULL) return;

    SDL_AtomicSet(&server->is_stopping, 1);
    mtp_session_cancel(server->session);
    platform_usb_interrupt();
    SDL_WaitThread(server->thread, NULL);
    platform_usb_close();
    mtp_session_destroy(server->session);
    platform_usb_free(server->command_buffer);
    if (server->is_album_open) platform_album_close();
    free(server);
    LOG_INFO("MTP: stopped");
}

void mtp_server_get_status(MtpServer *server, MtpServerStatus *status) {
    status->is_connected = SDL_AtomicGet(&server->is_connected) != 0;
    mtp_session_get_status(server->session, &status->session);
}
