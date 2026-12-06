#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include "features/transfers/mtp_session.h"
#include "platform/album.h"
#include "platform/platform.h"
#include "platform/usb.h"
#include "shared/byte_buffer.h"
#include "test.h"

/** Folder shown as the microSD, inside the folder the tests run in. */
#define ROOT "test_mtp_sd"
#define STORAGE_ID 0x00010001u
#define INSTALL_STORAGE_ID 0x00020001u
#define ALBUM_STORAGE_ID 0x00030001u
#define RESPONSE_STORE_READ_ONLY 0x200E
#define FORMAT_EXIF_JPEG 0x3801
#define GAME_A 0x0100000000001000ull
#define GAME_B 0x0100000000002000ull
/** A video read in several blocks. */
#define VIDEO_SIZE (PLATFORM_USB_BUFFER_SIZE + 4321)
#define IMAGE_SIZE 1000
#define RESPONSE_GENERAL_ERROR 0x2002
#define RESPONSE_ACCESS_DENIED 0x200F
#define RESPONSE_INVALID_OBJECT_FORMAT_CODE 0x200B
#define HELLO_TEXT "Hello"
#define NRO_SIZE 1000
/** Larger than the USB buffer, to be sent in several blocks. */
#define BIG_SIZE (PLATFORM_USB_BUFFER_SIZE * 2 + 1234)
#define ACCENTED_NAME "\xC3\xA9t\xC3\xA9.txt"

#define CONTAINER_HEADER_SIZE 12
#define CONTAINER_DATA 2
#define CONTAINER_RESPONSE 3
#define NAME_LENGTH 256

// Codes of the protocol, as the PC sends them
#define OPERATION_GET_DEVICE_INFO 0x1001
#define OPERATION_OPEN_SESSION 0x1002
#define OPERATION_GET_STORAGE_IDS 0x1004
#define OPERATION_GET_STORAGE_INFO 0x1005
#define OPERATION_GET_NUM_OBJECTS 0x1006
#define OPERATION_GET_OBJECT_HANDLES 0x1007
#define OPERATION_GET_OBJECT_INFO 0x1008
#define OPERATION_GET_OBJECT 0x1009
#define OPERATION_DELETE_OBJECT 0x100B
#define OPERATION_SEND_OBJECT_INFO 0x100C
#define OPERATION_SEND_OBJECT 0x100D
#define OPERATION_MOVE_OBJECT 0x1019
/** Not answered: the PC copies through itself. */
#define OPERATION_COPY_OBJECT 0x101A
#define OPERATION_GET_PARTIAL_OBJECT 0x101B
#define OPERATION_GET_PARTIAL_OBJECT_64 0x95C1
#define OPERATION_GET_OBJECT_PROP_VALUE 0x9803
#define OPERATION_SET_OBJECT_PROP_VALUE 0x9804
#define OPERATION_GET_OBJECT_PROP_LIST 0x9805
#define OPERATION_SEND_OBJECT_PROP_LIST 0x9808
#define RESPONSE_OK 0x2001
#define RESPONSE_SESSION_NOT_OPEN 0x2003
#define RESPONSE_OPERATION_NOT_SUPPORTED 0x2005
#define RESPONSE_INVALID_OBJECT_HANDLE 0x2009
#define RESPONSE_NO_VALID_OBJECT_INFO 0x2015
#define FORMAT_UNDEFINED 0x3000
#define FORMAT_ASSOCIATION 0x3001
#define TYPE_UINT16 0x0004
#define TYPE_UINT64 0x0008
#define TYPE_STRING 0xFFFF
#define OBJECT_INFO_NAME_OFFSET 52
/** Sent by the PC in several blocks. */
#define UPLOAD_SIZE (PLATFORM_USB_BUFFER_SIZE * 2 + 777)
#define SMALL_UPLOAD_SIZE 5000
#define PROPERTY_OBJECT_SIZE 0xDC04
#define PROPERTY_OBJECT_FILE_NAME 0xDC07
#define PROPERTY_COUNT 10
#define ALL 0xFFFFFFFFu
#define ACCESS_READ_WRITE 0

/**
 * @brief What the session wrote to the fake USB port.
 */
