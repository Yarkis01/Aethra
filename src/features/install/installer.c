#include "features/install/installer.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <SDL.h>

#include "features/install/content_meta.h"
#include "features/install/ncz_reader.h"
#include "shared/logger.h"
#include "shared/sha256.h"

/** Most NCAs, tickets and certificates kept for one package. */
#define MAX_CONTENTS 64
#define MAX_TICKET_FILES 16

/** Largest ticket or certificate accepted; real ones take a few kilobytes. */
#define MAX_TICKET_FILE_SIZE (64 * 1024)

/** Largest record of a title kept by ncm. */
#define RECORD_CAPACITY 0x1000

#define NCA_EXTENSION ".nca"
#define META_NCA_EXTENSION ".cnmt.nca"
#define COMPRESSED_EXTENSION ".ncz"
#define META_COMPRESSED_EXTENSION ".cnmt.ncz"
#define TICKET_EXTENSION ".tik"
#define CERTIFICATE_EXTENSION ".cert"
#define HEX_ID_LENGTH (CONTENT_ID_SIZE * 2)
#define STEM_LENGTH 64

/**
 * @brief What the file being read is.
 */
typedef enum {
    FILE_KIND_SKIPPED,
    FILE_KIND_CONTENT,
    /** NCZ of an NSZ or an XCZ: the NCA is rebuilt from it as it comes. */
    FILE_KIND_COMPRESSED,
    FILE_KIND_TICKET,
    FILE_KIND_CERTIFICATE
} FileKind;

/**
 * @brief NCA written and registered.
 */
typedef struct {
    uint8_t content_id[CONTENT_ID_SIZE];
    uint64_t size;
    uint8_t hash[SHA256_SIZE];
    bool is_meta;
} InstalledContent;

/**
 * @brief Ticket or certificate, kept in memory until the end: they pair by the name they share.
 */
typedef struct {
    char stem[STEM_LENGTH];
    bool is_certificate;
    uint8_t *data;
    size_t size;
} TicketFile;

struct Installer {
    PackageReader reader;
    PlatformInstall *platform;
    InstallError error;
    bool is_finished;

    FileKind kind;
    InstalledContent current;
    Sha256Hasher hasher;
    uint64_t written;
    TicketFile *ticket;
    /** Reader of the NCZ being read, and whether its NCA was created: its size is only known from its sections. */
    NczReader *ncz;
    bool is_content_created;

    InstalledContent contents[MAX_CONTENTS];
    int content_count;
    TicketFile tickets[MAX_TICKET_FILES];
    int ticket_count;
    uint64_t done;
    char name[PLATFORM_TITLE_NAME_LENGTH];
    /** InstallKind of the titles recorded. */
    unsigned int kinds;
    /** Version shown of the update recorded, empty when none. */
    char version[PLATFORM_TITLE_VERSION_LENGTH];
    /** Time spent writing the contents, hashing them and decompressing them, in performance counter ticks, for the log. */
    Uint64 write_ticks;
    Uint64 hash_ticks;
    Uint64 decompress_ticks;
};

/**
 * @brief Records why the installation failed, keeping the first reason.
 * @param installer Installation.
 * @param error Reason.
 * @return false, so that it can be returned at once.
 */
static bool fail(Installer *installer, InstallError error) {
    if (installer->error == INSTALL_ERROR_NONE) installer->error = error;
    return false;
}

/**
 * @brief Tells whether a name ends with an extension, in any case.
 * @param name Name.
 * @param extension Extension.
 * @return true when it does.
 */
static bool has_extension(const char *name, const char *extension) {
    size_t length = strlen(name);
    size_t extension_length = strlen(extension);
    return length >= extension_length && strcasecmp(name + length - extension_length, extension) == 0;
}

/**
 * @brief Reads the content id an NCA is named after: 32 hexadecimal digits.
 * @param name Name of the file.
 * @param content_id Buffer of CONTENT_ID_SIZE bytes.
 * @return false when the name holds no content id.
 */
static bool read_content_id(const char *name, uint8_t *content_id) {
    if (strlen(name) < HEX_ID_LENGTH) return false;

    for (int index = 0; index < CONTENT_ID_SIZE; index++) {
        char digits[3] = { name[index * 2], name[index * 2 + 1], '\0' };
        if (!isxdigit((unsigned char)digits[0]) || !isxdigit((unsigned char)digits[1])) return false;

        content_id[index] = (uint8_t)strtoul(digits, NULL, 16);
    }

    return true;
}

