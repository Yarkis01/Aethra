#include "platform/install.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "shared/logger.h"

// Commands of the application manager of ns that libnx does not wrap
#define NS_COMMAND_PUSH_APPLICATION_RECORD 16
#define NS_COMMAND_LIST_APPLICATION_RECORD_CONTENT_META 17
#define NS_COMMAND_DELETE_APPLICATION_RECORD 27
#define NS_COMMAND_INVALIDATE_APPLICATION_CONTROL_CACHE 404

/** Command of es that imports a ticket and its certificate. */
#define ES_COMMAND_IMPORT_TICKET 1

/** Event recorded with the application: it has just been installed. */
#define APPLICATION_RECORD_INSTALLED 3

/** Most records and contents read for one application, far above what titles have. */
#define MAX_RECORDS 64
#define MAX_CONTENT_INFOS 64

#define META_EXTENSION ".cnmt"
#define MAX_DIRECTORY_ENTRIES 16

/**
 * @brief Content storage of an application, as ns records it.
 */
typedef struct {
    NcmContentMetaKey key;
    uint8_t storage_id;
    uint8_t padding[7];
} ContentStorageRecord;

struct PlatformInstall {
    NcmStorageId storage_id;
    NcmContentStorage storage;
    NcmContentMetaDatabase database;
    bool has_placeholder;
    NcmPlaceHolderId placeholder;
    NcmContentId content_id;
};

/** Storages that may hold an earlier version of a title. */
static const NcmStorageId USER_STORAGES[] = { NcmStorageId_SdCard, NcmStorageId_BuiltInUser };

/**
 * @brief Copies a content id.
 * @param content_id 16 bytes.
 * @return The content id.
 */
static NcmContentId make_content_id(const uint8_t *content_id) {
    NcmContentId id;
    memcpy(id.c, content_id, sizeof(id.c));
    return id;
}

PlatformInstall *platform_install_open(InstallStorage storage) {
    PlatformInstall *install = calloc(1, sizeof(PlatformInstall));
    if (install == NULL) return NULL;

    install->storage_id = storage == INSTALL_STORAGE_NAND ? NcmStorageId_BuiltInUser : NcmStorageId_SdCard;
    Result result = ncmInitialize();
    if (R_FAILED(result)) {
        LOG_ERROR("Install: ncm unavailable (0x%X)", result);
        free(install);
        return NULL;
    }

    result = nsInitialize();
    if (R_SUCCEEDED(result)) result = ncmOpenContentStorage(&install->storage, install->storage_id);
    if (R_SUCCEEDED(result)) {
        result = ncmOpenContentMetaDatabase(&install->database, install->storage_id);
        if (R_FAILED(result)) ncmContentStorageClose(&install->storage);
    }

    if (R_FAILED(result)) {
        LOG_ERROR("Install: cannot open the storage of the titles (0x%X)", result);
        nsExit();
        ncmExit();
        free(install);
        return NULL;
    }

    return install;
}

void platform_install_close(PlatformInstall *install) {
    if (install == NULL) return;

    platform_install_content_abort(install);
    ncmContentMetaDatabaseClose(&install->database);
    ncmContentStorageClose(&install->storage);
    nsExit();
    ncmExit();
    free(install);
}

bool platform_install_content_create(PlatformInstall *install, const uint8_t *content_id, uint64_t size) {
    platform_install_content_abort(install);
    install->content_id = make_content_id(content_id);

    Result result = ncmContentStorageGeneratePlaceHolderId(&install->storage, &install->placeholder);
    if (R_SUCCEEDED(result)) result = ncmContentStorageCreatePlaceHolder(&install->storage, &install->content_id, &install->placeholder, (s64)size);
    if (R_FAILED(result)) {
        LOG_ERROR("Install: cannot make room for a content of %lu bytes (0x%X)", (unsigned long)size, result);
        return false;
    }

    install->has_placeholder = true;
    return true;
}

bool platform_install_content_write(PlatformInstall *install, uint64_t offset, const void *data, size_t size) {
    Result result = ncmContentStorageWritePlaceHolder(&install->storage, &install->placeholder, offset, data, size);
    if (R_FAILED(result)) LOG_ERROR("Install: cannot write a content (0x%X)", result);
    return R_SUCCEEDED(result);
}

