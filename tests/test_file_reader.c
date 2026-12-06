#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "features/transfers/file_reader.h"
#include "test.h"

#define PATH "test_file_reader.bin"
#define BLOCK_SIZE 4096
/** Two blocks and a half, so that the last one is short. */
#define FILE_SIZE (BLOCK_SIZE * 2 + BLOCK_SIZE / 2)
#define OFFSET 100

/**
 * @brief Gets the byte the test file holds at an offset.
 * @param offset Offset.
 * @return The byte.
 */
static uint8_t get_expected(size_t offset) {
    return (uint8_t)(offset * 13 + offset / 256);
}

/**
 * @brief Writes the test file.
 */
static void write_test_file(void) {
    FILE *file = fopen(PATH, "wb");
    if (file == NULL) {
        test_report_failure(__FILE__, __LINE__, "cannot write the test file");
        return;
    }

    for (size_t offset = 0; offset < FILE_SIZE; offset++) fputc(get_expected(offset), file);
    fclose(file);
}

/**
 * @brief Reads the test file through a reader and checks every byte.
 * @param offset Where the reading starts.
 * @param length Length asked for.
 * @param expected_size Bytes the reader should give.
 * @param is_failure_expected Whether the reader should report a failure.
 */
static void check_read(size_t offset, uint64_t length, size_t expected_size, bool is_failure_expected) {
    FILE *file = fopen(PATH, "rb");
    CHECK(file != NULL && fseek(file, (long)offset, SEEK_SET) == 0);
    if (file == NULL) return;

    FileReader *reader = file_reader_start(file, length, BLOCK_SIZE);
    CHECK(reader != NULL);

    const uint8_t *data = NULL;
    size_t size = 0;
    size_t total = 0;
    bool is_matching = true;
    while (reader != NULL && file_reader_next(reader, &data, &size)) {
        for (size_t index = 0; index < size; index++) is_matching = is_matching && data[index] == get_expected(offset + total + index);
        total += size;
    }

    CHECK(is_matching);
    CHECK_INT_EQ((int)total, (int)expected_size);
    CHECK(reader == NULL || file_reader_is_failed(reader) == is_failure_expected);
    CHECK(reader == NULL || !file_reader_next(reader, &data, &size));
    file_reader_stop(reader);
    fclose(file);
}

/**
 * @brief Stops a reader after its first block, as when the PC cancels.
 */
static void check_early_stop(void) {
    FILE *file = fopen(PATH, "rb");
    FileReader *reader = file != NULL ? file_reader_start(file, FILE_READER_TO_END, BLOCK_SIZE) : NULL;
    CHECK(reader != NULL);

    const uint8_t *data = NULL;
    size_t size = 0;
    CHECK(reader != NULL && file_reader_next(reader, &data, &size) && size == BLOCK_SIZE);
    file_reader_stop(reader);
    if (file != NULL) fclose(file);
}

int main(void) {
    write_test_file();
    check_read(0, FILE_READER_TO_END, FILE_SIZE, false);
    check_read(OFFSET, FILE_READER_TO_END, FILE_SIZE - OFFSET, false);
    check_read(OFFSET, BLOCK_SIZE + 10, BLOCK_SIZE + 10, false);
    check_read(0, 0, 0, false);
    check_read(0, FILE_SIZE + 10, FILE_SIZE, true);
    check_early_stop();
    remove(PATH);
    return TEST_RESULT();
}
