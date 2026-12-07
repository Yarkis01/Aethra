// Sizes and offsets of files past 2 GB, on Windows as well
#define _FILE_OFFSET_BITS 64

#include "features/transfers/ftp_server.h"

#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include <SDL.h>

#include "features/transfers/album_index.h"
#include "features/transfers/file_reader.h"
#include "features/transfers/file_writer.h"
#include "platform/album.h"
#include "platform/network.h"
#include "platform/platform.h"
#include "shared/logger.h"

/** Clients served at once; FTP clients open a few connections each, for browsing and for transfers. */
#define MAX_SESSIONS 8

/** Longest wait between two looks at whether the server is stopping, in milliseconds. */
#define WAIT_STEP_MS 250
/** Time without any command after which a client is disconnected. */
#define IDLE_TIMEOUT_MS (10 * 60 * 1000)
/** Longest wait for the data connection of a transfer, and for a stalled transfer. */
#define DATA_TIMEOUT_MS (30 * 1000)

#define THREAD_STACK_SIZE (128 * 1024)
#define COMMAND_LENGTH 1024
#define REPLY_LENGTH (FTP_PATH_LENGTH * 2 + 128)
#define REAL_PATH_LENGTH (FTP_PATH_LENGTH * 2)
#define COMMAND_NAME_LENGTH 8
/** Files are read and written by large blocks: the microSD is much slower with small ones. */
#define TRANSFER_BUFFER_SIZE (512 * 1024)
/** Send and receive buffers of the data connections, large enough for the latency of Wi-Fi. */
#define DATA_SOCKET_BUFFER_SIZE (1024 * 1024)
#define BYTES_PER_MEGABYTE (1024.0 * 1024.0)
/** Name of the first part of a concatenation file, inside its folder. */
/** Bytes of a listing gathered before they are sent. */
#define LISTING_BUFFER_SIZE (16 * 1024)
#define LISTING_LINE_LENGTH (FTP_PATH_LENGTH + 128)

/** Listing dates of files older than this show a year instead of a time, like ls. */
#define RECENT_SECONDS (182 * 24 * 60 * 60)

#define SYSTEM_NAME "UNIX Type: L8"
#define WELCOME_TEXT "Aethra FTP ready"

/**
 * @brief How the next transfer reaches the client.
 */
typedef enum {
    DATA_MODE_NONE,
    /** PASV or EPSV: the console listens, the client connects. */
    DATA_MODE_PASSIVE,
    /** PORT or EPRT: the console connects to the client. */
    DATA_MODE_ACTIVE
} DataMode;

/**
 * @brief Kinds of folder listings.
 */
typedef enum {
    /** LIST: lines in the format of ls -l, read by people and by most clients. */
    LISTING_LONG,
    /** NLST: names only. */
    LISTING_NAMES,
    /** MLSD: facts in a strict format, for clients that know it. */
    LISTING_FACTS
} ListingKind;

/**
 * @brief Connection of one client, served by a thread of its own.
 */
typedef struct {
    FtpServer *server;
    SDL_Thread *thread;
    bool is_used;
    /** Set by the thread when it ends, so that the listener can wait for it and reuse the slot. */
    SDL_atomic_t is_finished;

    PlatformSocket control;
    uint32_t peer_address;
    bool is_logged_in;
    char user[FTP_CREDENTIAL_LENGTH];
    char current[FTP_PATH_LENGTH];
    char rename_from[FTP_PATH_LENGTH];
    uint64_t restart_offset;

    DataMode data_mode;
    PlatformSocket passive_listener;
    uint32_t active_address;
    uint16_t active_port;

    char line[COMMAND_LENGTH];
    size_t line_used;
} FtpSession;

struct FtpServer {
    FtpConfig config;
    PlatformSocket listener;
    SDL_Thread *thread;
    SDL_atomic_t is_stopping;
    /** Guards the status, read by the screen while the sessions change it. */
    SDL_mutex *mutex;
    FtpStatus status;
    uint32_t next_activity_id;
    FtpSession sessions[MAX_SESSIONS];
    /** The album service is open: the root shows the album. */
    bool is_album_open;
    /** Guards the album service, which reads one file at a time for every session, and the index. */
    SDL_mutex *album_mutex;
    bool is_album_listed;
    AlbumIndex album;
};

/**
 * @brief What a path seen by the client leads to.
 */
typedef enum {
    PLACE_MISSING,
    /** "/", whose folders only exist for the clients. */
    PLACE_ROOT,
    /** "/microSD" and what it holds: real files. */
    PLACE_SD,
    PLACE_INSTALL_FOLDER,
    /** A file sent to the install folder, installed instead of written. */
    PLACE_INSTALL_FILE,
    PLACE_ALBUM_FOLDER,
    /** Folder of a game of the album. */
    PLACE_ALBUM_GAME,
    /** Screenshot or video of the album. */
    PLACE_ALBUM_FILE
} PlaceKind;

/**
 * @brief Path seen by the client, located.
 */
typedef struct {
    PlaceKind kind;
    /** Real path, for PLACE_SD. */
    char real_path[REAL_PATH_LENGTH];
    /** "/microSD" itself, which can be neither renamed nor deleted. */
    bool is_sd_root;
    /** Game, for PLACE_ALBUM_GAME. */
    uint64_t album_application_id;
    /** Date of the folder of the game, for PLACE_ALBUM_GAME. */
    time_t album_date;
    /** Copy of the file, for PLACE_ALBUM_FILE: the album may be listed again while it is read. */
    PlatformAlbumFile album_file;
} Place;

/**
 * @brief Handles one command of a client.
 * @param session Session of the client.
 * @param argument Text after the command name, empty when none.
 */
typedef void (*CommandHandler)(FtpSession *session, const char *argument);

/**
 * @brief Command of the protocol and how it is handled.
 */
typedef struct {
    const char *name;
    CommandHandler handler;
    /** Refused before the client logs in. */
    bool is_login_needed;
    /** Refused when the server is read only. */
    bool is_write;
} Command;

/**
 * @brief Tells whether the server is stopping.
 * @param server Server.
 * @return true once ftp_server_stop() was called.
 */
static bool is_stopping(FtpServer *server) {
    return SDL_AtomicGet(&server->is_stopping) != 0;
}

/**
 * @brief Waits on a socket by short steps, giving up when the server stops.
 * @param server Server.
 * @param socket Socket.
 * @param is_write true to wait until it can be written, false until it can be read.
 * @param timeout_ms Longest wait.
 * @return PLATFORM_SOCKET_ERROR when the server stops.
 */
static PlatformSocketWait wait_socket(FtpServer *server, PlatformSocket socket, bool is_write, int timeout_ms) {
    for (int waited = 0; waited < timeout_ms; waited += WAIT_STEP_MS) {
        if (is_stopping(server)) return PLATFORM_SOCKET_ERROR;

        PlatformSocketWait result = platform_socket_wait(socket, is_write, WAIT_STEP_MS);
        if (result != PLATFORM_SOCKET_TIMEOUT) return result;
    }

    return PLATFORM_SOCKET_TIMEOUT;
}

/**
 * @brief Sends every byte, waiting while the client reads slowly.
 * @param server Server.
 * @param socket Socket.
 * @param buffer Bytes to send.
 * @param length Number of bytes.
 * @return false when the connection failed, stalled or the server stops.
 */
static bool send_all(FtpServer *server, PlatformSocket socket, const void *buffer, size_t length) {
    const char *bytes = buffer;
    while (length > 0) {
        if (wait_socket(server, socket, true, DATA_TIMEOUT_MS) != PLATFORM_SOCKET_READY) return false;

        int sent = platform_socket_send(socket, bytes, length);
        if (sent <= 0) return false;

        bytes += sent;
        length -= (size_t)sent;
    }

    return true;
}

/**
 * @brief Sends a reply on the control connection, ending it with CRLF.
 * @param session Session.
 * @param format Reply, starting with its code, in printf format.
 */
static void reply(FtpSession *session, const char *format, ...) {
    char text[REPLY_LENGTH];
    va_list arguments;
    va_start(arguments, format);
    int length = vsnprintf(text, sizeof(text) - 2, format, arguments);
    va_end(arguments);
    if (length < 0) return;
    if ((size_t)length > sizeof(text) - 3) length = (int)sizeof(text) - 3;

    text[length++] = '\r';
    text[length++] = '\n';
    send_all(session->server, session->control, text, (size_t)length);
}

/**
 * @brief Writes an IPv4 address as text.
 * @param address Address, in host order.
 * @param out Buffer of FTP_ADDRESS_LENGTH bytes.
 */
static void format_address(uint32_t address, char *out) {
    snprintf(
        out,
        FTP_ADDRESS_LENGTH,
        "%u.%u.%u.%u",
        (unsigned int)(address >> 24) & 0xFF,
        (unsigned int)(address >> 16) & 0xFF,
        (unsigned int)(address >> 8) & 0xFF,
        (unsigned int)address & 0xFF
    );
}

// Status shown on the screen

/**
 * @brief Changes the number of clients connected.
 * @param server Server.
 * @param delta 1 when a client connects, -1 when it leaves.
 * @param peer_address Address of the client that connects, ignored when it leaves.
 */
