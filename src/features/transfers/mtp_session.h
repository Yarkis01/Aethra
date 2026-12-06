#ifndef AETHRA_FEATURES_TRANSFERS_MTP_SESSION_H
#define AETHRA_FEATURES_TRANSFERS_MTP_SESSION_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Most storages shown to the PC. */
#define MTP_MAX_STORAGES 3

/** Longest path on the console, terminator included. */
#define MTP_PATH_LENGTH 1024

/** Longest name of a storage, terminator included. */
#define MTP_STORAGE_NAME_LENGTH 64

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
} MtpStorage;

/**
 * @brief What the PC is doing, copied for the screen.
 */
typedef struct {
    /** The PC opened a session: it shows the drives. */
    bool is_session_open;
    uint64_t sent;
    uint64_t received;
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