/**
 * @brief Prepares the content an NCA or an NCZ gives, named after its content id.
 * @param installer Installation.
 * @param name Name of the file.
 * @param is_meta true for the meta NCA of a title.
 * @return false when the package holds too many contents or the name holds no content id.
 */
static bool prepare_content(Installer *installer, const char *name, bool is_meta) {
    if (installer->content_count >= MAX_CONTENTS) return fail(installer, INSTALL_ERROR_PACKAGE);

    InstalledContent *content = &installer->current;
    memset(content, 0, sizeof(*content));
    if (!read_content_id(name, content->content_id)) return fail(installer, INSTALL_ERROR_PACKAGE);

    content->is_meta = is_meta;
    sha256_init(&installer->hasher);
    installer->written = 0;
    installer->is_content_created = false;
    return true;
}

/**
 * @brief Creates the content being prepared, once its size is known.
 * @param installer Installation.
 * @param size Size of the NCA.
 * @return false when it cannot be created.
 */
static bool create_content(Installer *installer, uint64_t size) {
    installer->current.size = size;
    if (!platform_install_content_create(installer->platform, installer->current.content_id, size)) return fail(installer, INSTALL_ERROR_WRITE);

    installer->is_content_created = true;
    return true;
}

/**
 * @brief Starts writing an NCA.
 * @param installer Installation.
 * @param name Name of the file.
 * @param size Size of the file.
 * @return false when it cannot be written.
 */
static bool begin_content(Installer *installer, const char *name, uint64_t size) {
    if (!prepare_content(installer, name, has_extension(name, META_NCA_EXTENSION)) || !create_content(installer, size)) return false;

    installer->kind = FILE_KIND_CONTENT;
    return true;
}

/**
 * @brief Writes the next bytes of the content being created, and hashes them.
 * @param installer Installation.
 * @param data Bytes of the NCA.
 * @param size Number of bytes.
 * @return false when the write failed.
 */
static bool write_content(Installer *installer, const uint8_t *data, size_t size) {
    Uint64 start = SDL_GetPerformanceCounter();
    if (!platform_install_content_write(installer->platform, installer->written, data, size)) return fail(installer, INSTALL_ERROR_WRITE);

    Uint64 written = SDL_GetPerformanceCounter();
    sha256_update(&installer->hasher, data, size);
    installer->write_ticks += written - start;
    installer->hash_ticks += SDL_GetPerformanceCounter() - written;
    installer->written += size;
    return true;
}

/**
 * @brief Receives the bytes of the NCA rebuilt from an NCZ: the content is created with the first ones, as the reader
 * knows the size of the NCA by then.
 * @param context Installer.
 * @param data Bytes of the NCA.
 * @param size Number of bytes.
 * @return false when the content cannot be written.
 */
static bool write_rebuilt_content(void *context, const uint8_t *data, size_t size) {
    Installer *installer = context;
    if (!installer->is_content_created && !create_content(installer, ncz_reader_get_size(installer->ncz))) return false;

    return write_content(installer, data, size);
}

/**
 * @brief Starts rebuilding an NCA from an NCZ.
 * @param installer Installation.
 * @param name Name of the file.
 * @return false when it cannot be read.
 */
static bool begin_compressed_content(Installer *installer, const char *name) {
    if (!prepare_content(installer, name, has_extension(name, META_COMPRESSED_EXTENSION))) return false;

    installer->ncz = ncz_reader_create(write_rebuilt_content, installer);
    if (installer->ncz == NULL) return fail(installer, INSTALL_ERROR_COMPRESSED);

    installer->kind = FILE_KIND_COMPRESSED;
    return true;
}

/**
 * @brief Drops the NCZ being read and the content rebuilt from it so far.
 * @param installer Installation.
 */
static void drop_compressed_content(Installer *installer) {
    ncz_reader_free(installer->ncz);
    installer->ncz = NULL;
    if (installer->is_content_created) platform_install_content_abort(installer->platform);
    installer->is_content_created = false;
}

/**
 * @brief Starts keeping a ticket or a certificate.
 * @param installer Installation.
 * @param name Name of the file.
 * @param size Size of the file.
 * @param is_certificate true for a certificate.
 * @return false when there are too many or it is too large.
 */