static void change_client_count(FtpServer *server, int delta, uint32_t peer_address) {
    SDL_LockMutex(server->mutex);
    server->status.client_count += delta;
    if (delta > 0) format_address(peer_address, server->status.last_client);
    server->status.revision++;
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Adds a running transfer at the top of the activity. When it is full, the oldest ended transfer leaves.
 * @param server Server.
 * @param path Path of the file, as the client sees it.
 * @param direction Way the file goes.
 * @param size Size of the whole file, 0 when unknown.
 * @return Number of the transfer, for the updates that follow.
 */
static uint32_t begin_activity(FtpServer *server, const char *path, FtpDirection direction, uint64_t size) {
    SDL_LockMutex(server->mutex);
    FtpStatus *status = &server->status;

    int removed = status->activity_count < FTP_MAX_ACTIVITIES ? status->activity_count : FTP_MAX_ACTIVITIES - 1;
    for (int index = status->activity_count - 1; index >= 0 && status->activity_count == FTP_MAX_ACTIVITIES; index--) {
        if (status->activities[index].state == FTP_TRANSFER_RUNNING) continue;

        removed = index;
        break;
    }

    memmove(&status->activities[1], &status->activities[0], sizeof(FtpActivity) * (size_t)removed);
    if (status->activity_count < FTP_MAX_ACTIVITIES) status->activity_count++;

    FtpActivity *activity = &status->activities[0];
    *activity = (FtpActivity){ .id = ++server->next_activity_id, .direction = direction, .state = FTP_TRANSFER_RUNNING, .size = size };
    snprintf(activity->name, sizeof(activity->name), "%s", ftp_path_get_name(path));
    ftp_path_get_parent(path, activity->folder, sizeof(activity->folder));
    status->revision++;

    uint32_t id = activity->id;
    SDL_UnlockMutex(server->mutex);
    return id;
}

/**
 * @brief Finds a transfer of the activity, while the mutex is held.
 * @param server Server.
 * @param id Number of the transfer.
 * @return The transfer, NULL once it left the activity.
 */
static FtpActivity *find_activity(FtpServer *server, uint32_t id) {
    for (int index = 0; index < server->status.activity_count; index++) {
        if (server->status.activities[index].id == id) return &server->status.activities[index];
    }

    return NULL;
}

/**
 * @brief Counts bytes of a transfer.
 * @param server Server.
 * @param id Number of the transfer.
 * @param direction Way the bytes went.
 * @param count Number of bytes.
 */
static void add_progress(FtpServer *server, uint32_t id, FtpDirection direction, uint64_t count) {
    SDL_LockMutex(server->mutex);
    if (direction == FTP_DIRECTION_RECEIVED) server->status.received += count;
    else server->status.sent += count;

    FtpActivity *activity = find_activity(server, id);
    if (activity != NULL) activity->transferred += count;
    server->status.revision++;
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Marks a transfer as ended.
 * @param server Server.
 * @param id Number of the transfer.
 * @param is_done true when the whole file went through.
 */
static void end_activity(FtpServer *server, uint32_t id, bool is_done) {
    SDL_LockMutex(server->mutex);
    FtpActivity *activity = find_activity(server, id);
    if (activity != NULL) {
        activity->state = is_done ? FTP_TRANSFER_DONE : FTP_TRANSFER_FAILED;
        activity->end_ticks = SDL_GetTicks();
    }

    server->status.revision++;
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Counts the part of a resumed file the client already had, without adding it to the bytes sent.
 * @param server Server.
 * @param id Number of the transfer.
 * @param offset Bytes the transfer starts after.
 */
static void set_activity_start(FtpServer *server, uint32_t id, uint64_t offset) {
    SDL_LockMutex(server->mutex);
    FtpActivity *activity = find_activity(server, id);
    if (activity != NULL) activity->transferred = offset;
    SDL_UnlockMutex(server->mutex);
}

// Files of the microSD

/**
 * @brief Tells whether a path is a folder of the root or lies inside it.
 * @param path Resolved path.
 * @param folder Name of the folder of the root.
 * @return What follows the folder in the path, empty or starting with a slash; NULL when the path lies elsewhere.
 */
static const char *match_root_folder(const char *path, const char *folder) {
    size_t length = strlen(folder);
    if (path[0] != '/' || strncmp(path + 1, folder, length) != 0) return NULL;

    const char *rest = path + 1 + length;
    return rest[0] == '\0' || rest[0] == '/' ? rest : NULL;
}

/**
 * @brief Lists the album the first time a session looks into it. The album mutex must be held.
 * @param server Server.
 */
static void list_album_once(FtpServer *server) {
    if (server->is_album_listed) return;

    album_index_build(&server->album);
    server->is_album_listed = true;
}

/**
 * @brief Locates a path inside the album: a game folder, or a file of one.
 * @param server Server.
 * @param rest Path after "/Album", empty or starting with a slash.
 * @param place Place to fill; left missing when the game or the file does not exist.
 */
static void locate_in_album(FtpServer *server, const char *rest, Place *place) {
    if (rest[0] == '\0') {
        place->kind = PLACE_ALBUM_FOLDER;
        return;
    }

    // "/game" or "/game/file", nothing deeper
    const char *file_name = strchr(rest + 1, '/');
    size_t game_length = file_name != NULL ? (size_t)(file_name - rest - 1) : strlen(rest + 1);
    char game_name[ALBUM_NAME_LENGTH];
    if (game_length >= sizeof(game_name) || (file_name != NULL && strchr(file_name + 1, '/') != NULL)) return;

    memcpy(game_name, rest + 1, game_length);
    game_name[game_length] = '\0';

    SDL_LockMutex(server->album_mutex);
    list_album_once(server);
    int game = album_index_find_game(&server->album, game_name);
    int file = game >= 0 && file_name != NULL ? album_index_find_file(&server->album, game, file_name + 1) : -1;
    if (game >= 0 && file_name == NULL) {
        place->kind = PLACE_ALBUM_GAME;
        place->album_application_id = server->album.games[game].application_id;
        place->album_date = server->album.games[game].newest;
    } else if (file >= 0) {
        place->kind = PLACE_ALBUM_FILE;
        place->album_file = server->album.files[file];
    }

    SDL_UnlockMutex(server->album_mutex);
}

/**
 * @brief Locates a path seen by the client among the folders of the root.
 * @param server Server.
 * @param path Resolved path.
 * @param place Place to fill.
 */
static void locate(FtpServer *server, const char *path, Place *place) {
    place->kind = PLACE_MISSING;
    place->is_sd_root = false;
    if (strcmp(path, "/") == 0) {
        place->kind = PLACE_ROOT;
        return;
    }

    const char *rest = match_root_folder(path, FTP_SD_FOLDER);
    if (rest != NULL) {
        // The root of the microSD keeps its slash: "sdmc:" alone is no folder
        place->kind = PLACE_SD;
        place->is_sd_root = rest[0] == '\0';
        snprintf(place->real_path, sizeof(place->real_path), "%s%s", server->config.root, place->is_sd_root ? "/" : rest);
        return;
    }

    rest = server->config.is_install_shown ? match_root_folder(path, FTP_INSTALL_FOLDER) : NULL;
    if (rest != NULL) {
        // Files go right in the install folder, without subfolders
        if (rest[0] == '\0') place->kind = PLACE_INSTALL_FOLDER;
        else if (strchr(rest + 1, '/') == NULL) place->kind = PLACE_INSTALL_FILE;
        return;
    }

    rest = server->is_album_open ? match_root_folder(path, FTP_ALBUM_FOLDER) : NULL;
    if (rest != NULL) locate_in_album(server, rest, place);
}

/**
 * @brief Tells whether a place is a file or folder of the microSD that can be changed: anything but its root.
 * @param place Located path.
 * @return true inside the microSD.
 */
static bool is_changeable(const Place *place) {
    return place->kind == PLACE_SD && !place->is_sd_root;
}

/**
 * @brief Fills the information of a folder that has no file behind it.
 * @param info Information to fill.
 */
static void fill_virtual_folder(struct stat *info) {
    memset(info, 0, sizeof(*info));
    info->st_mode = S_IFDIR;
    info->st_mtime = time(NULL);
}

/**
 * @brief Fills the information of a screenshot or video of the album.
 * @param info Information to fill.
 * @param file Album file.
 */
static void fill_album_file(struct stat *info, const PlatformAlbumFile *file) {
    memset(info, 0, sizeof(*info));
    info->st_mode = S_IFREG;
    info->st_size = (off_t)file->size;
    info->st_mtime = album_get_date(file);
}

/**
 * @brief Reads the information of a located path.
 * @param place Located path.
 * @param info Information to fill.
 * @return false when the path does not exist.
 */
static bool read_place_info(const Place *place, struct stat *info) {
    switch (place->kind) {
    case PLACE_ROOT:
    case PLACE_INSTALL_FOLDER:
    case PLACE_ALBUM_FOLDER:
        fill_virtual_folder(info);
        return true;
    case PLACE_ALBUM_GAME:
        fill_virtual_folder(info);
        info->st_mtime = place->album_date;
        return true;
    case PLACE_ALBUM_FILE:
        fill_album_file(info, &place->album_file);
        return true;
    case PLACE_SD:
        if (stat(place->real_path, info) == 0) return true;
        if (!place->is_sd_root) return false;

        // The root of the microSD may refuse stat with its trailing slash, yet it always exists
        fill_virtual_folder(info);
        return true;
    default:
        return false;
    }
}

/**
 * @brief Reads the information of a path seen by the client.
 * @param server Server.
 * @param path Resolved path.
 * @param info Information to fill.
 * @return false when the path does not exist.
 */
static bool read_info(FtpServer *server, const char *path, struct stat *info) {
    Place place;
    locate(server, path, &place);
    return read_place_info(&place, info);
}

/**
 * @brief Creates a folder.
 * @param path Real path of the folder.
 * @return true on success.
 */
static bool make_directory(const char *path) {
#ifdef _WIN32
    return _mkdir(path) == 0;
#else
    return mkdir(path, 0777) == 0;
#endif
}


/**
 * @brief Writes a date with strftime, in UTC.
 * @param server Server, whose mutex guards gmtime, shared by the threads.
 * @param date Date.
 * @param format Format of strftime.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_date(FtpServer *server, time_t date, const char *format, char *out, size_t length) {
    SDL_LockMutex(server->mutex);
    struct tm *parts = gmtime(&date);
    if (parts == NULL || strftime(out, length, format, parts) == 0) snprintf(out, length, "?");
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Writes one entry of a listing.
 * @param server Server.
 * @param kind Kind of listing.
 * @param name Name of the entry.
 * @param info Information of the entry.
 * @param out Buffer of LISTING_LINE_LENGTH bytes.
 * @return Length of the line, CRLF included.
 */
static int format_listing_line(FtpServer *server, ListingKind kind, const char *name, const struct stat *info, char *out) {
    bool is_directory = S_ISDIR(info->st_mode);
    unsigned long long size = is_directory ? 0 : (unsigned long long)info->st_size;
    char date[24];

    if (kind == LISTING_NAMES) return snprintf(out, LISTING_LINE_LENGTH, "%s\r\n", name);

    if (kind == LISTING_FACTS) {
        format_date(server, info->st_mtime, "%Y%m%d%H%M%S", date, sizeof(date));
        if (is_directory) return snprintf(out, LISTING_LINE_LENGTH, "type=dir;modify=%s; %s\r\n", date, name);
        return snprintf(out, LISTING_LINE_LENGTH, "type=file;size=%llu;modify=%s; %s\r\n", size, date, name);
    }

    // Like ls: the time for a recent file, the year for an old one
    time_t now = time(NULL);
    bool is_recent = info->st_mtime <= now && now - info->st_mtime < RECENT_SECONDS;
    format_date(server, info->st_mtime, is_recent ? "%b %d %H:%M" : "%b %d  %Y", date, sizeof(date));
    const char *mode = is_directory ? "drwxr-xr-x" : "-rw-r--r--";
    return snprintf(out, LISTING_LINE_LENGTH, "%s 1 switch switch %13llu %s %s\r\n", mode, size, date, name);
}

// Data connection

/**
 * @brief Closes the data listener of a passive transfer and forgets how the next transfer connects.
 * @param session Session.
 */
static void reset_data_mode(FtpSession *session) {
    platform_socket_close(session->passive_listener);
    session->passive_listener = PLATFORM_SOCKET_INVALID;
    session->data_mode = DATA_MODE_NONE;
}

/**
 * @brief Opens the data connection set up by PASV, EPSV, PORT or EPRT. Used once: the next transfer needs a new one.
 * @param session Session.
 * @return The connection, PLATFORM_SOCKET_INVALID when the client never came.
 */
static PlatformSocket open_data_connection(FtpSession *session) {
    PlatformSocket connection = PLATFORM_SOCKET_INVALID;
    if (session->data_mode == DATA_MODE_PASSIVE
        && wait_socket(session->server, session->passive_listener, false, DATA_TIMEOUT_MS) == PLATFORM_SOCKET_READY) {
        connection = platform_socket_accept(session->passive_listener, NULL);
    } else if (session->data_mode == DATA_MODE_ACTIVE) {
        connection = platform_socket_connect(session->active_address, session->active_port, DATA_SOCKET_BUFFER_SIZE);
    }

    reset_data_mode(session);
    return connection;
}

/**
 * @brief Checks that a transfer can start, and tells the client it does.
 * @param session Session.
 * @return The data connection, PLATFORM_SOCKET_INVALID after replying with the error.
 */
static PlatformSocket start_data_transfer(FtpSession *session) {
    if (session->data_mode == DATA_MODE_NONE) {
        reply(session, "425 Use PASV or PORT first");
        return PLATFORM_SOCKET_INVALID;
    }

    // Some clients only connect once they read this reply, so it comes before the wait
    reply(session, "150 Opening data connection");
    PlatformSocket connection = open_data_connection(session);
    if (connection == PLATFORM_SOCKET_INVALID) reply(session, "425 Cannot open data connection");
    return connection;
}

// Commands

/**
 * @brief Resolves the path given to a command against the current folder.
 * @param session Session.
 * @param argument Path sent by the client.
 * @param out Buffer of FTP_PATH_LENGTH bytes.
 * @return false after replying with the error, when the path is too long.
 */
static bool resolve_argument(FtpSession *session, const char *argument, char *out) {
    if (ftp_path_resolve(session->current, argument, out, FTP_PATH_LENGTH)) return true;

    reply(session, "553 Path too long");
    return false;
}

/**
 * @brief Writes a path in a reply, doubling its quotes as the protocol asks.
 * @param path Path.
 * @param out Buffer of FTP_PATH_LENGTH * 2 bytes.
 */
static void quote_path(const char *path, char *out) {
    size_t used = 0;
    for (const char *character = path; *character != '\0' && used < FTP_PATH_LENGTH * 2 - 2; character++) {
        if (*character == '"') out[used++] = '"';
        out[used++] = *character;
    }

    out[used] = '\0';
}

/**
 * @brief USER: without credentials, any name opens the session at once.
 * @param session Session.
 * @param argument User name.
 */
static void handle_user(FtpSession *session, const char *argument) {
    snprintf(session->user, sizeof(session->user), "%s", argument);
    session->is_logged_in = session->server->config.user[0] == '\0';
    if (session->is_logged_in) reply(session, "230 Logged in");
    else reply(session, "331 Password required");
}

/**
 * @brief PASS: checks the user name and password.
 * @param session Session.
 * @param argument Password.
 */
static void handle_pass(FtpSession *session, const char *argument) {
    const FtpConfig *config = &session->server->config;
    bool is_allowed = session->is_logged_in
        || config->user[0] == '\0'
        || (strcmp(session->user, config->user) == 0 && strcmp(argument, config->password) == 0);
    if (!is_allowed) {
        LOG_WARN("FTP: wrong user name or password");
        reply(session, "530 Wrong user name or password");
        return;
    }

    session->is_logged_in = true;
    reply(session, "230 Logged in");
}

/**
 * @brief SYST: names the system, as a Unix one so that clients read LIST the usual way.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_syst(FtpSession *session, const char *argument) {
    (void)argument;
    reply(session, "215 " SYSTEM_NAME);
}

/**
 * @brief FEAT: lists the extensions of the protocol the server knows.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_feat(FtpSession *session, const char *argument) {
    (void)argument;
    reply(session, "211-Features:\r\n EPSV\r\n MDTM\r\n MLST type*;size*;modify*;\r\n REST STREAM\r\n SIZE\r\n UTF8\r\n211 End");
}

/**
 * @brief Answers OK to a command that changes nothing here, such as NOOP or OPTS UTF8 ON.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_ok(FtpSession *session, const char *argument) {
    (void)argument;
    reply(session, "200 OK");
}

/**
 * @brief PWD: gives the current folder.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_pwd(FtpSession *session, const char *argument) {
    (void)argument;
    char quoted[FTP_PATH_LENGTH * 2];
    quote_path(session->current, quoted);
    reply(session, "257 \"%s\" is the current folder", quoted);
}

/**
 * @brief CWD: changes the current folder.
 * @param session Session.
 * @param argument Folder.
 */
static void handle_cwd(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    struct stat info;
    if (!read_info(session->server, path, &info) || !S_ISDIR(info.st_mode)) {
        reply(session, "550 No such folder");
        return;
    }

    snprintf(session->current, sizeof(session->current), "%s", path);
    reply(session, "250 OK");
}

/**
 * @brief CDUP: goes to the parent folder.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_cdup(FtpSession *session, const char *argument) {
    (void)argument;
    handle_cwd(session, "..");
}

/**
 * @brief MODE: only the stream mode is known.
 * @param session Session.
 * @param argument Mode.
 */
static void handle_mode(FtpSession *session, const char *argument) {
    if (toupper((unsigned char)argument[0]) == 'S') reply(session, "200 OK");
    else reply(session, "504 Only stream mode");
}

/**
 * @brief STRU: only the file structure is known.
 * @param session Session.
 * @param argument Structure.
 */
static void handle_stru(FtpSession *session, const char *argument) {
    if (toupper((unsigned char)argument[0]) == 'F') reply(session, "200 OK");
    else reply(session, "504 Only file structure");
}

/**
 * @brief Opens a listener for a passive transfer.
 * @param session Session.
 * @param port Receives its port.
 * @return false after replying with the error.
 */
static bool open_passive_listener(FtpSession *session, uint16_t *port) {
    reset_data_mode(session);
    session->passive_listener = platform_socket_listen(0, DATA_SOCKET_BUFFER_SIZE);
    if (session->passive_listener == PLATFORM_SOCKET_INVALID
        || !platform_socket_get_local_address(session->passive_listener, NULL, port)) {
        reset_data_mode(session);
        reply(session, "425 Cannot open passive connection");
        return false;
    }

    session->data_mode = DATA_MODE_PASSIVE;
    return true;
}

/**
 * @brief PASV: the console waits for the data connection, on the address the client reached.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_pasv(FtpSession *session, const char *argument) {
    (void)argument;
    uint16_t port = 0;
    if (!open_passive_listener(session, &port)) return;

    uint32_t address = 0;
    platform_socket_get_local_address(session->control, &address, NULL);
    reply(
        session,
        "227 Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
        (unsigned int)(address >> 24) & 0xFF,
        (unsigned int)(address >> 16) & 0xFF,
        (unsigned int)(address >> 8) & 0xFF,
        (unsigned int)address & 0xFF,
        (unsigned int)(port >> 8),
        (unsigned int)(port & 0xFF)
    );
}

/**
 * @brief EPSV: like PASV, giving only the port.
 * @param session Session.
 * @param argument Empty, a protocol number, or ALL.
 */
static void handle_epsv(FtpSession *session, const char *argument) {
    if (strcasecmp(argument, "ALL") == 0) {
        reply(session, "200 OK");
        return;
    }

    uint16_t port = 0;
    if (!open_passive_listener(session, &port)) return;

    reply(session, "229 Entering Extended Passive Mode (|||%u|)", (unsigned int)port);
}

/**
 * @brief Sets up an active transfer: the console connects to the client.
 * @param session Session.
 * @param bytes Four bytes of the IPv4 address.
 * @param port Port.
 */
static void set_active_mode(FtpSession *session, const unsigned int bytes[4], unsigned int port) {
    reset_data_mode(session);
    session->active_address = (bytes[0] << 24) | (bytes[1] << 16) | (bytes[2] << 8) | bytes[3];
    session->active_port = (uint16_t)port;
    session->data_mode = DATA_MODE_ACTIVE;
    reply(session, "200 OK");
}

/**
 * @brief PORT: h1,h2,h3,h4,p1,p2.
 * @param session Session.
 * @param argument Address and port.
 */
static void handle_port(FtpSession *session, const char *argument) {
    unsigned int bytes[4];
    unsigned int port_bytes[2];
    int count = sscanf(argument, "%u,%u,%u,%u,%u,%u", &bytes[0], &bytes[1], &bytes[2], &bytes[3], &port_bytes[0], &port_bytes[1]);
    bool is_valid = count == 6 && port_bytes[0] <= 0xFF && port_bytes[1] <= 0xFF;
    for (int index = 0; index < 4 && is_valid; index++) is_valid = bytes[index] <= 0xFF;
    if (!is_valid) {
        reply(session, "501 Wrong address");
        return;
    }

    set_active_mode(session, bytes, (port_bytes[0] << 8) | port_bytes[1]);
}

/**
 * @brief EPRT: |1|address|port|, the first character being the delimiter.
 * @param session Session.
 * @param argument Protocol, address and port.
 */
static void handle_eprt(FtpSession *session, const char *argument) {
    char delimiter = argument[0];
    unsigned int protocol = 0;
    unsigned int bytes[4];
    unsigned int port = 0;
    char format[64];
    snprintf(format, sizeof(format), "%c%%u%c%%u.%%u.%%u.%%u%c%%u%c", delimiter, delimiter, delimiter, delimiter);
    int count = delimiter != '\0' ? sscanf(argument, format, &protocol, &bytes[0], &bytes[1], &bytes[2], &bytes[3], &port) : 0;
    bool is_valid = count == 6 && protocol == 1 && port <= 0xFFFF;
    for (int index = 0; index < 4 && is_valid; index++) is_valid = bytes[index] <= 0xFF;
    if (!is_valid) {
        reply(session, "522 Only IPv4, use (1)");
        return;
    }

    set_active_mode(session, bytes, port);
}

/**
 * @brief Gathers listing lines and sends them by blocks.
 */
typedef struct {
    FtpServer *server;
    PlatformSocket connection;
    char buffer[LISTING_BUFFER_SIZE];
    size_t used;
    bool is_failed;
} ListingWriter;

/**
 * @brief Sends what the writer gathered.
 * @param writer Writer.
 */
static void flush_listing(ListingWriter *writer) {
    if (writer->used == 0 || writer->is_failed) return;

    writer->is_failed = !send_all(writer->server, writer->connection, writer->buffer, writer->used);
    writer->used = 0;
}

/**
 * @brief Adds one entry to a listing.
 * @param writer Writer.
 * @param kind Kind of listing.
 * @param name Name of the entry.
 * @param info Information of the entry.
 */
static void write_listing_entry(ListingWriter *writer, ListingKind kind, const char *name, const struct stat *info) {
    char line[LISTING_LINE_LENGTH];
    int length = format_listing_line(writer->server, kind, name, info, line);
    if (length <= 0) return;
    if ((size_t)length >= sizeof(line)) length = (int)sizeof(line) - 1;

    if (writer->used + (size_t)length > sizeof(writer->buffer)) flush_listing(writer);
    memcpy(writer->buffer + writer->used, line, (size_t)length);
    writer->used += (size_t)length;
}

/**
 * @brief Skips the options some clients give to LIST, such as "-la".
 * @param argument Argument of the command.
 * @return The path that follows them, maybe empty.
 */
static const char *skip_list_options(const char *argument) {
    while (argument[0] == '-') {
        argument += strcspn(argument, " ");
        while (*argument == ' ') argument++;
    }

    return argument;
}

/**
 * @brief Writes every entry of a folder.
 * @param writer Writer.
 * @param kind Kind of listing.
 * @param real_path Real path of the folder.
 * @param directory Open folder.
 */
static void write_directory_entries(ListingWriter *writer, ListingKind kind, const char *real_path, DIR *directory) {
    const char *separator = real_path[strlen(real_path) - 1] == '/' ? "" : "/";
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL && !writer->is_failed) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        char entry_path[REAL_PATH_LENGTH + FTP_PATH_LENGTH];
        snprintf(entry_path, sizeof(entry_path), "%s%s%s", real_path, separator, entry->d_name);
        struct stat entry_info;
        if (stat(entry_path, &entry_info) != 0) continue;

        write_listing_entry(writer, kind, entry->d_name, &entry_info);
    }
}

/**
 * @brief Writes the folders of the root.
 * @param writer Writer.
 * @param kind Kind of listing.
 */
static void write_root_entries(ListingWriter *writer, ListingKind kind) {
    struct stat info;
    fill_virtual_folder(&info);
    write_listing_entry(writer, kind, FTP_SD_FOLDER, &info);
    if (writer->server->config.is_install_shown) write_listing_entry(writer, kind, FTP_INSTALL_FOLDER, &info);
    if (writer->server->is_album_open) write_listing_entry(writer, kind, FTP_ALBUM_FOLDER, &info);
}

/**
 * @brief Writes the games of the album, or the files of one game.
 * @param writer Writer.
 * @param kind Kind of listing.
 * @param place The album folder, or the folder of a game.
 */
static void write_album_entries(ListingWriter *writer, ListingKind kind, const Place *place) {
    FtpServer *server = writer->server;
    SDL_LockMutex(server->album_mutex);
    struct stat info;
    if (place->kind == PLACE_ALBUM_FOLDER) {
        // Opening the album lists it again: screenshots may have been taken since
        album_index_build(&server->album);
        server->is_album_listed = true;
        for (int index = 0; index < server->album.game_count && !writer->is_failed; index++) {
            fill_virtual_folder(&info);
            info.st_mtime = server->album.games[index].newest;
            write_listing_entry(writer, kind, server->album.games[index].name, &info);
        }
    } else {
        for (int index = 0; index < server->album.file_count && !writer->is_failed; index++) {
            const PlatformAlbumFile *file = &server->album.files[index];
            if (file->application_id != place->album_application_id) continue;

            char name[ALBUM_NAME_LENGTH];
            album_format_file_name(file, name, sizeof(name));
            fill_album_file(&info, file);
            write_listing_entry(writer, kind, name, &info);
        }
    }

    SDL_UnlockMutex(server->album_mutex);
}

/**
 * @brief Writes the entries of a located folder, or the file itself.
 * @param writer Writer.
 * @param kind Kind of listing.
 * @param path Resolved path.
 * @param place Located path.
 * @param info Its information.
 */
static void write_place_entries(ListingWriter *writer, ListingKind kind, const char *path, const Place *place, const struct stat *info) {
    if (!S_ISDIR(info->st_mode)) {
        write_listing_entry(writer, kind, ftp_path_get_name(path), info);
        return;
    }

    if (place->kind == PLACE_ROOT) {
        write_root_entries(writer, kind);
    } else if (place->kind == PLACE_ALBUM_FOLDER || place->kind == PLACE_ALBUM_GAME) {
        write_album_entries(writer, kind, place);
    } else if (place->kind == PLACE_SD) {
        DIR *directory = opendir(place->real_path);
        if (directory == NULL) return;

        write_directory_entries(writer, kind, place->real_path, directory);
        closedir(directory);
    }

    // The install folder holds nothing: its files are installed, not kept
}

/**
 * @brief Sends the content of a folder, or a single file, on the data connection.
 * @param session Session.
 * @param argument Path sent by the client.
 * @param kind Kind of listing.
 */
static void send_listing(FtpSession *session, const char *argument, ListingKind kind) {
    FtpServer *server = session->server;
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, kind == LISTING_FACTS ? argument : skip_list_options(argument), path)) return;

    Place place;
    locate(server, path, &place);
    struct stat info;
    if (!read_place_info(&place, &info)) {
        reply(session, "550 No such file or folder");
        return;
    }

    // On the heap: the threads of the sessions have small stacks
    ListingWriter *writer = calloc(1, sizeof(ListingWriter));
    if (writer == NULL) {
        reply(session, "451 Out of memory");
        return;
    }

    PlatformSocket connection = start_data_transfer(session);
    if (connection == PLATFORM_SOCKET_INVALID) {
        free(writer);
        return;
    }

    writer->server = server;
    writer->connection = connection;
    write_place_entries(writer, kind, path, &place, &info);
    flush_listing(writer);
    bool is_sent = !writer->is_failed;
    free(writer);
    platform_socket_close(connection);
    reply(session, is_sent ? "226 Listing sent" : "426 Listing cut");
}

