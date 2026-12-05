#include "shared/audio/sound_archive.h"

#include <stdlib.h>
#include <string.h>

#include "shared/audio/dsp_adpcm.h"

// Every Nintendo audio file (BFSAR, BFGRP, BFWSD, BFWAR, BFWAV) shares the same layout: a header with a
// list of sections, then sections made of tables of references. A reference is a 16-bit type and an offset
// relative to the table or section that holds it. Layouts follow the community documentation of the formats
// (Kinnay's Nintendo-File-Formats wiki) and libpulsar, used as a reference.

#define HEADER_BYTE_ORDER 0x04
#define HEADER_SECTION_COUNT 0x10
#define HEADER_SECTIONS 0x14
#define BYTE_ORDER_LITTLE 0xFEFF

/** Size of a section header: magic and size. */
#define SECTION_HEADER_SIZE 8
/** Size of a reference: type, padding and offset. */
#define REFERENCE_SIZE 8
/** Size of a sized reference: a reference followed by a size. */
#define SIZED_REFERENCE_SIZE 12
/** Most references read when looking for one in a list. */
#define MAX_SCANNED_REFERENCES 16

#define SECTION_STRG 0x2000
#define SECTION_INFO 0x2001
#define SECTION_FILE 0x2002
#define REFERENCE_STRING_TABLE 0x2400
#define REFERENCE_STRING_TREE 0x2401
#define REFERENCE_STRING_ENTRY 0x1F01
#define REFERENCE_SOUND_TABLE 0x2100
#define REFERENCE_WAVE_ARCHIVE_TABLE 0x2103
#define REFERENCE_GROUP_TABLE 0x2105
#define REFERENCE_FILE_TABLE 0x2106
#define REFERENCE_SOUND_ENTRY 0x2200
#define REFERENCE_WAVE_SOUND 0x2202
#define REFERENCE_GROUP_ENTRY 0x2208
#define REFERENCE_WAVE_ARCHIVE_ENTRY 0x2207
#define REFERENCE_FILE_ENTRY 0x220A
#define REFERENCE_INTERNAL_FILE 0x220C
#define REFERENCE_FILE_BLOCK 0x1F00

#define GROUP_SECTION_INFO 0x7800
#define GROUP_SECTION_FILE 0x7801
#define GROUP_LOCATION_ENTRY 0x7900

#define WAVE_SOUND_SECTION_INFO 0x6800
#define WAVE_SOUND_WAVE_ID_LIST 0x0100
#define WAVE_SOUND_DATA_TABLE 0x0101
#define WAVE_SOUND_DATA_ENTRY 0x4900
#define WAVE_SOUND_NOTE_TABLE 0x0101
#define WAVE_SOUND_NOTE_ENTRY 0x4902

#define WAVE_ARCHIVE_SECTION_INFO 0x6800
#define WAVE_ARCHIVE_SECTION_FILE 0x6801

#define WAVE_SECTION_INFO 0x7000
#define WAVE_SECTION_DATA 0x7001
#define WAVE_CHANNEL_ENTRY 0x7100
#define WAVE_ADPCM_INFO 0x0300
/** Size of the wave information before its channel table. */
#define WAVE_INFO_SIZE 20

#define WAVE_FORMAT_PCM8 0
#define WAVE_FORMAT_PCM16 1
#define WAVE_FORMAT_DSP_ADPCM 2

/** Item ids hold their type in their top 8 bits and their index in the others. */
#define ITEM_TYPE_SHIFT 24
#define ITEM_INDEX_MASK 0xFFFFFF
#define ITEM_TYPE_SOUND 1
#define ITEM_TYPE_WAVE_ARCHIVE 5

#define INVALID_OFFSET 0xFFFFFFFFu
#define INVALID_TYPE 0xFFFF

/** Longest wave decoded, so that a broken file cannot ask for gigabytes. */
#define MAX_SAMPLE_COUNT (48000 * 10)
#define MAX_CHANNEL_COUNT 2

