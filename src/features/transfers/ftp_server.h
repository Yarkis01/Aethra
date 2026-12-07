#ifndef AETHRA_FEATURES_TRANSFERS_FTP_SERVER_H
#define AETHRA_FEATURES_TRANSFERS_FTP_SERVER_H

#include <stdbool.h>
#include <stdint.h>

#include "features/install/installer.h"
#include "features/transfers/ftp_path.h"

/** Longest user name or password, terminator included. */
#define FTP_CREDENTIAL_LENGTH 64

/** Transfers kept in the activity, the newest first. */
#define FTP_MAX_ACTIVITIES 6

/** Longest file name kept in the activity, terminator included. */
#define FTP_ACTIVITY_NAME_LENGTH 128

/** Text of an IPv4 address, terminator included. */
#define FTP_ADDRESS_LENGTH 16

/** Longest version shown of an update, terminator included. */
#define FTP_VERSION_LENGTH 17

/** Folders of the root. Their names are part of the paths clients keep, so they stay the same in every language. */
#define FTP_SD_FOLDER "microSD"
#define FTP_INSTALL_FOLDER "Install (NSP, XCI, XCZ, NSZ)"
#define FTP_ALBUM_FOLDER "Album"

/** Standard port of FTP, the one clients use when the address gives none. */
#define FTP_STANDARD_PORT 21

/**
 * @brief How the server is set up, read when it starts.
 */
typedef struct {
    uint16_t port;
    /** Empty for an anonymous access, where any user name and password are accepted. */
    char user[FTP_CREDENTIAL_LENGTH];
    char password[FTP_CREDENTIAL_LENGTH];
    /** Refuses every command that would change the microSD. */
    bool is_read_only;
    /** Real folder of the microSD, shown to the clients as "/microSD". */
    char root[FTP_PATH_LENGTH];
    /** Size at which a file received becomes a concatenation file, as the microSD in FAT32 stops at 4 GB; 0 for none. */
    uint64_t file_part_size;
    /** Shows the install folder at the root: its NSP, NSZ, XCI and XCZ files are installed as they come, instead of written. */
    bool is_install_shown;
    /** Where those files are installed. */
    InstallStorage install_storage;
    /** Shows the album at the root, read only: a folder per game with its screenshots and videos. */
    bool is_album_shown;
} FtpConfig;

/**
 * @brief Way a file goes, seen from the console.
 */
typedef enum {
    /** Sent by the PC, written on the microSD. */
    FTP_DIRECTION_RECEIVED,
    /** Read from the microSD, sent to the PC. */
    FTP_DIRECTION_SENT
} FtpDirection;

/**
 * @brief Where a transfer stands.
 */
typedef enum {
    FTP_TRANSFER_RUNNING,
    FTP_TRANSFER_DONE,
    /** Cut before its end: the connection dropped, the client cancelled or the microSD failed. */
    FTP_TRANSFER_FAILED
} FtpTransferState;

/**
 * @brief One file sent or received.
 */
typedef struct {
    /** Number given by the server, unique while it runs. */
    uint32_t id;
    char name[FTP_ACTIVITY_NAME_LENGTH];
    /** Folder of the file, as the client sees it. */
    char folder[FTP_PATH_LENGTH];
    FtpDirection direction;
    FtpTransferState state;
    /** Size of the whole file; 0 when unknown, as for a file received. */
    uint64_t size;
    uint64_t transferred;
    /** Time the transfer ended, in SDL ticks. */
    uint32_t end_ticks;
    /** A file sent to the install folder: it is installed, not written. */
    bool is_install;
    /** Name of the title installed, read once it is recorded; empty before. */
    char title[FTP_ACTIVITY_NAME_LENGTH];
    /** Bytes of contents installed, out of the total the package holds (0 until its header is read). */
    uint64_t install_done;
    uint64_t install_total;
    InstallError install_error;
    /** InstallKind of the titles recorded, 0 before the end. */
    unsigned int install_kinds;
    /** Version shown of the update installed, empty when none. */
    char install_version[FTP_VERSION_LENGTH];
} FtpActivity;

/**
 * @brief What the server is doing, copied for the screen.
 */
typedef struct {
    int client_count;
    /** Address of the client that connected last, empty before the first one. */
    char last_client[FTP_ADDRESS_LENGTH];
    uint64_t received;
    uint64_t sent;
    /** Newest first. */
    FtpActivity activities[FTP_MAX_ACTIVITIES];
    int activity_count;
    /** Goes up each time something above changes, so that the screen only renders its texts again then. */
    uint32_t revision;
} FtpStatus;

/**
 * @brief FTP server running in threads of its own, one per client.
 */
typedef struct FtpServer FtpServer;

/**
 * @brief Starts the server. The network stack must be started.
 * @param config How the server is set up; copied.
 * @return The server, NULL when its port cannot be used.
 */
FtpServer *ftp_server_start(const FtpConfig *config);

/**
 * @brief Stops the server: the transfers are cut, the clients disconnected, and the threads waited for.
 * @param server Server to stop, released. Safe on NULL.
 */
void ftp_server_stop(FtpServer *server);

/**
 * @brief Copies what the server is doing.
 * @param server Running server.
 * @param status Status to fill.
 */
void ftp_server_get_status(FtpServer *server, FtpStatus *status);

/**
 * @brief Tells whether a file is being sent or received.
 * @param server Running server.
 * @return true while a transfer runs.
 */
bool ftp_server_is_transferring(FtpServer *server);

#endif
