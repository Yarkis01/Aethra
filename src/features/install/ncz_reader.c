#include "features/install/ncz_reader.h"

#include <stdlib.h>
#include <string.h>

#include <zstd.h>

#include "shared/aes128_ctr.h"
#include "shared/logger.h"

#define MAGIC_SIZE 8
#define SECTION_MAGIC "NCZSECTN"
#define BLOCK_MAGIC "NCZBLOCK"
/** The header of the NCA, the section magic and the number of sections. */
#define FIXED_SIZE (NCZ_HEADER_SIZE + MAGIC_SIZE + 8)
#define SECTION_ENTRY_SIZE 0x40
/** An NCA has four sections at most; nsz may add some for the gaps between them. */
#define MAX_SECTIONS 16
/** Header of the block mode, after its magic. */
#define BLOCK_HEADER_SIZE 16
#define BLOCK_TYPE_ZSTD 1
#define MIN_BLOCK_EXPONENT 14
#define MAX_BLOCK_EXPONENT 32

// How a section of the NCA is encrypted
#define CRYPTO_NONE 1
#define CRYPTO_CTR 3
/** Sections of an update, encrypted in CTR mode as well. */
#define CRYPTO_BKTR 4

/** Bytes decompressed at once, encrypted in place, then handed to the output. */
#define WORK_SIZE (1024 * 1024)

/**
 * @brief Step of the reading.
 */
typedef enum {
    /** Header of the NCA, section magic and number of sections. */
    STAGE_HEADER,
    STAGE_SECTIONS,
    /** Eight bytes telling the block mode from a solid zstd stream. */
    STAGE_MODE,
    STAGE_BLOCK_HEADER,
    STAGE_BLOCK_SIZES,
    /** Compressed body of the NCA. */
    STAGE_BODY,
    STAGE_FAILED
} Stage;

/**
 * @brief Part of the NCA and how to encrypt it again.
 */
typedef struct {
    uint64_t offset;
    uint64_t size;
    uint64_t crypto_type;
    uint8_t key[AES128_KEY_SIZE];
    uint8_t counter[AES_BLOCK_SIZE];
} NczSection;

struct NczReader {
    NczOutput output;
    void *context;
    Stage stage;

    /** Headers gathered until they are whole. */
    uint8_t *gather;
    size_t gather_capacity;
    size_t gather_used;
    size_t gather_needed;

    NczSection sections[MAX_SECTIONS];
    int section_count;
    uint64_t nca_size;
    /** Bytes of the NCA handed to the output. */
    uint64_t position;

    /** Section the cipher is set up for, -1 for none, and where in the NCA it stands. */
    int cipher_section;
    uint64_t cipher_position;
    Aes128Ctr cipher;

    ZSTD_DStream *stream;
    uint8_t *work;
    /** The last zstd frame ended: a solid NCZ is whole once its frame ended. */
    bool is_frame_ended;

    // Block mode
    bool is_blocked;
    uint64_t block_size;
    uint32_t block_count;
    uint32_t block_index;
    uint32_t *block_sizes;
    uint64_t block_input_left;
    uint64_t block_output_left;
    /** The block is stored as it is: compressing it gained nothing. */
    bool is_block_raw;
};

/**
 * @brief Reads a little endian number.
 * @param data Bytes.
 * @param size Number of bytes, 8 at most.
 * @return The number.
 */
static uint64_t read_little_endian(const uint8_t *data, int size) {
    uint64_t value = 0;
    for (int index = size - 1; index >= 0; index--) value = (value << 8) | data[index];
    return value;
}

/**
 * @brief Stops the reading after a failure, telling why in the log.
 * @param reader Reader.
 * @param reason Why, for the log.
 * @return false, so that it can be returned at once.
 */
static bool fail(NczReader *reader, const char *reason) {
    if (reader->stage != STAGE_FAILED) LOG_ERROR("NCZ: %s", reason);
    reader->stage = STAGE_FAILED;
    return false;
}

/**
 * @brief Sets how many bytes of headers must be gathered in all.
 * @param reader Reader.
 * @param needed Bytes, counted from the first one gathered.
 * @return false when the memory is short.
 */
static bool expect(NczReader *reader, size_t needed) {
    if (needed > reader->gather_capacity) {
        uint8_t *grown = realloc(reader->gather, needed);
        if (grown == NULL) return fail(reader, "out of memory");

        reader->gather = grown;
        reader->gather_capacity = needed;
    }

    reader->gather_needed = needed;
    return true;
}

/**
 * @brief Gathers the bytes of a header.
 * @param reader Reader.
 * @param data Bytes left, moved past the ones taken.
 * @param size Number of bytes left, lowered.
 * @return true once the header is whole.
 */