typedef struct {
    ByteBuffer bytes;
    /** Writes that ended a transfer. */
    int transfer_ends;
} UsbCapture;

static UsbCapture s_capture;

/** What the fake PC sends: a data phase, read in blocks of the size asked for. */
static ByteBuffer s_incoming;
static size_t s_incoming_offset;

/**
 * @brief What the session answered to one command.
 */
typedef struct {
    uint16_t response;
    uint32_t parameters[5];
    int parameter_count;
    /** Data sent before the response, NULL when none. Points into the capture. */
    const uint8_t *data;
    size_t data_size;
} Answer;

// The fake USB port: the session writes to the capture, nothing is ever read

const char *platform_get_sd_root(void) {
    // Apart from the root shown, which the listings count
    return "test_mtp_install";
}

/** Album of the tests: two games, a screenshot and a video in the first, two screenshots of the same second in the second. */
static const PlatformAlbumFile ALBUM_FILES[] = {
    { .application_id = GAME_A, .size = IMAGE_SIZE, .year = 2026, .month = 12, .day = 6, .hour = 18, .minute = 42, .second = 7 },
    { .application_id = GAME_A, .size = VIDEO_SIZE, .is_video = true, .year = 2026, .month = 12, .day = 6, .hour = 18, .minute = 43, .second = 0 },
    { .application_id = GAME_B, .size = IMAGE_SIZE, .year = 2025, .month = 1, .day = 2, .hour = 3, .minute = 4, .second = 5 },
    { .application_id = GAME_B, .size = IMAGE_SIZE, .year = 2025, .month = 1, .day = 2, .hour = 3, .minute = 4, .second = 5, .index = 1 },
};

/**
 * @brief Gets the byte an album file holds at an offset.
 * @param file Album file.
 * @param offset Offset.
 * @return The byte.
 */
static uint8_t get_album_byte(const PlatformAlbumFile *file, uint64_t offset) {
    return (uint8_t)(offset * 3 + file->minute);
}

bool platform_album_open(void) {
    return true;
}

void platform_album_close(void) {
}

int platform_album_list(PlatformAlbumFile **files) {
    *files = malloc(sizeof(ALBUM_FILES));
    if (*files == NULL) return 0;

    memcpy(*files, ALBUM_FILES, sizeof(ALBUM_FILES));
    return (int)(sizeof(ALBUM_FILES) / sizeof(ALBUM_FILES[0]));
}

bool platform_album_read(const PlatformAlbumFile *file, uint64_t offset, void *buffer, size_t size) {
    if (offset + size > file->size) return false;

    uint8_t *bytes = buffer;
    for (size_t index = 0; index < size; index++) bytes[index] = get_album_byte(file, offset + index);
    return true;
}

bool platform_usb_open(void) {
    return true;
}

void platform_usb_close(void) {
}

bool platform_usb_is_configured(void) {
    return true;
}

void platform_usb_interrupt(void) {
}

bool platform_usb_is_cancelled(void) {
    return false;
}

void platform_usb_end_cancel(void) {
}

void *platform_usb_alloc(void) {
    return malloc(PLATFORM_USB_BUFFER_SIZE);
}

void platform_usb_free(void *buffer) {
    free(buffer);
}

int64_t platform_usb_read(void *buffer, size_t size, int timeout_ms) {
    (void)timeout_ms;
    size_t left = s_incoming.size - s_incoming_offset;
    if (left == 0) return -1;

    size_t count = left < size ? left : size;
    memcpy(buffer, s_incoming.data + s_incoming_offset, count);
    s_incoming_offset += count;
    return (int64_t)count;
}

bool platform_usb_write(const void *buffer, size_t size, bool is_transfer_end, int timeout_ms) {
    (void)timeout_ms;
    byte_buffer_append(&s_capture.bytes, buffer, size);
    if (is_transfer_end) s_capture.transfer_ends++;
    return true;
}

uint64_t platform_get_file_part_size(void) {
    return 0;
}

bool platform_set_concatenation_file(const char *path) {
    (void)path;
    return false;
}

