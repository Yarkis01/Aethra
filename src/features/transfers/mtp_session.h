#ifndef AETHRA_FEATURES_TRANSFERS_MTP_SESSION_H
#define AETHRA_FEATURES_TRANSFERS_MTP_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "features/install/installer.h"

/** Most storages shown to the PC. */
#define MTP_MAX_STORAGES 3

/** Longest path on the console, terminator included. */
#define MTP_PATH_LENGTH 1024

/** Longest name of a storage, terminator included. */
#define MTP_STORAGE_NAME_LENGTH 64

/** Transfers kept in the status, the newest first. */
#define MTP_MAX_ACTIVITIES 6

/** Longest name of a file or a title in the status, terminator included. */
#define MTP_NAME_LENGTH 128

/** Longest folder of a file in the status, terminator included. */
#define MTP_FOLDER_LENGTH 256

/** Longest version shown of an update, terminator included. */
#define MTP_VERSION_LENGTH 17

/**
 * @brief Drive the PC shows, backed by a folder of the console.
 */
typedef struct {
    /** Id given to the PC, never 0. */
    uint32_t id;
    char name[MTP_STORAGE_NAME_LENGTH];
    /** Folder shown as the root of the drive, without the last "/". */
    char root[MTP_PATH_LENGTH];
    bool is_read_only;
    /** Installs the NSP, NSZ, XCI and XCZ files it receives instead of keeping them; root is then unused. */
    bool is_install;
    /** Where those files are installed. */
    InstallStorage install_storage;
    /** Shows the screenshots and videos of the album, a folder per game; root is then unused. */
    bool is_album;
} MtpStorage;

/**
 * @brief What a transfer does, seen from the console.
 */
typedef enum {
    /** Sent by the PC, written on the microSD. */
    MTP_ACTIVITY_RECEIVED,
    /** Read from the microSD, sent to the PC. */
    MTP_ACTIVITY_SENT,
    /** Sent by the PC to the install drive, installed as it comes. */
    MTP_ACTIVITY_INSTALL
} MtpActivityKind;

/**
 * @brief Where a transfer stands.
 */
typedef enum {
    MTP_ACTIVITY_RUNNING,
    MTP_ACTIVITY_DONE,
    /** Cut before its end, or an installation that failed. */
    MTP_ACTIVITY_FAILED
} MtpActivityState;

/**
 * @brief One file copied or installed.
 */
typedef struct {
    MtpActivityKind kind;
    MtpActivityState state;
    /** Name of the file. */
    char name[MTP_NAME_LENGTH];
    /** Folder of the file, such as "sdmc:/switch/"; empty for an installation. */
    char folder[MTP_FOLDER_LENGTH];
    /** Size of the file, 0 when unknown. */
    uint64_t size;
    /** Bytes copied so far. */
    uint64_t done;
    /** Time it ended, in SDL ticks. */
    uint32_t end_ticks;

    /** Where an installation goes. */
    InstallStorage storage;
    /** Name of the title installed, read once it is recorded; empty before. */
    char title[MTP_NAME_LENGTH];
    /** InstallKind of the titles recorded. */
    unsigned int install_kinds;
    /** Version shown of the update installed, empty when none. */
    char version[MTP_VERSION_LENGTH];
    InstallError error;
} MtpActivity;

/**
 * @brief What the PC is doing, copied for the screen.
 */
typedef struct {
    /** The PC opened a session: it shows the drives. */
    bool is_session_open;
    uint64_t sent;
    uint64_t received;
    /** A file is being copied, either way. */
    bool is_transferring;
    /** Name of that file. */
    char transfer_name[MTP_NAME_LENGTH];
    /** Newest first. */
    MtpActivity activities[MTP_MAX_ACTIVITIES];
    int activity_count;
    /** Goes up each time something above changes. */
    uint32_t revision;
} MtpStatus;

/**
 * @brief Session with the PC: the commands it sends and the objects it was given.
 */
typedef struct MtpSession MtpSession;

/**
 * @brief Creates a session. It answers through the USB port of the platform.
 * @param storages Drives to show; copied.
 * @param storage_count Number of drives, at most MTP_MAX_STORAGES.
 * @return The session, NULL when the memory is short.
 */
MtpSession *mtp_session_create(const MtpStorage *storages, int storage_count);

/**
 * @brief Destroys a session. Safe on NULL.
 * @param session Session, released.
 */
void mtp_session_destroy(MtpSession *session);

/**
 * @brief Closes the session once the PC is gone: the objects it was given are forgotten.
 * @param session Session.
 */
void mtp_session_reset(MtpSession *session);

/**
 * @brief Stops waiting for the PC, so that a transfer in progress ends soon. Safe from another thread.
 * @param session Session.
 */
void mtp_session_cancel(MtpSession *session);

/**
 * @brief Runs a command of the PC, with its data and its response.
 * @param session Session.
 * @param command Container read from the USB port.
 * @param size Size of the container.
 * @return false when the USB port failed: the PC is gone or stopped reading.
 */
bool mtp_session_handle_command(MtpSession *session, const uint8_t *command, size_t size);

/**
 * @brief Copies what the PC is doing. Safe from another thread.
 * @param session Session.
 * @param status Status to fill.
 */
void mtp_session_get_status(MtpSession *session, MtpStatus *status);

#endif