/**
 * @brief LIST: lines in the format of ls -l.
 * @param session Session.
 * @param argument Options and path.
 */
static void handle_list(FtpSession *session, const char *argument) {
    send_listing(session, argument, LISTING_LONG);
}

/**
 * @brief NLST: names only.
 * @param session Session.
 * @param argument Options and path.
 */
static void handle_nlst(FtpSession *session, const char *argument) {
    send_listing(session, argument, LISTING_NAMES);
}

/**
 * @brief MLSD: facts of each entry.
 * @param session Session.
 * @param argument Path.
 */
static void handle_mlsd(FtpSession *session, const char *argument) {
    send_listing(session, argument, LISTING_FACTS);
}

/**
 * @brief MLST: facts of one entry, inside the reply.
 * @param session Session.
 * @param argument Path.
 */
static void handle_mlst(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    struct stat info;
    if (!read_info(session->server, path, &info)) {
        reply(session, "550 No such file or folder");
        return;
    }

    char line[LISTING_LINE_LENGTH];
    int length = format_listing_line(session->server, LISTING_FACTS, path, &info, line);
    // The facts go inside the reply, without their CRLF
    if (length >= 2 && length < (int)sizeof(line)) line[length - 2] = '\0';
    reply(session, "250-Listing\r\n %s\r\n250 End", line);
}