static bool begin_ticket_file(Installer *installer, const char *name, uint64_t size, bool is_certificate) {
    if (installer->ticket_count >= MAX_TICKET_FILES || size > MAX_TICKET_FILE_SIZE) return fail(installer, INSTALL_ERROR_PACKAGE);

    TicketFile *file = &installer->tickets[installer->ticket_count];
    memset(file, 0, sizeof(*file));
    file->data = malloc(size > 0 ? (size_t)size : 1);
    if (file->data == NULL) return fail(installer, INSTALL_ERROR_PACKAGE);

    // The name without its extension pairs the ticket with its certificate
    size_t extension_length = strlen(is_certificate ? CERTIFICATE_EXTENSION : TICKET_EXTENSION);
    size_t stem_length = strlen(name) - extension_length;
    snprintf(file->stem, sizeof(file->stem), "%.*s", (int)stem_length, name);
    file->is_certificate = is_certificate;
    installer->ticket_count++;
    installer->ticket = file;
    installer->kind = is_certificate ? FILE_KIND_CERTIFICATE : FILE_KIND_TICKET;
    return true;
}

/**
 * @brief A file of the package starts.
 * @param context Installer.
 * @param name Name of the file.
 * @param size Size of the file.
 * @return false when the installation failed.
 */
static bool on_file_begin(void *context, const char *name, uint64_t size) {
    Installer *installer = context;
    installer->kind = FILE_KIND_SKIPPED;
    if (has_extension(name, COMPRESSED_EXTENSION)) return begin_compressed_content(installer, name);
    if (has_extension(name, NCA_EXTENSION)) return begin_content(installer, name, size);
    if (has_extension(name, TICKET_EXTENSION)) return begin_ticket_file(installer, name, size, false);
    if (has_extension(name, CERTIFICATE_EXTENSION)) return begin_ticket_file(installer, name, size, true);

    // Other files, such as the XML of some dumps, are of no use
    return true;
}

/**
 * @brief Bytes of the file being read.
 * @param context Installer.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when the installation failed.
 */
static bool on_file_data(void *context, const uint8_t *data, size_t size) {
    Installer *installer = context;
    if (installer->kind == FILE_KIND_CONTENT) {
        installer->done += size;
        return write_content(installer, data, size);
    }

    if (installer->kind == FILE_KIND_COMPRESSED) {
        // The time of the writes and hashes the reader asks for is counted apart
        Uint64 before = installer->write_ticks + installer->hash_ticks;
        Uint64 start = SDL_GetPerformanceCounter();
        bool is_read = ncz_reader_feed(installer->ncz, data, size);
        Uint64 elapsed = SDL_GetPerformanceCounter() - start;
        installer->decompress_ticks += elapsed - (installer->write_ticks + installer->hash_ticks - before);
        installer->done += size;
        // A write that failed keeps its own reason
        return is_read || fail(installer, INSTALL_ERROR_COMPRESSED);
    }

    if (installer->kind == FILE_KIND_TICKET || installer->kind == FILE_KIND_CERTIFICATE) {
        TicketFile *file = installer->ticket;
        memcpy(file->data + file->size, data, size);
        file->size += size;
    }

    return true;
}

/**
 * @brief The file being read ended: an NCA is checked against the content id it is named after, then registered.
 * @param context Installer.
 * @return false when the installation failed.
 */
static bool on_file_end(void *context) {
    Installer *installer = context;
    if (installer->kind == FILE_KIND_COMPRESSED) {
        bool is_complete = ncz_reader_is_complete(installer->ncz);
        ncz_reader_free(installer->ncz);
        installer->ncz = NULL;
        if (!is_complete) {
            drop_compressed_content(installer);
            return fail(installer, INSTALL_ERROR_COMPRESSED);
        }
    } else if (installer->kind != FILE_KIND_CONTENT) {
        return true;
    }

    InstalledContent *content = &installer->current;
    sha256_final(&installer->hasher, content->hash);
    // The content id is the first half of the hash of the NCA
    if (memcmp(content->hash, content->content_id, CONTENT_ID_SIZE) != 0) {
        platform_install_content_abort(installer->platform);
        return fail(installer, INSTALL_ERROR_CORRUPT);
    }

    if (!platform_install_content_register(installer->platform)) return fail(installer, INSTALL_ERROR_WRITE);

    installer->contents[installer->content_count++] = *content;
    installer->kind = FILE_KIND_SKIPPED;
    return true;
}