bool platform_read_console_space(uint64_t *total, uint64_t *free_space) {
    *total = 32ull * 1024 * 1024 * 1024;
    *free_space = 16ull * 1024 * 1024 * 1024;
    return true;
}

bool platform_read_sd_space(uint64_t *total, uint64_t *free_space) {
    *total = 512ull * 1024 * 1024 * 1024;
    *free_space = 100ull * 1024 * 1024 * 1024;
    return true;
}

/**
 * @brief Writes a test file.
 * @param path Path of the file.
 * @param data Content.
 * @param size Size of the content.
 */
static void write_file(const char *path, const void *data, size_t size) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        test_report_failure(__FILE__, __LINE__, "cannot write a test file");
        return;
    }

    fwrite(data, 1, size, file);
    fclose(file);
}

/**
 * @brief Makes a folder, already there or not.
 * @param path Path of the folder.
 */
static void make_folder(const char *path) {
#ifdef _WIN32
    _mkdir(path);
#else
    mkdir(path, 0777);
#endif
}

/**
 * @brief Fills the root with a text file, a folder holding a homebrew, a big file and a name with accents.
 * @param big Content of the big file.
 */
static void prepare_root(const uint8_t *big) {
    // What a failed run may have left
    remove(ROOT "/renamed.bin");
    remove(ROOT "/newdir/upload.bin");
    remove(ROOT "/newdir/renamed.bin");
    remove(ROOT "/newdir/small.dat");
#ifdef _WIN32
    _rmdir(ROOT "/newdir");
#else
    rmdir(ROOT "/newdir");
#endif

    make_folder(ROOT);
    make_folder(ROOT "/switch");
    write_file(ROOT "/hello.txt", HELLO_TEXT, strlen(HELLO_TEXT));
    write_file(ROOT "/big.bin", big, BIG_SIZE);
    write_file(ROOT "/" ACCENTED_NAME, "a", 1);

    uint8_t nro[NRO_SIZE] = { 0 };
    write_file(ROOT "/switch/app.nro", nro, sizeof(nro));
}

/**
 * @brief Sends a command to the session and splits what it answered.
 * @param session Session.
 * @param code Operation.
 * @param parameters Parameters.
 * @param count Number of parameters.
 * @return What the session answered.
 */
static Answer run_with_data(MtpSession *session, uint16_t code, const uint32_t *parameters, int count, const void *data, size_t data_size) {
    static uint32_t transaction = 0;
    s_incoming.size = 0;
    s_incoming_offset = 0;
    if (data != NULL) {
        byte_buffer_append_u32(&s_incoming, (uint32_t)(CONTAINER_HEADER_SIZE + data_size));
        byte_buffer_append_u16(&s_incoming, CONTAINER_DATA);
        byte_buffer_append_u16(&s_incoming, code);
        byte_buffer_append_u32(&s_incoming, transaction + 1);
        byte_buffer_append(&s_incoming, data, data_size);
    }

    uint8_t command[CONTAINER_HEADER_SIZE + 5 * 4];
    uint32_t length = CONTAINER_HEADER_SIZE + (uint32_t)count * 4;
    byte_write_u32(command, length);
    byte_write_u16(command + 4, 1);
    byte_write_u16(command + 6, code);
    byte_write_u32(command + 8, ++transaction);
    for (int index = 0; index < count; index++) byte_write_u32(command + CONTAINER_HEADER_SIZE + index * 4, parameters[index]);

    s_capture.bytes.size = 0;
    s_capture.transfer_ends = 0;
    CHECK(mtp_session_handle_command(session, command, length));

    Answer answer = { 0 };
    const uint8_t *bytes = s_capture.bytes.data;
    size_t size = s_capture.bytes.size;
    size_t offset = 0;

    // A data container first, whose header may give no length past 4 GB: the response then ends the capture
    if (size >= CONTAINER_HEADER_SIZE && bytes[4] == CONTAINER_DATA) {
        uint32_t data_length = byte_read_u32(bytes);
        size_t end = data_length == ALL ? size - CONTAINER_HEADER_SIZE : data_length;
        answer.data = bytes + CONTAINER_HEADER_SIZE;
        answer.data_size = end - CONTAINER_HEADER_SIZE;
        offset = end;
    }

    if (size - offset >= CONTAINER_HEADER_SIZE && bytes[offset + 4] == CONTAINER_RESPONSE) {
        uint32_t response_length = byte_read_u32(bytes + offset);
        answer.response = (uint16_t)(bytes[offset + 6] | (bytes[offset + 7] << 8));
        answer.parameter_count = (int)(response_length - CONTAINER_HEADER_SIZE) / 4;
        for (int index = 0; index < answer.parameter_count && index < 5; index++)
            answer.parameters[index] = byte_read_u32(bytes + offset + CONTAINER_HEADER_SIZE + index * 4);
    }

    return answer;
}