/**
 * @brief SIZE: size of a file.
 * @param session Session.
 * @param argument Path.
 */
static void handle_size(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    struct stat info;
    if (!read_info(session->server, path, &info) || S_ISDIR(info.st_mode)) {
        reply(session, "550 No such file");
        return;
    }

    reply(session, "213 %llu", (unsigned long long)info.st_size);
}

/**
 * @brief MDTM: date a file was last changed.
 * @param session Session.
 * @param argument Path.
 */
static void handle_mdtm(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    struct stat info;
    if (!read_info(session->server, path, &info)) {
        reply(session, "550 No such file");
        return;
    }

    char date[24];
    format_date(session->server, info.st_mtime, "%Y%m%d%H%M%S", date, sizeof(date));
    reply(session, "213 %s", date);
}

/**
 * @brief REST: the next transfer starts at an offset, to resume a cut one.
 * @param session Session.
 * @param argument Offset, in bytes.
 */
static void handle_rest(FtpSession *session, const char *argument) {
    char *end = NULL;
    unsigned long long offset = strtoull(argument, &end, 10);
    if (end == argument || *end != '\0') {
        reply(session, "501 Wrong offset");
        return;
    }

    session->restart_offset = offset;
    reply(session, "350 Restarting at %llu", offset);
}

/**
 * @brief Gets the time elapsed since a moment, in seconds.
 * @param start Value of SDL_GetPerformanceCounter() at that moment.
 * @return The time elapsed.
 */
