// Sizes and offsets of files past 2 GB, on Windows as well
#define _FILE_OFFSET_BITS 64

#include "features/transfers/mtp_session.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include <SDL.h>

#include "features/install/installer.h"
#include "features/install/package_reader.h"
#include "features/transfers/file_reader.h"
#include "features/transfers/file_writer.h"
#include "platform/album.h"
#include "platform/install.h"
#include "platform/platform.h"
#include "platform/usb.h"
#include "shared/byte_buffer.h"
#include "shared/logger.h"

// Containers, the blocks every command, data and response travel in
#define CONTAINER_HEADER_SIZE 12
#define CONTAINER_COMMAND 1
#define CONTAINER_DATA 2
#define CONTAINER_RESPONSE 3
#define MAX_PARAMETERS 5
/** Length written in the header of a data container past 4 GB: the PC reads until the transfer ends. */
#define CONTAINER_LENGTH_UNKNOWN 0xFFFFFFFFu

// Operations
#define OPERATION_GET_DEVICE_INFO 0x1001
#define OPERATION_OPEN_SESSION 0x1002
#define OPERATION_CLOSE_SESSION 0x1003
#define OPERATION_GET_STORAGE_IDS 0x1004
#define OPERATION_GET_STORAGE_INFO 0x1005
#define OPERATION_GET_NUM_OBJECTS 0x1006
#define OPERATION_GET_OBJECT_HANDLES 0x1007
#define OPERATION_GET_OBJECT_INFO 0x1008
#define OPERATION_GET_OBJECT 0x1009
#define OPERATION_DELETE_OBJECT 0x100B
#define OPERATION_SEND_OBJECT_INFO 0x100C
#define OPERATION_SEND_OBJECT 0x100D
#define OPERATION_MOVE_OBJECT 0x1019
#define OPERATION_GET_DEVICE_PROP_DESC 0x1014
#define OPERATION_GET_DEVICE_PROP_VALUE 0x1015
#define OPERATION_GET_PARTIAL_OBJECT 0x101B
#define OPERATION_GET_PARTIAL_OBJECT_64 0x95C1
#define OPERATION_GET_OBJECT_PROPS_SUPPORTED 0x9801
#define OPERATION_GET_OBJECT_PROP_DESC 0x9802
#define OPERATION_GET_OBJECT_PROP_VALUE 0x9803
#define OPERATION_SET_OBJECT_PROP_VALUE 0x9804
#define OPERATION_GET_OBJECT_PROP_LIST 0x9805
#define OPERATION_SEND_OBJECT_PROP_LIST 0x9808
#define OPERATION_GET_OBJECT_REFERENCES 0x9810

// Responses
#define RESPONSE_OK 0x2001
#define RESPONSE_GENERAL_ERROR 0x2002
#define RESPONSE_SESSION_NOT_OPEN 0x2003
#define RESPONSE_OPERATION_NOT_SUPPORTED 0x2005
#define RESPONSE_INCOMPLETE_TRANSFER 0x2007
#define RESPONSE_INVALID_STORAGE_ID 0x2008
#define RESPONSE_INVALID_OBJECT_HANDLE 0x2009
#define RESPONSE_DEVICE_PROP_NOT_SUPPORTED 0x200A
#define RESPONSE_INVALID_OBJECT_FORMAT_CODE 0x200B
#define RESPONSE_STORE_FULL 0x200C
#define RESPONSE_STORE_READ_ONLY 0x200E
#define RESPONSE_ACCESS_DENIED 0x200F
#define RESPONSE_NO_VALID_OBJECT_INFO 0x2015
#define RESPONSE_INVALID_PARENT_OBJECT 0x201A
#define RESPONSE_INVALID_PARAMETER 0x201D
#define RESPONSE_INVALID_OBJECT_PROP_CODE 0xA801
#define RESPONSE_INVALID_DATASET 0xA806
#define RESPONSE_SPECIFICATION_BY_GROUP_UNSUPPORTED 0xA807
#define RESPONSE_SPECIFICATION_BY_DEPTH_UNSUPPORTED 0xA808

// Formats of the objects
#define FORMAT_UNDEFINED 0x3000
#define FORMAT_ASSOCIATION 0x3001
#define FORMAT_EXIF_JPEG 0x3801
#define ASSOCIATION_GENERIC_FOLDER 0x0001

// Properties of the objects
#define PROPERTY_STORAGE_ID 0xDC01
#define PROPERTY_OBJECT_FORMAT 0xDC02
#define PROPERTY_PROTECTION_STATUS 0xDC03
#define PROPERTY_OBJECT_SIZE 0xDC04
#define PROPERTY_OBJECT_FILE_NAME 0xDC07
#define PROPERTY_DATE_CREATED 0xDC08
#define PROPERTY_DATE_MODIFIED 0xDC09
#define PROPERTY_PARENT_OBJECT 0xDC0B
#define PROPERTY_PERSISTENT_UNIQUE_ID 0xDC41
#define PROPERTY_NAME 0xDC44
#define DEVICE_PROPERTY_FRIENDLY_NAME 0xD402

// Types of the values; an array type is its element type with this flag
#define TYPE_INT8 0x0001
#define TYPE_UINT8 0x0002
#define TYPE_INT16 0x0003
#define TYPE_UINT16 0x0004
#define TYPE_INT32 0x0005
#define TYPE_UINT32 0x0006
#define TYPE_INT64 0x0007
#define TYPE_UINT64 0x0008
#define TYPE_INT128 0x0009
#define TYPE_UINT128 0x000A
#define TYPE_STRING 0xFFFF
#define TYPE_ARRAY_FLAG 0x4000
#define PROPERTY_GET_ONLY 0x00
#define PROPERTY_GET_SET 0x01
#define FORM_NONE 0x00

// Storages
#define STORAGE_TYPE_REMOVABLE_RAM 0x0004
#define FILESYSTEM_GENERIC_HIERARCHICAL 0x0002
#define ACCESS_READ_WRITE 0x0000
/** Read only, objects cannot be deleted either. */
#define ACCESS_READ_ONLY 0x0001
#define FREE_OBJECTS_UNKNOWN 0xFFFFFFFFu

// Special values of the parameters
#define ALL_STORAGES 0xFFFFFFFFu
#define ROOT_FOLDER 0xFFFFFFFFu
#define ALL_PROPERTIES 0xFFFFFFFFu
/** A 32-bit size past 4 GB: the PC then reads the 64-bit size property. */
#define SIZE_PAST_4_GB 0xFFFFFFFFu

// Device
#define MTP_VERSION 100
#define VENDOR_EXTENSION_MICROSOFT 6
#define VENDOR_EXTENSION_VERSION 100
#define VENDOR_EXTENSION_TEXT "microsoft.com: 1.0;"
#define MANUFACTURER_NAME "Nintendo"
#define MODEL_NAME "Nintendo Switch"
#define DEVICE_VERSION_TEXT "1.0"
/** Not the serial number of the console, which must not leave it. */
#define SERIAL_TEXT "Aethra"

/** Buckets of the table that finds an object by its folder and name; a power of two. */
#define BUCKET_COUNT 16384
#define FIRST_OBJECT_CAPACITY 1024
/** Deepest folder whose path is built. */
#define MAX_DEPTH 128
/** Longest string of MTP, in UTF-16 units, terminator included. */
#define MAX_STRING_UNITS 255
/** Wait for the PC to take a block: as long as it is there, as it may pause, such as a video player with enough ahead. */
#define WRITE_TIMEOUT_MS PLATFORM_USB_NO_TIMEOUT
/** Steps of the wait for the next block of a data phase, between which a stop request is seen. */
#define READ_STEP_MS 200
/** Largest dataset the PC may send, far above what an object description takes. */
#define MAX_DATASET_SIZE (64 * 1024)
/** Size of an object received when the PC does not give it. */
#define SIZE_UNKNOWN UINT64_MAX
/** Longest name of a file, in UTF-8 bytes, terminator included. */
#define NAME_LENGTH 768

// Offsets in the ObjectInfo dataset the PC sends
#define OBJECT_INFO_FORMAT_OFFSET 4
#define OBJECT_INFO_SIZE_OFFSET 8
#define OBJECT_INFO_NAME_OFFSET 52

/** Files kept in the list of the install storage; the oldest one leaves first. */
#define MAX_INSTALL_ENTRIES 64

/** "YYYYMMDDThhmmss" and its terminator. */
#define DATE_LENGTH 16
#define SECONDS_PER_DAY 86400
#define BYTES_PER_MEGABYTE (1024.0 * 1024.0)

#define FNV_OFFSET_32 2166136261u
#define FNV_PRIME_32 16777619u
#define FNV_OFFSET_64 14695981039346656037ull
#define FNV_PRIME_64 1099511628211ull
/** Second seed of the path hash, for the upper half of the unique id. */
#define FNV_SECOND_SEED 0x9E3779B97F4A7C15ull

/**
 * @brief Operations answered, listed to the PC.
 */
static const uint16_t SUPPORTED_OPERATIONS[] = {
    OPERATION_GET_DEVICE_INFO,
    OPERATION_OPEN_SESSION,
    OPERATION_CLOSE_SESSION,
    OPERATION_GET_STORAGE_IDS,
    OPERATION_GET_STORAGE_INFO,
    OPERATION_GET_NUM_OBJECTS,
    OPERATION_GET_OBJECT_HANDLES,
    OPERATION_GET_OBJECT_INFO,
    OPERATION_GET_OBJECT,
    OPERATION_DELETE_OBJECT,
    OPERATION_SEND_OBJECT_INFO,
    OPERATION_SEND_OBJECT,
    OPERATION_MOVE_OBJECT,
    OPERATION_GET_DEVICE_PROP_DESC,
    OPERATION_GET_DEVICE_PROP_VALUE,
    OPERATION_GET_PARTIAL_OBJECT,
    OPERATION_GET_PARTIAL_OBJECT_64,
    OPERATION_GET_OBJECT_PROPS_SUPPORTED,
    OPERATION_GET_OBJECT_PROP_DESC,
    OPERATION_GET_OBJECT_PROP_VALUE,
    OPERATION_SET_OBJECT_PROP_VALUE,
    OPERATION_GET_OBJECT_PROP_LIST,
    OPERATION_SEND_OBJECT_PROP_LIST,
    OPERATION_GET_OBJECT_REFERENCES,
};

static const uint16_t SUPPORTED_FORMATS[] = { FORMAT_UNDEFINED, FORMAT_ASSOCIATION, FORMAT_EXIF_JPEG };

/**
 * @brief Property of the objects and the type of its value.
 */
typedef struct {
    uint16_t code;
    uint16_t type;
} PropertySpec;

static const PropertySpec PROPERTIES[] = {
    { PROPERTY_STORAGE_ID, TYPE_UINT32 },
    { PROPERTY_OBJECT_FORMAT, TYPE_UINT16 },
    { PROPERTY_PROTECTION_STATUS, TYPE_UINT16 },
    { PROPERTY_OBJECT_SIZE, TYPE_UINT64 },
    { PROPERTY_OBJECT_FILE_NAME, TYPE_STRING },
    { PROPERTY_DATE_CREATED, TYPE_STRING },
    { PROPERTY_DATE_MODIFIED, TYPE_STRING },
    { PROPERTY_PARENT_OBJECT, TYPE_UINT32 },
    { PROPERTY_PERSISTENT_UNIQUE_ID, TYPE_UINT128 },
    { PROPERTY_NAME, TYPE_STRING },
};

#define PROPERTY_COUNT ((int)(sizeof(PROPERTIES) / sizeof(PROPERTIES[0])))

/**
 * @brief Command read from the PC.
 */
typedef struct {
    uint16_t code;
    uint32_t transaction;
    uint32_t parameters[MAX_PARAMETERS];
} Command;

/**
 * @brief File or folder given to the PC. Its handle is its index in the table plus one.
 */
typedef struct {
    uint32_t storage_id;
    /** Handle of its folder, 0 at the root of the storage. */
    uint32_t parent;
    /** Next object of the same bucket, 0 for none. */
    uint32_t next;
    char *name;
    /** In the album storage: the game of a folder, or the file; -1 elsewhere. */
    int album_index;
} MtpObject;

/**
 * @brief What the PC is told about an object, read from the microSD.
 */
typedef struct {
    uint32_t handle;
    uint32_t storage_id;
    uint32_t parent;
    const char *name;
    bool is_folder;
    uint16_t format;
    uint64_t size;
    time_t modified;
    char path[MTP_PATH_LENGTH];
} ObjectDetails;

/**
 * @brief Game of the album, shown as a folder named after it.
 */
typedef struct {
    uint64_t application_id;
    char name[MTP_NAME_LENGTH];
    /** Newest screenshot or video, the date of the folder. */
    time_t newest;
} AlbumGame;

/**
 * @brief File sent to the install storage. Nothing is written on the microSD: it only lives in the session, so that
 * the PC sees what it sent.
 */
typedef struct {
    uint32_t handle;
    uint64_t size;
    time_t added;
} InstallEntry;

struct MtpSession {
    MtpStorage storages[MTP_MAX_STORAGES];
    int storage_count;
    bool is_open;
    Command command;

    MtpObject *objects;
    uint32_t object_count;
    uint32_t object_capacity;
    uint32_t *buckets;

    /** Data and responses sent to the PC, of PLATFORM_USB_BUFFER_SIZE bytes. */
    uint8_t *buffer;

    InstallEntry install_entries[MAX_INSTALL_ENTRIES];
    int install_entry_count;