/**
 * @brief Sends a command without data phase.
 * @param session Session.
 * @param code Operation.
 * @param parameters Parameters.
 * @param count Number of parameters.
 * @return What the session answered.
 */
static Answer run(MtpSession *session, uint16_t code, const uint32_t *parameters, int count) {
    return run_with_data(session, code, parameters, count, NULL, 0);
}

/**
 * @brief Appends a string of MTP, for ASCII names.
 * @param buffer Dataset.
 * @param text Text.
 */
static void append_string(ByteBuffer *buffer, const char *text) {
    uint8_t count = (uint8_t)(strlen(text) + 1);
    byte_buffer_append(buffer, &count, 1);
    for (const char *character = text; *character != '\0'; character++) byte_buffer_append_u16(buffer, (uint16_t)*character);
    byte_buffer_append_u16(buffer, 0);
}

/**
 * @brief Announces an object with SendObjectInfo.
 * @param session Session.
 * @param parent Folder, ALL for the root.
 * @param name Name.
 * @param format Format.
 * @param size Size of a file.
 * @return What the session answered: the handle is its third parameter.
 */
static Answer send_object_info_to(MtpSession *session, uint32_t storage_id, uint32_t parent, const char *name, uint16_t format, uint32_t size) {
    ByteBuffer dataset;
    byte_buffer_init(&dataset);
    byte_buffer_append_zeros(&dataset, OBJECT_INFO_NAME_OFFSET);
    byte_write_u16(dataset.data + 4, format);
    byte_write_u32(dataset.data + 8, size);
    append_string(&dataset, name);
    append_string(&dataset, "");
    append_string(&dataset, "");
    append_string(&dataset, "");

    uint32_t parameters[] = { storage_id, parent };
    Answer answer = run_with_data(session, OPERATION_SEND_OBJECT_INFO, parameters, 2, dataset.data, dataset.size);
    byte_buffer_free(&dataset);
    return answer;
}

/**
 * @brief Announces an object of the microSD with SendObjectInfo.
 * @param session Session.
 * @param parent Folder, ALL for the root.
 * @param name Name.
 * @param format Format.
 * @param size Size of a file.
 * @return What the session answered: the handle is its third parameter.
 */
static Answer send_object_info(MtpSession *session, uint32_t parent, const char *name, uint16_t format, uint32_t size) {
    return send_object_info_to(session, STORAGE_ID, parent, name, format, size);
}

/**
 * @brief Tells whether a file holds the given bytes.
 * @param path Path of the file.
 * @param data Bytes expected.
 * @param size Number of bytes.
 * @return true when it matches.
 */
static bool is_file_content(const char *path, const uint8_t *data, size_t size) {
    FILE *file = fopen(path, "rb");
    if (file == NULL) return false;

    uint8_t *content = malloc(size + 1);
    size_t read = content != NULL ? fread(content, 1, size + 1, file) : 0;
    bool is_matching = read == size && memcmp(content, data, size) == 0;
    free(content);
    fclose(file);
    return is_matching;
}

/**
 * @brief Tells whether a path exists.
 * @param path Path.
 * @return true when it does.
 */
static bool is_existing(const char *path) {
    struct stat info;
    return stat(path, &info) == 0;
}

/**
 * @brief Reads a string of MTP into UTF-8, for the names the tests use.
 * @param bytes String: its length in UTF-16 units, then the units.
 * @param out Buffer of NAME_LENGTH bytes.
 */