/**
 * @brief Finds an NCA written from the package.
 * @param installer Installation.
 * @param content_id Content id.
 * @return The NCA, NULL when the package did not hold it.
 */
static const InstalledContent *find_content(const Installer *installer, const uint8_t *content_id) {
    for (int index = 0; index < installer->content_count; index++) {
        if (memcmp(installer->contents[index].content_id, content_id, CONTENT_ID_SIZE) == 0) return &installer->contents[index];
    }

    return NULL;
}

/**
 * @brief Imports each ticket with the certificate of the same name.
 * @param installer Installation.
 * @return false when one was refused or has no certificate.
 */
static bool import_tickets(Installer *installer) {
    for (int index = 0; index < installer->ticket_count; index++) {
        const TicketFile *ticket = &installer->tickets[index];
        if (ticket->is_certificate) continue;

        const TicketFile *certificate = NULL;
        for (int other = 0; other < installer->ticket_count && certificate == NULL; other++) {
            const TicketFile *file = &installer->tickets[other];
            if (file->is_certificate && strcmp(file->stem, ticket->stem) == 0) certificate = file;
        }

        if (certificate == NULL) return fail(installer, INSTALL_ERROR_TICKET);
        if (!platform_install_import_ticket(ticket->data, ticket->size, certificate->data, certificate->size)) return fail(installer, INSTALL_ERROR_TICKET);
    }

    return true;
}

/**
 * @brief Checks the contents a title lists against the ones written, then drops the ones not installed.
 * @param installer Installation.
 * @param meta What the title is made of.
 * @return false when one is missing or damaged.
 */
static bool check_contents(Installer *installer, const ContentMeta *meta) {
    for (int index = 0; index < meta->content_count; index++) {
        const ContentMetaContent *listed = &meta->contents[index];
        const InstalledContent *written = find_content(installer, listed->content_id);
        if (!content_meta_is_installed(listed)) {
            // A delta fragment only rebuilds an update from the previous one
            if (written != NULL) platform_install_content_delete(installer->platform, listed->content_id);
            continue;
        }

        if (written == NULL) return fail(installer, INSTALL_ERROR_META);
        if (written->size != listed->size || memcmp(written->hash, listed->hash, CONTENT_HASH_SIZE) != 0) return fail(installer, INSTALL_ERROR_CORRUPT);
    }

    return true;
}

/**
 * @brief Reads the name of the game a title belongs to, once recorded: an update or a DLC shows its game. An update
 * also gives the version it brings, which the game now shows.
 * @param installer Installation.
 * @param meta What the title is made of.
 */
static void read_title_name(Installer *installer, const ContentMeta *meta) {
    bool is_update = meta->type == CONTENT_META_PATCH;
    installer->kinds |= is_update ? INSTALL_KIND_UPDATE : meta->type == CONTENT_META_ADD_ON ? INSTALL_KIND_DLC : INSTALL_KIND_GAME;
    if (installer->name[0] != '\0' && !is_update) return;

    char name[PLATFORM_TITLE_NAME_LENGTH] = "";
    char version[PLATFORM_TITLE_VERSION_LENGTH] = "";
    if (!platform_install_read_name(meta->application_id, name, version)) return;

    if (installer->name[0] == '\0') snprintf(installer->name, sizeof(installer->name), "%s", name);
    if (is_update) snprintf(installer->version, sizeof(installer->version), "%s", version);
}

/**
 * @brief Records one title of the package, from its meta NCA.
 * @param installer Installation.
 * @param meta_content Meta NCA of the title.
 * @return false when the title cannot be recorded.
 */
static bool record_title(Installer *installer, const InstalledContent *meta_content) {
    uint8_t *meta_file = NULL;
    size_t meta_file_size = 0;
    if (!platform_install_read_meta(installer->platform, meta_content->content_id, &meta_file, &meta_file_size)) return fail(installer, INSTALL_ERROR_META);

    ContentMeta *meta = malloc(sizeof(ContentMeta));
    uint8_t *record = malloc(RECORD_CAPACITY);
    bool is_parsed = meta != NULL && record != NULL && content_meta_parse(meta_file, meta_file_size, meta);
    free(meta_file);
    size_t record_size = is_parsed ? content_meta_build_record(meta, meta_content->content_id, meta_content->size, record, RECORD_CAPACITY) : 0;

    bool is_recorded = record_size > 0;
    if (!is_recorded) fail(installer, INSTALL_ERROR_META);

    is_recorded = is_recorded && check_contents(installer, meta);
    if (is_recorded) {
        PlatformInstallTitle title = {
            .title_id = meta->title_id,
            .version = meta->version,
            .type = (uint8_t)meta->type,
            .application_id = meta->application_id,
            .record = record,
            .record_size = record_size,
        };
        is_recorded = platform_install_commit(installer->platform, &title);
        if (!is_recorded) fail(installer, INSTALL_ERROR_RECORD);
    }

    if (is_recorded) {
        read_title_name(installer, meta);
        LOG_INFO("Install: %016llX version %u recorded", (unsigned long long)meta->title_id, meta->version);
    }

    free(record);
    free(meta);
    return is_recorded;
}

