#ifndef AETHRA_FEATURES_INSTALL_PACKAGE_READER_H
#define AETHRA_FEATURES_INSTALL_PACKAGE_READER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Longest name of a file inside a package, terminator included. */
#define PACKAGE_NAME_LENGTH 256

/** Most files a package can hold. */
#define PACKAGE_MAX_FILES 64

/**
 * @brief Kind of package, told by the name of the file.
 */
typedef enum {
    /** NSP: a PFS0 holding the NCAs, the tickets and their certificates; NSZ is the same with compressed NCAs. */
    PACKAGE_FORMAT_NSP,
    /** XCI: a game card image, whose secure partition holds the NCAs; XCZ is the same with compressed NCAs. */
    PACKAGE_FORMAT_XCI
} PackageFormat;

/**
 * @brief Receives the files of a package, in the order they come.
 */
typedef struct {
    /**
     * @brief A file starts.
     * @param context Pointer given to package_reader_init().
     * @param name Name of the file.
     * @param size Size of the file.
     * @return false to stop the reading.
     */
    bool (*on_file_begin)(void *context, const char *name, uint64_t size);
    /**
     * @brief Bytes of the current file.
     * @param context Pointer given to package_reader_init().
     * @param data Bytes.
     * @param size Number of bytes.
     * @return false to stop the reading.
     */
    bool (*on_file_data)(void *context, const uint8_t *data, size_t size);
    /**
     * @brief The current file ended.
     * @param context Pointer given to package_reader_init().
     * @return false to stop the reading.
     */
    bool (*on_file_end)(void *context);
} PackageCallbacks;

/**
 * @brief File listed in the header of a package.
 */
typedef struct {
    char name[PACKAGE_NAME_LENGTH];
    /** Offset of the file from the start of the package. */
    uint64_t offset;
    uint64_t size;
} PackageFile;

/**
 * @brief Reads a package as its bytes come, from the first to the last, without going back:
 * the headers first, then each file, handed to the callbacks.
 */
typedef struct {
    PackageFormat format;
    PackageCallbacks callbacks;
    void *context;
    /** Bytes of the package read so far. */
    uint64_t position;
    /** Step of the reading, see package_reader.c. */
    int stage;
    /** Header being gathered, and where it starts in the package. */
    uint8_t *header;
    size_t header_size;
    size_t header_used;
    uint64_t header_offset;
    /** Start of the secure partition of an XCI. */
    uint64_t partition_offset;
    PackageFile files[PACKAGE_MAX_FILES];
    int file_count;
    /** File being read, file_count once they all were. */
    int file_index;
    bool is_in_file;
    bool is_failed;
} PackageReader;

/**
 * @brief Prepares the reading of a package.
 * @param reader Reader to prepare.
 * @param format Kind of package.
 * @param callbacks Functions receiving the files.
 * @param context Pointer handed to the callbacks.
 */
void package_reader_init(PackageReader *reader, PackageFormat format, const PackageCallbacks *callbacks, void *context);

/**
 * @brief Reads the next bytes of the package.
 * @param reader Reader.
 * @param data Bytes, following the ones given before.
 * @param size Number of bytes.
 * @return false when the package is not valid or a callback stopped the reading.
 */
bool package_reader_feed(PackageReader *reader, const uint8_t *data, size_t size);

/**
 * @brief Checks that the whole package was read.
 * @param reader Reader.
 * @return true when every file was handed to the callbacks.
 */
bool package_reader_is_complete(const PackageReader *reader);

/**
 * @brief Releases what the reader holds.
 * @param reader Reader.
 */
void package_reader_free(PackageReader *reader);

/**
 * @brief Tells the kind of package from the name of a file.
 * @param name Name of the file.
 * @param format Receives the kind.
 * @return false when the file is no package that can be installed.
 */
bool package_get_format(const char *name, PackageFormat *format);

#endif