bool platform_install_content_register(PlatformInstall *install) {
    // The same content may already be there from an earlier install
    bool is_present = false;
    if (R_SUCCEEDED(ncmContentStorageHas(&install->storage, &is_present, &install->content_id)) && is_present) {
        ncmContentStorageDelete(&install->storage, &install->content_id);
    }

    Result result = ncmContentStorageRegister(&install->storage, &install->content_id, &install->placeholder);
    if (R_FAILED(result)) {
        LOG_ERROR("Install: cannot register a content (0x%X)", result);
        platform_install_content_abort(install);
        return false;
    }

    install->has_placeholder = false;
    return true;
}

void platform_install_content_abort(PlatformInstall *install) {
    if (!install->has_placeholder) return;

    ncmContentStorageDeletePlaceHolder(&install->storage, &install->placeholder);
    install->has_placeholder = false;
}

void platform_install_content_delete(PlatformInstall *install, const uint8_t *content_id) {
    NcmContentId id = make_content_id(content_id);
    ncmContentStorageDelete(&install->storage, &id);
}

/**
 * @brief Opens the file system inside a registered content, which the system decrypts. Only for the meta NCA:
 * its key does not depend on a ticket.
 * @param install Installation.
 * @param content_id Content id.
 * @param type Kind of file system.
 * @param file_system Receives the file system.
 * @return false when it cannot be opened.
 */
