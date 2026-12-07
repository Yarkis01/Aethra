#ifndef AETHRA_FEATURES_INSTALL_INSTALLER_H
#define AETHRA_FEATURES_INSTALL_INSTALLER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "features/install/package_reader.h"
#include "platform/install.h"

/**
 * @brief Why an installation failed.
 */
typedef enum {
    INSTALL_ERROR_NONE,
    /** The file is no valid NSP or XCI, or it was cut. */
    INSTALL_ERROR_PACKAGE,
    /** A compressed NCA of an NSZ or an XCZ cannot be read: damaged, or of a kind not known. */
    INSTALL_ERROR_COMPRESSED,
    /** A content could not be written: no room left, or the storage refused it. */
    INSTALL_ERROR_WRITE,
    /** A content does not match its hash: the file is damaged. */
    INSTALL_ERROR_CORRUPT,
    /** The metadata of the title could not be read, or a content it lists is missing. */
    INSTALL_ERROR_META,
    /** The ticket was refused. */
    INSTALL_ERROR_TICKET,
    /** The system refused to record the title. */
    INSTALL_ERROR_RECORD
} InstallError;

/**
 * @brief Kinds of titles a package records, as bits.
 */
typedef enum {
    INSTALL_KIND_GAME = 1 << 0,
    INSTALL_KIND_UPDATE = 1 << 1,
    INSTALL_KIND_DLC = 1 << 2
} InstallKind;

/**
 * @brief Installation of one package, fed with its bytes in order, from wherever they come.
 */
typedef struct Installer Installer;

/**
 * @brief Starts an installation.
 * @param format Kind of package.
 * @param storage Where the title goes.
 * @return The installation, NULL when the services cannot be opened.
 */
Installer *installer_begin(PackageFormat format, InstallStorage storage);

/**
 * @brief Installs the next bytes of the package.
 * @param installer Installation.
 * @param data Bytes, following the ones given before.
 * @param size Number of bytes.
 * @return false once the installation failed: the next bytes are of no use.
 */
bool installer_feed(Installer *installer, const uint8_t *data, size_t size);

/**
 * @brief Ends the installation once every byte was given: checks the contents, imports the tickets and records
 * the titles. On failure, what was written is removed.
 * @param installer Installation.
 * @return true when the titles are installed.
 */
bool installer_finish(Installer *installer);

/**
 * @brief Releases the installation. One that did not finish is undone: what was written is removed.
 * @param installer Installation, released. Safe on NULL.
 */
void installer_free(Installer *installer);

/**
 * @brief Gets the progress of the installation.
 * @param installer Installation.
 * @param done Receives the bytes of contents read from the package, compressed ones included as they are.
 * @param total Receives the bytes of contents the package holds, 0 until its header is read.
 */
void installer_get_progress(const Installer *installer, uint64_t *done, uint64_t *total);

/**
 * @brief Gets the name of the title, read from its control data once installed.
 * @param installer Installation.
 * @return The name, empty when unknown.
 */
const char *installer_get_name(const Installer *installer);

/**
 * @brief Gets the kinds of titles recorded: a package may hold a game with its update, for instance.
 * @param installer Installation.
 * @return Bit mask of InstallKind, 0 before a title is recorded.
 */
unsigned int installer_get_kinds(const Installer *installer);

/**
 * @brief Gets the version shown of the update recorded, such as "1.1.3".
 * @param installer Installation.
 * @return The version, empty when the package holds no update or the game shows none.
 */
const char *installer_get_version(const Installer *installer);

/**
 * @brief Gets why the installation failed.
 * @param installer Installation.
 * @return The reason, INSTALL_ERROR_NONE while nothing failed.
 */
InstallError installer_get_error(const Installer *installer);

#endif
