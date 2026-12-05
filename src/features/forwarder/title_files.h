#ifndef AETHRA_FEATURES_FORWARDER_TITLE_FILES_H
#define AETHRA_FEATURES_FORWARDER_TITLE_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "shared/byte_buffer.h"
#include "shared/sha256.h"

/** Size of an NCA content id, the first bytes of the hash of the NCA. */
#define CONTENT_ID_SIZE 16

/** Size of a NACP, the file describing a title (names, version, rights). */
#define NACP_SIZE 0x4000

/** Size of one language entry of a NACP: a name then a publisher. */
#define NACP_LANGUAGE_ENTRY_SIZE 0x300
#define NACP_NAME_LENGTH 0x200
#define NACP_PUBLISHER_LENGTH 0x100
#define NACP_LANGUAGE_COUNT 16

/**
 * @brief Kind of an NCA, as the content metadata lists it (not the same values as in the NCA header).
 */
typedef enum {
    CONTENT_TYPE_META = 0,
    CONTENT_TYPE_PROGRAM = 1,
    CONTENT_TYPE_CONTROL = 3,
} ContentType;

/**
 * @brief An NCA of a title, as listed by its content metadata.
 */
typedef struct {
    uint8_t hash[SHA256_SIZE];
    uint8_t content_id[CONTENT_ID_SIZE];
    uint64_t size;
    ContentType type;
} TitleContent;

/**
 * @brief Fills the hash, content id and size of an NCA from its final bytes, header encrypted.
 * @param content Content to fill; its type is left as is.
 * @param nca Bytes of the NCA.
 * @param size Size of the NCA.
 */
void title_content_describe(TitleContent *content, const uint8_t *nca, size_t size);

/**
 * @brief Builds the packaged content metadata (.cnmt) of an application.
 * @param application_id Title of the application.
 * @param contents NCAs of the application, the metadata NCA excepted.
 * @param count Number of NCAs.
 * @param out Buffer receiving the file, after what it already holds.
 * @return true on success, false when memory runs out.
 */
bool cnmt_build(uint64_t application_id, const TitleContent *contents, int count, ByteBuffer *out);

/**
 * @brief Changes the program id of an NPDM, the access rights of a program, in its ACI0 and ACID parts.
 * @param npdm Bytes of the NPDM, changed in place.
 * @param size Size of the NPDM.
 * @param program_id New program id.
 * @return true on success, false when the NPDM is not valid.
 */
bool npdm_set_program_id(uint8_t *npdm, size_t size, uint64_t program_id);

/**
 * @brief Adapts the NACP of a homebrew to be installed as a title.
 *
 * Links it to the title, removes its save data sizes so that no save is created, sets how the startup logo
 * is shown, and fills the American English entry, the only language the forwarder has an icon for.
 *
 * @param nacp Bytes of the NACP (NACP_SIZE), changed in place.
 * @param application_id Title of the forwarder.
 * @param name Name shown on the HOME menu, NULL or empty to keep the one of the homebrew.
 * @param is_user_selected_at_launch true to show the user selector of the console when the title starts.
 * @param has_startup_logo true when the program has a logo section, which the system then shows at startup.
 */
void nacp_prepare_for_forwarder(uint8_t *nacp, uint64_t application_id, const char *name, bool is_user_selected_at_launch, bool has_startup_logo);

#endif
