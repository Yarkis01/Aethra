#include "shared/audio/sound_archive.h"

#include <math.h>
#include <stdlib.h>

#include "test.h"

/** Archive built by data/make_test_bfsar.py. */
#define ARCHIVE_PATH TEST_DATA_DIRECTORY "/test.bfsar"

#define SINE_SAMPLE_COUNT 3200
#define SINE_AMPLITUDE 8000
#define SINE_FREQUENCY 440
#define SAMPLE_RATE 32000

/**
 * @brief Checks that missing files and files of another format are refused.
 */
static void test_open_refuses_other_files(void) {
    SoundArchive archive;
    CHECK(!sound_archive_open(&archive, TEST_DATA_DIRECTORY "/missing.bfsar"));
    sound_archive_close(&archive);

    CHECK(!sound_archive_open(&archive, TEST_DATA_DIRECTORY "/make_test_bfsar.py"));
    sound_archive_close(&archive);
}

/**
 * @brief Reads the names, in the order of the string table.
 * @param archive Open archive.
 */
static void test_names(const SoundArchive *archive) {
    char name[SOUND_ARCHIVE_NAME_LENGTH];
    CHECK(sound_archive_get_name(archive, 0, name));
    CHECK_STR_EQ(name, "SeGameIconFocus");
    CHECK(sound_archive_get_name(archive, 1, name));
    CHECK_STR_EQ(name, "SeGameIconLimit");
    CHECK(!sound_archive_get_name(archive, 2, name));
}

/**
 * @brief Loads the PCM16 sound and compares it with the sine it was built from.
 * @param archive Open archive.
 */
static void test_load_pcm16(const SoundArchive *archive) {
    SoundWave wave = { 0 };
    CHECK(sound_archive_load_wave(archive, "SeGameIconFocus", &wave));
    CHECK_INT_EQ(wave.sample_count, SINE_SAMPLE_COUNT);
    CHECK_INT_EQ(wave.sample_rate, SAMPLE_RATE);
    if (wave.samples == NULL || wave.sample_count != SINE_SAMPLE_COUNT) {
        sound_wave_free(&wave);
        return;
    }

    // The generator rounds with Python's float math: allow one step of difference
    int mismatch_count = 0;
    for (int index = 0; index < SINE_SAMPLE_COUNT; index++) {
        int expected = (int)(SINE_AMPLITUDE * sin(2 * M_PI * SINE_FREQUENCY * index / SAMPLE_RATE));
        if (abs(wave.samples[index] - expected) > 1) mismatch_count++;
    }
    CHECK_INT_EQ(mismatch_count, 0);
    sound_wave_free(&wave);
}

/**
 * @brief Loads the DSP-ADPCM sound, whose 10 frames all decode to the same 14 samples.
 * @param archive Open archive.
 */
static void test_load_dsp_adpcm(const SoundArchive *archive) {
    static const int16_t FRAME_SAMPLES[] = { 4, 8, 12, 16, 20, 24, 28, -4, -32, -28, -24, -20, -16, -12 };

    SoundWave wave = { 0 };
    CHECK(sound_archive_load_wave(archive, "SeGameIconLimit", &wave));
    CHECK_INT_EQ(wave.sample_count, 140);
    if (wave.samples == NULL || wave.sample_count != 140) {
        sound_wave_free(&wave);
        return;
    }

    int mismatch_count = 0;
    for (int index = 0; index < 140; index++) {
        if (wave.samples[index] != FRAME_SAMPLES[index % 14]) mismatch_count++;
    }
    CHECK_INT_EQ(mismatch_count, 0);
    sound_wave_free(&wave);
}

/**
 * @brief Checks that a name missing from the archive is reported, and that freeing an empty wave is safe.
 * @param archive Open archive.
 */
static void test_load_missing(const SoundArchive *archive) {
    SoundWave wave = { 0 };
    CHECK(!sound_archive_load_wave(archive, "SeMissing", &wave));
    CHECK(!sound_archive_load_wave(archive, "", &wave));
    sound_wave_free(&wave);
}

int main(void) {
    test_open_refuses_other_files();

    SoundArchive archive;
    if (!sound_archive_open(&archive, ARCHIVE_PATH)) {
        test_report_failure(__FILE__, __LINE__, "cannot open " ARCHIVE_PATH);
        return TEST_RESULT();
    }

    test_names(&archive);
    test_load_pcm16(&archive);
    test_load_dsp_adpcm(&archive);
    test_load_missing(&archive);
    sound_archive_close(&archive);
    return TEST_RESULT();
}
