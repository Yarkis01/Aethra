#include "features/install/content_meta.h"

#include <string.h>

// Header of a packaged .cnmt
#define HEADER_SIZE 0x20
#define HEADER_TITLE_ID 0x0
#define HEADER_VERSION 0x8
#define HEADER_TYPE 0xC
#define HEADER_EXTENDED_HEADER_SIZE 0xE
#define HEADER_CONTENT_COUNT 0x10
#define HEADER_META_COUNT 0x12
#define HEADER_ATTRIBUTES 0x14

// Content entry of a packaged .cnmt: its hash, then the entry ncm keeps
#define PACKAGED_CONTENT_SIZE 0x38
#define PACKAGED_CONTENT_ID 0x20
#define PACKAGED_CONTENT_SIZE_FIELD 0x30
#define PACKAGED_CONTENT_TYPE 0x36
#define PACKAGED_CONTENT_ID_OFFSET 0x37
#define CONTENT_SIZE_BYTES 6

// Record kept by ncm
#define RECORD_HEADER_SIZE 0x8
#define RECORD_CONTENT_SIZE 0x18

/** Offset of the size of the extended data in the extended header of an update. */
#define PATCH_EXTENDED_DATA_SIZE 0xC
#define PATCH_EXTENDED_HEADER_SIZE 0x18

/**
 * @brief Reads a little-endian value of a few bytes.
 * @param data Bytes.
 * @param count Number of bytes, 8 at most.
 * @return The value.
 */
static uint64_t read_le(const uint8_t *data, int count) {
    uint64_t value = 0;
    for (int index = count - 1; index >= 0; index--) value = value << 8 | data[index];

    return value;
}

/**
 * @brief Writes a little-endian value on a few bytes.
 * @param data Bytes.
 * @param value Value.
 * @param count Number of bytes.
 */
static void write_le(uint8_t *data, uint64_t value, int count) {
    for (int index = 0; index < count; index++) data[index] = (uint8_t)(value >> (8 * index));
}

bool content_meta_parse(const uint8_t *data, size_t size, ContentMeta *meta) {
    memset(meta, 0, sizeof(*meta));
    if (size < HEADER_SIZE) return false;

    meta->title_id = read_le(data + HEADER_TITLE_ID, 8);
    meta->version = (uint32_t)read_le(data + HEADER_VERSION, 4);
    meta->type = (ContentMetaType)data[HEADER_TYPE];
    meta->attributes = data[HEADER_ATTRIBUTES];
    meta->extended_header_size = (uint16_t)read_le(data + HEADER_EXTENDED_HEADER_SIZE, 2);
    meta->content_count = (int)read_le(data + HEADER_CONTENT_COUNT, 2);
    meta->meta_count = (int)read_le(data + HEADER_META_COUNT, 2);

    bool is_known_type = meta->type == CONTENT_META_APPLICATION || meta->type == CONTENT_META_PATCH || meta->type == CONTENT_META_ADD_ON;
    if (!is_known_type || meta->extended_header_size > CONTENT_META_MAX_EXTENDED_HEADER) return false;
    if (meta->content_count > CONTENT_META_MAX_CONTENTS || meta->meta_count > CONTENT_META_MAX_METAS) return false;

    size_t needed = HEADER_SIZE + meta->extended_header_size
        + (size_t)meta->content_count * PACKAGED_CONTENT_SIZE
        + (size_t)meta->meta_count * CONTENT_META_INFO_SIZE;
    if (size < needed || (meta->type != CONTENT_META_APPLICATION && meta->extended_header_size < 8)) return false;

    const uint8_t *extended_header = data + HEADER_SIZE;
    memcpy(meta->extended_header, extended_header, meta->extended_header_size);
    // An update and a DLC start their extended header with the application they belong to
    meta->application_id = meta->type == CONTENT_META_APPLICATION ? meta->title_id : read_le(extended_header, 8);

    const uint8_t *entry = extended_header + meta->extended_header_size;
    for (int index = 0; index < meta->content_count; index++, entry += PACKAGED_CONTENT_SIZE) {
        ContentMetaContent *content = &meta->contents[index];
        memcpy(content->hash, entry, CONTENT_HASH_SIZE);
        memcpy(content->content_id, entry + PACKAGED_CONTENT_ID, CONTENT_ID_SIZE);
        content->size = read_le(entry + PACKAGED_CONTENT_SIZE_FIELD, CONTENT_SIZE_BYTES);
        content->type = entry[PACKAGED_CONTENT_TYPE];
        content->id_offset = entry[PACKAGED_CONTENT_ID_OFFSET];
    }

    for (int index = 0; index < meta->meta_count; index++, entry += CONTENT_META_INFO_SIZE) {
        memcpy(meta->metas[index], entry, CONTENT_META_INFO_SIZE);
    }

    return true;
}