static double get_seconds_since(Uint64 start) {
    return (double)(SDL_GetPerformanceCounter() - start) / (double)SDL_GetPerformanceFrequency();
}

/**
 * @brief Writes the size, duration and speed of a transfer to the log, to tell how fast FTP goes.
 * @param path Path of the file.
 * @param verb "sent" or "received".
 * @param is_done true when the whole file went through.
 * @param bytes Bytes transferred.
 * @param seconds Duration of the transfer.
 * @param write_seconds Time spent writing to the microSD, negative for a file sent.
 */
static void log_transfer(const char *path, const char *verb, bool is_done, uint64_t bytes, double seconds, double write_seconds) {
    double megabytes = (double)bytes / BYTES_PER_MEGABYTE;
    double speed = seconds > 0.0 ? megabytes / seconds : 0.0;
    const char *state = is_done ? "" : ", cut";
    if (write_seconds < 0.0) {
        LOG_INFO("FTP: %s %s%s, %.1f MB in %.1f s, %.2f MB/s", path, verb, state, megabytes, seconds, speed);
        return;
    }

    LOG_INFO("FTP: %s %s%s, %.1f MB in %.1f s, %.2f MB/s, %.1f s writing to the microSD", path, verb, state, megabytes, seconds, speed, write_seconds);
}

/**
 * @brief Sends the content of a file on a data connection. The file is read ahead while each block is sent.
 * @param server Server.
 * @param connection Data connection.
 * @param reader File read ahead.
 * @param id Number of the transfer.
 * @param bytes Receives the number of bytes sent.
 * @return true when the whole file went through.
 */
static bool send_file(FtpServer *server, PlatformSocket connection, FileReader *reader, uint32_t id, uint64_t *bytes) {
    const uint8_t *data = NULL;
    size_t size = 0;
    while (file_reader_next(reader, &data, &size)) {
        if (!send_all(server, connection, data, size)) return false;

        add_progress(server, id, FTP_DIRECTION_SENT, size);
        *bytes += size;
    }

    return !file_reader_is_failed(reader);
}

/**
 * @brief Sends a screenshot or video of the album, read through the album service.
 * @param server Server.
 * @param connection Data connection.
 * @param file Album file.
 * @param offset Where the client resumes, 0 for the whole file.
 * @param id Number of the transfer.
 * @param bytes Receives the number of bytes sent.
 * @return true when the whole file went through.
 */
static bool send_album_file(FtpServer *server, PlatformSocket connection, const PlatformAlbumFile *file, uint64_t offset, uint32_t id, uint64_t *bytes) {
    uint8_t *buffer = malloc(TRANSFER_BUFFER_SIZE);
    if (buffer == NULL) return false;

    bool is_done = true;
    while (is_done && offset < file->size) {
        size_t size = file->size - offset < TRANSFER_BUFFER_SIZE ? (size_t)(file->size - offset) : TRANSFER_BUFFER_SIZE;
        // The album service reads one file at a time, for every session
        SDL_LockMutex(server->album_mutex);
        is_done = platform_album_read(file, offset, buffer, size);
        SDL_UnlockMutex(server->album_mutex);
        is_done = is_done && send_all(server, connection, buffer, size);
        if (!is_done) break;

        add_progress(server, id, FTP_DIRECTION_SENT, size);
        *bytes += size;
        offset += size;
    }

    free(buffer);
    return is_done;
}

/**
 * @brief RETR of a screenshot or video of the album.
 * @param session Session.
 * @param path Path of the file.
 * @param file Album file.
 * @param offset Where the client resumes, 0 for the whole file.
 */
static void retrieve_album_file(FtpSession *session, const char *path, const PlatformAlbumFile *file, uint64_t offset) {
    FtpServer *server = session->server;
    PlatformSocket connection = start_data_transfer(session);
    if (connection == PLATFORM_SOCKET_INVALID) return;

    uint32_t id = begin_activity(server, path, FTP_DIRECTION_SENT, file->size);
    set_activity_start(server, id, offset);
    Uint64 start = SDL_GetPerformanceCounter();
    uint64_t bytes = 0;
    bool is_done = send_album_file(server, connection, file, offset, id, &bytes);
    platform_socket_close(connection);
    end_activity(server, id, is_done);

    log_transfer(path, "sent", is_done, bytes, get_seconds_since(start), -1.0);
    reply(session, is_done ? "226 File sent" : "426 Transfer cut");
}

/**
 * @brief RETR: sends a file to the client.
 * @param session Session.
 * @param argument Path of the file.
 */