static bool gather(NczReader *reader, const uint8_t **data, size_t *size) {
    size_t missing = reader->gather_needed - reader->gather_used;
    size_t taken = *size < missing ? *size : missing;
    memcpy(reader->gather + reader->gather_used, *data, taken);
    reader->gather_used += taken;
    *data += taken;
    *size -= taken;
    return reader->gather_used == reader->gather_needed;
}

/**
 * @brief Finds the section holding a place of the NCA.
 * @param reader Reader.
 * @param position Place in the NCA.
 * @return Index of the section, -1 between two sections.
 */
static int find_section(const NczReader *reader, uint64_t position) {
    for (int index = 0; index < reader->section_count; index++) {
        const NczSection *section = &reader->sections[index];
        if (position >= section->offset && position < section->offset + section->size) return index;
    }

    return -1;
}

/**
 * @brief Finds where the part of the NCA holding a place ends: the end of its section, or the start of the next one.
 * @param reader Reader.
 * @param position Place in the NCA.
 * @param section Section holding it, -1 for none.
 * @return The end.
 */
static uint64_t find_part_end(const NczReader *reader, uint64_t position, int section) {
    if (section >= 0) return reader->sections[section].offset + reader->sections[section].size;

    uint64_t end = reader->nca_size;
    for (int index = 0; index < reader->section_count; index++) {
        if (reader->sections[index].offset > position && reader->sections[index].offset < end) end = reader->sections[index].offset;
    }

    return end;
}

/**
 * @brief Sets the cipher up for a place of a section: the upper half of the counter comes from the section, the lower
 * half is the number of the block of the NCA, big endian.
 * @param reader Reader.
 * @param section Index of the section.
 */
static void start_cipher(NczReader *reader, int section) {
    uint8_t counter[AES_BLOCK_SIZE];
    memcpy(counter, reader->sections[section].counter, AES_BLOCK_SIZE / 2);
    uint64_t block = reader->position / AES_BLOCK_SIZE;
    for (int index = AES_BLOCK_SIZE - 1; index >= AES_BLOCK_SIZE / 2; index--) {
        counter[index] = (uint8_t)block;
        block >>= 8;
    }

    aes128_ctr_init(&reader->cipher, reader->sections[section].key, counter);
    // A place inside a block skips the start of its key stream
    uint8_t skipped[AES_BLOCK_SIZE] = { 0 };
    aes128_ctr_crypt(&reader->cipher, skipped, reader->position % AES_BLOCK_SIZE);
    reader->cipher_section = section;
    reader->cipher_position = reader->position;
}

/**
 * @brief Encrypts decompressed bytes again, section by section, and hands them to the output.
 * @param reader Reader.
 * @param data Bytes following the ones already given, encrypted in place.
 * @param size Number of bytes.
 * @return false when they go past the end of the NCA, or the output stopped the reading.
 */
static bool emit_plain(NczReader *reader, uint8_t *data, size_t size) {
    if (size > reader->nca_size - reader->position) return fail(reader, "more data than the sections hold");

    size_t done = 0;
    while (done < size) {
        int section = find_section(reader, reader->position);
        uint64_t part_end = find_part_end(reader, reader->position, section);
        size_t part = size - done < part_end - reader->position ? size - done : (size_t)(part_end - reader->position);
        uint64_t crypto_type = section >= 0 ? reader->sections[section].crypto_type : CRYPTO_NONE;
        if (crypto_type == CRYPTO_CTR || crypto_type == CRYPTO_BKTR) {
            if (reader->cipher_section != section || reader->cipher_position != reader->position) start_cipher(reader, section);
            aes128_ctr_crypt(&reader->cipher, data + done, part);
            reader->cipher_position += part;
        } else if (crypto_type != CRYPTO_NONE) {
            return fail(reader, "unknown encryption of a section");
        }

        reader->position += part;
        done += part;
    }

    if (!reader->output(reader->context, data, size)) {
        reader->stage = STAGE_FAILED;
        return false;
    }

    return true;
}

/**
 * @brief Reads the sections, then hands the header of the NCA to the output.
 * @param reader Reader, whose sections are gathered.
 * @return false when they are not valid.
 */
static bool read_sections(NczReader *reader) {
    uint64_t previous_end = NCZ_HEADER_SIZE;
    for (int index = 0; index < reader->section_count; index++) {
        const uint8_t *entry = reader->gather + FIXED_SIZE + (size_t)index * SECTION_ENTRY_SIZE;
        NczSection *section = &reader->sections[index];
        section->offset = read_little_endian(entry, 8);
        section->size = read_little_endian(entry + 8, 8);
        section->crypto_type = read_little_endian(entry + 16, 8);
        memcpy(section->key, entry + 32, AES128_KEY_SIZE);
        memcpy(section->counter, entry + 48, AES_BLOCK_SIZE);

        // In order, after the header, without overlapping
        bool is_valid = section->offset >= previous_end && section->size > 0 && section->offset + section->size > section->offset;
        if (!is_valid) return fail(reader, "sections out of order");

        previous_end = section->offset + section->size;
    }

    // The last section ends with the NCA
    reader->nca_size = previous_end;
    if (!reader->output(reader->context, reader->gather, NCZ_HEADER_SIZE)) {
        reader->stage = STAGE_FAILED;
        return false;
    }

    reader->position = NCZ_HEADER_SIZE;
    reader->stage = STAGE_MODE;
    return expect(reader, reader->gather_used + MAGIC_SIZE);
}