static void read_string(const uint8_t *bytes, char *out) {
    size_t used = 0;
    int count = bytes[0];
    for (int index = 0; index + 1 < count && used + 4 < NAME_LENGTH; index++) {
        uint16_t unit = (uint16_t)(bytes[1 + index * 2] | (bytes[2 + index * 2] << 8));
        if (unit < 0x80) {
            out[used++] = (char)unit;
        } else {
            out[used++] = (char)(0xC0 | (unit >> 6));
            out[used++] = (char)(0x80 | (unit & 0x3F));
        }
    }

    out[used] = '\0';
}

/**
 * @brief Finds a file among the handles of a listing, by its name.
 * @param session Session.
 * @param listing Answer of GetObjectHandles.
 * @param name Name looked for.
 * @return The handle, 0 when not found.
 */
static uint32_t find_handle(MtpSession *session, const Answer *listing, const char *name) {
    // The listing lives in the capture, which the next commands overwrite
    uint32_t handles[16];
    uint32_t count = listing->data_size >= 4 ? byte_read_u32(listing->data) : 0;
    for (uint32_t index = 0; index < count && index < 16; index++) handles[index] = byte_read_u32(listing->data + 4 + index * 4);

    for (uint32_t index = 0; index < count && index < 16; index++) {
        uint32_t parameters[] = { handles[index], PROPERTY_OBJECT_FILE_NAME };
        Answer answer = run(session, OPERATION_GET_OBJECT_PROP_VALUE, parameters, 2);
        char found[NAME_LENGTH];
        read_string(answer.data, found);
        if (strcmp(found, name) == 0) return handles[index];
    }

    return 0;
}

/**
 * @brief Opens a session and checks what the device and its storage tell.
 * @param session Session.
 */