    /** Screenshots and videos, listed when the PC first opens the album, and again with each session. */
    bool is_album_listed;
    PlatformAlbumFile *album_files;
    int album_file_count;
    AlbumGame *album_games;
    int album_game_count;

    /** Object announced by SendObjectInfo or SendObjectPropList, written by the next SendObject. */
    bool has_pending_object;
    uint32_t pending_handle;
    /** Its size, SIZE_UNKNOWN when the PC did not give it. */
    uint64_t pending_size;

    /** The PC cancelled the transaction, and the device was told ready before the end of its cleaning. */
    bool is_cancel_answered;

    /** Set to stop waiting for the PC, when the server stops. */
    SDL_atomic_t is_cancelled;
    /** Guards the status, read by the screen. */
    SDL_mutex *mutex;
    MtpStatus status;
};

/**
 * @brief Hashes a byte string with FNV-1a, 32 bits.
 * @param hash Hash so far.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return The new hash.
 */
static uint32_t hash_bytes(uint32_t hash, const void *data, size_t size) {
    const uint8_t *bytes = data;
    for (size_t index = 0; index < size; index++) hash = (hash ^ bytes[index]) * FNV_PRIME_32;
    return hash;
}

/**
 * @brief Gets the bucket of an object.
 * @param storage_id Storage.
 * @param parent Handle of its folder, 0 at the root.
 * @param name Name.
 * @return Index of the bucket.
 */
static uint32_t get_bucket(uint32_t storage_id, uint32_t parent, const char *name) {
    uint32_t hash = hash_bytes(FNV_OFFSET_32, &storage_id, sizeof(storage_id));
    hash = hash_bytes(hash, &parent, sizeof(parent));
    return hash_bytes(hash, name, strlen(name)) & (BUCKET_COUNT - 1);
}

/**
 * @brief Gets an object from its handle.
 * @param session Session.
 * @param handle Handle.
 * @return The object, NULL when no object has that handle.
 */
static const MtpObject *get_object(const MtpSession *session, uint32_t handle) {
    if (handle == 0 || handle > session->object_count) return NULL;
    return &session->objects[handle - 1];
}

/**
 * @brief Finds the handle of an object, giving it one the first time.
 * @param session Session.
 * @param storage_id Storage.
 * @param parent Handle of its folder, 0 at the root.
 * @param name Name.
 * @return The handle, 0 when the memory is short.
 */
static uint32_t add_object(MtpSession *session, uint32_t storage_id, uint32_t parent, const char *name) {
    uint32_t bucket = get_bucket(storage_id, parent, name);
    for (uint32_t handle = session->buckets[bucket]; handle != 0; handle = session->objects[handle - 1].next) {
        const MtpObject *object = &session->objects[handle - 1];
        if (object->storage_id == storage_id && object->parent == parent && strcmp(object->name, name) == 0) return handle;
    }

    if (session->object_count == session->object_capacity) {
        uint32_t capacity = session->object_capacity * 2;
        MtpObject *objects = realloc(session->objects, capacity * sizeof(MtpObject));
        if (objects == NULL) return 0;

        session->objects = objects;
        session->object_capacity = capacity;
    }

    char *copy = strdup(name);
    if (copy == NULL) return 0;

    uint32_t handle = ++session->object_count;
    session->objects[handle - 1] = (MtpObject){ storage_id, parent, session->buckets[bucket], copy, -1 };
    session->buckets[bucket] = handle;
    return handle;
}

/**
 * @brief Forgets every object, whose handles the PC no longer holds.
 * @param session Session.
 */
static void clear_objects(MtpSession *session) {
    for (uint32_t index = 0; index < session->object_count; index++) free(session->objects[index].name);
    session->object_count = 0;
    session->install_entry_count = 0;
    // The album is listed again: screenshots may have been taken since
    session->is_album_listed = false;
    memset(session->buckets, 0, BUCKET_COUNT * sizeof(uint32_t));
}

/**
 * @brief Finds a storage from its id.
 * @param session Session.
 * @param storage_id Id.
 * @return The storage, NULL when none has that id.
 */
static const MtpStorage *find_storage(const MtpSession *session, uint32_t storage_id) {
    for (int index = 0; index < session->storage_count; index++) {
        if (session->storages[index].id == storage_id) return &session->storages[index];
    }

    return NULL;
}

/**
 * @brief Tells whether a storage installs what it receives.
 * @param session Session.
 * @param storage_id Storage.
 * @return true for the install storage.
 */
static bool is_install_storage(const MtpSession *session, uint32_t storage_id) {
    const MtpStorage *storage = find_storage(session, storage_id);
    return storage != NULL && storage->is_install;
}

/**
 * @brief Tells whether a storage shows the album.
 * @param session Session.
 * @param storage_id Storage.
 * @return true for the album storage.
 */
static bool is_album_storage(const MtpSession *session, uint32_t storage_id) {
    const MtpStorage *storage = find_storage(session, storage_id);
    return storage != NULL && storage->is_album;
}

/**
 * @brief Converts a date of the console clock to seconds since 1970, counted as UTC like the files of the microSD.
 * @param file Album file.
 * @return The date.
 */
static time_t get_album_date(const PlatformAlbumFile *file) {
    // A civil date to days since 1970, counted in eras of 400 years starting in March
    int64_t year = (int64_t)file->year - (file->month <= 2 ? 1 : 0);
    int64_t era = (year >= 0 ? year : year - 399) / 400;
    int64_t year_of_era = year - era * 400;
    int64_t month = file->month;
    int64_t day_of_year = (153 * (month > 2 ? month - 3 : month + 9) + 2) / 5 + file->day - 1;
    int64_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    int64_t days = era * 146097 + day_of_era - 719468;
    return (time_t)(days * SECONDS_PER_DAY + file->hour * 3600 + file->minute * 60 + file->second);
}

/**
 * @brief Writes a name the PC can use for a file: the characters Windows refuses become dashes.
 * @param name Name, changed in place.
 */
static void clean_file_name(char *name) {
    for (char *character = name; *character != '\0'; character++) {
        if (strchr("\\/:*?\"<>|", *character) != NULL) *character = '-';
    }
}

/**
 * @brief Finds the game of an album file, adding it the first time with its name.
 * @param session Session.
 * @param file File.
 * @return Index of the game, -1 when the memory is short.
 */
static int find_album_game(MtpSession *session, const PlatformAlbumFile *file) {
    for (int index = 0; index < session->album_game_count; index++) {
        if (session->album_games[index].application_id == file->application_id) return index;
    }

    AlbumGame *games = realloc(session->album_games, (size_t)(session->album_game_count + 1) * sizeof(AlbumGame));
    if (games == NULL) return -1;

    session->album_games = games;
    AlbumGame *game = &games[session->album_game_count];
    *game = (AlbumGame){ .application_id = file->application_id };

    // The name of the game when it is installed, its id otherwise; two games of the same name get their ids
    char name[PLATFORM_TITLE_NAME_LENGTH] = "";
    char version[PLATFORM_TITLE_VERSION_LENGTH];
    if (!platform_install_read_name(file->application_id, name, version) || name[0] == '\0')
        snprintf(name, sizeof(name), "%016llX", (unsigned long long)file->application_id);
    snprintf(game->name, sizeof(game->name), "%.*s", MTP_NAME_LENGTH - 20, name);
    clean_file_name(game->name);
    for (int index = 0; index < session->album_game_count; index++) {
        if (strcmp(games[index].name, game->name) != 0) continue;

        size_t length = strlen(game->name);
        snprintf(game->name + length, sizeof(game->name) - length, " %016llX", (unsigned long long)file->application_id);
        break;
    }

    return session->album_game_count++;
}

/**
 * @brief Lists the album once per session: its files, and the games they were taken in.
 * @param session Session.
 */
static void list_album(MtpSession *session) {
    if (session->is_album_listed) return;

    free(session->album_files);
    free(session->album_games);
    session->album_games = NULL;
    session->album_game_count = 0;
    session->album_file_count = platform_album_list(&session->album_files);
    session->is_album_listed = true;

    for (int index = 0; index < session->album_file_count; index++) {
        int game = find_album_game(session, &session->album_files[index]);
        time_t date = get_album_date(&session->album_files[index]);
        if (game >= 0 && date > session->album_games[game].newest) session->album_games[game].newest = date;
    }

    LOG_INFO("MTP: album of %d file(s) from %d game(s)", session->album_file_count, session->album_game_count);
}

/**
 * @brief Writes the name of an album file from its date, such as "2026-12-06 18-42-07.jpg".
 * @param file File.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_album_name(const PlatformAlbumFile *file, char *out, size_t length) {
    char number[8] = "";
    if (file->index > 0) snprintf(number, sizeof(number), " (%u)", (unsigned int)file->index + 1);
    snprintf(
        out,
        length,
        "%04u-%02u-%02u %02u-%02u-%02u%s.%s",
        (unsigned int)file->year % 10000u,
        (unsigned int)file->month % 100u,
        (unsigned int)file->day % 100u,
        (unsigned int)file->hour % 100u,
        (unsigned int)file->minute % 100u,
        (unsigned int)file->second % 100u,
        number,
        file->is_video ? "mp4" : "jpg"
    );
}

/**
 * @brief Appends the handles of a folder of the album: the games at its root, their files inside.
 * @param session Session.
 * @param storage_id Album storage.
 * @param parent Handle of the folder, 0 for the root.
 * @param handles Receives the handles, 4 bytes each.
 * @return false when the folder is no game of the album.
 */
static bool collect_album_children(MtpSession *session, uint32_t storage_id, uint32_t parent, ByteBuffer *handles) {
    list_album(session);
    if (parent == 0) {
        for (int index = 0; index < session->album_game_count; index++) {
            uint32_t handle = add_object(session, storage_id, 0, session->album_games[index].name);
            if (handle == 0) continue;

            session->objects[handle - 1].album_index = index;
            byte_buffer_append_u32(handles, handle);
        }

        return true;
    }

    const MtpObject *folder = get_object(session, parent);
    if (folder == NULL || folder->parent != 0 || folder->album_index < 0 || folder->album_index >= session->album_game_count) return false;

    uint64_t application_id = session->album_games[folder->album_index].application_id;
    for (int index = 0; index < session->album_file_count; index++) {
        const PlatformAlbumFile *file = &session->album_files[index];
        if (file->application_id != application_id) continue;

        char name[MTP_NAME_LENGTH];
        format_album_name(file, name, sizeof(name));
        uint32_t handle = add_object(session, storage_id, parent, name);
        if (handle == 0) continue;

        session->objects[handle - 1].album_index = index;
        byte_buffer_append_u32(handles, handle);
    }

    return true;
}

/**
 * @brief Finds a file of the install list.
 * @param session Session.
 * @param handle Handle of the file.
 * @return Its index, -1 when it is not in the list.
 */
static int find_install_entry(const MtpSession *session, uint32_t handle) {
    for (int index = 0; index < session->install_entry_count; index++) {
        if (session->install_entries[index].handle == handle) return index;
    }

    return -1;
}

/**
 * @brief Removes a file from the install list.
 * @param session Session.
 * @param handle Handle of the file.
 */
static void remove_install_entry(MtpSession *session, uint32_t handle) {
    int index = find_install_entry(session, handle);
    if (index < 0) return;

    int moved = session->install_entry_count - index - 1;
    memmove(&session->install_entries[index], &session->install_entries[index + 1], (size_t)moved * sizeof(InstallEntry));
    session->install_entry_count--;
}

/**
 * @brief Adds a file to the install list, or updates it. The oldest file leaves when the list is full.
 * @param session Session.
 * @param handle Handle of the file.
 * @param size Its size.
 */
static void add_install_entry(MtpSession *session, uint32_t handle, uint64_t size) {
    remove_install_entry(session, handle);
    if (session->install_entry_count == MAX_INSTALL_ENTRIES) remove_install_entry(session, session->install_entries[0].handle);

    session->install_entries[session->install_entry_count++] = (InstallEntry){ handle, size, time(NULL) };
}

/**
 * @brief Builds the path of an object on the console.
 * @param session Session.
 * @param handle Handle of the object.
 * @param path Buffer of MTP_PATH_LENGTH bytes.
 * @return false when the handle is unknown or the path too long.
 */
static bool build_object_path(const MtpSession *session, uint32_t handle, char *path) {
    const MtpObject *object = get_object(session, handle);
    const MtpStorage *storage = object != NULL ? find_storage(session, object->storage_id) : NULL;
    if (storage == NULL) return false;

    // The names from the object up to the root, then written the other way round
    const char *names[MAX_DEPTH];
    int depth = 0;
    for (uint32_t current = handle; current != 0; current = session->objects[current - 1].parent) {
        if (depth == MAX_DEPTH) return false;
        names[depth++] = session->objects[current - 1].name;
    }

    size_t length = (size_t)snprintf(path, MTP_PATH_LENGTH, "%s", storage->root);
    for (int index = depth - 1; index >= 0 && length < MTP_PATH_LENGTH; index--)
        length += (size_t)snprintf(path + length, MTP_PATH_LENGTH - length, "/%s", names[index]);
    return length < MTP_PATH_LENGTH;
}

/**
 * @brief Reads what the PC is told about an object.
 * @param session Session.
 * @param handle Handle.
 * @param details Details to fill.
 * @return false when the handle is unknown or the object is gone.
 */
