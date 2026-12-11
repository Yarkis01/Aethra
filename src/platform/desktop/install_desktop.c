// Sizes and offsets of files past 2 GB, on Windows as well
#define _FILE_OFFSET_BITS 64

#include "platform/install.h"
#include "platform/desktop/install_desktop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"
#include "shared/file_utils.h"
#include "shared/logger.h"

/*
 * Simulated installation: the contents are written as files in a folder of the simulated microSD, and the meta NCA
 * of a test package holds its .cnmt as it is, since the desktop cannot decrypt real NCAs.
 */
#define SIMULATION_FOLDER "aethra_install"
#define FOLDER_LENGTH 384
#define PATH_LENGTH (FOLDER_LENGTH + 64)
#define CONTENT_ID_SIZE 16

/** Step made to fail by the tests, and the calls of it that still succeed first. */
static InstallDesktopStep failing_step = INSTALL_DESKTOP_STEP_NONE;
static int successes_left = 0;

struct PlatformInstall {
    char folder[FOLDER_LENGTH];
    FILE *file;
    char path[PATH_LENGTH];
};

/**
 * @brief Builds the path of a content in the simulation folder.
 * @param install Installation.
 * @param content_id Content id.
 * @param out Buffer of PATH_LENGTH bytes.
 */
static void build_content_path(const PlatformInstall *install, const uint8_t *content_id, char *out) {
    char hex[CONTENT_ID_SIZE * 2 + 1];
    for (int index = 0; index < CONTENT_ID_SIZE; index++) snprintf(hex + index * 2, 3, "%02x", content_id[index]);

    snprintf(out, PATH_LENGTH, "%s/%s.nca", install->folder, hex);
}

void install_desktop_fail_at(InstallDesktopStep step, int successes) {
    failing_step = step;
    successes_left = successes;
}

/**
 * @brief Tells whether a step must fail, as the tests asked.
 * @param step Step about to run.
 * @return true when it must fail.
 */
static bool is_failing(InstallDesktopStep step) {
    if (step != failing_step) return false;
    if (successes_left == 0) return true;

    successes_left--;
    return false;
}

PlatformInstall *platform_install_open(InstallStorage storage) {
    PlatformInstall *install = calloc(1, sizeof(PlatformInstall));
    if (install == NULL) return NULL;

    snprintf(install->folder, sizeof(install->folder), "%s/%s", platform_get_sd_root(), SIMULATION_FOLDER);
    if (!file_create_directories(install->folder)) {
        free(install);
        return NULL;
    }

    LOG_INFO("Simulated install to the %s", storage == INSTALL_STORAGE_NAND ? "console" : "microSD");
    return install;
}

void platform_install_close(PlatformInstall *install) {
    if (install == NULL) return;

    platform_install_content_abort(install);
    free(install);
}

bool platform_install_content_create(PlatformInstall *install, const uint8_t *content_id, uint64_t size) {
    (void)size;
    platform_install_content_abort(install);
    if (is_failing(INSTALL_DESKTOP_STEP_CREATE)) return false;

    build_content_path(install, content_id, install->path);
    install->file = fopen(install->path, "wb");
    return install->file != NULL;
}

bool platform_install_content_write(PlatformInstall *install, uint64_t offset, const void *data, size_t size) {
    if (is_failing(INSTALL_DESKTOP_STEP_WRITE)) return false;

    return fseeko(install->file, (off_t)offset, SEEK_SET) == 0 && fwrite(data, 1, size, install->file) == size;
}

bool platform_install_content_register(PlatformInstall *install) {
    if (is_failing(INSTALL_DESKTOP_STEP_REGISTER)) {
        platform_install_content_abort(install);
        return false;
    }

    bool is_closed = fclose(install->file) == 0;
    install->file = NULL;
    return is_closed;
}

void platform_install_content_abort(PlatformInstall *install) {
    if (install->file == NULL) return;

    fclose(install->file);
    install->file = NULL;
    remove(install->path);
}

void platform_install_content_delete(PlatformInstall *install, const uint8_t *content_id) {
    char path[PATH_LENGTH];
    build_content_path(install, content_id, path);
    remove(path);
}

bool platform_install_read_meta(PlatformInstall *install, const uint8_t *content_id, uint8_t **data, size_t *size) {
    char path[PATH_LENGTH];
    build_content_path(install, content_id, path);
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;

    fseeko(file, 0, SEEK_END);
    long length = (long)ftello(file);
    fseeko(file, 0, SEEK_SET);
    uint8_t *bytes = length > 0 ? malloc((size_t)length) : NULL;
    bool is_read = bytes != NULL && fread(bytes, 1, (size_t)length, file) == (size_t)length;
    fclose(file);
    if (!is_read) {
        free(bytes);
        return false;
    }

    *data = bytes;
    *size = (size_t)length;
    return true;
}

bool platform_install_read_name(uint64_t application_id, char *name, char *version) {
    (void)application_id;
    (void)name;
    (void)version;
    return false;
}

bool platform_install_import_ticket(const void *ticket, size_t ticket_size, const void *certificate, size_t certificate_size) {
    (void)ticket;
    (void)certificate;
    if (is_failing(INSTALL_DESKTOP_STEP_TICKET)) return false;

    LOG_INFO("Simulated ticket import: %lu bytes, certificate %lu bytes", (unsigned long)ticket_size, (unsigned long)certificate_size);
    return true;
}

bool platform_install_commit(PlatformInstall *install, const PlatformInstallTitle *title) {
    (void)install;
    if (is_failing(INSTALL_DESKTOP_STEP_COMMIT)) return false;

    LOG_INFO("Simulated record of %016llX version %u", (unsigned long long)title->title_id, title->version);
    return true;
}
