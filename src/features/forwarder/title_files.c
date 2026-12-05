#include "features/forwarder/title_files.h"

#include <string.h>

#define CNMT_TYPE_APPLICATION 0x80
#define CNMT_HEADER_SIZE 0x20
#define CNMT_APPLICATION_HEADER_SIZE 0x10
#define CNMT_PACKAGED_CONTENT_INFO_SIZE 0x38

/** Patches of an application have its id with this bit set. */
#define PATCH_ID_FLAG 0x800

// Offsets in an NPDM
#define NPDM_MAGIC "META"
#define NPDM_ACI_OFFSET 0x70
#define NPDM_ACID_OFFSET 0x78
#define ACI_MAGIC "ACI0"
#define ACI_PROGRAM_ID 0x10
#define ACID_MAGIC "ACID"
/** The ACID starts with its signature and public key, 0x100 bytes each. */
#define ACID_BODY 0x200
#define ACID_PROGRAM_ID_MIN (ACID_BODY + 0x10)
#define ACID_PROGRAM_ID_MAX (ACID_BODY + 0x18)

// Offsets in a NACP
#define NACP_STARTUP_USER_ACCOUNT 0x3025
#define NACP_SUPPORTED_LANGUAGE_FLAG 0x302C
#define NACP_PRESENCE_GROUP_ID 0x3038
#define NACP_SAVE_DATA_OWNER_ID 0x3078
/** From the user account save data size to the BCAT storage size: 5 sizes of 8 bytes. */
#define NACP_SAVE_SIZES 0x3080
#define NACP_SAVE_SIZES_LENGTH 0x28
#define NACP_LOGO_TYPE 0x30F0
#define NACP_LOGO_HANDLING 0x30F1
/** From the largest user account save data size to the cache storage index: sizes the title may grow to. */
#define NACP_SAVE_SIZES_MAX 0x3148
#define NACP_SAVE_SIZES_MAX_LENGTH 0x42

/** Values of the startup user account: none, or the user selector of the console. */
#define STARTUP_USER_ACCOUNT_NONE 0
#define STARTUP_USER_ACCOUNT_REQUIRED 1

/** The system shows the logo section at startup, or the title takes care of it (and shows none). */
#define LOGO_HANDLING_AUTO 0
#define LOGO_HANDLING_MANUAL 1
/** Kind of logo shown: the plain one, without the "Licensed by" mention. */
#define LOGO_TYPE_NINTENDO 2

#define LANGUAGE_AMERICAN_ENGLISH 0

void title_content_describe(TitleContent *content, const uint8_t *nca, size_t size) {
    sha256_calculate(nca, size, content->hash);
    memcpy(content->content_id, content->hash, CONTENT_ID_SIZE);
    content->size = size;
}

bool cnmt_build(uint64_t application_id, const TitleContent *contents, int count, ByteBuffer *out) {
    byte_buffer_append_u64(out, application_id);
    // Version, type, platform, then the size of the application header
    byte_buffer_append_u32(out, 0);
    uint8_t type_and_platform[2] = { CNMT_TYPE_APPLICATION, 0 };
    byte_buffer_append(out, type_and_platform, sizeof(type_and_platform));
    byte_buffer_append_u16(out, CNMT_APPLICATION_HEADER_SIZE);
    byte_buffer_append_u16(out, (uint16_t)count);
    // Content meta count, attributes, reserved, required download system version, reserved
    byte_buffer_append_zeros(out, CNMT_HEADER_SIZE - 0x12);

    byte_buffer_append_u64(out, application_id | PATCH_ID_FLAG);
    // Required system version, required application version
    byte_buffer_append_zeros(out, 8);

    for (int index = 0; index < count; index++) {
        uint8_t info[CNMT_PACKAGED_CONTENT_INFO_SIZE] = { 0 };
        memcpy(info, contents[index].hash, SHA256_SIZE);
        memcpy(info + 0x20, contents[index].content_id, CONTENT_ID_SIZE);
        // The size takes 6 bytes
        for (int byte = 0; byte < 6; byte++) info[0x30 + byte] = (uint8_t)(contents[index].size >> (byte * 8));
        info[0x36] = (uint8_t)contents[index].type;
        byte_buffer_append(out, info, sizeof(info));
    }

    // Digest, only checked on development consoles
    byte_buffer_append_zeros(out, SHA256_SIZE);
    return !out->is_failed;
}