static bool read_details(const MtpSession *session, uint32_t handle, ObjectDetails *details) {
    if (!build_object_path(session, handle, details->path)) return false;

    const MtpObject *object = get_object(session, handle);
    details->handle = handle;
    details->storage_id = object->storage_id;
    details->parent = object->parent;
    details->name = object->name;

    details->format = FORMAT_UNDEFINED;

    // The album is read from its list: folders for the games, then their files
    if (is_album_storage(session, object->storage_id)) {
        bool is_folder = object->parent == 0;
        int count = is_folder ? session->album_game_count : session->album_file_count;
        if (!session->is_album_listed || object->album_index < 0 || object->album_index >= count) return false;

        details->is_folder = is_folder;
        if (is_folder) {
            details->format = FORMAT_ASSOCIATION;
            details->size = 0;
            details->modified = session->album_games[object->album_index].newest;
            return true;
        }

        const PlatformAlbumFile *file = &session->album_files[object->album_index];
        // A video announced as MP4 is streamed by Windows, which the album cannot do: as a plain file it is copied first
        details->format = file->is_video ? FORMAT_UNDEFINED : FORMAT_EXIF_JPEG;
        details->size = file->size;
        details->modified = get_album_date(file);
        return true;
    }

    // A file of the install storage is only in its list
    if (is_install_storage(session, object->storage_id)) {
        int index = find_install_entry(session, handle);
        if (index < 0) return false;

        details->is_folder = false;
        details->size = session->install_entries[index].size;
        details->modified = session->install_entries[index].added;
        return true;
    }

    struct stat info;
    if (stat(details->path, &info) != 0) return false;

    details->is_folder = S_ISDIR(info.st_mode);
    if (details->is_folder) details->format = FORMAT_ASSOCIATION;
    details->size = details->is_folder ? 0 : (uint64_t)info.st_size;
    details->modified = info.st_mtime;
    return true;
}

/**
 * @brief Gets the path of a folder: an object, or the root of a storage.
 * @param session Session.
 * @param storage_id Storage, used for the root.
 * @param parent Handle of the folder, 0 for the root.
 * @param path Buffer of MTP_PATH_LENGTH bytes.
 * @return false when the folder is unknown or not a folder.
 */
static bool get_folder_path(const MtpSession *session, uint32_t storage_id, uint32_t parent, char *path) {
    if (parent != 0) {
        ObjectDetails details;
        if (!read_details(session, parent, &details) || !details.is_folder) return false;

        snprintf(path, MTP_PATH_LENGTH, "%s", details.path);
        return true;
    }

    const MtpStorage *storage = find_storage(session, storage_id);
    if (storage == NULL) return false;

    // The root needs its "/", which "sdmc:" alone does not open
    snprintf(path, MTP_PATH_LENGTH, "%.*s/", MTP_PATH_LENGTH - 2, storage->root);
    return true;
}

/**
 * @brief Appends the handles of the files and folders in a folder.
 * @param session Session.
 * @param storage_id Storage.
 * @param parent Handle of the folder, 0 for the root.
 * @param handles Receives the handles, 4 bytes each.
 * @return false when the folder cannot be opened.
 */
static bool collect_children(MtpSession *session, uint32_t storage_id, uint32_t parent, ByteBuffer *handles) {
    if (is_album_storage(session, storage_id)) return collect_album_children(session, storage_id, parent, handles);

    // The install storage has no folders: its root lists the files sent to it
    if (is_install_storage(session, storage_id)) {
        for (int index = 0; parent == 0 && index < session->install_entry_count; index++) byte_buffer_append_u32(handles, session->install_entries[index].handle);
        return parent == 0;
    }

    char path[MTP_PATH_LENGTH];
    if (!get_folder_path(session, storage_id, parent, path)) return false;

    DIR *directory = opendir(path);
    if (directory == NULL) return false;

    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        uint32_t handle = add_object(session, storage_id, parent, entry->d_name);
        if (handle != 0) byte_buffer_append_u32(handles, handle);
    }

    closedir(directory);
    return true;
}

/**
 * @brief Decodes one character of a UTF-8 text.
 * @param text Text, moved past the character.
 * @return The code point, '?' for a byte that starts no valid character.
 */
static uint32_t decode_utf8(const char **text) {
    const uint8_t *bytes = (const uint8_t *)*text;
    int length = bytes[0] < 0x80 ? 1 : (bytes[0] & 0xE0) == 0xC0 ? 2 : (bytes[0] & 0xF0) == 0xE0 ? 3 : (bytes[0] & 0xF8) == 0xF0 ? 4 : 0;
    uint32_t point = length == 1 ? bytes[0] : length == 2 ? bytes[0] & 0x1F : length == 3 ? bytes[0] & 0x0F : bytes[0] & 0x07;

    for (int index = 1; index < length; index++) {
        if ((bytes[index] & 0xC0) != 0x80) length = 0;
        if (length == 0) break;
        point = (point << 6) | (bytes[index] & 0x3F);
    }

    *text += length > 0 ? length : 1;
    return length > 0 ? point : '?';
}

/**
 * @brief Appends a string of MTP: its length in UTF-16 units, terminator included, then the units.
 * @param buffer Buffer.
 * @param text UTF-8 text, cut when longer than MTP allows.
 */
static void append_string(ByteBuffer *buffer, const char *text) {
    uint16_t units[MAX_STRING_UNITS];
    int count = 0;

    while (*text != '\0') {
        uint32_t point = decode_utf8(&text);
        int needed = point >= 0x10000 ? 2 : 1;
        if (count + needed > MAX_STRING_UNITS - 1) break;

        if (needed == 2) {
            point -= 0x10000;
            units[count++] = (uint16_t)(0xD800 | (point >> 10));
            units[count++] = (uint16_t)(0xDC00 | (point & 0x3FF));
        } else {
            units[count++] = (uint16_t)point;
        }
    }

    // An empty string is a single 0, without terminator
    uint8_t length = count == 0 ? 0 : (uint8_t)(count + 1);
    byte_buffer_append(buffer, &length, 1);
    if (count == 0) return;

    for (int index = 0; index < count; index++) byte_buffer_append_u16(buffer, units[index]);
    byte_buffer_append_u16(buffer, 0);
}

/**
 * @brief Appends a list of 16-bit codes, after its count.
 * @param buffer Buffer.
 * @param codes Codes.
 * @param count Number of codes.
 */
static void append_codes(ByteBuffer *buffer, const uint16_t *codes, size_t count) {
    byte_buffer_append_u32(buffer, (uint32_t)count);
    for (size_t index = 0; index < count; index++) byte_buffer_append_u16(buffer, codes[index]);
}

/**
 * @brief Writes a date the way MTP does, "YYYYMMDDThhmmss" in UTC. Thread safe, unlike gmtime().
 * @param date Date.
 * @param out Buffer of DATE_LENGTH bytes.
 */
static void format_date(time_t date, char *out) {
    int64_t days = (int64_t)date / SECONDS_PER_DAY;
    int64_t seconds = (int64_t)date % SECONDS_PER_DAY;
    if (seconds < 0) {
        seconds += SECONDS_PER_DAY;
        days--;
    }

    // Days since 1970 to a civil date, counted in eras of 400 years starting in March
    int64_t shifted = days + 719468;
    int64_t era = (shifted >= 0 ? shifted : shifted - 146096) / 146097;
    int64_t day_of_era = shifted - era * 146097;
    int64_t year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    int64_t day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    int64_t month_index = (5 * day_of_year + 2) / 153;
    int day = (int)(day_of_year - (153 * month_index + 2) / 5 + 1);
    int month = (int)(month_index < 10 ? month_index + 3 : month_index - 9);
    int year = (int)(year_of_era + era * 400 + (month <= 2 ? 1 : 0));

    int hour = (int)(seconds / 3600);
    int minute = (int)(seconds / 60 % 60);
    // Each value kept to its digits, as the compiler cannot tell they fit
    snprintf(
        out,
        DATE_LENGTH,
        "%04u%02u%02uT%02u%02u%02u",
        (unsigned int)year % 10000u,
        (unsigned int)month % 100u,
        (unsigned int)day % 100u,
        (unsigned int)hour % 100u,
        (unsigned int)minute % 100u,
        (unsigned int)(seconds % 60)
    );
}

/**
 * @brief Hashes a path into 64 bits, for the unique id of an object.
 * @param path Path.
 * @param seed Starting value.
 * @return The hash.
 */
static uint64_t hash_path(const char *path, uint64_t seed) {
    uint64_t hash = seed;
    for (const uint8_t *byte = (const uint8_t *)path; *byte != '\0'; byte++) hash = (hash ^ *byte) * FNV_PRIME_64;
    return hash;
}

/**
 * @brief Finds a property of the objects.
 * @param code Code of the property.
 * @return The property, NULL when it is not supported.
 */
static const PropertySpec *find_property(uint32_t code) {
    for (int index = 0; index < PROPERTY_COUNT; index++) {
        if (PROPERTIES[index].code == code) return &PROPERTIES[index];
    }

    return NULL;
}

/**
 * @brief Gets the format of an object.
 * @param details Object.
 * @return The format.
 */
static uint16_t get_format(const ObjectDetails *details) {
    return details->format;
}

/**
 * @brief Appends the value of a property of an object.
 * @param buffer Buffer.
 * @param code Code of a supported property.
 * @param details Object.
 */
static void append_property_value(ByteBuffer *buffer, uint16_t code, const ObjectDetails *details) {
    char date[DATE_LENGTH];

    switch (code) {
    case PROPERTY_STORAGE_ID: byte_buffer_append_u32(buffer, details->storage_id); break;
    case PROPERTY_OBJECT_FORMAT: byte_buffer_append_u16(buffer, get_format(details)); break;
    case PROPERTY_PROTECTION_STATUS: byte_buffer_append_u16(buffer, 0); break;
    case PROPERTY_OBJECT_SIZE: byte_buffer_append_u64(buffer, details->size); break;
    case PROPERTY_PARENT_OBJECT: byte_buffer_append_u32(buffer, details->parent); break;
    case PROPERTY_PERSISTENT_UNIQUE_ID:
        byte_buffer_append_u64(buffer, hash_path(details->path, FNV_OFFSET_64));
        byte_buffer_append_u64(buffer, hash_path(details->path, FNV_SECOND_SEED));
        break;
    case PROPERTY_DATE_CREATED:
    case PROPERTY_DATE_MODIFIED:
        format_date(details->modified, date);
        append_string(buffer, date);
        break;
    default: append_string(buffer, details->name); break;
    }
}

/**
 * @brief Appends the empty value of a type, the default of the properties.
 * @param buffer Buffer.
 * @param type Type.
 */
static void append_default_value(ByteBuffer *buffer, uint16_t type) {
    switch (type) {
    case TYPE_UINT16: byte_buffer_append_u16(buffer, 0); break;
    case TYPE_UINT32: byte_buffer_append_u32(buffer, 0); break;
    case TYPE_UINT64: byte_buffer_append_u64(buffer, 0); break;
    case TYPE_UINT128: byte_buffer_append_zeros(buffer, 16); break;
    default: append_string(buffer, ""); break;
    }
}

/**
 * @brief Writes the header of a container at the start of the buffer.
 * @param session Session, whose command gives the code and the transaction.
 * @param length Length written in the header.
 * @param type Kind of container.
 * @param code Code of the container.
 */
static void write_header(MtpSession *session, uint32_t length, uint16_t type, uint16_t code) {
    byte_write_u32(session->buffer, length);
    byte_write_u16(session->buffer + 4, type);
    byte_write_u16(session->buffer + 6, code);
    byte_write_u32(session->buffer + 8, session->command.transaction);
}

/**
 * @brief Sends the response to the command.
 * @param session Session.
 * @param code Response code.
 * @param parameters Parameters, may be NULL when there are none.
 * @param count Number of parameters.
 * @return false when the USB port failed.
 */
static bool send_response_with(MtpSession *session, uint16_t code, const uint32_t *parameters, int count) {
    uint32_t length = CONTAINER_HEADER_SIZE + (uint32_t)count * 4;
    write_header(session, length, CONTAINER_RESPONSE, code);
    for (int index = 0; index < count; index++) byte_write_u32(session->buffer + CONTAINER_HEADER_SIZE + index * 4, parameters[index]);
    return platform_usb_write(session->buffer, length, true, WRITE_TIMEOUT_MS);
}

/**
 * @brief Sends a response without parameters.
 * @param session Session.
 * @param code Response code.
 * @return false when the USB port failed.
 */
static bool send_response(MtpSession *session, uint16_t code) {
    return send_response_with(session, code, NULL, 0);
}

/**
 * @brief Sends the data of the command, in as many blocks as needed, then the response OK.
 * @param session Session.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when the USB port failed.
 */
static bool send_data(MtpSession *session, const uint8_t *data, size_t size) {
    uint64_t total = CONTAINER_HEADER_SIZE + (uint64_t)size;
    write_header(session, total > CONTAINER_LENGTH_UNKNOWN ? CONTAINER_LENGTH_UNKNOWN : (uint32_t)total, CONTAINER_DATA, session->command.code);

    size_t used = CONTAINER_HEADER_SIZE;
    size_t offset = 0;
    do {
        size_t chunk = size - offset < PLATFORM_USB_BUFFER_SIZE - used ? size - offset : PLATFORM_USB_BUFFER_SIZE - used;
        memcpy(session->buffer + used, data + offset, chunk);
        offset += chunk;
        if (!platform_usb_write(session->buffer, used + chunk, offset == size, WRITE_TIMEOUT_MS)) return false;
        used = 0;
    } while (offset < size);

    return send_response(session, RESPONSE_OK);
}