bool content_meta_is_installed(const ContentMetaContent *content) {
    return content->type != CONTENT_TYPE_DELTA_FRAGMENT;
}

/**
 * @brief Writes one content entry as ncm keeps it.
 * @param out Entry of RECORD_CONTENT_SIZE bytes.
 * @param content_id Content id.
 * @param size Size of the content.
 * @param type Kind of content.
 * @param id_offset Id offset of the content.
 */
static void write_record_content(uint8_t *out, const uint8_t *content_id, uint64_t size, uint8_t type, uint8_t id_offset) {
    memset(out, 0, RECORD_CONTENT_SIZE);
    memcpy(out, content_id, CONTENT_ID_SIZE);
    // Five bytes of size, then the attributes, left at zero
    write_le(out + CONTENT_ID_SIZE, size, 5);
    out[CONTENT_ID_SIZE + 6] = type;
    out[CONTENT_ID_SIZE + 7] = id_offset;
}

size_t content_meta_build_record(
    const ContentMeta *meta,
    const uint8_t *meta_content_id,
    uint64_t meta_size,
    uint8_t *out,
    size_t capacity
) {
    int installed_count = 1;
    for (int index = 0; index < meta->content_count; index++) {
        if (content_meta_is_installed(&meta->contents[index])) installed_count++;
    }

    size_t size = RECORD_HEADER_SIZE + meta->extended_header_size
        + (size_t)installed_count * RECORD_CONTENT_SIZE
        + (size_t)meta->meta_count * CONTENT_META_INFO_SIZE;
    if (size > capacity) return 0;

    memset(out, 0, size);
    write_le(out, meta->extended_header_size, 2);
    write_le(out + 2, (uint64_t)installed_count, 2);
    write_le(out + 4, (uint64_t)meta->meta_count, 2);
    out[6] = meta->attributes;

    uint8_t *cursor = out + RECORD_HEADER_SIZE;
    memcpy(cursor, meta->extended_header, meta->extended_header_size);
    // The extended data of an update describes its delta fragments, which are not installed
    if (meta->type == CONTENT_META_PATCH && meta->extended_header_size >= PATCH_EXTENDED_HEADER_SIZE) write_le(cursor + PATCH_EXTENDED_DATA_SIZE, 0, 4);
    cursor += meta->extended_header_size;

    write_record_content(cursor, meta_content_id, meta_size, CONTENT_TYPE_META, 0);
    cursor += RECORD_CONTENT_SIZE;
    for (int index = 0; index < meta->content_count; index++) {
        const ContentMetaContent *content = &meta->contents[index];
        if (!content_meta_is_installed(content)) continue;

        write_record_content(cursor, content->content_id, content->size, content->type, content->id_offset);
        cursor += RECORD_CONTENT_SIZE;
    }

    for (int index = 0; index < meta->meta_count; index++, cursor += CONTENT_META_INFO_SIZE) {
        memcpy(cursor, meta->metas[index], CONTENT_META_INFO_SIZE);
    }

    return size;
}