static void handle_retr(FtpSession *session, const char *argument) {
    FtpServer *server = session->server;
    uint64_t offset = session->restart_offset;
    session->restart_offset = 0;

    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(server, path, &place);
    if (place.kind == PLACE_ALBUM_FILE) {
        retrieve_album_file(session, path, &place.album_file, offset);
        return;
    }

    struct stat info;
    bool is_file = place.kind == PLACE_SD && stat(place.real_path, &info) == 0 && !S_ISDIR(info.st_mode);
    FILE *file = is_file ? fopen(place.real_path, "rb") : NULL;
    if (file == NULL) {
        reply(session, "550 Cannot open the file");
        return;
    }

    FileReader *reader = offset == 0 || fseeko(file, (off_t)offset, SEEK_SET) == 0
        ? file_reader_start(file, FILE_READER_TO_END, TRANSFER_BUFFER_SIZE)
        : NULL;
    if (reader == NULL) {
        fclose(file);
        reply(session, "451 Cannot read the file");
        return;
    }

    PlatformSocket connection = start_data_transfer(session);
    if (connection == PLATFORM_SOCKET_INVALID) {
        file_reader_stop(reader);
        fclose(file);
        return;
    }

    // A resumed transfer counts what the client already has, so that the progress ends at 100 %
    uint32_t id = begin_activity(server, path, FTP_DIRECTION_SENT, (uint64_t)info.st_size);
    set_activity_start(server, id, offset);
    Uint64 start = SDL_GetPerformanceCounter();
    uint64_t bytes = 0;
    bool is_done = send_file(server, connection, reader, id, &bytes);
    file_reader_stop(reader);
    fclose(file);
    platform_socket_close(connection);
    end_activity(server, id, is_done);

    log_transfer(path, "sent", is_done, bytes, get_seconds_since(start), -1.0);
    reply(session, is_done ? "226 File sent" : "426 Transfer cut");
}

/**
 * @brief Installation fed by the writer, whose progress is copied into its transfer.
 */
typedef struct {
    Installer *installer;
    FtpServer *server;
    uint32_t activity_id;
} InstallFeed;

/**
 * @brief Copies the progress of an installation into its transfer.
 * @param server Server.
 * @param id Number of the transfer.
 * @param installer Installation.
 */
static void update_install_progress(FtpServer *server, uint32_t id, const Installer *installer) {
    uint64_t done = 0;
    uint64_t total = 0;
    installer_get_progress(installer, &done, &total);

    SDL_LockMutex(server->mutex);
    FtpActivity *activity = find_activity(server, id);
    if (activity != NULL) {
        activity->install_done = done;
        activity->install_total = total;
    }

    server->status.revision++;
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Gives one block to the installation, from the thread of the writer.
 * @param context InstallFeed.
 * @param data Bytes of the block.
 * @param size Number of bytes.
 * @return false when the installation refused it.
 */
static bool feed_installer(void *context, const uint8_t *data, size_t size) {
    InstallFeed *feed = context;
    bool is_fed = installer_feed(feed->installer, data, size);
    update_install_progress(feed->server, feed->activity_id, feed->installer);
    return is_fed;
}

/**
 * @brief Fills one block with what comes on a data connection, until it is full or the client closes it.
 * @param server Server.
 * @param connection Data connection.
 * @param buffer Block of TRANSFER_BUFFER_SIZE bytes.
 * @param used Receives the number of bytes in the block.
 * @param is_ended Set once the client closed the connection.
 * @return false when the connection failed, stalled or the server stops.
 */
static bool fill_block(FtpServer *server, PlatformSocket connection, char *buffer, size_t *used, bool *is_ended) {
    *used = 0;
    while (*used < TRANSFER_BUFFER_SIZE && !*is_ended) {
        if (wait_socket(server, connection, false, DATA_TIMEOUT_MS) != PLATFORM_SOCKET_READY) return false;

        int received = platform_socket_receive(connection, buffer + *used, TRANSFER_BUFFER_SIZE - *used);
        if (received < 0) return false;

        *is_ended = received == 0;
        *used += (size_t)received;
    }

    return true;
}

/**
 * @brief Gives to a writer what comes on a data connection, until the client closes it.
 * @param server Server.
 * @param connection Data connection.
 * @param writer Writer, whose blocks are TRANSFER_BUFFER_SIZE bytes.
 * @param id Number of the transfer.
 * @param bytes Receives the number of bytes received.
 * @return true when the whole file was received; the writer tells whether it was written.
 */
static bool receive_into_file(FtpServer *server, PlatformSocket connection, FileWriter *writer, uint32_t id, uint64_t *bytes) {
    bool is_received = true;
    bool is_ended = false;
    while (is_received && !is_ended && !file_writer_is_failed(writer)) {
        char *block = (char *)file_writer_acquire(writer);
        size_t used = 0;
        is_received = fill_block(server, connection, block, &used, &is_ended);
        file_writer_commit(writer, used);
        add_progress(server, id, FTP_DIRECTION_RECEIVED, used);
        *bytes += used;
    }

    return is_received;
}

/**
 * @brief Tells whether another session is receiving a file.
 * @param server Server.
 * @param path Path of the file, as the client sees it.
 * @return true while a transfer to that file runs.
 */
static bool is_being_received(FtpServer *server, const char *path) {
    bool is_receiving = false;
    SDL_LockMutex(server->mutex);
    for (int index = 0; index < server->status.activity_count && !is_receiving; index++) {
        const FtpActivity *activity = &server->status.activities[index];
        if (activity->state != FTP_TRANSFER_RUNNING || activity->direction != FTP_DIRECTION_RECEIVED) continue;

        char activity_path[FTP_PATH_LENGTH + FTP_ACTIVITY_NAME_LENGTH];
        const char *separator = strcmp(activity->folder, "/") == 0 ? "" : "/";
        snprintf(activity_path, sizeof(activity_path), "%s%s%s", activity->folder, separator, activity->name);
        is_receiving = strcmp(activity_path, path) == 0;
    }

    SDL_UnlockMutex(server->mutex);
    return is_receiving;
}

/**
 * @brief Waits for the end of a transfer to the same file. A client that gave up on a stalled transfer
 * sends the file again at once, while the old transfer still holds it open for a few seconds.
 * @param server Server.
 * @param path Path of the file, as the client sees it.
 */
static void wait_for_previous_receive(FtpServer *server, const char *path) {
    for (int waited = 0; waited < DATA_TIMEOUT_MS && !is_stopping(server) && is_being_received(server, path); waited += WAIT_STEP_MS) {
        SDL_Delay(WAIT_STEP_MS);
    }
}

/**
 * @brief Opens the file a client sends, where the writes start.
 * @param real_path Real path of the file.
 * @param is_append true for APPE, which adds to the end of the file.
 * @param offset Offset given by REST, 0 for none.
 * @param position Receives the bytes already in the file before the writes.
 * @return The open file, NULL when it cannot be written.
 */
static FILE *open_received_file(const char *real_path, bool is_append, uint64_t offset, uint64_t *position) {
    struct stat info;
    bool is_existing = stat(real_path, &info) == 0;
    if (is_existing && S_ISDIR(info.st_mode)) return NULL;

    *position = 0;
    if (is_append) {
        *position = is_existing ? (uint64_t)info.st_size : 0;
        return fopen(real_path, "ab");
    }

    // A restart keeps the start of the file and writes over the rest
    if (offset > 0) {
        FILE *file = fopen(real_path, "r+b");
        if (file != NULL && fseeko(file, (off_t)offset, SEEK_SET) != 0) {
            fclose(file);
            return NULL;
        }

        *position = offset;
        return file;
    }

    // A new file starts plain, even in place of a concatenation file, which emptying would keep as a folder
    if (is_existing) remove(real_path);
    return fopen(real_path, "wb");
}

/**
 * @brief Marks a transfer as an installation, and records how it ended once it did.
 * @param server Server.
 * @param id Number of the transfer.
 * @param installer Installation.
 * @param is_ended true once the installation ended, to copy its error and the name of the title.
 */
static void set_install_state(FtpServer *server, uint32_t id, const Installer *installer, bool is_ended) {
    SDL_LockMutex(server->mutex);
    FtpActivity *activity = find_activity(server, id);
    if (activity != NULL) {
        activity->is_install = true;
        if (is_ended) {
            activity->install_error = installer_get_error(installer);
            snprintf(activity->title, sizeof(activity->title), "%s", installer_get_name(installer));
            snprintf(activity->install_version, sizeof(activity->install_version), "%.*s", FTP_VERSION_LENGTH - 1, installer_get_version(installer));
            activity->install_kinds = installer_get_kinds(installer);
        }
    }

    server->status.revision++;
    SDL_UnlockMutex(server->mutex);
}

/**
 * @brief Installs an NSP, NSZ, XCI or XCZ sent to the install folder, as its bytes come: nothing is written on the microSD.
 * @param session Session.
 * @param path Path of the file, inside the install folder.
 * @param is_resumed true for APPE or after REST: an installation cannot be resumed.
 */
static void receive_install(FtpSession *session, const char *path, bool is_resumed) {
    FtpServer *server = session->server;
    PackageFormat format;
    if (is_resumed) {
        reply(session, "550 An installation cannot be resumed: send the file again");
        return;
    }

    if (!package_get_format(path, &format)) {
        reply(session, "553 Only NSP, NSZ, XCI and XCZ files can be installed");
        return;
    }

    Installer *installer = installer_begin(format, server->config.install_storage);
    InstallFeed feed = { installer, server, 0 };
    FileWriter *writer = installer != NULL ? file_writer_start_sink(feed_installer, &feed, TRANSFER_BUFFER_SIZE) : NULL;
    if (writer == NULL) {
        installer_free(installer);
        reply(session, "451 Cannot start the installation");
        return;
    }

    PlatformSocket connection = start_data_transfer(session);
    if (connection == PLATFORM_SOCKET_INVALID) {
        file_writer_finish(writer, NULL);
        installer_free(installer);
        return;
    }

    // The id is set before the first block reaches the thread of the writer
    uint32_t id = begin_activity(server, path, FTP_DIRECTION_RECEIVED, 0);
    feed.activity_id = id;
    set_install_state(server, id, installer, false);
    Uint64 start = SDL_GetPerformanceCounter();
    uint64_t bytes = 0;
    bool is_received = receive_into_file(server, connection, writer, id, &bytes);
    bool is_fed = file_writer_finish(writer, NULL);
    platform_socket_close(connection);

    // Once every byte is in, the contents are checked and the title recorded
    bool is_installed = is_received && is_fed && installer_finish(installer);
    set_install_state(server, id, installer, true);
    end_activity(server, id, is_installed);

    // The failure is told just below, with its reason: no ", cut" here
    log_transfer(path, is_installed ? "installed" : "not installed", true, bytes, get_seconds_since(start), -1.0);
    if (!is_installed) LOG_ERROR("FTP: installation of %s failed, reason %d", path, (int)installer_get_error(installer));
    installer_free(installer);
    reply(session, is_installed ? "226 Installed" : "451 Installation failed");
}

/**
 * @brief STOR and APPE: writes a file sent by the client.
 * @param session Session.
 * @param argument Path of the file.
 * @param is_append true for APPE, which adds to the end of the file.
 */
static void receive_file(FtpSession *session, const char *argument, bool is_append) {
    FtpServer *server = session->server;
    uint64_t offset = session->restart_offset;
    session->restart_offset = 0;

    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(server, path, &place);
    if (place.kind == PLACE_INSTALL_FILE) {
        receive_install(session, path, is_append || offset > 0);
        return;
    }

    // Only the microSD takes files: the root and the album are read only
    if (!is_changeable(&place)) {
        reply(session, "550 Files can only be written in /" FTP_SD_FOLDER);
        return;
    }

    const char *real_path = place.real_path;
    wait_for_previous_receive(server, path);

    uint64_t position = 0;
    FILE *file = open_received_file(real_path, is_append, offset, &position);
    if (file == NULL) {
        reply(session, "550 Cannot write the file");
        return;
    }

    FileWriter *writer = file_writer_start_file(file, real_path, server->config.file_part_size, position, TRANSFER_BUFFER_SIZE);
    if (writer == NULL) {
        fclose(file);
        reply(session, "451 Cannot write the file");
        return;
    }

    PlatformSocket connection = start_data_transfer(session);
    if (connection == PLATFORM_SOCKET_INVALID) {
        file_writer_finish(writer, NULL);
        return;
    }

    uint32_t id = begin_activity(server, path, FTP_DIRECTION_RECEIVED, 0);
    Uint64 start = SDL_GetPerformanceCounter();
    uint64_t bytes = 0;
    bool is_done = receive_into_file(server, connection, writer, id, &bytes);
    double write_seconds = 0.0;
    is_done = file_writer_finish(writer, &write_seconds) && is_done;
    platform_socket_close(connection);
    end_activity(server, id, is_done);

    log_transfer(path, "received", is_done, bytes, get_seconds_since(start), write_seconds);
    reply(session, is_done ? "226 File received" : "426 Transfer cut");
}

/**
 * @brief STOR: writes a file, replacing the one of the same name.
 * @param session Session.
 * @param argument Path of the file.
 */
static void handle_stor(FtpSession *session, const char *argument) {
    receive_file(session, argument, false);
}

/**
 * @brief APPE: adds to the end of a file.
 * @param session Session.
 * @param argument Path of the file.
 */
static void handle_appe(FtpSession *session, const char *argument) {
    receive_file(session, argument, true);
}

/**
 * @brief DELE: deletes a file.
 * @param session Session.
 * @param argument Path of the file.
 */
static void handle_dele(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(session->server, path, &place);
    if (!is_changeable(&place) || remove(place.real_path) != 0) {
        reply(session, "550 Cannot delete the file");
        return;
    }

    LOG_INFO("FTP: %s deleted", path);
    reply(session, "250 Deleted");
}

/**
 * @brief MKD: creates a folder.
 * @param session Session.
 * @param argument Path of the folder.
 */
static void handle_mkd(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(session->server, path, &place);
    if (!is_changeable(&place) || !make_directory(place.real_path)) {
        reply(session, "550 Cannot create the folder");
        return;
    }

    char quoted[FTP_PATH_LENGTH * 2];
    quote_path(path, quoted);
    reply(session, "257 \"%s\" created", quoted);
}

/**
 * @brief RMD: deletes an empty folder.
 * @param session Session.
 * @param argument Path of the folder.
 */
static void handle_rmd(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(session->server, path, &place);
    if (!is_changeable(&place) || rmdir(place.real_path) != 0) {
        reply(session, "550 Cannot delete the folder");
        return;
    }

    LOG_INFO("FTP: folder %s deleted", path);
    reply(session, "250 Deleted");
}

/**
 * @brief RNFR: keeps the file or folder to rename.
 * @param session Session.
 * @param argument Its path.
 */
static void handle_rnfr(FtpSession *session, const char *argument) {
    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) return;

    Place place;
    locate(session->server, path, &place);
    struct stat info;
    if (!is_changeable(&place) || !read_place_info(&place, &info)) {
        reply(session, "550 Only the files of /" FTP_SD_FOLDER " can be renamed");
        return;
    }

    snprintf(session->rename_from, sizeof(session->rename_from), "%s", path);
    reply(session, "350 Ready for the new name");
}

