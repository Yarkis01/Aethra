#include "shared/ini.h"

#include <stdio.h>
#include <string.h>

#include "test.h"

#define FILE_PATH "test_ini.tmp"
#define MAX_ENTRIES 16
#define ENTRY_LENGTH 128

/**
 * @brief Entries read from a file, written as "section|key|value".
 */
typedef struct {
    char entries[MAX_ENTRIES][ENTRY_LENGTH];
    int count;
} ReadEntries;

/**
 * @brief Stores each entry the parser reads.
 * @param context ReadEntries to fill.
 * @param section Section of the entry.
 * @param key Key of the entry.
 * @param value Value of the entry.
 */
static void store_entry(void *context, const char *section, const char *key, const char *value) {
    ReadEntries *read = context;
    if (read->count >= MAX_ENTRIES) return;

    snprintf(read->entries[read->count], ENTRY_LENGTH, "%s|%s|%s", section, key, value);
    read->count++;
}

/**
 * @brief Writes a file to parse.
 * @param content Content of the file.
 */
static void write_file(const char *content) {
    FILE *file = fopen(FILE_PATH, "w");
    if (file == NULL) return;

    fputs(content, file);
    fclose(file);
}

/**
 * @brief Parses a file with sections, comments, blank lines, extra spaces and malformed lines.
 */
static void test_parse(void) {
    write_file(
        "before = section\n"
        "; comment\n"
        "# comment too\n"
        "\n"
        "[ first ]\n"
        "  key   =   value with spaces  \n"
        "empty =\n"
        "no separator\n"
        "= no key\n"
        "[second]\n"
        "equals = a=b\n"
        "[broken\n"
        "after = broken section\n"
    );

    ReadEntries read = { 0 };
    CHECK(ini_parse_file(FILE_PATH, store_entry, &read));
    CHECK_INT_EQ(read.count, 5);
    CHECK_STR_EQ(read.entries[0], "|before|section");
    CHECK_STR_EQ(read.entries[1], "first|key|value with spaces");
    CHECK_STR_EQ(read.entries[2], "first|empty|");
    CHECK_STR_EQ(read.entries[3], "second|equals|a=b");
    // A section without its closing bracket keeps the previous one
    CHECK_STR_EQ(read.entries[4], "second|after|broken section");
}

/**
 * @brief Checks that a line too long for the parser is dropped without breaking the next one.
 */
static void test_long_line(void) {
    char content[2048];
    char long_value[1024];
    memset(long_value, 'x', sizeof(long_value) - 1);
    long_value[sizeof(long_value) - 1] = '\0';
    snprintf(content, sizeof(content), "[section]\nlong = %s\nnext = kept\n", long_value);
    write_file(content);

    ReadEntries read = { 0 };
    CHECK(ini_parse_file(FILE_PATH, store_entry, &read));
    // The start of the long line is read cut, its end is skipped
    CHECK_INT_EQ(read.count, 2);
    if (read.count == 2) CHECK_STR_EQ(read.entries[1], "section|next|kept");
}

/**
 * @brief Checks that a missing file is reported.
 */
static void test_missing_file(void) {
    ReadEntries read = { 0 };
    CHECK(!ini_parse_file("missing_file.ini", store_entry, &read));
    CHECK_INT_EQ(read.count, 0);
}

int main(void) {
    test_parse();
    test_long_line();
    test_missing_file();
    remove(FILE_PATH);
    return TEST_RESULT();
}