/**
 * @brief Sends a dataset built in a buffer, or a general error when the memory was short.
 * @param session Session.
 * @param buffer Dataset, released.
 * @return false when the USB port failed.
 */
static bool send_dataset(MtpSession *session, ByteBuffer *buffer) {
    bool is_sent = buffer->is_failed ? send_response(session, RESPONSE_GENERAL_ERROR) : send_data(session, buffer->data, buffer->size);
    byte_buffer_free(buffer);
    return is_sent;
}

/**
 * @brief Adds bytes sent to the status.
 * @param session Session.
 * @param sent Bytes sent.
 */
static void add_sent(MtpSession *session, uint64_t sent) {
    SDL_LockMutex(session->mutex);
    session->status.sent += sent;
    session->status.revision++;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Adds a transfer at the top of the status, the oldest one leaving when it is full. The file is then the
 * one being copied.
 * @param session Session.
 * @param kind What the transfer does.
 * @param name Name of the file.
 * @param folder Folder of the file, empty for an installation.
 * @param size Size of the file, 0 when unknown.
 * @param storage Where an installation goes.
 */
static void begin_activity(MtpSession *session, MtpActivityKind kind, const char *name, const char *folder, uint64_t size, InstallStorage storage) {
    SDL_LockMutex(session->mutex);
    MtpStatus *status = &session->status;
    int kept = status->activity_count < MTP_MAX_ACTIVITIES ? status->activity_count : MTP_MAX_ACTIVITIES - 1;
    memmove(&status->activities[1], &status->activities[0], (size_t)kept * sizeof(MtpActivity));
    status->activity_count = kept + 1;

    MtpActivity *activity = &status->activities[0];
    *activity = (MtpActivity){ .kind = kind, .state = MTP_ACTIVITY_RUNNING, .size = size, .storage = storage };
    snprintf(activity->name, sizeof(activity->name), "%.*s", MTP_NAME_LENGTH - 1, name);
    snprintf(activity->folder, sizeof(activity->folder), "%.*s", MTP_FOLDER_LENGTH - 1, folder);
    status->is_transferring = true;
    snprintf(status->transfer_name, sizeof(status->transfer_name), "%s", activity->name);
    status->revision++;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Adds bytes copied to the transfer in progress, when one is shown.
 * @param session Session.
 * @param bytes Bytes copied.
 */
static void add_activity_progress(MtpSession *session, uint64_t bytes) {
    SDL_LockMutex(session->mutex);
    MtpStatus *status = &session->status;
    if (status->is_transferring && status->activity_count > 0) status->activities[0].done += bytes;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Records how the transfer in progress ended; an installation also gives its title and what it held.
 * @param session Session.
 * @param is_done Whether it succeeded.
 * @param installer Installation, NULL for a copy.
 */
static void end_activity(MtpSession *session, bool is_done, const Installer *installer) {
    SDL_LockMutex(session->mutex);
    MtpStatus *status = &session->status;
    MtpActivity *activity = &status->activities[0];
    activity->state = is_done ? MTP_ACTIVITY_DONE : MTP_ACTIVITY_FAILED;
    activity->end_ticks = SDL_GetTicks();
    if (activity->kind == MTP_ACTIVITY_INSTALL) activity->error = installer != NULL ? installer_get_error(installer) : INSTALL_ERROR_WRITE;
    if (installer != NULL) {
        snprintf(activity->title, sizeof(activity->title), "%.*s", MTP_NAME_LENGTH - 1, installer_get_name(installer));
        snprintf(activity->version, sizeof(activity->version), "%.*s", MTP_VERSION_LENGTH - 1, installer_get_version(installer));
        activity->install_kinds = installer_get_kinds(installer);
    }

    status->is_transferring = false;
    status->transfer_name[0] = '\0';
    status->revision++;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Tells the PC at once that the device is ready again after it cancelled a data phase, before the cleaning,
 * which may take seconds: Windows otherwise says the device is busy. The writer drops its blocks.
 * @param session Session.
 * @param writer Writer of the data phase, may be NULL.
 * @return true when the PC cancelled.
 */
static bool answer_cancel(MtpSession *session, FileWriter *writer) {
    if (!platform_usb_is_cancelled()) return false;

    if (writer != NULL) file_writer_cancel(writer);
    platform_usb_end_cancel();
    session->is_cancel_answered = true;
    return true;
}

/**
 * @brief Removes the transfer in progress from the status, as if it never started: the PC dropped it on purpose.
 * @param session Session.
 * @return Bytes it copied.
 */
static uint64_t drop_activity(MtpSession *session) {
    SDL_LockMutex(session->mutex);
    MtpStatus *status = &session->status;
    uint64_t done = status->activity_count > 0 ? status->activities[0].done : 0;
    if (status->activity_count > 0) {
        memmove(&status->activities[0], &status->activities[1], (size_t)(status->activity_count - 1) * sizeof(MtpActivity));
        status->activity_count--;
    }

    status->is_transferring = false;
    status->transfer_name[0] = '\0';
    status->revision++;
    SDL_UnlockMutex(session->mutex);
    return done;
}

/**
 * @brief Writes the folder of a file the way homebrew paths are written, such as "sdmc:/switch/".
 * @param session Session.
 * @param details File.
 * @param out Buffer of MTP_FOLDER_LENGTH bytes.
 */
static void format_shown_folder(const MtpSession *session, const ObjectDetails *details, char *out) {
    const MtpStorage *storage = find_storage(session, details->storage_id);
    const char *relative = storage != NULL ? details->path + strlen(storage->root) : details->path;
    const char *name = strrchr(relative, '/');
    int length = name != NULL ? (int)(name - relative) + 1 : 0;
    snprintf(out, MTP_FOLDER_LENGTH, "sdmc:%.*s", length < MTP_FOLDER_LENGTH - 6 ? length : MTP_FOLDER_LENGTH - 6, relative);
}

/**
 * @brief Marks the session open or closed in the status.
 * @param session Session.
 * @param is_open Whether it is open.
 */
static void set_open(MtpSession *session, bool is_open) {
    session->is_open = is_open;
    SDL_LockMutex(session->mutex);
    session->status.is_session_open = is_open;
    session->status.revision++;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Part of a file read ahead, copied into the blocks sent to the PC.
 */
typedef struct {
    FileReader *reader;
    /** Bytes of the block read that are not copied yet. */
    const uint8_t *data;
    size_t available;
    /** false once the file could not give what was asked. */
    bool is_complete;
} FileSource;

/**
 * @brief Fills a part of the USB buffer from the file. What the file cannot give is filled with zeros, so that the
 * PC gets the length it was told.
 * @param source File read ahead.
 * @param out Where the bytes go.
 * @param size Number of bytes.
 */
static void fill_from_file(FileSource *source, uint8_t *out, size_t size) {
    size_t filled = 0;
    while (filled < size) {
        if (source->available == 0 && source->is_complete && !file_reader_next(source->reader, &source->data, &source->available))
            source->is_complete = false;
        if (!source->is_complete) break;

        size_t part = size - filled < source->available ? size - filled : source->available;
        memcpy(out + filled, source->data, part);
        source->data += part;
        source->available -= part;
        filled += part;
    }

    if (filled < size) memset(out + filled, 0, size - filled);
}

/**
 * @brief Sends a part of a file as the data of the command. The file is read ahead while the PC takes each block.
 * @param session Session.
 * @param path Path of the file.
 * @param offset Where the part starts.
 * @param length Length of the part.
 * @param is_complete Receives false when the file could not be read to the end.
 * @return false when the USB port failed.
 */
static bool send_file(MtpSession *session, const char *path, uint64_t offset, uint64_t length, bool *is_complete) {
    FILE *file = fopen(path, "rb");
    bool is_open = file != NULL && fseeko(file, (off_t)offset, SEEK_SET) == 0;
    FileSource source = { 0 };
    source.reader = is_open ? file_reader_start(file, length, PLATFORM_USB_BUFFER_SIZE) : NULL;
    source.is_complete = source.reader != NULL;

    uint64_t total = CONTAINER_HEADER_SIZE + length;
    write_header(session, total > CONTAINER_LENGTH_UNKNOWN ? CONTAINER_LENGTH_UNKNOWN : (uint32_t)total, CONTAINER_DATA, session->command.code);

    size_t used = CONTAINER_HEADER_SIZE;
    uint64_t done = 0;
    bool is_written = true;
    do {
        size_t room = PLATFORM_USB_BUFFER_SIZE - used;
        size_t chunk = length - done < room ? (size_t)(length - done) : room;
        fill_from_file(&source, session->buffer + used, chunk);

        done += chunk;
        is_written = platform_usb_write(session->buffer, used + chunk, done == length, WRITE_TIMEOUT_MS);
        if (is_written) add_sent(session, chunk);
        if (is_written) add_activity_progress(session, chunk);
        used = 0;
    } while (is_written && done < length);

    *is_complete = source.is_complete && !file_reader_is_failed(source.reader);
    file_reader_stop(source.reader);
    if (file != NULL) fclose(file);
    return is_written;
}

/**
 * @brief Sends a part of an album file as the data of the command. A file that cannot be read is completed with
 * zeros, so that the PC gets the length it was told.
 * @param session Session.
 * @param file Album file.
 * @param offset Where the part starts.
 * @param length Length of the part.
 * @param is_complete Receives false when the file could not be read.
 * @return false when the USB port failed.
 */
static bool send_album_file(MtpSession *session, const PlatformAlbumFile *file, uint64_t offset, uint64_t length, bool *is_complete) {
    *is_complete = true;
    uint64_t total = CONTAINER_HEADER_SIZE + length;
    write_header(session, total > CONTAINER_LENGTH_UNKNOWN ? CONTAINER_LENGTH_UNKNOWN : (uint32_t)total, CONTAINER_DATA, session->command.code);

    size_t used = CONTAINER_HEADER_SIZE;
    uint64_t done = 0;
    bool is_written = true;
    do {
        size_t room = PLATFORM_USB_BUFFER_SIZE - used;
        size_t chunk = length - done < room ? (size_t)(length - done) : room;
        if (*is_complete && chunk > 0 && !platform_album_read(file, offset + done, session->buffer + used, chunk)) *is_complete = false;
        if (!*is_complete) memset(session->buffer + used, 0, chunk);

        done += chunk;
        is_written = platform_usb_write(session->buffer, used + chunk, done == length, WRITE_TIMEOUT_MS);
        if (is_written) add_sent(session, chunk);
        if (is_written) add_activity_progress(session, chunk);
        used = 0;
    } while (is_written && done < length);

    return is_written;
}

/**
 * @brief Answers GetDeviceInfo: what the device is and what it answers.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_device_info(MtpSession *session) {
    static const uint16_t DEVICE_PROPERTIES[] = { DEVICE_PROPERTY_FRIENDLY_NAME };

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u16(&buffer, MTP_VERSION);
    byte_buffer_append_u32(&buffer, VENDOR_EXTENSION_MICROSOFT);
    byte_buffer_append_u16(&buffer, VENDOR_EXTENSION_VERSION);
    append_string(&buffer, VENDOR_EXTENSION_TEXT);
    byte_buffer_append_u16(&buffer, 0);
    append_codes(&buffer, SUPPORTED_OPERATIONS, sizeof(SUPPORTED_OPERATIONS) / sizeof(SUPPORTED_OPERATIONS[0]));
    append_codes(&buffer, NULL, 0);
    append_codes(&buffer, DEVICE_PROPERTIES, sizeof(DEVICE_PROPERTIES) / sizeof(DEVICE_PROPERTIES[0]));
    append_codes(&buffer, NULL, 0);
    append_codes(&buffer, SUPPORTED_FORMATS, sizeof(SUPPORTED_FORMATS) / sizeof(SUPPORTED_FORMATS[0]));
    append_string(&buffer, MANUFACTURER_NAME);
    append_string(&buffer, MODEL_NAME);
    append_string(&buffer, DEVICE_VERSION_TEXT);
    append_string(&buffer, SERIAL_TEXT);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers OpenSession. A session opened again starts over, as after a PC that lost track of it.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_open_session(MtpSession *session) {
    if (session->command.parameters[0] == 0) return send_response(session, RESPONSE_INVALID_PARAMETER);

    clear_objects(session);
    session->has_pending_object = false;
    set_open(session, true);
    LOG_INFO("MTP: session opened");
    return send_response(session, RESPONSE_OK);
}

/**
 * @brief Answers CloseSession.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_close_session(MtpSession *session) {
    clear_objects(session);
    set_open(session, false);
    LOG_INFO("MTP: session closed");
    return send_response(session, RESPONSE_OK);
}

/**
 * @brief Answers GetStorageIDs.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_storage_ids(MtpSession *session) {
    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, (uint32_t)session->storage_count);
    for (int index = 0; index < session->storage_count; index++) byte_buffer_append_u32(&buffer, session->storages[index].id);
    return send_dataset(session, &buffer);
}

/**
 * @brief Reads the size and free space behind a storage: the console memory for an install drive aimed at it,
 * the size of its files for the album, the microSD otherwise.
 * @param session Session.
 * @param storage Storage.
 * @param total Receives the size, in bytes.
 * @param free_space Receives the free space, in bytes.
 * @return false when they cannot be read.
 */
static bool read_storage_space(const MtpSession *session, const MtpStorage *storage, uint64_t *total, uint64_t *free_space) {
    // The album shows the size of its screenshots and videos, full since nothing can be added
    if (storage->is_album) {
        *total = 0;
        *free_space = 0;
        for (int index = 0; index < session->album_file_count; index++) *total += session->album_files[index].size;
        return true;
    }


    bool is_console = storage->is_install && storage->install_storage == INSTALL_STORAGE_NAND;
    return is_console ? platform_read_console_space(total, free_space) : platform_read_sd_space(total, free_space);
}

/**
 * @brief Answers GetStorageInfo: kind, access, size and name of a storage.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_storage_info(MtpSession *session) {
    const MtpStorage *storage = find_storage(session, session->command.parameters[0]);
    if (storage == NULL) return send_response(session, RESPONSE_INVALID_STORAGE_ID);

    uint64_t total = 0;
    uint64_t free_space = 0;
    if (storage->is_album) list_album(session);
    read_storage_space(session, storage, &total, &free_space);

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u16(&buffer, STORAGE_TYPE_REMOVABLE_RAM);
    byte_buffer_append_u16(&buffer, FILESYSTEM_GENERIC_HIERARCHICAL);
    byte_buffer_append_u16(&buffer, storage->is_read_only ? ACCESS_READ_ONLY : ACCESS_READ_WRITE);
    byte_buffer_append_u64(&buffer, total);
    byte_buffer_append_u64(&buffer, free_space);
    byte_buffer_append_u32(&buffer, FREE_OBJECTS_UNKNOWN);
    append_string(&buffer, storage->name);
    append_string(&buffer, "");
    return send_dataset(session, &buffer);
}

/**
 * @brief Gathers the handles a listing asks for: the content of a folder, of one storage or of all of them.
 * @param session Session.
 * @param handles Receives the handles, 4 bytes each.
 * @return RESPONSE_OK, or the error to answer.
 */
static uint16_t gather_handles(MtpSession *session, ByteBuffer *handles) {
    uint32_t storage_id = session->command.parameters[0];
    uint32_t format = session->command.parameters[1];
    uint32_t parent = session->command.parameters[2] == ROOT_FOLDER ? 0 : session->command.parameters[2];
    if (storage_id != ALL_STORAGES && find_storage(session, storage_id) == NULL) return RESPONSE_INVALID_STORAGE_ID;

    if (parent != 0) {
        const MtpObject *object = get_object(session, parent);
        if (object == NULL || !collect_children(session, object->storage_id, parent, handles)) return RESPONSE_INVALID_PARENT_OBJECT;
    }

    for (int index = 0; parent == 0 && index < session->storage_count; index++) {
        uint32_t id = session->storages[index].id;
        if (storage_id == ALL_STORAGES || storage_id == id) collect_children(session, id, 0, handles);
    }

    if (format == 0) return RESPONSE_OK;

    // Only the objects of the format asked for are kept
    size_t kept = 0;
    for (size_t offset = 0; offset < handles->size; offset += 4) {
        ObjectDetails details;
        uint32_t handle = byte_read_u32(handles->data + offset);
        if (!read_details(session, handle, &details) || get_format(&details) != format) continue;

        byte_write_u32(handles->data + kept, handle);
        kept += 4;
    }

    handles->size = kept;
    return RESPONSE_OK;
}

/**
 * @brief Answers GetObjectHandles: the objects of a folder.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_handles(MtpSession *session) {
    ByteBuffer handles;
    byte_buffer_init(&handles);
    uint16_t response = gather_handles(session, &handles);
    if (response != RESPONSE_OK) {
        byte_buffer_free(&handles);
        return send_response(session, response);
    }

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, (uint32_t)(handles.size / 4));
    byte_buffer_append(&buffer, handles.data, handles.size);
    byte_buffer_free(&handles);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetNumObjects: how many objects a folder holds.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_num_objects(MtpSession *session) {
    ByteBuffer handles;
    byte_buffer_init(&handles);
    uint16_t response = gather_handles(session, &handles);
    uint32_t count = (uint32_t)(handles.size / 4);
    byte_buffer_free(&handles);
    if (response != RESPONSE_OK) return send_response(session, response);

    return send_response_with(session, RESPONSE_OK, &count, 1);
}

/**
 * @brief Answers GetObjectInfo: the dataset that describes an object.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_info(MtpSession *session) {
    ObjectDetails details;
    if (!read_details(session, session->command.parameters[0], &details)) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);

    char date[DATE_LENGTH];
    format_date(details.modified, date);

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, details.storage_id);
    byte_buffer_append_u16(&buffer, get_format(&details));
    byte_buffer_append_u16(&buffer, 0);
    byte_buffer_append_u32(&buffer, details.size > SIZE_PAST_4_GB ? SIZE_PAST_4_GB : (uint32_t)details.size);
    // No thumbnail, no image size, no bit depth
    byte_buffer_append_u16(&buffer, 0);
    byte_buffer_append_zeros(&buffer, 4 * 6);
    byte_buffer_append_u32(&buffer, details.parent);
    byte_buffer_append_u16(&buffer, details.is_folder ? ASSOCIATION_GENERIC_FOLDER : 0);
    byte_buffer_append_u32(&buffer, 0);
    byte_buffer_append_u32(&buffer, 0);
    append_string(&buffer, details.name);
    append_string(&buffer, date);
    append_string(&buffer, date);
    append_string(&buffer, "");
    return send_dataset(session, &buffer);
}

/**
 * @brief Sends a part of a file, then the response.
 * @param session Session.
 * @param details File.
 * @param offset Where the part starts.
 * @param length Length of the part.
 * @param is_length_returned true to give the length sent in the response, as the partial reads do.
 * @return false when the USB port failed.
 */
static bool send_object(MtpSession *session, const ObjectDetails *details, uint64_t offset, uint64_t length, bool is_length_returned) {
    bool is_complete = false;
    const MtpObject *object = get_object(session, details->handle);
    bool is_album = is_album_storage(session, details->storage_id);
    bool is_sent = is_album
        ? send_album_file(session, &session->album_files[object->album_index], offset, length, &is_complete)
        : send_file(session, details->path, offset, length, &is_complete);
    if (!is_sent) return false;

    if (!is_complete) {
        LOG_ERROR("MTP: %s could not be read", details->name);
        return send_response(session, RESPONSE_INCOMPLETE_TRANSFER);
    }

    uint32_t sent = length > SIZE_PAST_4_GB ? SIZE_PAST_4_GB : (uint32_t)length;
    return send_response_with(session, RESPONSE_OK, &sent, is_length_returned ? 1 : 0);
}

/**
 * @brief Answers GetObject: the whole file.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object(MtpSession *session) {
    ObjectDetails details;
    bool is_file = read_details(session, session->command.parameters[0], &details) && !details.is_folder;
    if (!is_file) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);
    if (is_install_storage(session, details.storage_id)) return send_response(session, RESPONSE_ACCESS_DENIED);

    char folder[MTP_FOLDER_LENGTH];
    format_shown_folder(session, &details, folder);
    Uint64 start = SDL_GetTicks64();
    begin_activity(session, MTP_ACTIVITY_SENT, details.name, folder, details.size, INSTALL_STORAGE_SD_CARD);
    bool is_sent = send_object(session, &details, 0, details.size, false);
    double seconds = (double)(SDL_GetTicks64() - start) / 1000.0;

    if (is_sent) {
        end_activity(session, true, NULL);
        double megabytes = (double)details.size / BYTES_PER_MEGABYTE;
        LOG_INFO("MTP: %s sent, %.1f MB in %.1f s, %.2f MB/s", details.name, megabytes, seconds, seconds > 0.0 ? megabytes / seconds : 0.0);
        return true;
    }

    // A read the PC cancelled is no failure: players cancel to jump elsewhere in the file
    bool is_dropped = platform_usb_is_cancelled();
    uint64_t done = is_dropped ? drop_activity(session) : 0;
    if (!is_dropped) end_activity(session, false, NULL);
    const char *state = is_dropped ? "cancelled by the PC" : "the PC is gone";
    LOG_INFO("MTP: %s not sent, %s, %.1f MB of %.1f MB", details.name, state, (double)done / BYTES_PER_MEGABYTE, (double)details.size / BYTES_PER_MEGABYTE);
    return false;
}

/**
 * @brief Answers GetPartialObject and GetPartialObject64: a part of a file.
 * @param session Session.
 * @param is_64_bits true when the offset takes two parameters.
 * @return false when the USB port failed.
 */
static bool handle_get_partial_object(MtpSession *session, bool is_64_bits) {
    const uint32_t *parameters = session->command.parameters;
    ObjectDetails details;
    bool is_file = read_details(session, parameters[0], &details) && !details.is_folder;
    if (!is_file) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);
    if (is_install_storage(session, details.storage_id)) return send_response(session, RESPONSE_ACCESS_DENIED);

    uint64_t offset = is_64_bits ? parameters[1] | ((uint64_t)parameters[2] << 32) : parameters[1];
    uint64_t asked = is_64_bits ? parameters[3] : parameters[2];
    uint64_t left = offset < details.size ? details.size - offset : 0;
    return send_object(session, &details, offset, asked < left ? asked : left, true);
}

/**
 * @brief Answers GetDevicePropDesc: only the name of the device is known.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_device_prop_desc(MtpSession *session) {
    if (session->command.parameters[0] != DEVICE_PROPERTY_FRIENDLY_NAME) return send_response(session, RESPONSE_DEVICE_PROP_NOT_SUPPORTED);

    uint8_t flag = PROPERTY_GET_ONLY;
    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u16(&buffer, DEVICE_PROPERTY_FRIENDLY_NAME);
    byte_buffer_append_u16(&buffer, TYPE_STRING);
    byte_buffer_append(&buffer, &flag, 1);
    append_string(&buffer, MODEL_NAME);
    append_string(&buffer, MODEL_NAME);
    flag = FORM_NONE;
    byte_buffer_append(&buffer, &flag, 1);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetDevicePropValue: the name the PC shows for the device.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_device_prop_value(MtpSession *session) {
    if (session->command.parameters[0] != DEVICE_PROPERTY_FRIENDLY_NAME) return send_response(session, RESPONSE_DEVICE_PROP_NOT_SUPPORTED);

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    append_string(&buffer, MODEL_NAME);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetObjectPropsSupported: the same properties for every format.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_props_supported(MtpSession *session) {
    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, PROPERTY_COUNT);
    for (int index = 0; index < PROPERTY_COUNT; index++) byte_buffer_append_u16(&buffer, PROPERTIES[index].code);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetObjectPropDesc: the type of a property, read only for now.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_prop_desc(MtpSession *session) {
    const PropertySpec *property = find_property(session->command.parameters[0]);
    if (property == NULL) return send_response(session, RESPONSE_INVALID_OBJECT_PROP_CODE);

    // Changing the file name renames the file; the other properties follow the file
    uint8_t flag = property->code == PROPERTY_OBJECT_FILE_NAME ? PROPERTY_GET_SET : PROPERTY_GET_ONLY;
    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u16(&buffer, property->code);
    byte_buffer_append_u16(&buffer, property->type);
    byte_buffer_append(&buffer, &flag, 1);
    append_default_value(&buffer, property->type);
    byte_buffer_append_u32(&buffer, 0);
    flag = FORM_NONE;
    byte_buffer_append(&buffer, &flag, 1);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetObjectPropValue: one property of one object.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_prop_value(MtpSession *session) {
    ObjectDetails details;
    if (!read_details(session, session->command.parameters[0], &details)) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);

    const PropertySpec *property = find_property(session->command.parameters[1]);
    if (property == NULL) return send_response(session, RESPONSE_INVALID_OBJECT_PROP_CODE);

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    append_property_value(&buffer, property->code, &details);
    return send_dataset(session, &buffer);
}

/**
 * @brief Appends the properties of an object to a property list.
 * @param buffer List.
 * @param details Object.
 * @param property Property asked for, NULL for all of them.
 * @return Number of elements appended.
 */
static uint32_t append_property_elements(ByteBuffer *buffer, const ObjectDetails *details, const PropertySpec *property) {
    uint32_t count = 0;
    for (int index = 0; index < PROPERTY_COUNT; index++) {
        const PropertySpec *current = &PROPERTIES[index];
        if (property != NULL && property != current) continue;

        byte_buffer_append_u32(buffer, details->handle);
        byte_buffer_append_u16(buffer, current->code);
        byte_buffer_append_u16(buffer, current->type);
        append_property_value(buffer, current->code, details);
        count++;
    }

    return count;
}

/**
 * @brief Answers GetObjectPropList: properties of one object (depth 0) or of the content of a folder (depth 1).
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_prop_list(MtpSession *session) {
    const uint32_t *parameters = session->command.parameters;
    uint32_t handle = parameters[0];
    uint32_t depth = parameters[4];
    const PropertySpec *property = parameters[2] == ALL_PROPERTIES ? NULL : find_property(parameters[2]);

    if (parameters[2] == 0) return send_response(session, RESPONSE_SPECIFICATION_BY_GROUP_UNSUPPORTED);
    if (parameters[2] != ALL_PROPERTIES && property == NULL) return send_response(session, RESPONSE_INVALID_OBJECT_PROP_CODE);
    bool is_root = handle == 0 || handle == ROOT_FOLDER;
    if (depth > 1 || (depth == 0 && is_root)) return send_response(session, RESPONSE_SPECIFICATION_BY_DEPTH_UNSUPPORTED);

    ByteBuffer handles;
    byte_buffer_init(&handles);
    if (depth == 0) {
        byte_buffer_append_u32(&handles, handle);
    } else {
        session->command.parameters[0] = ALL_STORAGES;
        session->command.parameters[1] = 0;
        session->command.parameters[2] = is_root ? ROOT_FOLDER : handle;
        uint16_t response = gather_handles(session, &handles);
        if (response != RESPONSE_OK) {
            byte_buffer_free(&handles);
            return send_response(session, response);
        }
    }

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, 0);
    uint32_t count = 0;
    for (size_t offset = 0; offset < handles.size; offset += 4) {
        ObjectDetails details;
        bool is_read = read_details(session, byte_read_u32(handles.data + offset), &details);
        if (is_read) count += append_property_elements(&buffer, &details, property);
        else if (depth == 0) count = UINT32_MAX;
    }

    byte_buffer_free(&handles);
    if (count == UINT32_MAX) {
        byte_buffer_free(&buffer);
        return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);
    }

    if (!buffer.is_failed) byte_write_u32(buffer.data, count);
    return send_dataset(session, &buffer);
}

/**
 * @brief Answers GetObjectReferences: no object refers to another.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_get_object_references(MtpSession *session) {
    if (get_object(session, session->command.parameters[0]) == NULL) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);

    ByteBuffer buffer;
    byte_buffer_init(&buffer);
    byte_buffer_append_u32(&buffer, 0);
    return send_dataset(session, &buffer);
}

/**
 * @brief Tells whether the server asked the session to stop waiting for the PC.
 * @param session Session.
 * @return true once cancelled.
 */
static bool is_cancelled(MtpSession *session) {
    return SDL_AtomicGet(&session->is_cancelled) != 0;
}

/**
 * @brief Adds bytes received to the status.
 * @param session Session.
 * @param received Bytes received.
 */
static void add_received(MtpSession *session, uint64_t received) {
    SDL_LockMutex(session->mutex);
    session->status.received += received;
    session->status.revision++;
    SDL_UnlockMutex(session->mutex);
}

/**
 * @brief Destination of the bytes of a data phase.
 * @param context Context of the destination.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when the destination refused them: the rest of the data phase is then only read.
 */
typedef bool (*DataConsumer)(void *context, const uint8_t *data, size_t size);

/**
 * @brief Reads one block of the data phase into the buffer, waiting by steps so that a stop is seen.
 * @param session Session.
 * @return Number of bytes read, -1 when the PC is gone, cancelled or the server stops.
 */
static int64_t read_block(MtpSession *session) {
    // The PC may pause as long as it stays: only a cancel, the cable or the server stop the wait
    while (!is_cancelled(session)) {
        int64_t size = platform_usb_read(session->buffer, PLATFORM_USB_BUFFER_SIZE, READ_STEP_MS);
        if (size != 0) return size;
    }

    return -1;
}

/**
 * @brief Reads the data phase the PC sends after the command, and gives its bytes to a destination.
 * @param session Session.
 * @param expected Bytes the PC announced, SIZE_UNKNOWN when it did not: used past 4 GB, where the header has no length.
 * @param consume Destination.
 * @param context Context of the destination.
 * @param is_consumed Receives false when the destination refused some bytes.
 * @param received Receives the number of bytes of data, so far when it stops.
 * @return false when the USB port failed or the PC sent no data.
 */
static bool receive_data(MtpSession *session, uint64_t expected, DataConsumer consume, void *context, bool *is_consumed, uint64_t *received) {
    *is_consumed = true;
    *received = 0;
    int64_t size = read_block(session);
    if (size < CONTAINER_HEADER_SIZE || session->buffer[4] != CONTAINER_DATA) return false;

    // Past 4 GB the length of the header cannot be right, and Windows does not always write 0xFFFFFFFF there:
    // the size announced before is the one to trust
    uint32_t length = byte_read_u32(session->buffer);
    bool is_past_header = expected != SIZE_UNKNOWN && CONTAINER_HEADER_SIZE + expected > CONTAINER_LENGTH_UNKNOWN;
    uint64_t total = length;
    if (is_past_header) total = CONTAINER_HEADER_SIZE + expected;
    else if (length == CONTAINER_LENGTH_UNKNOWN) total = expected != SIZE_UNKNOWN ? CONTAINER_HEADER_SIZE + expected : SIZE_UNKNOWN;
    if (is_past_header && length != CONTAINER_LENGTH_UNKNOWN) LOG_WARN("MTP: data header gives %u bytes, the size announced is used", (unsigned int)length);

    uint64_t done = 0;
    size_t start = CONTAINER_HEADER_SIZE;
    for (;;) {
        size_t payload = (size_t)size - start;
        if (*is_consumed && payload > 0) *is_consumed = consume(context, session->buffer + start, payload);
        done += (uint64_t)size;

        // Without a length, a block shorter than the buffer ends the transfer
        bool is_short = (size_t)size < PLATFORM_USB_BUFFER_SIZE;
        if (total != SIZE_UNKNOWN ? done >= total : is_short) break;

        size = read_block(session);
        if (size < 0) {
            *received = done - CONTAINER_HEADER_SIZE;
            return false;
        }

        start = 0;
    }

    *received = done - CONTAINER_HEADER_SIZE;
    return true;
}

/**
 * @brief Appends bytes of a data phase to a dataset, up to MAX_DATASET_SIZE.
 * @param context ByteBuffer.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when the dataset is too large.
 */
static bool consume_dataset(void *context, const uint8_t *data, size_t size) {
    ByteBuffer *buffer = context;
    if (buffer->size + size > MAX_DATASET_SIZE) return false;

    byte_buffer_append(buffer, data, size);
    return !buffer->is_failed;
}

/**
 * @brief Drops the bytes of a data phase sent for a command that is refused.
 * @param context Unused.
 * @param data Unused.
 * @param size Unused.
 * @return false, as nothing is kept.
 */
static bool consume_nothing(void *context, const uint8_t *data, size_t size) {
    (void)context;
    (void)data;
    (void)size;
    return false;
}

/**
 * @brief Reads the dataset the PC sends with a command.
 * @param session Session.
 * @param dataset Receives the bytes; to free with byte_buffer_free().
 * @param is_valid Receives false when the dataset was too large.
 * @return false when the USB port failed.
 */
static bool receive_dataset(MtpSession *session, ByteBuffer *dataset, bool *is_valid) {
    byte_buffer_init(dataset);
    uint64_t received = 0;
    return receive_data(session, SIZE_UNKNOWN, consume_dataset, dataset, is_valid, &received);
}

/**
 * @brief Writes a code point in UTF-8.
 * @param point Code point.
 * @param out Buffer of 4 bytes at least.
 * @return Number of bytes written.
 */
static size_t encode_utf8(uint32_t point, char *out) {
    if (point < 0x80) {
        out[0] = (char)point;
        return 1;
    }

    if (point < 0x800) {
        out[0] = (char)(0xC0 | (point >> 6));
        out[1] = (char)(0x80 | (point & 0x3F));
        return 2;
    }

    if (point < 0x10000) {
        out[0] = (char)(0xE0 | (point >> 12));
        out[1] = (char)(0x80 | ((point >> 6) & 0x3F));
        out[2] = (char)(0x80 | (point & 0x3F));
        return 3;
    }

    out[0] = (char)(0xF0 | (point >> 18));
    out[1] = (char)(0x80 | ((point >> 12) & 0x3F));
    out[2] = (char)(0x80 | ((point >> 6) & 0x3F));
    out[3] = (char)(0x80 | (point & 0x3F));
    return 4;
}

/**
 * @brief Reads a string of MTP sent by the PC, into UTF-8.
 * @param bytes Dataset.
 * @param size Size of the dataset.
 * @param offset Offset of the string, moved past it.
 * @param out Buffer of NAME_LENGTH bytes.
 * @return false when the string runs past the dataset or does not fit.
 */
static bool read_string(const uint8_t *bytes, size_t size, size_t *offset, char *out) {
    if (*offset >= size) return false;

    size_t count = bytes[*offset];
    const uint8_t *units = bytes + *offset + 1;
    if (*offset + 1 + count * 2 > size) return false;

    size_t used = 0;
    for (size_t index = 0; index < count; index++) {
        uint32_t point = (uint32_t)(units[index * 2] | (units[index * 2 + 1] << 8));
        if (point == 0) break;

        // A pair of surrogates makes one character past the first 65536
        bool is_pair = point >= 0xD800 && point < 0xDC00 && index + 1 < count;
        if (is_pair) {
            uint32_t low = (uint32_t)(units[index * 2 + 2] | (units[index * 2 + 3] << 8));
            point = 0x10000 + ((point - 0xD800) << 10) + (low - 0xDC00);
            index++;
        }

        if (used + 4 >= NAME_LENGTH) return false;
        used += encode_utf8(point, out + used);
    }

    out[used] = '\0';
    *offset += 1 + count * 2;
    return true;
}

/**
 * @brief Skips a value of a property list.
 * @param bytes Dataset.
 * @param size Size of the dataset.
 * @param offset Offset of the value, moved past it.
 * @param type Type of the value.
 * @return false when the value runs past the dataset or its type is unknown.
 */
static bool skip_value(const uint8_t *bytes, size_t size, size_t *offset, uint16_t type) {
    if (type == TYPE_STRING) {
        if (*offset >= size) return false;

        *offset += 1 + (size_t)bytes[*offset] * 2;
        return *offset <= size;
    }

    uint16_t element = type & (uint16_t)~TYPE_ARRAY_FLAG;
    size_t element_size = 0;
    switch (element) {
    case TYPE_INT8:
    case TYPE_UINT8: element_size = 1; break;
    case TYPE_INT16:
    case TYPE_UINT16: element_size = 2; break;
    case TYPE_INT32:
    case TYPE_UINT32: element_size = 4; break;
    case TYPE_INT64:
    case TYPE_UINT64: element_size = 8; break;
    case TYPE_INT128:
    case TYPE_UINT128: element_size = 16; break;
    default: return false;
    }

    size_t count = 1;
    if (type & TYPE_ARRAY_FLAG) {
        if (*offset + 4 > size) return false;

        count = byte_read_u32(bytes + *offset);
        *offset += 4;
    }

    *offset += count * element_size;
    return *offset <= size;
}

/**
 * @brief Tells whether a name sent by the PC can name a file of the console.
 * @param name Name.
 * @return false for an empty name, one with a slash, or the folder itself or its parent.
 */
static bool is_valid_name(const char *name) {
    return name[0] != '\0' && strchr(name, '/') == NULL && strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

/**
 * @brief Builds the path of an object in a folder.
 * @param session Session.
 * @param storage_id Storage, used for the root.
 * @param parent Handle of the folder, 0 for the root.
 * @param name Name of the object.
 * @param path Buffer of MTP_PATH_LENGTH bytes.
 * @return false when the folder is unknown or the path too long.
 */
static bool build_child_path(const MtpSession *session, uint32_t storage_id, uint32_t parent, const char *name, char *path) {
    char folder[MTP_PATH_LENGTH];
    const MtpStorage *storage = find_storage(session, storage_id);
    if (parent != 0 && !build_object_path(session, parent, folder)) return false;
    if (parent == 0 && storage == NULL) return false;

    int length = snprintf(path, MTP_PATH_LENGTH, "%s/%s", parent != 0 ? folder : storage->root, name);
    return length > 0 && length < MTP_PATH_LENGTH;
}

/**
 * @brief Makes a folder.
 * @param path Path of the folder.
 * @return false when it cannot be made; true when it already exists.
 */
static bool make_folder(const char *path) {
#ifdef _WIN32
    int result = _mkdir(path);
#else
    int result = mkdir(path, 0777);
#endif
    return result == 0 || errno == EEXIST;
}

/**
 * @brief Removes an empty folder.
 * @param path Path of the folder.
 * @return false when it cannot be removed.
 */
static bool remove_folder(const char *path) {
#ifdef _WIN32
    return _rmdir(path) == 0;
#else
    return rmdir(path) == 0;
#endif
}

/**
 * @brief Deletes a file, or a folder with all it holds.
 * @param path Path.
 * @param is_folder Whether it is a folder.
 * @return false when something could not be deleted.
 */
static bool delete_tree(const char *path, bool is_folder) {
    if (!is_folder) return remove(path) == 0;

    DIR *directory = opendir(path);
    if (directory == NULL) return false;

    // One path per level, on the heap: the folders may be deep and the stack of the thread is small
    char *child = malloc(MTP_PATH_LENGTH);
    bool is_deleted = child != NULL;
    struct dirent *entry;
    while (is_deleted && (entry = readdir(directory)) != NULL) {
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;

        int length = snprintf(child, MTP_PATH_LENGTH, "%s/%s", path, entry->d_name);
        struct stat info;
        is_deleted = length > 0 && length < MTP_PATH_LENGTH && stat(child, &info) == 0 && delete_tree(child, S_ISDIR(info.st_mode));
    }

    closedir(directory);
    free(child);
    return is_deleted && remove_folder(path);
}

/**
 * @brief Moves an object in the table, after a rename or a move: its handle stays the same.
 * @param session Session.
 * @param handle Handle of the object.
 * @param parent Handle of its new folder, 0 for the root.
 * @param name Its new name.
 * @return false when the memory is short; the object then stays as it was.
 */
static bool rekey_object(MtpSession *session, uint32_t handle, uint32_t parent, const char *name) {
    char *copy = strdup(name);
    if (copy == NULL) return false;

    MtpObject *object = &session->objects[handle - 1];
    uint32_t *link = &session->buckets[get_bucket(object->storage_id, object->parent, object->name)];
    while (*link != handle) link = &session->objects[*link - 1].next;
    *link = object->next;

    free(object->name);
    object->name = copy;
    object->parent = parent;
    uint32_t bucket = get_bucket(object->storage_id, parent, copy);
    object->next = session->buckets[bucket];
    session->buckets[bucket] = handle;
    return true;
}

/**
 * @brief Gets the path of an object relative to its storage, for the log.
 * @param session Session.
 * @param details Object.
 * @return The path, starting with "/".
 */
static const char *get_shown_path(const MtpSession *session, const ObjectDetails *details) {
    const MtpStorage *storage = find_storage(session, details->storage_id);
    return storage != NULL ? details->path + strlen(storage->root) : details->path;
}

/**
 * @brief Creates an object announced by the PC: a folder at once, a file on the next SendObject.
 * @param session Session.
 * @param storage_id Storage asked for, 0 to let the device choose.
 * @param parent_parameter Folder asked for, ROOT_FOLDER or 0 for the root.
 * @param name Name of the object.
 * @param format Format of the object.
 * @param size Size of a file, SIZE_UNKNOWN when not given.
 * @param handle Receives the handle of the object.
 * @return RESPONSE_OK, or the error to answer.
 */
static uint16_t create_object(MtpSession *session, uint32_t storage_id, uint32_t parent_parameter, const char *name, uint16_t format, uint64_t size, uint32_t *handle) {
    uint32_t parent = parent_parameter == ROOT_FOLDER ? 0 : parent_parameter;
    if (parent != 0) {
        ObjectDetails folder;
        if (!read_details(session, parent, &folder) || !folder.is_folder) return RESPONSE_INVALID_PARENT_OBJECT;
        storage_id = folder.storage_id;
    }

    if (storage_id == 0 && session->storage_count > 0) storage_id = session->storages[0].id;
    const MtpStorage *storage = find_storage(session, storage_id);
    if (storage == NULL) return RESPONSE_INVALID_STORAGE_ID;
    if (storage->is_read_only) return RESPONSE_STORE_READ_ONLY;
    if (!is_valid_name(name)) return RESPONSE_INVALID_DATASET;

    PackageFormat package_format;
    bool is_package = format != FORMAT_ASSOCIATION && package_get_format(name, &package_format);
    if (storage->is_install && !is_package) return RESPONSE_INVALID_OBJECT_FORMAT_CODE;

    char path[MTP_PATH_LENGTH];
    if (!build_child_path(session, storage_id, parent, name, path)) return RESPONSE_INVALID_DATASET;

    if (format == FORMAT_ASSOCIATION) {
        if (!make_folder(path)) return RESPONSE_GENERAL_ERROR;
        LOG_INFO("MTP: folder %s created", path + strlen(storage->root));
    } else {
        uint64_t total = 0;
        uint64_t free_space = 0;
        if (size != SIZE_UNKNOWN && read_storage_space(session, storage, &total, &free_space) && size > free_space) return RESPONSE_STORE_FULL;
    }

    *handle = add_object(session, storage_id, parent, name);
    if (*handle == 0) return RESPONSE_GENERAL_ERROR;

    // The PC looks at the file it announced before sending it: it shows in the list until it fails
    if (storage->is_install) add_install_entry(session, *handle, size == SIZE_UNKNOWN ? 0 : size);

    session->has_pending_object = format != FORMAT_ASSOCIATION;
    session->pending_handle = *handle;
    session->pending_size = size;
    return RESPONSE_OK;
}

/**
 * @brief Answers SendObjectInfo: the PC describes a file or folder it is about to send.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_send_object_info(MtpSession *session) {
    uint32_t storage_id = session->command.parameters[0];
    uint32_t parent = session->command.parameters[1];
    session->has_pending_object = false;

    ByteBuffer dataset;
    bool is_valid = false;
    bool is_read = receive_dataset(session, &dataset, &is_valid);
    if (!is_read) {
        byte_buffer_free(&dataset);
        return false;
    }

    char name[NAME_LENGTH];
    size_t offset = OBJECT_INFO_NAME_OFFSET;
    is_valid = is_valid && dataset.size > OBJECT_INFO_NAME_OFFSET && read_string(dataset.data, dataset.size, &offset, name);
    uint16_t format = is_valid ? (uint16_t)(dataset.data[OBJECT_INFO_FORMAT_OFFSET] | (dataset.data[OBJECT_INFO_FORMAT_OFFSET + 1] << 8)) : 0;
    uint32_t size = is_valid ? byte_read_u32(dataset.data + OBJECT_INFO_SIZE_OFFSET) : 0;
    byte_buffer_free(&dataset);
    if (!is_valid) return send_response(session, RESPONSE_INVALID_DATASET);

    // Past 4 GB the size does not fit: it is only known once the file is in
    uint32_t handle = 0;
    uint64_t announced = size == SIZE_PAST_4_GB ? SIZE_UNKNOWN : size;
    uint16_t response = create_object(session, storage_id, parent, name, format, announced, &handle);
    if (response != RESPONSE_OK) return send_response(session, response);

    const MtpObject *object = get_object(session, handle);
    uint32_t parameters[] = { object->storage_id, parent, handle };
    return send_response_with(session, RESPONSE_OK, parameters, 3);
}

/**
 * @brief Answers SendObjectPropList: the PC describes a file or folder with its properties, the size on 64 bits.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_send_object_prop_list(MtpSession *session) {
    const uint32_t *parameters = session->command.parameters;
    uint32_t storage_id = parameters[0];
    uint32_t parent = parameters[1];
    uint16_t format = (uint16_t)parameters[2];
    uint64_t size = ((uint64_t)parameters[3] << 32) | parameters[4];
    session->has_pending_object = false;

    ByteBuffer dataset;
    bool is_valid = false;
    if (!receive_dataset(session, &dataset, &is_valid)) {
        byte_buffer_free(&dataset);
        return false;
    }

    // Only the name and the size matter: the other properties follow the file
    char name[NAME_LENGTH] = "";
    uint64_t listed_size = 0;
    size_t offset = 4;
    uint32_t count = is_valid && dataset.size >= 4 ? byte_read_u32(dataset.data) : 0;
    for (uint32_t index = 0; index < count && is_valid; index++) {
        if (offset + 8 > dataset.size) {
            is_valid = false;
            break;
        }

        uint16_t code = (uint16_t)(dataset.data[offset + 4] | (dataset.data[offset + 5] << 8));
        uint16_t type = (uint16_t)(dataset.data[offset + 6] | (dataset.data[offset + 7] << 8));
        offset += 8;
        if (code == PROPERTY_OBJECT_SIZE && type == TYPE_UINT64 && offset + 8 <= dataset.size) listed_size = byte_read_u64(dataset.data + offset);
        if (code == PROPERTY_OBJECT_FILE_NAME && type == TYPE_STRING) is_valid = read_string(dataset.data, dataset.size, &offset, name);
        else is_valid = skip_value(dataset.data, dataset.size, &offset, type);
    }

    byte_buffer_free(&dataset);
    if (!is_valid) return send_response(session, RESPONSE_INVALID_DATASET);

    // Windows gives the size in the list and leaves the parameters at 0
    if (size == 0) size = listed_size;

    uint32_t handle = 0;
    uint16_t response = create_object(session, storage_id, parent, name, format, size, &handle);
    if (response != RESPONSE_OK) return send_response(session, response);

    const MtpObject *object = get_object(session, handle);
    uint32_t answer[] = { object->storage_id, parent, handle, 0 };
    return send_response_with(session, RESPONSE_OK, answer, 4);
}

/**
 * @brief Blocks of a file received, filled from the data phase and written by the writer.
 */
typedef struct {
    MtpSession *session;
    FileWriter *writer;
    uint8_t *block;
    size_t used;
} WriterFeed;

/**
 * @brief Copies bytes of the data phase into the blocks of the writer.
 * @param context WriterFeed.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false once a write failed.
 */
static bool feed_writer(void *context, const uint8_t *data, size_t size) {
    WriterFeed *feed = context;
    add_received(feed->session, size);
    add_activity_progress(feed->session, size);

    while (size > 0) {
        if (feed->block == NULL) {
            if (file_writer_is_failed(feed->writer)) return false;

            feed->block = file_writer_acquire(feed->writer);
            feed->used = 0;
        }

        size_t part = size < PLATFORM_USB_BUFFER_SIZE - feed->used ? size : PLATFORM_USB_BUFFER_SIZE - feed->used;
        memcpy(feed->block + feed->used, data, part);
        feed->used += part;
        data += part;
        size -= part;
        if (feed->used < PLATFORM_USB_BUFFER_SIZE) continue;

        file_writer_commit(feed->writer, feed->used);
        feed->block = NULL;
    }

    return !file_writer_is_failed(feed->writer);
}

/**
 * @brief Logs a file received.
 * @param path Path shown.
 * @param state What happened.
 * @param bytes Bytes received.
 * @param start Start of the transfer, in SDL ticks.
 * @param write_seconds Time spent writing to the microSD.
 */
static void log_received(const char *path, const char *state, uint64_t bytes, Uint64 start, double write_seconds) {
    double seconds = (double)(SDL_GetTicks64() - start) / 1000.0;
    double megabytes = (double)bytes / BYTES_PER_MEGABYTE;
    double speed = seconds > 0.0 ? megabytes / seconds : 0.0;
    LOG_INFO("MTP: %s %s, %.1f MB in %.1f s, %.2f MB/s, %.1f s writing to the microSD", path, state, megabytes, seconds, speed, write_seconds);
}

/**
 * @brief Gives one block to the installation, from the thread of the writer.
 * @param context Installer.
 * @param data Bytes of the block.
 * @param size Number of bytes.
 * @return false when the installation refused it.
 */
static bool feed_installer(void *context, const uint8_t *data, size_t size) {
    return installer_feed(context, data, size);
}

/**
 * @brief Installs a file sent to the install storage as its bytes come: nothing is written on the microSD.
 * @param session Session.
 * @param handle Handle of the file, announced just before.
 * @return false when the USB port failed.
 */
static bool receive_install(MtpSession *session, uint32_t handle) {
    const MtpObject *object = get_object(session, handle);
    char name[NAME_LENGTH];
    snprintf(name, sizeof(name), "%s", object->name);

    PackageFormat format = PACKAGE_FORMAT_NSP;
    package_get_format(name, &format);
    InstallStorage storage = find_storage(session, object->storage_id)->install_storage;
    Installer *installer = installer_begin(format, storage);
    begin_activity(session, MTP_ACTIVITY_INSTALL, name, "", session->pending_size == SIZE_UNKNOWN ? 0 : session->pending_size, storage);
    FileWriter *writer = installer != NULL ? file_writer_start_sink(feed_installer, installer, PLATFORM_USB_BUFFER_SIZE) : NULL;

    Uint64 start = SDL_GetTicks64();
    bool is_consumed = false;
    uint64_t received = 0;
    WriterFeed feed = { session, writer, NULL, 0 };
    bool is_read = receive_data(session, session->pending_size, writer != NULL ? feed_writer : consume_nothing, &feed, &is_consumed, &received);
    if (feed.block != NULL) file_writer_commit(writer, feed.used);
    bool is_cancelled = !is_read && answer_cancel(session, writer);

    // Once every byte is in, the contents are checked and the title recorded
    double install_seconds = 0.0;
    bool is_fed = writer != NULL && file_writer_finish(writer, &install_seconds) && is_consumed;
    bool is_complete = session->pending_size == SIZE_UNKNOWN || received == session->pending_size;
    bool is_installed = is_read && is_fed && is_complete && installer_finish(installer);

    double seconds = (double)(SDL_GetTicks64() - start) / 1000.0;
    double megabytes = (double)received / BYTES_PER_MEGABYTE;
    const char *state = is_installed ? "installed" : is_cancelled ? "not installed, cancelled by the PC" : "not installed";
    double speed = seconds > 0.0 ? megabytes / seconds : 0.0;
    LOG_INFO("MTP: %s %s, %.1f MB in %.1f s, %.2f MB/s, %.1f s installing", name, state, megabytes, seconds, speed, install_seconds);
    if (!is_installed) LOG_ERROR("MTP: installation of %s failed, reason %d", name, installer != NULL ? (int)installer_get_error(installer) : -1);
    end_activity(session, is_installed, installer);
    installer_free(installer);

    if (!is_installed) remove_install_entry(session, handle);
    if (is_installed) add_install_entry(session, handle, received);
    if (!is_read) return false;

    return send_response(session, is_installed ? RESPONSE_OK : RESPONSE_GENERAL_ERROR);
}

/**
 * @brief Answers SendObject: the content of the file announced just before, written to the microSD.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_send_object(MtpSession *session) {
    ObjectDetails details = { 0 };
    bool has_object = session->has_pending_object && build_object_path(session, session->pending_handle, details.path);
    session->has_pending_object = false;

    // The data comes anyway: it is read, so that the next command is understood
    bool is_consumed = false;
    uint64_t received = 0;
    if (!has_object) {
        if (!receive_data(session, SIZE_UNKNOWN, consume_nothing, NULL, &is_consumed, &received)) return false;
        return send_response(session, RESPONSE_NO_VALID_OBJECT_INFO);
    }

    const MtpObject *object = get_object(session, session->pending_handle);
    if (is_install_storage(session, object->storage_id)) return receive_install(session, session->pending_handle);

    details.storage_id = object->storage_id;
    const char *shown_path = get_shown_path(session, &details);

    // A new file starts plain, even in place of a concatenation file, which emptying would keep as a folder
    remove(details.path);
    FILE *file = fopen(details.path, "wb");
    FileWriter *writer = file != NULL ? file_writer_start_file(file, details.path, platform_get_file_part_size(), 0, PLATFORM_USB_BUFFER_SIZE) : NULL;
    if (writer == NULL && file != NULL) fclose(file);

    Uint64 start = SDL_GetTicks64();
    char folder[MTP_FOLDER_LENGTH];
    format_shown_folder(session, &details, folder);
    uint64_t announced = session->pending_size == SIZE_UNKNOWN ? 0 : session->pending_size;
    begin_activity(session, MTP_ACTIVITY_RECEIVED, object->name, folder, announced, INSTALL_STORAGE_SD_CARD);
    WriterFeed feed = { session, writer, NULL, 0 };
    bool is_read = receive_data(session, session->pending_size, writer != NULL ? feed_writer : consume_nothing, &feed, &is_consumed, &received);
    if (feed.block != NULL) file_writer_commit(writer, feed.used);
    bool is_cancelled = !is_read && answer_cancel(session, writer);

    double write_seconds = 0.0;
    bool is_written = writer != NULL && file_writer_finish(writer, &write_seconds) && is_consumed;
    bool is_complete = session->pending_size == SIZE_UNKNOWN || received == session->pending_size;
    bool is_done = is_read && is_written && is_complete;
    if (!is_done) remove(details.path);
    end_activity(session, is_done, NULL);

    const char *state = "received";
    if (!is_read) state = is_cancelled ? "not received, cancelled by the PC" : "not received, the PC is gone";
    else if (!is_written) state = "not received, the microSD refused it";
    else if (!is_complete) state = "not received, the size differs from the one announced";
    if (is_read && !is_complete) LOG_WARN("MTP: %llu bytes announced", (unsigned long long)session->pending_size);
    log_received(shown_path, state, received, start, write_seconds);
    if (!is_read) return false;

    if (!is_written) return send_response(session, writer == NULL ? RESPONSE_ACCESS_DENIED : RESPONSE_STORE_FULL);
    return send_response(session, is_complete ? RESPONSE_OK : RESPONSE_INCOMPLETE_TRANSFER);
}

/**
 * @brief Answers DeleteObject: a file, or a folder with all it holds.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_delete_object(MtpSession *session) {
    ObjectDetails details;
    if (!read_details(session, session->command.parameters[0], &details)) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);

    const MtpStorage *storage = find_storage(session, details.storage_id);
    if (storage->is_read_only) return send_response(session, RESPONSE_STORE_READ_ONLY);

    // A file of the install list only leaves the list: the title stays installed
    if (storage->is_install) {
        remove_install_entry(session, details.handle);
        return send_response(session, RESPONSE_OK);
    }

    if (!delete_tree(details.path, details.is_folder)) {
        LOG_ERROR("MTP: %s cannot be deleted", get_shown_path(session, &details));
        return send_response(session, RESPONSE_GENERAL_ERROR);
    }

    LOG_INFO("MTP: %s deleted", get_shown_path(session, &details));
    return send_response(session, RESPONSE_OK);
}

/**
 * @brief Renames or moves an object on the microSD and in the table.
 * @param session Session.
 * @param details Object.
 * @param parent Handle of its new folder, 0 for the root.
 * @param name Its new name.
 * @return RESPONSE_OK, or the error to answer.
 */
static uint16_t relocate_object(MtpSession *session, const ObjectDetails *details, uint32_t parent, const char *name) {
    if (!is_valid_name(name)) return RESPONSE_INVALID_DATASET;

    char path[MTP_PATH_LENGTH];
    struct stat info;
    if (!build_child_path(session, details->storage_id, parent, name, path)) return RESPONSE_INVALID_DATASET;
    if (stat(path, &info) == 0 || rename(details->path, path) != 0) return RESPONSE_GENERAL_ERROR;

    const MtpStorage *storage = find_storage(session, details->storage_id);
    LOG_INFO("MTP: %s moved to %s", get_shown_path(session, details), path + strlen(storage->root));
    return rekey_object(session, details->handle, parent, name) ? RESPONSE_OK : RESPONSE_GENERAL_ERROR;
}

/**
 * @brief Tells whether a folder is an object or lies inside it, which a move into it would loop.
 * @param session Session.
 * @param folder Handle of the folder, 0 for the root.
 * @param handle Handle of the object.
 * @return true when the folder is the object or one of its subfolders.
 */
static bool is_inside_object(const MtpSession *session, uint32_t folder, uint32_t handle) {
    for (uint32_t current = folder; current != 0; current = session->objects[current - 1].parent) {
        if (current == handle) return true;
    }

    return false;
}

/**
 * @brief Answers MoveObject: an object goes to another folder of the same storage.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_move_object(MtpSession *session) {
    const uint32_t *parameters = session->command.parameters;
    ObjectDetails details;
    if (!read_details(session, parameters[0], &details)) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);

    const MtpStorage *storage = find_storage(session, details.storage_id);
    if (storage->is_read_only) return send_response(session, RESPONSE_STORE_READ_ONLY);
    if (storage->is_install) return send_response(session, RESPONSE_ACCESS_DENIED);
    if (parameters[1] != details.storage_id) return send_response(session, RESPONSE_OPERATION_NOT_SUPPORTED);

    uint32_t parent = parameters[2] == ROOT_FOLDER ? 0 : parameters[2];
    ObjectDetails folder;
    bool is_folder = parent == 0 || (read_details(session, parent, &folder) && folder.is_folder && folder.storage_id == details.storage_id);
    if (!is_folder || is_inside_object(session, parent, details.handle)) return send_response(session, RESPONSE_INVALID_PARENT_OBJECT);

    return send_response(session, relocate_object(session, &details, parent, details.name));
}

/**
 * @brief Answers SetObjectPropValue: only the file name can change, which renames the file.
 * @param session Session.
 * @return false when the USB port failed.
 */
static bool handle_set_object_prop_value(MtpSession *session) {
    uint32_t handle = session->command.parameters[0];
    uint32_t code = session->command.parameters[1];

    ByteBuffer dataset;
    bool is_valid = false;
    if (!receive_dataset(session, &dataset, &is_valid)) {
        byte_buffer_free(&dataset);
        return false;
    }

    char name[NAME_LENGTH];
    size_t offset = 0;
    is_valid = is_valid && read_string(dataset.data, dataset.size, &offset, name);
    byte_buffer_free(&dataset);

    ObjectDetails details;
    if (!read_details(session, handle, &details)) return send_response(session, RESPONSE_INVALID_OBJECT_HANDLE);
    if (find_property(code) == NULL) return send_response(session, RESPONSE_INVALID_OBJECT_PROP_CODE);
    if (code != PROPERTY_OBJECT_FILE_NAME) return send_response(session, RESPONSE_ACCESS_DENIED);
    if (find_storage(session, details.storage_id)->is_read_only) return send_response(session, RESPONSE_STORE_READ_ONLY);
    if (is_install_storage(session, details.storage_id)) return send_response(session, RESPONSE_ACCESS_DENIED);
    if (!is_valid) return send_response(session, RESPONSE_INVALID_DATASET);

    return send_response(session, relocate_object(session, &details, details.parent, name));
}

/**
 * @brief Reads a command container.
 * @param bytes Container.
 * @param size Size of the container.
 * @param command Command to fill; the parameters left out are 0.
 * @return false when it is no command.
 */
static bool parse_command(const uint8_t *bytes, size_t size, Command *command) {
    if (size < CONTAINER_HEADER_SIZE) return false;

    uint32_t length = byte_read_u32(bytes);
    uint16_t type = (uint16_t)(bytes[4] | (bytes[5] << 8));
    if (type != CONTAINER_COMMAND || length < CONTAINER_HEADER_SIZE || length > size) return false;

    *command = (Command){ 0 };
    command->code = (uint16_t)(bytes[6] | (bytes[7] << 8));
    command->transaction = byte_read_u32(bytes + 8);
    uint32_t count = (length - CONTAINER_HEADER_SIZE) / 4;
    for (uint32_t index = 0; index < count && index < MAX_PARAMETERS; index++)
        command->parameters[index] = byte_read_u32(bytes + CONTAINER_HEADER_SIZE + index * 4);
    return true;
}

MtpSession *mtp_session_create(const MtpStorage *storages, int storage_count) {
    MtpSession *session = calloc(1, sizeof(MtpSession));
    if (session == NULL) return NULL;

    session->storage_count = storage_count < MTP_MAX_STORAGES ? storage_count : MTP_MAX_STORAGES;
    memcpy(session->storages, storages, (size_t)session->storage_count * sizeof(MtpStorage));
    session->object_capacity = FIRST_OBJECT_CAPACITY;
    session->objects = malloc(FIRST_OBJECT_CAPACITY * sizeof(MtpObject));
    session->buckets = calloc(BUCKET_COUNT, sizeof(uint32_t));
    session->buffer = platform_usb_alloc();
    session->mutex = SDL_CreateMutex();

    if (session->objects == NULL || session->buckets == NULL || session->buffer == NULL || session->mutex == NULL) {
        mtp_session_destroy(session);
        return NULL;
    }

    return session;
}

void mtp_session_destroy(MtpSession *session) {
    if (session == NULL) return;

    if (session->objects != NULL && session->buckets != NULL) clear_objects(session);
    free(session->album_files);
    free(session->album_games);
    free(session->objects);
    free(session->buckets);
    platform_usb_free(session->buffer);
    if (session->mutex != NULL) SDL_DestroyMutex(session->mutex);
    free(session);
}

void mtp_session_reset(MtpSession *session) {
    clear_objects(session);
    session->has_pending_object = false;
    set_open(session, false);
}

void mtp_session_cancel(MtpSession *session) {
    SDL_AtomicSet(&session->is_cancelled, 1);
}

/**
 * @brief Runs a command of the PC.
 * @param session Session, whose command is read.
 * @return false when the USB port failed.
 */
static bool run_command(MtpSession *session) {
    uint16_t code = session->command.code;
    if (!session->is_open && code != OPERATION_GET_DEVICE_INFO && code != OPERATION_OPEN_SESSION)
        return send_response(session, RESPONSE_SESSION_NOT_OPEN);

    switch (code) {
    case OPERATION_GET_DEVICE_INFO: return handle_get_device_info(session);
    case OPERATION_OPEN_SESSION: return handle_open_session(session);
    case OPERATION_CLOSE_SESSION: return handle_close_session(session);
    case OPERATION_GET_STORAGE_IDS: return handle_get_storage_ids(session);
    case OPERATION_GET_STORAGE_INFO: return handle_get_storage_info(session);
    case OPERATION_GET_NUM_OBJECTS: return handle_get_num_objects(session);
    case OPERATION_GET_OBJECT_HANDLES: return handle_get_object_handles(session);
    case OPERATION_GET_OBJECT_INFO: return handle_get_object_info(session);
    case OPERATION_GET_OBJECT: return handle_get_object(session);
    case OPERATION_GET_DEVICE_PROP_DESC: return handle_get_device_prop_desc(session);
    case OPERATION_GET_DEVICE_PROP_VALUE: return handle_get_device_prop_value(session);
    case OPERATION_GET_PARTIAL_OBJECT: return handle_get_partial_object(session, false);
    case OPERATION_GET_PARTIAL_OBJECT_64: return handle_get_partial_object(session, true);
    case OPERATION_GET_OBJECT_PROPS_SUPPORTED: return handle_get_object_props_supported(session);
    case OPERATION_GET_OBJECT_PROP_DESC: return handle_get_object_prop_desc(session);
    case OPERATION_GET_OBJECT_PROP_VALUE: return handle_get_object_prop_value(session);
    case OPERATION_GET_OBJECT_PROP_LIST: return handle_get_object_prop_list(session);
    case OPERATION_GET_OBJECT_REFERENCES: return handle_get_object_references(session);
    case OPERATION_SEND_OBJECT_INFO: return handle_send_object_info(session);
    case OPERATION_SEND_OBJECT_PROP_LIST: return handle_send_object_prop_list(session);
    case OPERATION_SEND_OBJECT: return handle_send_object(session);
    case OPERATION_DELETE_OBJECT: return handle_delete_object(session);
    case OPERATION_MOVE_OBJECT: return handle_move_object(session);
    case OPERATION_SET_OBJECT_PROP_VALUE: return handle_set_object_prop_value(session);
    default: return send_response(session, RESPONSE_OPERATION_NOT_SUPPORTED);
    }
}

bool mtp_session_handle_command(MtpSession *session, const uint8_t *command, size_t size) {
    // A data container left by a command already refused is dropped
    if (!parse_command(command, size, &session->command)) return true;

    bool is_answered = run_command(session);
    bool is_cancelled = session->is_cancel_answered || platform_usb_is_cancelled();
    session->is_cancel_answered = false;
    if (is_answered || !is_cancelled) return is_answered;

    // The PC cancelled the transfer: it expects no response, only the device ready again
    LOG_INFO("MTP: transfer cancelled by the PC");
    platform_usb_end_cancel();
    return true;
}

void mtp_session_get_status(MtpSession *session, MtpStatus *status) {
    SDL_LockMutex(session->mutex);
    *status = session->status;
    SDL_UnlockMutex(session->mutex);
}