static bool open_content_file_system(PlatformInstall *install, const uint8_t *content_id, FsFileSystemType type, FsFileSystem *file_system) {
    NcmContentId id = make_content_id(content_id);
    char path[FS_MAX_PATH];
    Result result = ncmContentStorageGetPath(&install->storage, path, sizeof(path), &id);
    if (R_SUCCEEDED(result)) result = fsOpenFileSystemWithId(file_system, 0, type, path, FsContentAttributes_All);
    if (R_FAILED(result)) LOG_ERROR("Install: cannot open a content (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Reads a whole file of a file system.
 * @param file_system File system.
 * @param path Path of the file.
 * @param data Receives the bytes, to release with free().
 * @param size Receives the size.
 * @return false when it cannot be read.
 */
static bool read_whole_file(FsFileSystem *file_system, const char *path, uint8_t **data, size_t *size) {
    FsFile file;
    if (R_FAILED(fsFsOpenFile(file_system, path, FsOpenMode_Read, &file))) return false;

    s64 file_size = 0;
    u64 read_size = 0;
    uint8_t *bytes = NULL;
    bool is_read = R_SUCCEEDED(fsFileGetSize(&file, &file_size)) && file_size > 0 && (bytes = malloc((size_t)file_size)) != NULL;
    is_read = is_read && R_SUCCEEDED(fsFileRead(&file, 0, bytes, (u64)file_size, FsReadOption_None, &read_size));
    is_read = is_read && read_size == (u64)file_size;
    fsFileClose(&file);

    if (!is_read) {
        free(bytes);
        return false;
    }

    *data = bytes;
    *size = (size_t)file_size;
    return true;
}

/**
 * @brief Finds the .cnmt file at the root of a meta NCA.
 * @param file_system File system of the meta NCA.
 * @param path Buffer of FS_MAX_PATH bytes receiving the path of the file.
 * @return false when there is none.
 */
static bool find_meta_file(FsFileSystem *file_system, char *path) {
    FsDir directory;
    if (R_FAILED(fsFsOpenDirectory(file_system, "/", FsDirOpenMode_ReadFiles, &directory))) return false;

    FsDirectoryEntry entries[MAX_DIRECTORY_ENTRIES];
    s64 count = 0;
    bool is_found = false;
    if (R_SUCCEEDED(fsDirRead(&directory, &count, MAX_DIRECTORY_ENTRIES, entries))) {
        for (s64 index = 0; index < count && !is_found; index++) {
            const char *extension = strrchr(entries[index].name, '.');
            if (extension == NULL || strcmp(extension, META_EXTENSION) != 0) continue;

            // The precision tells the compiler the name fits after the slash
            snprintf(path, FS_MAX_PATH, "/%.*s", FS_MAX_PATH - 2, entries[index].name);
            is_found = true;
        }
    }

    fsDirClose(&directory);
    return is_found;
}

bool platform_install_read_meta(PlatformInstall *install, const uint8_t *content_id, uint8_t **data, size_t *size) {
    FsFileSystem file_system;
    if (!open_content_file_system(install, content_id, FsFileSystemType_ContentMeta, &file_system)) return false;

    char path[FS_MAX_PATH];
    bool is_read = find_meta_file(&file_system, path) && read_whole_file(&file_system, path, data, size);
    fsFsClose(&file_system);
    if (!is_read) LOG_ERROR("Install: cannot read the content metadata");
    return is_read;
}

bool platform_install_read_name(uint64_t application_id, char *name, char *version) {
    // The control data of a recorded game comes from ns, which decrypts it with the ticket already imported.
    // ns is opened here as well: the album asks for names outside of an installation
    NsApplicationControlData *data = malloc(sizeof(NsApplicationControlData));
    if (data == NULL) return false;

    if (R_FAILED(nsInitialize())) {
        free(data);
        return false;
    }

    u64 size = 0;
    Result result = nsGetApplicationControlData(NsApplicationControlSource_Storage, application_id, data, sizeof(*data), &size);
    nsExit();
    bool is_read = R_SUCCEEDED(result) && size >= sizeof(NacpStruct);
    if (!is_read) LOG_WARN("Install: cannot read the name of %016lX (0x%X)", application_id, result);

    NacpLanguageEntry *entry = NULL;
    bool is_found = is_read && R_SUCCEEDED(nacpGetLanguageEntry(&data->nacp, &entry)) && entry != NULL && entry->name[0] != '\0';
    if (is_found) snprintf(name, PLATFORM_TITLE_NAME_LENGTH, "%.*s", (int)sizeof(entry->name) - 1, entry->name);

    // Otherwise the first language that has a name, as each game fills only some of them
    for (int index = 0; is_read && !is_found && index < 16; index++) {
        if (data->nacp.lang[index].name[0] == '\0') continue;

        snprintf(name, PLATFORM_TITLE_NAME_LENGTH, "%.*s", (int)sizeof(data->nacp.lang[index].name) - 1, data->nacp.lang[index].name);
        is_found = true;
    }

    int version_length = (int)sizeof(data->nacp.display_version) < PLATFORM_TITLE_VERSION_LENGTH - 1
        ? (int)sizeof(data->nacp.display_version)
        : PLATFORM_TITLE_VERSION_LENGTH - 1;
    if (is_read) snprintf(version, PLATFORM_TITLE_VERSION_LENGTH, "%.*s", version_length, data->nacp.display_version);

    free(data);
    return is_found;
}

bool platform_install_import_ticket(const void *ticket, size_t ticket_size, const void *certificate, size_t certificate_size) {
    Service es;
    Result result = smGetService(&es, "es");
    if (R_FAILED(result)) {
        LOG_ERROR("Install: es unavailable (0x%X)", result);
        return false;
    }

    result = serviceDispatch(&es, ES_COMMAND_IMPORT_TICKET,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In, SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { ticket, ticket_size }, { certificate, certificate_size } },
    );
    serviceClose(&es);

    if (R_FAILED(result)) LOG_ERROR("Install: the ticket was refused (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Tells whether a content is part of a record being installed.
 * @param title Title being installed.
 * @param content_id Content id.
 * @return true when the new record lists it.
 */
static bool is_in_new_record(const PlatformInstallTitle *title, const NcmContentId *content_id) {
    // The record is a header, the extended header, then entries of 0x18 bytes starting with their content id
    const uint8_t *record = title->record;
    uint16_t extended_size = (uint16_t)(record[0] | record[1] << 8);
    uint16_t count = (uint16_t)(record[2] | record[3] << 8);
    const uint8_t *entry = record + 8 + extended_size;
    for (uint16_t index = 0; index < count; index++, entry += sizeof(NcmContentInfo)) {
        if (memcmp(entry, content_id->c, sizeof(content_id->c)) == 0) return true;
    }

    return false;
}

/**
 * @brief Removes the versions of a title already in one storage, before the new one is recorded: their contents,
 * then their metadata. The contents just written for the new version stay.
 * @param storage_id Storage to clean.
 * @param install_storage_id Storage the new version goes to.
 * @param title Title being installed.
 */
static void remove_other_versions(NcmStorageId storage_id, NcmStorageId install_storage_id, const PlatformInstallTitle *title) {
    NcmContentMetaDatabase database;
    NcmContentStorage storage;
    if (R_FAILED(ncmOpenContentMetaDatabase(&database, storage_id))) return;
    if (R_FAILED(ncmOpenContentStorage(&storage, storage_id))) {
        ncmContentMetaDatabaseClose(&database);
        return;
    }

    NcmContentMetaKey keys[MAX_RECORDS];
    s32 total = 0;
    s32 count = 0;
    Result result = ncmContentMetaDatabaseList(
        &database, &total, &count, keys, MAX_RECORDS, (NcmContentMetaType)title->type, 0, title->title_id, title->title_id,
        NcmContentInstallType_Full
    );
    for (s32 index = 0; R_SUCCEEDED(result) && index < count; index++) {
        NcmContentInfo infos[MAX_CONTENT_INFOS];
        s32 info_count = 0;
        if (R_SUCCEEDED(ncmContentMetaDatabaseListContentInfo(&database, &info_count, infos, MAX_CONTENT_INFOS, &keys[index], 0))) {
            for (s32 info = 0; info < info_count; info++) {
                bool is_kept = storage_id == install_storage_id && is_in_new_record(title, &infos[info].content_id);
                if (!is_kept) ncmContentStorageDelete(&storage, &infos[info].content_id);
            }
        }

        ncmContentMetaDatabaseRemove(&database, &keys[index]);
        LOG_INFO("Install: version %u of %016lX removed", keys[index].version, keys[index].id);
    }

    ncmContentMetaDatabaseCommit(&database);
    ncmContentStorageClose(&storage);
    ncmContentMetaDatabaseClose(&database);
}

/**
 * @brief Records the contents of an application with ns, replacing the other versions of the title just installed.
 * @param install Installation.
 * @param title Title just installed.
 * @param key Key of the title.
 * @return false when ns refused the records.
 */
static bool push_application_records(PlatformInstall *install, const PlatformInstallTitle *title, const NcmContentMetaKey *key) {
    Service manager;
    Result result = nsGetApplicationManagerInterface(&manager);
    if (R_FAILED(result)) {
        LOG_ERROR("Install: cannot open the application manager (0x%X)", result);
        return false;
    }

    ContentStorageRecord *records = calloc(MAX_RECORDS, sizeof(ContentStorageRecord));
    if (records == NULL) {
        serviceClose(&manager);
        return false;
    }

    // The records of the application stay, but for the other versions of this title
    const struct {
        u64 offset;
        u64 application_id;
    } list_input = { 0, title->application_id };
    s32 existing_count = 0;
    if (R_FAILED(serviceDispatchInOut(&manager, NS_COMMAND_LIST_APPLICATION_RECORD_CONTENT_META, list_input, existing_count,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_Out },
        .buffers = { { records, sizeof(ContentStorageRecord) * (MAX_RECORDS - 1) } },
    ))) {
        existing_count = 0;
    }

    int count = 0;
    for (s32 index = 0; index < existing_count && index < MAX_RECORDS - 1; index++) {
        bool is_same_title = records[index].key.id == title->title_id && records[index].key.type == title->type;
        if (!is_same_title) records[count++] = records[index];
    }

    records[count++] = (ContentStorageRecord){ .key = *key, .storage_id = install->storage_id };
    if (existing_count > 0) serviceDispatchIn(&manager, NS_COMMAND_DELETE_APPLICATION_RECORD, title->application_id);

    const struct {
        u8 last_modified_event;
        u8 padding[7];
        u64 application_id;
    } push_input = { APPLICATION_RECORD_INSTALLED, { 0 }, title->application_id };
    result = serviceDispatchIn(&manager, NS_COMMAND_PUSH_APPLICATION_RECORD, push_input,
        .buffer_attrs = { SfBufferAttr_HipcMapAlias | SfBufferAttr_In },
        .buffers = { { records, sizeof(ContentStorageRecord) * (size_t)count } },
    );
    if (R_SUCCEEDED(result)) serviceDispatchIn(&manager, NS_COMMAND_INVALIDATE_APPLICATION_CONTROL_CACHE, title->application_id);

    free(records);
    serviceClose(&manager);
    if (R_FAILED(result)) LOG_ERROR("Install: cannot add the title to the HOME menu (0x%X)", result);
    return R_SUCCEEDED(result);
}

bool platform_install_commit(PlatformInstall *install, const PlatformInstallTitle *title) {
    for (size_t index = 0; index < sizeof(USER_STORAGES) / sizeof(USER_STORAGES[0]); index++) {
        remove_other_versions(USER_STORAGES[index], install->storage_id, title);
    }

    NcmContentMetaKey key = {
        .id = title->title_id,
        .version = title->version,
        .type = title->type,
        .install_type = NcmContentInstallType_Full,
    };
    Result result = ncmContentMetaDatabaseSet(&install->database, &key, title->record, title->record_size);
    if (R_SUCCEEDED(result)) result = ncmContentMetaDatabaseCommit(&install->database);
    if (R_FAILED(result)) {
        LOG_ERROR("Install: cannot record the content metadata (0x%X)", result);
        return false;
    }

    return push_application_records(install, title, &key);
}