static void test_device_and_storage(MtpSession *session) {
    Answer answer = run(session, OPERATION_GET_DEVICE_INFO, NULL, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(answer.data_size > 2 && answer.data[0] == 100);

    answer = run(session, OPERATION_GET_STORAGE_IDS, NULL, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_SESSION_NOT_OPEN);

    uint32_t session_id = 1;
    answer = run(session, OPERATION_OPEN_SESSION, &session_id, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);

    answer = run(session, OPERATION_GET_STORAGE_IDS, NULL, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK_INT_EQ(byte_read_u32(answer.data), 2);
    CHECK_INT_EQ(byte_read_u32(answer.data + 4), STORAGE_ID);
    CHECK_INT_EQ(byte_read_u32(answer.data + 8), INSTALL_STORAGE_ID);

    uint32_t storage_id = STORAGE_ID;
    answer = run(session, OPERATION_GET_STORAGE_INFO, &storage_id, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK_INT_EQ(answer.data[4], ACCESS_READ_WRITE);
    CHECK(byte_read_u64(answer.data + 6) == 512ull * 1024 * 1024 * 1024);
}

/**
 * @brief Lists the root and a folder, reads files whole and in parts.
 * @param session Session, open.
 * @param big Content of the big file.
 */
static void test_browse_and_read(MtpSession *session, const uint8_t *big) {
    uint32_t parameters[5] = { ALL, 0, ALL };
    Answer listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    CHECK_INT_EQ(listing.response, RESPONSE_OK);
    CHECK_INT_EQ(byte_read_u32(listing.data), 4);

    Answer count = run(session, OPERATION_GET_NUM_OBJECTS, parameters, 3);
    CHECK_INT_EQ(count.parameters[0], 4);

    listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    uint32_t hello = find_handle(session, &listing, "hello.txt");
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    uint32_t folder = find_handle(session, &listing, "switch");
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    uint32_t big_handle = find_handle(session, &listing, "big.bin");
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    CHECK(find_handle(session, &listing, ACCENTED_NAME) != 0);
    CHECK(hello != 0 && folder != 0 && big_handle != 0);

    Answer answer = run(session, OPERATION_GET_OBJECT, &hello, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(answer.data_size == strlen(HELLO_TEXT) && memcmp(answer.data, HELLO_TEXT, answer.data_size) == 0);

    uint32_t partial[] = { hello, 1, 3 };
    answer = run(session, OPERATION_GET_PARTIAL_OBJECT, partial, 3);
    CHECK_INT_EQ(answer.parameters[0], 3);
    CHECK(answer.data_size == 3 && memcmp(answer.data, "ell", 3) == 0);

    // The big file goes in several blocks, the PC told only once that the transfer ends
    answer = run(session, OPERATION_GET_OBJECT, &big_handle, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(answer.data_size == BIG_SIZE && memcmp(answer.data, big, BIG_SIZE) == 0);
    CHECK_INT_EQ(s_capture.transfer_ends, 2);

    uint32_t partial_64[] = { big_handle, PLATFORM_USB_BUFFER_SIZE, 0, 10 };
    answer = run(session, OPERATION_GET_PARTIAL_OBJECT_64, partial_64, 4);
    CHECK(answer.data_size == 10 && memcmp(answer.data, big + PLATFORM_USB_BUFFER_SIZE, 10) == 0);

    uint32_t in_folder[] = { STORAGE_ID, 0, folder };
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, in_folder, 3);
    CHECK_INT_EQ(byte_read_u32(listing.data), 1);
    uint32_t nro = find_handle(session, &listing, "app.nro");
    uint32_t size_parameters[] = { nro, PROPERTY_OBJECT_SIZE };
    answer = run(session, OPERATION_GET_OBJECT_PROP_VALUE, size_parameters, 2);
    CHECK(answer.data_size == 8 && byte_read_u64(answer.data) == NRO_SIZE);
}

/**
 * @brief Checks the property lists, of one object and of a folder, and the errors.
 * @param session Session, open.
 */
static void test_property_lists(MtpSession *session) {
    uint32_t parameters[5] = { ALL, 0, ALL };
    Answer listing = run(session, OPERATION_GET_OBJECT_HANDLES, parameters, 3);
    uint32_t first = byte_read_u32(listing.data + 4);

    uint32_t one[] = { first, 0, ALL, 0, 0 };
    Answer answer = run(session, OPERATION_GET_OBJECT_PROP_LIST, one, 5);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK_INT_EQ(byte_read_u32(answer.data), PROPERTY_COUNT);

    uint32_t root[] = { ALL, 0, ALL, 0, 1 };
    answer = run(session, OPERATION_GET_OBJECT_PROP_LIST, root, 5);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK_INT_EQ(byte_read_u32(answer.data), 4 * PROPERTY_COUNT);

    uint32_t unknown = 999;
    answer = run(session, OPERATION_GET_OBJECT_INFO, &unknown, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_INVALID_OBJECT_HANDLE);

    answer = run(session, OPERATION_COPY_OBJECT, NULL, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_OPERATION_NOT_SUPPORTED);
}

/**
 * @brief Creates a folder, sends files into it, renames, moves and deletes them.
 * @param session Session, open.
 * @param big Bytes of the file sent.
 */
static void test_writes(MtpSession *session, const uint8_t *big) {
    Answer answer = send_object_info(session, ALL, "newdir", FORMAT_ASSOCIATION, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    uint32_t folder = answer.parameters[2];
    CHECK(is_existing(ROOT "/newdir"));

    // A file in several blocks, announced by its info
    answer = send_object_info(session, folder, "upload.bin", FORMAT_UNDEFINED, UPLOAD_SIZE);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    uint32_t upload = answer.parameters[2];
    answer = run_with_data(session, OPERATION_SEND_OBJECT, NULL, 0, big, UPLOAD_SIZE);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(is_file_content(ROOT "/newdir/upload.bin", big, UPLOAD_SIZE));

    // A file announced by its properties, its size only in the list, as Windows does
    ByteBuffer list;
    byte_buffer_init(&list);
    byte_buffer_append_u32(&list, 3);
    byte_buffer_append_u32(&list, 0);
    byte_buffer_append_u16(&list, 0xDC02);
    byte_buffer_append_u16(&list, TYPE_UINT16);
    byte_buffer_append_u16(&list, FORMAT_UNDEFINED);
    byte_buffer_append_u32(&list, 0);
    byte_buffer_append_u16(&list, PROPERTY_OBJECT_FILE_NAME);
    byte_buffer_append_u16(&list, TYPE_STRING);
    append_string(&list, "small.dat");
    byte_buffer_append_u32(&list, 0);
    byte_buffer_append_u16(&list, PROPERTY_OBJECT_SIZE);
    byte_buffer_append_u16(&list, TYPE_UINT64);
    byte_buffer_append_u64(&list, SMALL_UPLOAD_SIZE);
    uint32_t prop_list[] = { STORAGE_ID, folder, FORMAT_UNDEFINED, 0, 0 };
    answer = run_with_data(session, OPERATION_SEND_OBJECT_PROP_LIST, prop_list, 5, list.data, list.size);
    byte_buffer_free(&list);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    answer = run_with_data(session, OPERATION_SEND_OBJECT, NULL, 0, big, SMALL_UPLOAD_SIZE);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(is_file_content(ROOT "/newdir/small.dat", big, SMALL_UPLOAD_SIZE));

    // A file sent without being announced is refused, and its data read so that the next command works
    answer = run_with_data(session, OPERATION_SEND_OBJECT, NULL, 0, big, SMALL_UPLOAD_SIZE);
    CHECK_INT_EQ(answer.response, RESPONSE_NO_VALID_OBJECT_INFO);

    ByteBuffer name;
    byte_buffer_init(&name);
    append_string(&name, "renamed.bin");
    uint32_t rename_parameters[] = { upload, PROPERTY_OBJECT_FILE_NAME };
    answer = run_with_data(session, OPERATION_SET_OBJECT_PROP_VALUE, rename_parameters, 2, name.data, name.size);
    byte_buffer_free(&name);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(is_existing(ROOT "/newdir/renamed.bin") && !is_existing(ROOT "/newdir/upload.bin"));

    uint32_t move_parameters[] = { upload, STORAGE_ID, ALL };
    answer = run(session, OPERATION_MOVE_OBJECT, move_parameters, 3);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(is_file_content(ROOT "/renamed.bin", big, UPLOAD_SIZE));

    // A folder cannot go inside itself
    uint32_t loop_parameters[] = { folder, STORAGE_ID, folder };
    answer = run(session, OPERATION_MOVE_OBJECT, loop_parameters, 3);
    CHECK(answer.response != RESPONSE_OK);

    answer = run(session, OPERATION_DELETE_OBJECT, &folder, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(!is_existing(ROOT "/newdir"));

    answer = run(session, OPERATION_DELETE_OBJECT, &upload, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    CHECK(!is_existing(ROOT "/renamed.bin"));
}

/**
 * @brief Checks the install storage: only NSP and XCI files, never read back, and a package that fails leaves it.
 * @param session Session, open.
 */
static void test_install_storage(MtpSession *session) {
    Answer answer = send_object_info_to(session, INSTALL_STORAGE_ID, ALL, "notes.txt", FORMAT_UNDEFINED, 10);
    CHECK_INT_EQ(answer.response, RESPONSE_INVALID_OBJECT_FORMAT_CODE);
    answer = send_object_info_to(session, INSTALL_STORAGE_ID, ALL, "folder", FORMAT_ASSOCIATION, 0);
    CHECK_INT_EQ(answer.response, RESPONSE_INVALID_OBJECT_FORMAT_CODE);

    // Shown while announced, so that the PC finds the file it is about to send
    const char *garbage = "not a package at all, only bytes";
    answer = send_object_info_to(session, INSTALL_STORAGE_ID, ALL, "game.nsp", FORMAT_UNDEFINED, (uint32_t)strlen(garbage));
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    uint32_t handle = answer.parameters[2];
    uint32_t listing[] = { INSTALL_STORAGE_ID, 0, ALL };
    answer = run(session, OPERATION_GET_OBJECT_HANDLES, listing, 3);
    CHECK(answer.data_size == 8 && byte_read_u32(answer.data + 4) == handle);

    answer = run(session, OPERATION_GET_OBJECT, &handle, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_ACCESS_DENIED);

    // Bytes that are no NSP: the installation fails, the file leaves the list and nothing is written
    answer = run_with_data(session, OPERATION_SEND_OBJECT, NULL, 0, garbage, strlen(garbage));
    CHECK_INT_EQ(answer.response, RESPONSE_GENERAL_ERROR);
    answer = run(session, OPERATION_GET_OBJECT_HANDLES, listing, 3);
    CHECK_INT_EQ(byte_read_u32(answer.data), 0);
    CHECK(!is_existing(ROOT "/game.nsp"));
}

/**
 * @brief Checks the album: a folder per game, files named by their date, read through the album service, read only.
 */
static void test_album(void) {
    MtpStorage storage = { .id = ALBUM_STORAGE_ID, .name = "Album", .root = "album:", .is_read_only = true, .is_album = true };
    MtpSession *session = mtp_session_create(&storage, 1);
    CHECK(session != NULL);
    if (session == NULL) return;

    uint32_t session_id = 1;
    run(session, OPERATION_OPEN_SESSION, &session_id, 1);

    uint32_t root[] = { ALBUM_STORAGE_ID, 0, ALL };
    Answer listing = run(session, OPERATION_GET_OBJECT_HANDLES, root, 3);
    CHECK_INT_EQ(byte_read_u32(listing.data), 2);
    uint32_t game_a = find_handle(session, &listing, "0100000000001000");
    CHECK(game_a != 0);

    uint32_t in_game[] = { ALBUM_STORAGE_ID, 0, game_a };
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, in_game, 3);
    CHECK_INT_EQ(byte_read_u32(listing.data), 2);
    uint32_t image = find_handle(session, &listing, "2026-12-06 18-42-07.jpg");
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, in_game, 3);
    uint32_t video = find_handle(session, &listing, "2026-12-06 18-43-00.mp4");
    CHECK(image != 0 && video != 0);

    Answer answer = run(session, OPERATION_GET_OBJECT_INFO, &image, 1);
    CHECK_INT_EQ(answer.data[4] | (answer.data[5] << 8), FORMAT_EXIF_JPEG);

    // The video comes in several blocks, read through the album
    answer = run(session, OPERATION_GET_OBJECT, &video, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_OK);
    bool is_matching = answer.data_size == VIDEO_SIZE;
    for (size_t index = 0; is_matching && index < VIDEO_SIZE; index++) is_matching = answer.data[index] == get_album_byte(&ALBUM_FILES[1], index);
    CHECK(is_matching);

    // The activity shows the folder of the game under the album, not on the microSD
    MtpStatus status;
    mtp_session_get_status(session, &status);
    CHECK_STR_EQ(status.activities[0].folder, "Album/0100000000001000/");

    // Two screenshots of the same second keep apart
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, root, 3);
    uint32_t game_b = find_handle(session, &listing, "0100000000002000");
    uint32_t in_game_b[] = { ALBUM_STORAGE_ID, 0, game_b };
    listing = run(session, OPERATION_GET_OBJECT_HANDLES, in_game_b, 3);
    CHECK(find_handle(session, &listing, "2025-01-02 03-04-05 (2).jpg") != 0);

    answer = run(session, OPERATION_DELETE_OBJECT, &image, 1);
    CHECK_INT_EQ(answer.response, RESPONSE_STORE_READ_ONLY);
    mtp_session_destroy(session);
}

int main(void) {
    byte_buffer_init(&s_capture.bytes);
    byte_buffer_init(&s_incoming);
    uint8_t *big = malloc(BIG_SIZE);
    for (size_t index = 0; big != NULL && index < BIG_SIZE; index++) big[index] = (uint8_t)(index * 7 + index / 251);
    if (big == NULL) return 1;

    prepare_root(big);
    MtpStorage storages[] = {
        { .id = STORAGE_ID, .name = "microSD", .root = ROOT },
        { .id = INSTALL_STORAGE_ID, .name = "Install", .root = "install:", .is_install = true },
    };
    MtpSession *session = mtp_session_create(storages, 2);
    CHECK(session != NULL);
    if (session != NULL) {
        test_device_and_storage(session);
        test_browse_and_read(session, big);
        test_property_lists(session);
        test_writes(session, big);
        test_install_storage(session);
        test_album();
        mtp_session_destroy(session);
    }

    free(big);
    byte_buffer_free(&s_capture.bytes);
    byte_buffer_free(&s_incoming);
    return TEST_RESULT();
}
