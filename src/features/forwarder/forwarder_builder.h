#ifndef AETHRA_FEATURES_FORWARDER_FORWARDER_BUILDER_H
#define AETHRA_FEATURES_FORWARDER_FORWARDER_BUILDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "features/forwarder/title_files.h"
#include "shared/byte_buffer.h"

/** Every title id of a forwarder starts with this byte, which no official title uses. */
#define FORWARDER_TITLE_ID_PREFIX 0x0500000000000000ull

/**
 * @brief NCAs of a forwarder: program, control, then content metadata.
 */
typedef enum {
    FORWARDER_NCA_PROGRAM,
    FORWARDER_NCA_CONTROL,
    FORWARDER_NCA_META,
    FORWARDER_NCA_COUNT
} ForwarderNca;

/**
 * @brief Encrypts the header of an NCA in place.
 * @param header The NCA_HEADER_SIZE first bytes of the NCA.
 * @param context Pointer given in ForwarderInput.
 */
typedef void (*NcaHeaderEncryptor)(uint8_t *header, void *context);

/**
 * @brief What a forwarder is made of.
 */
typedef struct {
    /** Path of the homebrew as the console opens it ("sdmc:/switch/…/x.nro"). */
    const char *nro_path;
    /** NACP of the homebrew, NACP_SIZE bytes. */
    const uint8_t *nacp;
    /** JPEG icon shown on the HOME menu: the one of the homebrew, or one the user chose. */
    const uint8_t *icon;
    size_t icon_size;
    /** Name shown on the HOME menu, NULL or empty to keep the one of the homebrew. */
    const char *name;
    /** Arguments given to the homebrew after its path, NULL or empty for none. */
    const char *arguments;
    /** Shows the user selector of the console when the forwarder starts, for homebrews that work on one user. */
    bool is_user_selected_at_launch;
    /** Startup logo shown in the top-left corner (PNG) and animation in the bottom-right corner (GIF). Both or none. */
    const uint8_t *logo_png;
    size_t logo_png_size;
    const uint8_t *logo_gif;
    size_t logo_gif_size;
    /** Program and access rights of the loader, embedded in Aethra. */
    const uint8_t *loader_nso;
    size_t loader_nso_size;
    const uint8_t *loader_npdm;
    size_t loader_npdm_size;
    NcaHeaderEncryptor encrypt_header;
    void *encrypt_context;
} ForwarderInput;

/**
 * @brief The NCAs of a forwarder, ready to be installed.
 */
typedef struct {
    uint64_t title_id;
    ByteBuffer ncas[FORWARDER_NCA_COUNT];
    TitleContent contents[FORWARDER_NCA_COUNT];
} Forwarder;

/**
 * @brief Gets the title id of the forwarder of a homebrew, always the same for the same path.
 * @param nro_path Path of the homebrew.
 * @return The title id.
 */
uint64_t forwarder_get_title_id(const char *nro_path);

/**
 * @brief Builds the three NCAs of a forwarder.
 * @param input What the forwarder is made of.
 * @param forwarder Forwarder to fill; must be freed with forwarder_free(), even on failure.
 * @return true on success, false when the input is invalid or memory runs out.
 */
bool forwarder_build(const ForwarderInput *input, Forwarder *forwarder);

/**
 * @brief Releases the NCAs of a forwarder. Safe on an empty forwarder.
 * @param forwarder Forwarder to release.
 */
void forwarder_free(Forwarder *forwarder);

#endif