/**
 * @brief Checks that a part of a file fits in it and starts with a magic.
 * @param file Bytes of the file.
 * @param size Size of the file.
 * @param offset Offset of the part.
 * @param part_size Bytes needed from the part.
 * @param magic The 4 letters the part starts with.
 * @return true if the part is valid.
 */
static bool is_part_valid(const uint8_t *file, size_t size, size_t offset, size_t part_size, const char *magic) {
    return offset + part_size <= size && memcmp(file + offset, magic, 4) == 0;
}

bool npdm_set_program_id(uint8_t *npdm, size_t size, uint64_t program_id) {
    if (!is_part_valid(npdm, size, 0, NPDM_ACID_OFFSET + 4, NPDM_MAGIC)) return false;

    size_t aci = byte_read_u32(npdm + NPDM_ACI_OFFSET);
    size_t acid = byte_read_u32(npdm + NPDM_ACID_OFFSET);
    if (!is_part_valid(npdm, size, aci, ACI_PROGRAM_ID + 8, ACI_MAGIC)) return false;
    if (!is_part_valid(npdm, size, acid + ACID_BODY, ACID_PROGRAM_ID_MAX + 8 - ACID_BODY, ACID_MAGIC)) return false;

    byte_write_u64(npdm + aci + ACI_PROGRAM_ID, program_id);
    byte_write_u64(npdm + acid + ACID_PROGRAM_ID_MIN, program_id);
    byte_write_u64(npdm + acid + ACID_PROGRAM_ID_MAX, program_id);
    return true;
}

/**
 * @brief Copies the first language entry that has a name into the American English entry, when that one is empty.
 * @param nacp Bytes of the NACP.
 */
static void fill_american_english_entry(uint8_t *nacp) {
    uint8_t *english = nacp + LANGUAGE_AMERICAN_ENGLISH * NACP_LANGUAGE_ENTRY_SIZE;
    if (english[0] != '\0') return;

    for (int language = 0; language < NACP_LANGUAGE_COUNT; language++) {
        const uint8_t *entry = nacp + language * NACP_LANGUAGE_ENTRY_SIZE;
        if (entry[0] == '\0') continue;

        memcpy(english, entry, NACP_LANGUAGE_ENTRY_SIZE);
        return;
    }
}

void nacp_prepare_for_forwarder(uint8_t *nacp, uint64_t application_id, const char *name, bool is_user_selected_at_launch, bool has_startup_logo) {
    fill_american_english_entry(nacp);
    byte_write_u32(nacp + NACP_SUPPORTED_LANGUAGE_FLAG, 1u << LANGUAGE_AMERICAN_ENGLISH);

    // A name too long for the field is cut, always ending with its terminator
    if (name != NULL && name[0] != '\0') {
        char *english_name = (char *)nacp + LANGUAGE_AMERICAN_ENGLISH * NACP_LANGUAGE_ENTRY_SIZE;
        memset(english_name, 0, NACP_NAME_LENGTH);
        strncpy(english_name, name, NACP_NAME_LENGTH - 1);
    }

    nacp[NACP_STARTUP_USER_ACCOUNT] = is_user_selected_at_launch ? STARTUP_USER_ACCOUNT_REQUIRED : STARTUP_USER_ACCOUNT_NONE;
    nacp[NACP_LOGO_TYPE] = LOGO_TYPE_NINTENDO;
    nacp[NACP_LOGO_HANDLING] = has_startup_logo ? LOGO_HANDLING_AUTO : LOGO_HANDLING_MANUAL;
    byte_write_u64(nacp + NACP_PRESENCE_GROUP_ID, application_id);
    byte_write_u64(nacp + NACP_SAVE_DATA_OWNER_ID, application_id);
    memset(nacp + NACP_SAVE_SIZES, 0, NACP_SAVE_SIZES_LENGTH);
    memset(nacp + NACP_SAVE_SIZES_MAX, 0, NACP_SAVE_SIZES_MAX_LENGTH);
}
