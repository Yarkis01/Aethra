#include "features/transfers/mtp_server.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL.h>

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

struct MtpServer {
    MtpSession *session;
    /** Commands read from the PC, of PLATFORM_USB_BUFFER_SIZE bytes. */
    uint8_t *command_buffer;
    SDL_Thread *thread;
    SDL_atomic_t is_stopping;
    SDL_atomic_t is_connected;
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

        // The PC went away during the read: the cable is looked at again after a pause
        if (size < 0) {
            SDL_Delay(POLL_MS);
            continue;
        }

        if (!mtp_session_handle_command(server->session, server->command_buffer, (size_t)size))
            LOG_WARN("MTP: the PC stopped reading");
    }

    return 0;
}

MtpServer *mtp_server_start(const MtpConfig *config) {
    MtpServer *server = calloc(1, sizeof(MtpServer));
    if (server == NULL) return NULL;

    // The microSD, and a drive whose NSP and XCI files are installed as they come
    MtpStorage storages[2] = {
        { .id = SD_STORAGE_ID, .name = SD_STORAGE_NAME },
        { .id = INSTALL_STORAGE_ID, .root = INSTALL_STORAGE_ROOT, .is_install = true, .install_storage = config->install_storage },
    };
    snprintf(storages[0].root, sizeof(storages[0].root), "%s", config->sd_root);
    snprintf(storages[1].name, sizeof(storages[1].name), "%s", i18n_get(STR_FTP_INSTALL_FOLDER));

    server->session = mtp_session_create(storages, config->is_install_enabled ? 2 : 1);
    server->command_buffer = platform_usb_alloc();
    if (server->session == NULL || server->command_buffer == NULL || !platform_usb_open()) {
        mtp_session_destroy(server->session);
        platform_usb_free(server->command_buffer);
        free(server);
        return NULL;
    }

    server->thread = SDL_CreateThread(run_server, "mtp_server", server);
    if (server->thread == NULL) {
        LOG_ERROR("MTP: cannot start the thread: %s", SDL_GetError());
        platform_usb_close();
        mtp_session_destroy(server->session);
        platform_usb_free(server->command_buffer);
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
    SDL_WaitThread(server->thread, NULL);
    platform_usb_close();
    mtp_session_destroy(server->session);
    platform_usb_free(server->command_buffer);
    free(server);
    LOG_INFO("MTP: stopped");
}

void mtp_server_get_status(MtpServer *server, MtpServerStatus *status) {
    status->is_connected = SDL_AtomicGet(&server->is_connected) != 0;
    mtp_session_get_status(server->session, &status->session);
}
