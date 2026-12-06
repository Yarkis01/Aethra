#ifndef AETHRA_FEATURES_INSTALL_CONTENT_META_H
#define AETHRA_FEATURES_INSTALL_CONTENT_META_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Most contents a title can list. */
#define CONTENT_META_MAX_CONTENTS 32

/** Most content metas a title can list, which only system updates use. */
#define CONTENT_META_MAX_METAS 8

/** Largest extended header known, with room to spare. */
#define CONTENT_META_MAX_EXTENDED_HEADER 0x40

#define CONTENT_ID_SIZE 16
#define CONTENT_HASH_SIZE 32

/** Size of a content meta entry, as ncm stores it. */
#define CONTENT_META_INFO_SIZE 0x10

/**
 * @brief Kinds of titles that can be installed, as ncm numbers them.
 */
typedef enum {
    CONTENT_META_APPLICATION = 0x80,
    CONTENT_META_PATCH = 0x81,
    CONTENT_META_ADD_ON = 0x82
} ContentMetaType;

/**
 * @brief Kinds of contents, as ncm numbers them.
 */
typedef enum {
    CONTENT_TYPE_META = 0,
    CONTENT_TYPE_PROGRAM = 1,
    CONTENT_TYPE_DATA = 2,
    CONTENT_TYPE_CONTROL = 3,
    CONTENT_TYPE_HTML_DOCUMENT = 4,
    CONTENT_TYPE_LEGAL_INFORMATION = 5,
    /** Pieces to build an update from the previous one: of no use to an update installed whole. */
    CONTENT_TYPE_DELTA_FRAGMENT = 6
} ContentType;

/**
 * @brief One content (NCA) of a title.
 */
typedef struct {
    uint8_t hash[CONTENT_HASH_SIZE];
    uint8_t content_id[CONTENT_ID_SIZE];
    uint64_t size;
    uint8_t type;
    uint8_t id_offset;
} ContentMetaContent;

/**
 * @brief What a title is made of, read from the .cnmt file of its meta NCA.
 */
typedef struct {
    uint64_t title_id;
    uint32_t version;
    ContentMetaType type;
    /** Application the title belongs to: itself, or the game of an update or of a DLC. */
    uint64_t application_id;
    uint8_t attributes;
    uint8_t extended_header[CONTENT_META_MAX_EXTENDED_HEADER];
    uint16_t extended_header_size;
    ContentMetaContent contents[CONTENT_META_MAX_CONTENTS];
    int content_count;
    uint8_t metas[CONTENT_META_MAX_METAS][CONTENT_META_INFO_SIZE];
    int meta_count;
} ContentMeta;

/**
 * @brief Reads a .cnmt file.
 * @param data Bytes of the file.
 * @param size Size of the file.
 * @param meta Receives what the title is made of.
 * @return false when the file is not valid, or is no application, update or DLC.
 */
bool content_meta_parse(const uint8_t *data, size_t size, ContentMeta *meta);

/**
 * @brief Tells whether a content is installed. Delta fragments are left out.
 * @param content Content.
 * @return true when the content is installed.
 */
bool content_meta_is_installed(const ContentMetaContent *content);

/**
 * @brief Builds the record ncm keeps for an installed title: the header, the extended header, the meta NCA itself
 * then the other contents installed, and the content metas.
 * @param meta What the title is made of.
 * @param meta_content_id Content id of the meta NCA.
 * @param meta_size Size of the meta NCA.
 * @param out Buffer receiving the record.
 * @param capacity Size of the buffer.
 * @return Size of the record, 0 when the buffer is too small.
 */
size_t content_meta_build_record(
    const ContentMeta *meta,
    const uint8_t *meta_content_id,
    uint64_t meta_size,
    uint8_t *out,
    size_t capacity
);

#endif
