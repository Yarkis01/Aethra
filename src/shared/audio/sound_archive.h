#ifndef AETHRA_SHARED_AUDIO_SOUND_ARCHIVE_H
#define AETHRA_SHARED_AUDIO_SOUND_ARCHIVE_H

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/** Longest sound name read from an archive, terminator included. */
#define SOUND_ARCHIVE_NAME_LENGTH 64

/**
 * @brief Nintendo sound archive (BFSAR), read from its file as needed.
 *
 * Only what plays a short sound effect is supported: a sound found by its name, made of one wave
 * stored in a wave archive, inside the archive itself or inside one of its groups.
 */
typedef struct {
    FILE *file;
    /** Positions of the parts of the archive, from the start of the file. */
    uint32_t file_section;
    uint32_t string_table;
    uint32_t string_tree;
    uint32_t sound_table;
    uint32_t wave_archive_table;
    uint32_t group_table;
    uint32_t file_table;
} SoundArchive;

/**
 * @brief Sound decoded to 16-bit mono samples.
 */
typedef struct {
    int16_t *samples;
    int sample_count;
    int sample_rate;
} SoundWave;

/**
 * @brief Opens a sound archive and reads where its parts are.
 * @param archive Archive to open; must be closed with sound_archive_close().
 * @param path Path of the .bfsar file.
 * @return true if the file is a sound archive this reader understands.
 */
bool sound_archive_open(SoundArchive *archive, const char *path);

/**
 * @brief Closes the archive. Safe on an archive that failed to open.
 * @param archive Archive to close.
 */
void sound_archive_close(SoundArchive *archive);

/**
 * @brief Reads one name of the archive.
 * @param archive Open archive.
 * @param index Index of the name.
 * @param buffer Buffer of SOUND_ARCHIVE_NAME_LENGTH bytes receiving the name.
 * @return true if the name could be read.
 */
bool sound_archive_get_name(const SoundArchive *archive, int index, char *buffer);

/**
 * @brief Finds a sound by its name and decodes its wave.
 * @param archive Open archive.
 * @param name Name of the sound.
 * @param wave Wave to fill; must be freed with sound_wave_free().
 * @return true on success, false when the sound is missing or stored in a way this reader does not support.
 */
bool sound_archive_load_wave(const SoundArchive *archive, const char *name, SoundWave *wave);

/**
 * @brief Releases the samples of a wave. Safe on an empty wave.
 * @param wave Wave to release.
 */
void sound_wave_free(SoundWave *wave);

#endif