/**
 * @brief Decompresses bytes of a zstd stream, handing what comes out to the output.
 * @param reader Reader.
 * @param data Compressed bytes.
 * @param size Number of bytes.
 * @param produced Receives the number of bytes decompressed.
 * @return false when the stream is damaged or needs too much memory.
 */
static bool decompress(NczReader *reader, const uint8_t *data, size_t size, uint64_t *produced) {
    ZSTD_inBuffer input = { data, size, 0 };
    *produced = 0;
    // A full output may hold back more bytes: the stream is called until it gives less
    bool is_output_full = true;
    while (input.pos < input.size || is_output_full) {
        ZSTD_outBuffer output = { reader->work, WORK_SIZE, 0 };
        size_t input_before = input.pos;
        size_t result = ZSTD_decompressStream(reader->stream, &output, &input);
        if (ZSTD_isError(result)) {
            LOG_ERROR("NCZ: zstd: %s", ZSTD_getErrorName(result));
            return fail(reader, "damaged compressed data");
        }

        // A call that moved nothing tells nothing: after a frame that filled the output exactly, it would read as
        // the start of a new frame
        if (output.pos == 0 && input.pos == input_before) break;

        reader->is_frame_ended = result == 0;
        is_output_full = output.pos == output.size;
        *produced += output.pos;
        if (output.pos > 0 && !emit_plain(reader, reader->work, output.pos)) return false;
    }

    return true;
}

/**
 * @brief Sets the next block up: its compressed size, and the size it gives.
 * @param reader Reader.
 * @return false when the block is not valid.
 */
static bool start_block(NczReader *reader) {
    uint64_t left = reader->nca_size - reader->position;
    reader->block_output_left = left < reader->block_size ? left : reader->block_size;
    reader->block_input_left = reader->block_sizes[reader->block_index];
    // nsz keeps a block as it is when compressing it gains nothing
    reader->is_block_raw = reader->block_input_left == reader->block_output_left;
    if (reader->block_input_left == 0) return fail(reader, "empty block");

    return true;
}

/**
 * @brief Checks that a block gave all its bytes, then moves to the next one.
 * @param reader Reader.
 * @return false when the block was cut.
 */
static bool end_block(NczReader *reader) {
    if (reader->block_output_left != 0 || (!reader->is_block_raw && !reader->is_frame_ended)) return fail(reader, "block cut");

    // Each block is a zstd frame of its own
    ZSTD_DCtx_reset(reader->stream, ZSTD_reset_session_only);
    reader->block_index++;
    return reader->block_index == reader->block_count || start_block(reader);
}

/**
 * @brief Reads bytes of the body in block mode.
 * @param reader Reader.
 * @param data Bytes.
 * @param size Number of bytes.
 * @return false when a block is not valid.
 */
static bool feed_blocks(NczReader *reader, const uint8_t *data, size_t size) {
    while (size > 0) {
        if (reader->block_index == reader->block_count) return fail(reader, "data after the last block");

        size_t part = size < reader->block_input_left ? size : (size_t)reader->block_input_left;
        if (reader->is_block_raw) {
            // Copied into the work buffer, as the bytes given are read only
            for (size_t done = 0; done < part;) {
                size_t chunk = part - done < WORK_SIZE ? part - done : WORK_SIZE;
                memcpy(reader->work, data + done, chunk);
                if (!emit_plain(reader, reader->work, chunk)) return false;

                done += chunk;
            }

            reader->block_output_left -= part;
        } else {
            uint64_t produced = 0;
            if (!decompress(reader, data, part, &produced)) return false;
            if (produced > reader->block_output_left) return fail(reader, "block larger than announced");

            reader->block_output_left -= produced;
        }

        reader->block_input_left -= part;
        data += part;
        size -= part;
        if (reader->block_input_left == 0 && !end_block(reader)) return false;
    }

    return true;
}

/**
 * @brief Reads the header of the block mode, then gathers the sizes of the blocks.
 * @param reader Reader, whose block header is gathered.
 * @return false when it is not valid.
 */