/**
 * @brief Removes every NCA written, after a failure.
 * @param installer Installation.
 */
static void undo(Installer *installer) {
    ncz_reader_free(installer->ncz);
    installer->ncz = NULL;
    platform_install_content_abort(installer->platform);
    for (int index = 0; index < installer->content_count; index++) {
        platform_install_content_delete(installer->platform, installer->contents[index].content_id);
    }

    installer->content_count = 0;
}

Installer *installer_begin(PackageFormat format, InstallStorage storage) {
    Installer *installer = calloc(1, sizeof(Installer));
    if (installer == NULL) return NULL;

    installer->platform = platform_install_open(storage);
    if (installer->platform == NULL) {
        free(installer);
        return NULL;
    }

    PackageCallbacks callbacks = { on_file_begin, on_file_data, on_file_end };
    package_reader_init(&installer->reader, format, &callbacks, installer);
    return installer;
}

bool installer_feed(Installer *installer, const uint8_t *data, size_t size) {
    if (installer->error != INSTALL_ERROR_NONE) return false;
    if (package_reader_feed(&installer->reader, data, size)) return true;

    return fail(installer, INSTALL_ERROR_PACKAGE);
}

bool installer_finish(Installer *installer) {
    if (installer->error == INSTALL_ERROR_NONE && !package_reader_is_complete(&installer->reader)) fail(installer, INSTALL_ERROR_PACKAGE);

    // Where the time went, to see what limits the speed
    double frequency = (double)SDL_GetPerformanceFrequency();
    LOG_INFO(
        "Install: %.1f s writing the contents, %.1f s checking them, %.1f s decompressing them",
        (double)installer->write_ticks / frequency,
        (double)installer->hash_ticks / frequency,
        (double)installer->decompress_ticks / frequency
    );

    // The tickets first: a title recorded without its key could not start
    Uint64 record_start = SDL_GetPerformanceCounter();
    bool is_installed = installer->error == INSTALL_ERROR_NONE && import_tickets(installer);
    int title_count = 0;
    for (int index = 0; index < installer->content_count && is_installed; index++) {
        if (!installer->contents[index].is_meta) continue;

        is_installed = record_title(installer, &installer->contents[index]);
        title_count++;
    }

    if (is_installed && title_count == 0) is_installed = fail(installer, INSTALL_ERROR_META);
    if (!is_installed) undo(installer);
    LOG_INFO("Install: %.1f s recording", (double)(SDL_GetPerformanceCounter() - record_start) / frequency);

    installer->is_finished = true;
    return is_installed;
}

void installer_free(Installer *installer) {
    if (installer == NULL) return;

    if (!installer->is_finished) undo(installer);
    platform_install_close(installer->platform);
    package_reader_free(&installer->reader);
    for (int index = 0; index < installer->ticket_count; index++) free(installer->tickets[index].data);
    free(installer);
}

void installer_get_progress(const Installer *installer, uint64_t *done, uint64_t *total) {
    *done = installer->done;
    *total = 0;
    const PackageReader *reader = &installer->reader;
    for (int index = 0; index < reader->file_count; index++) {
        const char *name = reader->files[index].name;
        if (has_extension(name, NCA_EXTENSION) || has_extension(name, COMPRESSED_EXTENSION)) *total += reader->files[index].size;
    }
}

const char *installer_get_name(const Installer *installer) {
    return installer->name;
}

unsigned int installer_get_kinds(const Installer *installer) {
    return installer->kinds;
}

const char *installer_get_version(const Installer *installer) {
    return installer->version;
}

InstallError installer_get_error(const Installer *installer) {
    return installer->error;
}