/**
 * @brief File inside the archive, read with offsets relative to its own start.
 */
typedef struct {
    const SoundArchive *archive;
    uint32_t base;
} Block;

/**
 * @brief Reads bytes of a block.
 * @param block Block to read.
 * @param offset Position in the block.
 * @param buffer Buffer receiving the bytes.
 * @param size Number of bytes.
 * @return true if every byte could be read.
 */
static bool read_bytes(Block block, uint32_t offset, void *buffer, size_t size) {
    if (fseek(block.archive->file, (long)(block.base + offset), SEEK_SET) != 0) return false;

    return fread(buffer, 1, size, block.archive->file) == size;
}

/**
 * @brief Reads a little-endian 16-bit value.
 * @param block Block to read.
 * @param offset Position in the block.
 * @param value Value read.
 * @return true on success.
 */
static bool read_u16(Block block, uint32_t offset, uint16_t *value) {
    uint8_t bytes[2];
    if (!read_bytes(block, offset, bytes, sizeof(bytes))) return false;

    *value = (uint16_t)(bytes[0] | bytes[1] << 8);
    return true;
}

/**
 * @brief Reads a little-endian 32-bit value.
 * @param block Block to read.
 * @param offset Position in the block.
 * @param value Value read.
 * @return true on success.
 */