/**
 * @brief RNTO: renames or moves what RNFR named.
 * @param session Session.
 * @param argument New path.
 */
static void handle_rnto(FtpSession *session, const char *argument) {
    if (session->rename_from[0] == '\0') {
        reply(session, "503 Send RNFR first");
        return;
    }

    // On the heap: the threads of the sessions have small stacks
    Place *places = malloc(2 * sizeof(Place));
    if (places == NULL) {
        session->rename_from[0] = '\0';
        reply(session, "451 Out of memory");
        return;
    }

    locate(session->server, session->rename_from, &places[0]);
    session->rename_from[0] = '\0';

    char path[FTP_PATH_LENGTH];
    if (!resolve_argument(session, argument, path)) {
        free(places);
        return;
    }

    locate(session->server, path, &places[1]);
    bool is_renamed = is_changeable(&places[0]) && is_changeable(&places[1]) && rename(places[0].real_path, places[1].real_path) == 0;
    free(places);
    if (!is_renamed) {
        reply(session, "550 Cannot rename");
        return;
    }

    reply(session, "250 Renamed");
}

/**
 * @brief ALLO: nothing to reserve on a microSD.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_allo(FtpSession *session, const char *argument) {
    (void)argument;
    reply(session, "202 No storage to allocate");
}

/**
 * @brief ABOR: transfers run in the thread of the session, so none runs while a command is read.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_abor(FtpSession *session, const char *argument) {
    (void)argument;
    reset_data_mode(session);
    reply(session, "226 Nothing to abort");
}

/**
 * @brief QUIT: the client leaves.
 * @param session Session.
 * @param argument Unused.
 */
static void handle_quit(FtpSession *session, const char *argument) {
    (void)argument;
    reply(session, "221 Goodbye");
}

static const Command COMMANDS[] = {
    { "USER", handle_user, false, false },
    { "PASS", handle_pass, false, false },
    { "SYST", handle_syst, false, false },
    { "FEAT", handle_feat, false, false },
    { "OPTS", handle_ok, false, false },
    { "NOOP", handle_ok, false, false },
    { "QUIT", handle_quit, false, false },
    { "PWD", handle_pwd, true, false },
    { "XPWD", handle_pwd, true, false },
    { "CWD", handle_cwd, true, false },
    { "XCWD", handle_cwd, true, false },
    { "CDUP", handle_cdup, true, false },
    { "XCUP", handle_cdup, true, false },
    // Every transfer is binary: ASCII mode would only change the line ends, which no one needs on a microSD
    { "TYPE", handle_ok, true, false },
    { "MODE", handle_mode, true, false },
    { "STRU", handle_stru, true, false },
    { "PASV", handle_pasv, true, false },
    { "EPSV", handle_epsv, true, false },
    { "PORT", handle_port, true, false },
    { "EPRT", handle_eprt, true, false },
    { "LIST", handle_list, true, false },
    { "NLST", handle_nlst, true, false },
    { "MLSD", handle_mlsd, true, false },
    { "MLST", handle_mlst, true, false },
    { "SIZE", handle_size, true, false },
    { "MDTM", handle_mdtm, true, false },
    { "REST", handle_rest, true, false },
    { "RETR", handle_retr, true, false },
    { "ALLO", handle_allo, true, false },
    { "ABOR", handle_abor, true, false },
    { "STOR", handle_stor, true, true },
    { "APPE", handle_appe, true, true },
    { "DELE", handle_dele, true, true },
    { "MKD", handle_mkd, true, true },
    { "XMKD", handle_mkd, true, true },
    { "RMD", handle_rmd, true, true },
    { "XRMD", handle_rmd, true, true },
    { "RNFR", handle_rnfr, true, true },
    { "RNTO", handle_rnto, true, true },
};