static bool read_block_header(NczReader *reader) {
    const uint8_t *header = reader->gather + reader->gather_used - BLOCK_HEADER_SIZE;
    uint8_t type = header[1];
    uint8_t exponent = header[3];
    uint32_t count = (uint32_t)read_little_endian(header + 4, 4);
    uint64_t decompressed_size = read_little_endian(header + 8, 8);
    if (type != BLOCK_TYPE_ZSTD || exponent < MIN_BLOCK_EXPONENT || exponent > MAX_BLOCK_EXPONENT) return fail(reader, "unknown block mode");

    reader->block_size = (uint64_t)1 << exponent;
    uint64_t expected_count = (decompressed_size + reader->block_size - 1) / reader->block_size;
    if (decompressed_size != reader->nca_size - NCZ_HEADER_SIZE || count == 0 || count != expected_count) return fail(reader, "blocks do not match the sections");

    reader->block_count = count;
    reader->block_sizes = malloc((size_t)count * sizeof(uint32_t));
    if (reader->block_sizes == NULL) return fail(reader, "out of memory");

    reader->stage = STAGE_BLOCK_SIZES;
    return expect(reader, reader->gather_used + (size_t)count * sizeof(uint32_t));
}

/**
 * @brief Handles a header once it is whole.
 * @param reader Reader.
 * @return false when it is not valid.
 */
static bool handle_header(NczReader *reader) {
    switch (reader->stage) {
    case STAGE_HEADER: {
        if (memcmp(reader->gather + NCZ_HEADER_SIZE, SECTION_MAGIC, MAGIC_SIZE) != 0) return fail(reader, "no section table");

        uint64_t count = read_little_endian(reader->gather + NCZ_HEADER_SIZE + MAGIC_SIZE, 8);
        if (count == 0 || count > MAX_SECTIONS) return fail(reader, "wrong number of sections");

        reader->section_count = (int)count;
        reader->stage = STAGE_SECTIONS;
        return expect(reader, FIXED_SIZE + (size_t)count * SECTION_ENTRY_SIZE);
    }
    case STAGE_SECTIONS:
        return read_sections(reader);
    case STAGE_MODE: {
        const uint8_t *magic = reader->gather + reader->gather_used - MAGIC_SIZE;
        if (memcmp(magic, BLOCK_MAGIC, MAGIC_SIZE) == 0) {
            reader->is_blocked = true;
            reader->stage = STAGE_BLOCK_HEADER;
            return expect(reader, reader->gather_used + BLOCK_HEADER_SIZE);
        }

        // A solid NCZ: these bytes already start the zstd stream
        reader->stage = STAGE_BODY;
        uint64_t produced = 0;
        return decompress(reader, magic, MAGIC_SIZE, &produced);
    }
    case STAGE_BLOCK_HEADER:
        return read_block_header(reader);
    case STAGE_BLOCK_SIZES: {
        const uint8_t *sizes = reader->gather + reader->gather_used - (size_t)reader->block_count * sizeof(uint32_t);
        for (uint32_t index = 0; index < reader->block_count; index++) reader->block_sizes[index] = (uint32_t)read_little_endian(sizes + index * 4, 4);

        reader->stage = STAGE_BODY;
        return start_block(reader);
    }
    default:
        return fail(reader, "unexpected header");
    }
}

NczReader *ncz_reader_create(NczOutput output, void *context) {
    NczReader *reader = calloc(1, sizeof(NczReader));
    if (reader == NULL) return NULL;

    reader->output = output;
    reader->context = context;
    reader->cipher_section = -1;
    reader->stage = STAGE_HEADER;
    reader->work = malloc(WORK_SIZE);
    reader->stream = ZSTD_createDStream();
    if (reader->work == NULL || reader->stream == NULL || !expect(reader, FIXED_SIZE)) {
        ncz_reader_free(reader);
        return NULL;
    }

    return reader;
}

bool ncz_reader_feed(NczReader *reader, const uint8_t *data, size_t size) {
    while (size > 0 && reader->stage != STAGE_FAILED) {
        if (reader->stage == STAGE_BODY) {
            uint64_t produced = 0;
            return reader->is_blocked ? feed_blocks(reader, data, size) : decompress(reader, data, size, &produced);
        }

        if (gather(reader, &data, &size) && !handle_header(reader)) return false;
    }

    return reader->stage != STAGE_FAILED;
}

uint64_t ncz_reader_get_size(const NczReader *reader) {
    return reader->nca_size;
}

bool ncz_reader_is_complete(const NczReader *reader) {
    if (reader->stage != STAGE_BODY || reader->position != reader->nca_size) return false;

    return reader->is_blocked ? reader->block_index == reader->block_count : reader->is_frame_ended;
}

void ncz_reader_free(NczReader *reader) {
    if (reader == NULL) return;

    ZSTD_freeDStream(reader->stream);
    free(reader->work);
    free(reader->gather);
    free(reader->block_sizes);
    free(reader);
}