static bool read_u32(Block block, uint32_t offset, uint32_t *value) {
    uint8_t bytes[4];
    if (!read_bytes(block, offset, bytes, sizeof(bytes))) return false;

    *value = (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
    return true;
}

/**
 * @brief Reads a reference: its type and its offset.
 * @param block Block to read.
 * @param offset Position of the reference.
 * @param type Type read.
 * @param target Offset read, still relative to what holds the reference.
 * @return true on success.
 */
static bool read_reference(Block block, uint32_t offset, uint16_t *type, uint32_t *target) {
    return read_u16(block, offset, type) && read_u32(block, offset + 4, target);
}

/**
 * @brief Finds a section of a file from the list of its header, after checking the magic of the file.
 * @param block File to search.
 * @param magic Magic the file must start with.
 * @param type Type of the section.
 * @param section Position of the section in the file.
 * @return true if the section is found.
 */
static bool find_section(Block block, const char *magic, uint16_t type, uint32_t *section) {
    char file_magic[4];
    uint16_t byte_order = 0;
    uint16_t section_count = 0;
    if (!read_bytes(block, 0, file_magic, sizeof(file_magic)) || memcmp(file_magic, magic, sizeof(file_magic)) != 0) return false;
    if (!read_u16(block, HEADER_BYTE_ORDER, &byte_order) || byte_order != BYTE_ORDER_LITTLE) return false;
    if (!read_u16(block, HEADER_SECTION_COUNT, &section_count)) return false;

    for (uint32_t index = 0; index < section_count; index++) {
        uint16_t section_type = 0;
        if (!read_reference(block, HEADER_SECTIONS + index * SIZED_REFERENCE_SIZE, &section_type, section)) return false;
        if (section_type == type) return true;
    }

    return false;
}

/**
 * @brief Finds a reference in the list that opens a section, and resolves it.
 * @param block File to search.
 * @param section Position of the section.
 * @param type Type of the reference.
 * @param target Position the reference points to.
 * @return true if the reference is found.
 */
static bool find_section_reference(Block block, uint32_t section, uint16_t type, uint32_t *target) {
    uint32_t list = section + SECTION_HEADER_SIZE;
    for (uint32_t index = 0; index < MAX_SCANNED_REFERENCES; index++) {
        uint16_t reference_type = 0;
        uint32_t offset = 0;
        if (!read_reference(block, list + index * REFERENCE_SIZE, &reference_type, &offset)) return false;
        if (reference_type != type) continue;

        *target = list + offset;
        return true;
    }

    return false;
}

/**
 * @brief Gets an entry of a table: a count followed by references relative to the table.
 * @param block File holding the table.
 * @param table Position of the table.
 * @param index Index of the entry.
 * @param type Type the reference must have.
 * @param entry Position of the entry.
 * @return true if the entry exists and has the right type.
 */
static bool get_table_entry(Block block, uint32_t table, uint32_t index, uint16_t type, uint32_t *entry) {
    uint32_t count = 0;
    uint16_t reference_type = 0;
    uint32_t offset = 0;
    if (!read_u32(block, table, &count) || index >= count) return false;
    if (!read_reference(block, table + 4 + index * REFERENCE_SIZE, &reference_type, &offset) || reference_type != type) return false;

    *entry = table + offset;
    return true;
}

/**
 * @brief Gets an entry of a table of sized references.
 * @param block File holding the table.
 * @param table Position of the table.
 * @param index Index of the entry.
 * @param type Type the reference must have.
 * @param offset Offset of the entry, still relative to the table.
 * @param size Size of the entry.
 * @return true if the entry exists and has the right type.
 */
static bool get_table_block(Block block, uint32_t table, uint32_t index, uint16_t type, uint32_t *offset, uint32_t *size) {
    uint32_t count = 0;
    uint16_t reference_type = 0;
    uint32_t position = table + 4 + index * SIZED_REFERENCE_SIZE;
    if (!read_u32(block, table, &count) || index >= count) return false;
    if (!read_reference(block, position, &reference_type, offset) || reference_type != type) return false;

    return read_u32(block, position + 8, size);
}

/**
 * @brief Gets the whole archive as a block.
 * @param archive Archive.
 * @return The block.
 */
static Block get_root(const SoundArchive *archive) {
    return (Block){ archive, 0 };
}

/**
 * @brief Finds a file stored directly in the archive.
 * @param archive Archive.
 * @param file_index Index of the file in the file table.
 * @param position Position of the file in the archive.
 * @return true if the file is in the archive itself, false when it is external or stored in a group.
 */
static bool find_internal_file(const SoundArchive *archive, uint32_t file_index, uint32_t *position) {
    Block root = get_root(archive);
    uint32_t entry = 0;
    uint16_t type = 0;
    uint32_t location = 0;
    if (!get_table_entry(root, archive->file_table, file_index, REFERENCE_FILE_ENTRY, &entry)) return false;
    if (!read_reference(root, entry, &type, &location) || type != REFERENCE_INTERNAL_FILE) return false;

    uint16_t block_type = 0;
    uint32_t offset = 0;
    if (!read_reference(root, entry + location, &block_type, &offset)) return false;
    if (block_type == INVALID_TYPE || offset == INVALID_OFFSET) return false;

    *position = archive->file_section + SECTION_HEADER_SIZE + offset;
    return true;
}

/**
 * @brief Looks for a file in one group of the archive.
 * @param archive Archive.
 * @param group Position of the group file in the archive.
 * @param file_index Index of the file in the file table.
 * @param position Position of the file in the archive.
 * @return true if the group holds the file.
 */
static bool find_file_in_group(const SoundArchive *archive, uint32_t group, uint32_t file_index, uint32_t *position) {
    Block block = { archive, group };
    uint32_t info = 0;
    uint32_t files = 0;
    uint32_t count = 0;
    if (!find_section(block, "FGRP", GROUP_SECTION_INFO, &info) || !find_section(block, "FGRP", GROUP_SECTION_FILE, &files)) return false;

    uint32_t table = info + SECTION_HEADER_SIZE;
    if (!read_u32(block, table, &count)) return false;

    for (uint32_t index = 0; index < count; index++) {
        uint32_t entry = 0;
        uint32_t entry_file = 0;
        uint16_t type = 0;
        uint32_t offset = 0;
        if (!get_table_entry(block, table, index, GROUP_LOCATION_ENTRY, &entry)) return false;
        if (!read_u32(block, entry, &entry_file) || entry_file != file_index) continue;
        if (!read_reference(block, entry + 4, &type, &offset) || type != REFERENCE_FILE_BLOCK) return false;

        *position = group + files + SECTION_HEADER_SIZE + offset;
        return true;
    }

    return false;
}

/**
 * @brief Finds a file, in the archive itself or in one of its groups.
 * @param archive Archive.
 * @param file_index Index of the file in the file table.
 * @param position Position of the file in the archive.
 * @return true if the file is found.
 */
static bool find_file(const SoundArchive *archive, uint32_t file_index, uint32_t *position) {
    if (find_internal_file(archive, file_index, position)) return true;

    // A file left out of the archive is often packed in a group, itself stored in the archive
    Block root = get_root(archive);
    uint32_t group_count = 0;
    if (!read_u32(root, archive->group_table, &group_count)) return false;

    for (uint32_t index = 0; index < group_count; index++) {
        uint32_t entry = 0;
        uint32_t group_file = 0;
        uint32_t group = 0;
        if (!get_table_entry(root, archive->group_table, index, REFERENCE_GROUP_ENTRY, &entry)) continue;
        if (!read_u32(root, entry, &group_file) || !find_internal_file(archive, group_file, &group)) continue;
        if (find_file_in_group(archive, group, file_index, position)) return true;
    }

    return false;
}

/**
 * @brief Finds the item id of a name with the search tree of the archive.
 * @param archive Archive.
 * @param name Name to look for.
 * @param item_id Item id of the name.
 * @return true if the name is in the archive.
 */
static bool find_item(const SoundArchive *archive, const char *name, uint32_t *item_id) {
    Block root = get_root(archive);
    uint32_t node_index = 0;
    uint32_t node_count = 0;
    if (!read_u32(root, archive->string_tree, &node_index) || !read_u32(root, archive->string_tree + 4, &node_count)) return false;

    // Each inner node tests one bit of the name; leaves hold the string index and the item id
    size_t length = strlen(name);
    uint32_t nodes = archive->string_tree + 8;
    const uint32_t node_size = 20;
    uint32_t string_index = 0;
    for (uint32_t step = 0; step < node_count && node_index < node_count; step++) {
        uint32_t node = nodes + node_index * node_size;
        uint16_t is_leaf = 0;
        uint16_t bit = 0;
        if (!read_u16(root, node, &is_leaf) || !read_u16(root, node + 2, &bit)) return false;

        if (is_leaf) {
            if (!read_u32(root, node + 12, &string_index) || !read_u32(root, node + 16, item_id)) return false;

            char found[SOUND_ARCHIVE_NAME_LENGTH];
            return sound_archive_get_name(archive, (int)string_index, found) && strcmp(found, name) == 0;
        }

        unsigned char character = bit / 8 < length ? (unsigned char)name[bit / 8] : 0;
        bool is_right = (character >> (7 - bit % 8)) & 1;
        if (!read_u32(root, node + (is_right ? 8 : 4), &node_index)) return false;
    }

    return false;
}

/**
 * @brief Decodes one channel of a wave.
 * @param block Wave file.
 * @param data_start Position of the sample data of the wave.
 * @param channel_table Position of the channel table.
 * @param channel Index of the channel.
 * @param format Sample format.
 * @param sample_count Number of samples.
 * @param samples Buffer receiving the samples.
 * @return true on success.
 */
static bool decode_channel(
    Block block,
    uint32_t data_start,
    uint32_t channel_table,
    uint32_t channel,
    uint8_t format,
    uint32_t sample_count,
    int16_t *samples
) {
    uint32_t entry = 0;
    uint16_t data_type = 0;
    uint32_t data_offset = 0;
    if (!get_table_entry(block, channel_table, channel, WAVE_CHANNEL_ENTRY, &entry)) return false;
    if (!read_reference(block, entry, &data_type, &data_offset) || data_type != REFERENCE_FILE_BLOCK) return false;

    uint32_t data_position = data_start + data_offset;
    uint32_t data_size = format == WAVE_FORMAT_DSP_ADPCM ? dsp_adpcm_get_data_size(sample_count)
        : format == WAVE_FORMAT_PCM16 ? sample_count * 2
        : sample_count;
    uint8_t *data = malloc(data_size);
    if (data == NULL) return false;

    bool is_read = read_bytes(block, data_position, data, data_size);
    if (is_read && format == WAVE_FORMAT_DSP_ADPCM) {
        uint16_t adpcm_type = 0;
        uint32_t adpcm_offset = 0;
        DspAdpcmChannel decoder = { 0 };
        is_read = read_reference(block, entry + REFERENCE_SIZE, &adpcm_type, &adpcm_offset) && adpcm_type == WAVE_ADPCM_INFO;
        for (int index = 0; is_read && index < DSP_ADPCM_COEFFICIENT_COUNT; index++) {
            uint16_t coefficient = 0;
            is_read = read_u16(block, entry + adpcm_offset + index * 2, &coefficient);
            decoder.coefficients[index] = (int16_t)coefficient;
        }

        // The first context follows the coefficients: header, then the two previous samples
        uint16_t history1 = 0;
        uint16_t history2 = 0;
        uint32_t context = entry + adpcm_offset + DSP_ADPCM_COEFFICIENT_COUNT * 2;
        is_read = is_read && read_u16(block, context + 2, &history1) && read_u16(block, context + 4, &history2);
        decoder.history1 = (int16_t)history1;
        decoder.history2 = (int16_t)history2;
        if (is_read) dsp_adpcm_decode(&decoder, data, samples, sample_count);
    } else if (is_read && format == WAVE_FORMAT_PCM16) {
        for (uint32_t index = 0; index < sample_count; index++) samples[index] = (int16_t)(data[index * 2] | data[index * 2 + 1] << 8);
    } else if (is_read) {
        for (uint32_t index = 0; index < sample_count; index++) samples[index] = (int16_t)((int8_t)data[index] * 256);
    }

    free(data);
    return is_read;
}

/**
 * @brief Decodes a wave file, mixing its first two channels into one.
 * @param archive Archive.
 * @param position Position of the wave file in the archive.
 * @param wave Wave to fill.
 * @return true on success.
 */
static bool decode_wave(const SoundArchive *archive, uint32_t position, SoundWave *wave) {
    Block block = { archive, position };
    uint32_t info = 0;
    uint32_t data = 0;
    if (!find_section(block, "FWAV", WAVE_SECTION_INFO, &info) || !find_section(block, "FWAV", WAVE_SECTION_DATA, &data)) return false;

    uint8_t format = 0;
    uint32_t sample_rate = 0;
    uint32_t sample_count = 0;
    uint32_t channel_count = 0;
    uint32_t wave_info = info + SECTION_HEADER_SIZE;
    uint32_t channel_table = wave_info + WAVE_INFO_SIZE;
    if (!read_bytes(block, wave_info, &format, 1) || format > WAVE_FORMAT_DSP_ADPCM) return false;
    if (!read_u32(block, wave_info + 4, &sample_rate) || !read_u32(block, wave_info + 12, &sample_count)) return false;
    if (!read_u32(block, channel_table, &channel_count) || channel_count == 0) return false;
    if (sample_rate == 0 || sample_count == 0 || sample_count > MAX_SAMPLE_COUNT) return false;

    if (channel_count > MAX_CHANNEL_COUNT) channel_count = MAX_CHANNEL_COUNT;
    int16_t *channels[MAX_CHANNEL_COUNT] = { NULL, NULL };
    bool is_decoded = true;
    for (uint32_t channel = 0; channel < channel_count && is_decoded; channel++) {
        channels[channel] = malloc(sample_count * sizeof(int16_t));
        is_decoded = channels[channel] != NULL
            && decode_channel(block, data + SECTION_HEADER_SIZE, channel_table, channel, format, sample_count, channels[channel]);
    }

    // A stereo effect becomes mono: the interface plays every effect in the middle
    if (is_decoded && channel_count == 2) {
        for (uint32_t index = 0; index < sample_count; index++) channels[0][index] = (int16_t)((channels[0][index] + channels[1][index]) / 2);
    }

    free(channels[1]);
    if (!is_decoded) {
        free(channels[0]);
        return false;
    }

    wave->samples = channels[0];
    wave->sample_count = (int)sample_count;
    wave->sample_rate = (int)sample_rate;
    return true;
}

/**
 * @brief Finds the wave archive and the index of the wave a wave sound plays.
 * @param archive Archive.
 * @param wave_sound Position of the wave sound file (BFWSD) in the archive.
 * @param sound_index Index of the sound in the wave sound file.
 * @param wave_archive_index Index of the wave archive in the archive.
 * @param wave_index Index of the wave in the wave archive.
 * @return true on success.
 */
static bool find_wave_of_sound(
    const SoundArchive *archive,
    uint32_t wave_sound,
    uint32_t sound_index,
    uint32_t *wave_archive_index,
    uint32_t *wave_index
) {
    Block block = { archive, wave_sound };
    uint32_t info = 0;
    uint32_t wave_ids = 0;
    uint32_t sound_data_table = 0;
    if (!find_section(block, "FWSD", WAVE_SOUND_SECTION_INFO, &info)) return false;
    if (!find_section_reference(block, info, WAVE_SOUND_WAVE_ID_LIST, &wave_ids)) return false;
    if (!find_section_reference(block, info, WAVE_SOUND_DATA_TABLE, &sound_data_table)) return false;

    // The sound data points to its notes, the first note to an entry of the wave id list
    uint32_t sound_data = 0;
    uint16_t note_table_type = 0;
    uint32_t note_table_offset = 0;
    uint32_t note = 0;
    uint32_t wave_id_index = 0;
    uint32_t wave_id_count = 0;
    if (!get_table_entry(block, sound_data_table, sound_index, WAVE_SOUND_DATA_ENTRY, &sound_data)) return false;
    if (!read_reference(block, sound_data + REFERENCE_SIZE * 2, &note_table_type, &note_table_offset)) return false;
    if (note_table_type != WAVE_SOUND_NOTE_TABLE) return false;
    if (!get_table_entry(block, sound_data + note_table_offset, 0, WAVE_SOUND_NOTE_ENTRY, &note)) return false;
    if (!read_u32(block, note, &wave_id_index)) return false;
    if (!read_u32(block, wave_ids, &wave_id_count) || wave_id_index >= wave_id_count) return false;

    uint32_t item_id = 0;
    uint32_t wave_id = wave_ids + 4 + wave_id_index * 8;
    if (!read_u32(block, wave_id, &item_id) || !read_u32(block, wave_id + 4, wave_index)) return false;
    if (item_id >> ITEM_TYPE_SHIFT != ITEM_TYPE_WAVE_ARCHIVE) return false;

    *wave_archive_index = item_id & ITEM_INDEX_MASK;
    return true;
}

/**
 * @brief Finds a wave in a wave archive.
 * @param archive Archive.
 * @param wave_archive_index Index of the wave archive in the archive.
 * @param wave_index Index of the wave in the wave archive.
 * @param position Position of the wave file in the archive.
 * @return true on success.
 */
static bool find_wave_file(const SoundArchive *archive, uint32_t wave_archive_index, uint32_t wave_index, uint32_t *position) {
    Block root = get_root(archive);
    uint32_t entry = 0;
    uint32_t file_index = 0;
    uint32_t wave_archive = 0;
    if (!get_table_entry(root, archive->wave_archive_table, wave_archive_index, REFERENCE_WAVE_ARCHIVE_ENTRY, &entry)) return false;
    if (!read_u32(root, entry, &file_index) || !find_file(archive, file_index, &wave_archive)) return false;

    Block block = { archive, wave_archive };
    uint32_t info = 0;
    uint32_t files = 0;
    uint32_t offset = 0;
    uint32_t size = 0;
    if (!find_section(block, "FWAR", WAVE_ARCHIVE_SECTION_INFO, &info) || !find_section(block, "FWAR", WAVE_ARCHIVE_SECTION_FILE, &files)) return false;
    if (!get_table_block(block, info + SECTION_HEADER_SIZE, wave_index, REFERENCE_FILE_BLOCK, &offset, &size)) return false;

    *position = wave_archive + files + SECTION_HEADER_SIZE + offset;
    return true;
}

bool sound_archive_open(SoundArchive *archive, const char *path) {
    *archive = (SoundArchive){ 0 };
    archive->file = fopen(path, "rb");
    if (archive->file == NULL) return false;

    Block root = get_root(archive);
    uint32_t strg = 0;
    uint32_t info = 0;
    bool is_valid = find_section(root, "FSAR", SECTION_STRG, &strg)
        && find_section(root, "FSAR", SECTION_INFO, &info)
        && find_section(root, "FSAR", SECTION_FILE, &archive->file_section)
        && find_section_reference(root, strg, REFERENCE_STRING_TABLE, &archive->string_table)
        && find_section_reference(root, strg, REFERENCE_STRING_TREE, &archive->string_tree)
        && find_section_reference(root, info, REFERENCE_SOUND_TABLE, &archive->sound_table)
        && find_section_reference(root, info, REFERENCE_WAVE_ARCHIVE_TABLE, &archive->wave_archive_table)
        && find_section_reference(root, info, REFERENCE_GROUP_TABLE, &archive->group_table)
        && find_section_reference(root, info, REFERENCE_FILE_TABLE, &archive->file_table);

    if (!is_valid) sound_archive_close(archive);
    return is_valid;
}

void sound_archive_close(SoundArchive *archive) {
    if (archive->file != NULL) fclose(archive->file);
    archive->file = NULL;
}

bool sound_archive_get_name(const SoundArchive *archive, int index, char *buffer) {
    Block root = get_root(archive);
    uint32_t offset = 0;
    uint32_t size = 0;
    if (index < 0 || !get_table_block(root, archive->string_table, (uint32_t)index, REFERENCE_STRING_ENTRY, &offset, &size)) return false;

    size_t length = size < SOUND_ARCHIVE_NAME_LENGTH ? size : SOUND_ARCHIVE_NAME_LENGTH - 1;
    if (!read_bytes(root, archive->string_table + offset, buffer, length)) return false;

    buffer[length] = '\0';
    return true;
}

bool sound_archive_load_wave(const SoundArchive *archive, const char *name, SoundWave *wave) {
    *wave = (SoundWave){ 0 };
    Block root = get_root(archive);
    uint32_t item_id = 0;
    if (!find_item(archive, name, &item_id) || item_id >> ITEM_TYPE_SHIFT != ITEM_TYPE_SOUND) return false;

    // The sound entry gives its wave sound file and, for a wave sound, the index of the sound inside it
    uint32_t entry = 0;
    uint32_t file_index = 0;
    uint16_t detail_type = 0;
    uint32_t detail_offset = 0;
    uint32_t sound_index = 0;
    if (!get_table_entry(root, archive->sound_table, item_id & ITEM_INDEX_MASK, REFERENCE_SOUND_ENTRY, &entry)) return false;
    if (!read_u32(root, entry, &file_index)) return false;
    if (!read_reference(root, entry + 12, &detail_type, &detail_offset) || detail_type != REFERENCE_WAVE_SOUND) return false;
    if (!read_u32(root, entry + detail_offset, &sound_index)) return false;

    uint32_t wave_sound = 0;
    uint32_t wave_archive_index = 0;
    uint32_t wave_index = 0;
    uint32_t wave_file = 0;
    return find_file(archive, file_index, &wave_sound)
        && find_wave_of_sound(archive, wave_sound, sound_index, &wave_archive_index, &wave_index)
        && find_wave_file(archive, wave_archive_index, wave_index, &wave_file)
        && decode_wave(archive, wave_file, wave);
}

void sound_wave_free(SoundWave *wave) {
    free(wave->samples);
    *wave = (SoundWave){ 0 };
}
