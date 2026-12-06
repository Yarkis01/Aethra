#ifndef AETHRA_PLATFORM_INSTALL_H
#define AETHRA_PLATFORM_INSTALL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Longest name of a title read from its control data, terminator included. */
#define PLATFORM_TITLE_NAME_LENGTH 0x200

/** Longest version shown of a title, such as "1.1.3", terminator included. */
#define PLATFORM_TITLE_VERSION_LENGTH 0x11

/**
 * @brief Where titles are installed.
 */
typedef enum {
    INSTALL_STORAGE_SD_CARD,
    /** Memory of the console. */
    INSTALL_STORAGE_NAND
} InstallStorage;

/**
 * @brief Title to record once its contents are written.
 */
typedef struct {
    uint64_t title_id;
    uint32_t version;
    /** ContentMetaType. */
    uint8_t type;
    uint64_t application_id;
    /** Record ncm keeps for the title, built by content_meta_build_record(). */
    const uint8_t *record;
    size_t record_size;
} PlatformInstallTitle;

/**
 * @brief Installation in progress on the console: the services it needs and the content being written.
 */
typedef struct PlatformInstall PlatformInstall;

/**
 * @brief Opens the services that install titles.
 * @param storage Where the titles go.
 * @return The installation, NULL when the services cannot be opened.
 */
PlatformInstall *platform_install_open(InstallStorage storage);

/**
 * @brief Closes the services. The contents not yet registered are dropped.
 * @param install Installation, released. Safe on NULL.
 */
void platform_install_close(PlatformInstall *install);

/**
 * @brief Reserves the room of a content, which is then written by pieces.
 * @param install Installation.
 * @param content_id Content id, 16 bytes.
 * @param size Size of the content.
 * @return false when there is no room left or the services refuse.
 */
bool platform_install_content_create(PlatformInstall *install, const uint8_t *content_id, uint64_t size);

/**
 * @brief Writes a piece of the content being created.
 * @param install Installation.
 * @param offset Where the piece goes in the content.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when the write failed.
 */
bool platform_install_content_write(PlatformInstall *install, uint64_t offset, const void *data, size_t size);

/**
 * @brief Registers the content being created, replacing a previous copy.
 * @param install Installation.
 * @return false when it cannot be registered; the content is then dropped.
 */
bool platform_install_content_register(PlatformInstall *install);

/**
 * @brief Drops the content being created, if any.
 * @param install Installation.
 */
void platform_install_content_abort(PlatformInstall *install);

/**
 * @brief Deletes a registered content.
 * @param install Installation.
 * @param content_id Content id, 16 bytes.
 */
void platform_install_content_delete(PlatformInstall *install, const uint8_t *content_id);

/**
 * @brief Reads the .cnmt file inside a registered meta NCA, which the system decrypts.
 * @param install Installation.
 * @param content_id Content id of the meta NCA.
 * @param data Receives the bytes of the file, to release with free().
 * @param size Receives the size of the file.
 * @return false when it cannot be read.
 */
bool platform_install_read_meta(PlatformInstall *install, const uint8_t *content_id, uint8_t **data, size_t *size);

/**
 * @brief Reads the name of an application once recorded, in the language of the console when the game has it, and
 * the version it shows, which is the one of its newest update.
 * @param application_id Application.
 * @param name Buffer of PLATFORM_TITLE_NAME_LENGTH bytes.
 * @param version Buffer of PLATFORM_TITLE_VERSION_LENGTH bytes, empty when the game shows none.
 * @return false when they cannot be read.
 */
bool platform_install_read_name(uint64_t application_id, char *name, char *version);

/**
 * @brief Imports a ticket and its certificate, which hold the key of the contents of a title.
 * @param ticket Bytes of the .tik file.
 * @param ticket_size Size of the ticket.
 * @param certificate Bytes of the .cert file.
 * @param certificate_size Size of the certificate.
 * @return false when the system refused them.
 */
bool platform_install_import_ticket(const void *ticket, size_t ticket_size, const void *certificate, size_t certificate_size);

/**
 * @brief Records a title whose contents are registered, and shows it on the HOME menu. An earlier version of the
 * same title is removed.
 * @param install Installation.
 * @param title Title to record.
 * @return false when the system refused it.
 */
bool platform_install_commit(PlatformInstall *install, const PlatformInstallTitle *title);

#endif