/**
 * @brief Finds a command by its name, in any case.
 * @param name Name sent by the client.
 * @return The command, NULL when unknown.
 */
static const Command *find_command(const char *name) {
    for (size_t index = 0; index < sizeof(COMMANDS) / sizeof(COMMANDS[0]); index++) {
        if (strcasecmp(COMMANDS[index].name, name) == 0) return &COMMANDS[index];
    }

    return NULL;
}

/**
 * @brief Runs one line sent by the client.
 * @param session Session.
 * @param line Line, without its CRLF.
 * @return false once the client asked to leave.
 */
static bool run_command(FtpSession *session, const char *line) {
    // Telnet bytes sent before an urgent command, such as ABOR, are skipped
    while (*line != '\0' && !isalpha((unsigned char)*line)) line++;

    size_t name_length = strcspn(line, " ");
    char name[COMMAND_NAME_LENGTH];
    if (name_length >= sizeof(name)) name_length = sizeof(name) - 1;
    memcpy(name, line, name_length);
    name[name_length] = '\0';

    const char *argument = line + strcspn(line, " ");
    if (*argument == ' ') argument++;

    const Command *command = find_command(name);
    if (command == NULL) {
        reply(session, "502 Command not implemented");
        return true;
    }

    if (command->is_login_needed && !session->is_logged_in) {
        reply(session, "530 Log in first");
        return true;
    }

    if (command->is_write && session->server->config.is_read_only) {
        reply(session, "550 The server is read only");
        return true;
    }

    command->handler(session, argument);
    return command->handler != handle_quit;
}

/**
 * @brief Reads the next line sent by the client.
 * @param session Session.
 * @param out Buffer of COMMAND_LENGTH bytes receiving the line, without its CRLF.
 * @return false when the client left, stayed idle too long or the server stops.
 */
static bool read_command(FtpSession *session, char *out) {
    while (true) {
        char *end = memchr(session->line, '\n', session->line_used);
        if (end != NULL) {
            size_t length = (size_t)(end - session->line);
            size_t text_length = length > 0 && session->line[length - 1] == '\r' ? length - 1 : length;
            memcpy(out, session->line, text_length);
            out[text_length] = '\0';
            session->line_used -= length + 1;
            memmove(session->line, end + 1, session->line_used);
            return true;
        }

        // A line longer than the buffer is no command: it is dropped
        if (session->line_used == sizeof(session->line)) session->line_used = 0;

        if (wait_socket(session->server, session->control, false, IDLE_TIMEOUT_MS) != PLATFORM_SOCKET_READY) return false;

        size_t room = sizeof(session->line) - session->line_used;
        int received = platform_socket_receive(session->control, session->line + session->line_used, room);
        if (received <= 0) return false;

        session->line_used += (size_t)received;
    }
}

/**
 * @brief Serves one client until it leaves.
 * @param data Session.
 * @return 0.
 */
static int run_session(void *data) {
    FtpSession *session = data;
    FtpServer *server = session->server;
    change_client_count(server, 1, session->peer_address);
    LOG_INFO("FTP: client connected");

    reply(session, "220 " WELCOME_TEXT);
    char *line = malloc(COMMAND_LENGTH);
    while (line != NULL && read_command(session, line)) {
        if (!run_command(session, line)) break;
    }

    free(line);
    reset_data_mode(session);
    platform_socket_close(session->control);
    session->control = PLATFORM_SOCKET_INVALID;
    change_client_count(server, -1, 0);
    LOG_INFO("FTP: client disconnected");
    SDL_AtomicSet(&session->is_finished, 1);
    return 0;
}

/**
 * @brief Waits for the sessions whose client left, so that their slots can be used again.
 * @param server Server.
 * @param is_all true to wait for every session, when the server stops.
 */
static void reap_sessions(FtpServer *server, bool is_all) {
    for (int index = 0; index < MAX_SESSIONS; index++) {
        FtpSession *session = &server->sessions[index];
        if (!session->is_used || (!is_all && SDL_AtomicGet(&session->is_finished) == 0)) continue;

        SDL_WaitThread(session->thread, NULL);
        session->thread = NULL;
        session->is_used = false;
    }
}

/**
 * @brief Gives a new client a session and its thread.
 * @param server Server.
 * @param connection Control connection of the client.
 * @param peer_address Address of the client.
 */
static void start_session(FtpServer *server, PlatformSocket connection, uint32_t peer_address) {
    FtpSession *session = NULL;
    for (int index = 0; index < MAX_SESSIONS && session == NULL; index++) {
        if (!server->sessions[index].is_used) session = &server->sessions[index];
    }

    if (session == NULL) {
        const char *text = "421 Too many connections\r\n";
        platform_socket_send(connection, text, strlen(text));
        platform_socket_close(connection);
        return;
    }

    memset(session, 0, sizeof(*session));
    session->server = server;
    session->is_used = true;
    session->control = connection;
    session->peer_address = peer_address;
    session->passive_listener = PLATFORM_SOCKET_INVALID;
    snprintf(session->current, sizeof(session->current), "/");

    session->thread = SDL_CreateThreadWithStackSize(run_session, "ftp_session", THREAD_STACK_SIZE, session);
    if (session->thread == NULL) {
        LOG_ERROR("FTP: cannot start a session thread: %s", SDL_GetError());
        platform_socket_close(connection);
        session->is_used = false;
    }
}

/**
 * @brief Accepts the clients until the server stops.
 * @param data Server.
 * @return 0.
 */
static int run_listener(void *data) {
    FtpServer *server = data;
    while (!is_stopping(server)) {
        reap_sessions(server, false);
        if (platform_socket_wait(server->listener, false, WAIT_STEP_MS) != PLATFORM_SOCKET_READY) continue;

        uint32_t peer_address = 0;
        PlatformSocket connection = platform_socket_accept(server->listener, &peer_address);
        if (connection != PLATFORM_SOCKET_INVALID) start_session(server, connection, peer_address);
    }

    reap_sessions(server, true);
    return 0;
}

FtpServer *ftp_server_start(const FtpConfig *config) {
    FtpServer *server = calloc(1, sizeof(FtpServer));
    if (server == NULL) return NULL;

    server->config = *config;
    server->listener = platform_socket_listen(config->port, 0);
    if (server->listener == PLATFORM_SOCKET_INVALID) {
        LOG_ERROR("FTP: port %u cannot be used", (unsigned int)config->port);
        free(server);
        return NULL;
    }

    server->mutex = SDL_CreateMutex();
    server->album_mutex = SDL_CreateMutex();
    bool has_mutexes = server->mutex != NULL && server->album_mutex != NULL;
    // Without the album service the root simply shows no album
    server->is_album_open = has_mutexes && config->is_album_shown && platform_album_open();
    server->thread = has_mutexes ? SDL_CreateThread(run_listener, "ftp_listener", server) : NULL;
    if (server->thread == NULL) {
        LOG_ERROR("FTP: cannot start the listener: %s", SDL_GetError());
        if (server->is_album_open) platform_album_close();
        if (server->album_mutex != NULL) SDL_DestroyMutex(server->album_mutex);
        if (server->mutex != NULL) SDL_DestroyMutex(server->mutex);
        platform_socket_close(server->listener);
        free(server);
        return NULL;
    }

    LOG_INFO("FTP: server started on port %u%s", (unsigned int)config->port, config->is_read_only ? ", read only" : "");
    return server;
}

void ftp_server_stop(FtpServer *server) {
    if (server == NULL) return;

    SDL_AtomicSet(&server->is_stopping, 1);
    SDL_WaitThread(server->thread, NULL);
    platform_socket_close(server->listener);
    album_index_free(&server->album);
    if (server->is_album_open) platform_album_close();
    SDL_DestroyMutex(server->album_mutex);
    SDL_DestroyMutex(server->mutex);
    free(server);
    LOG_INFO("FTP: server stopped");
}

void ftp_server_get_status(FtpServer *server, FtpStatus *status) {
    SDL_LockMutex(server->mutex);
    *status = server->status;
    SDL_UnlockMutex(server->mutex);
}

bool ftp_server_is_transferring(FtpServer *server) {
    SDL_LockMutex(server->mutex);
    bool is_transferring = false;
    for (int index = 0; index < server->status.activity_count; index++) {
        if (server->status.activities[index].state == FTP_TRANSFER_RUNNING) is_transferring = true;
    }

    SDL_UnlockMutex(server->mutex);
    return is_transferring;
}
