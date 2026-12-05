#include "shared/audio/dsp_adpcm.h"

#include "test.h"

/**
 * @brief Checks the size of the data that holds a number of samples, rounded up to whole frames.
 */
static void test_data_size(void) {
    CHECK_INT_EQ(dsp_adpcm_get_data_size(0), 0);
    CHECK_INT_EQ(dsp_adpcm_get_data_size(1), 8);
    CHECK_INT_EQ(dsp_adpcm_get_data_size(14), 8);
    CHECK_INT_EQ(dsp_adpcm_get_data_size(15), 16);
    CHECK_INT_EQ(dsp_adpcm_get_data_size(140), 80);
}

/**
 * @brief Decodes a frame without prediction, where each sample is its signed nibble times the scale.
 */
static void test_decode_without_prediction(void) {
    // Scale 1 << 2, then the nibbles 1 to 7, -1, -8 to -3
    static const uint8_t DATA[] = { 0x02, 0x12, 0x34, 0x56, 0x7F, 0x89, 0xAB, 0xCD };
    static const int16_t EXPECTED[] = { 4, 8, 12, 16, 20, 24, 28, -4, -32, -28, -24, -20, -16, -12 };

    DspAdpcmChannel channel = { 0 };
    int16_t samples[DSP_ADPCM_SAMPLES_PER_FRAME];
    dsp_adpcm_decode(&channel, DATA, samples, DSP_ADPCM_SAMPLES_PER_FRAME);

    for (int index = 0; index < DSP_ADPCM_SAMPLES_PER_FRAME; index++) CHECK_INT_EQ(samples[index], EXPECTED[index]);
    CHECK_INT_EQ(channel.history1, -12);
    CHECK_INT_EQ(channel.history2, -16);
}

/**
 * @brief Decodes with the second pair of coefficients, which repeats the previous sample (2048 is 1.0).
 */
static void test_decode_with_prediction(void) {
    // Predictor 1, scale 1, every nibble is 1: each sample adds 1 to the previous one
    static const uint8_t DATA[] = { 0x10, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11 };

    DspAdpcmChannel channel = { .coefficients = { [2] = 2048 }, .history1 = 100 };
    int16_t samples[DSP_ADPCM_SAMPLES_PER_FRAME];
    dsp_adpcm_decode(&channel, DATA, samples, DSP_ADPCM_SAMPLES_PER_FRAME);

    for (int index = 0; index < DSP_ADPCM_SAMPLES_PER_FRAME; index++) CHECK_INT_EQ(samples[index], 101 + index);
}

/**
 * @brief Checks that samples beyond the 16-bit range are clamped instead of wrapping around.
 */
static void test_decode_clamps(void) {
    // Predictor 1, scale 1 << 11: nibble 7 adds 14336, nibble -8 removes 16384
    static const uint8_t RISING[] = { 0x1B, 0x77, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    static const uint8_t FALLING[] = { 0x1B, 0x88, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 };
    int16_t samples[2];

    DspAdpcmChannel channel = { .coefficients = { [2] = 2048 }, .history1 = 30000 };
    dsp_adpcm_decode(&channel, RISING, samples, 2);
    CHECK_INT_EQ(samples[0], INT16_MAX);
    CHECK_INT_EQ(samples[1], INT16_MAX);

    channel = (DspAdpcmChannel){ .coefficients = { [2] = 2048 }, .history1 = -30000 };
    dsp_adpcm_decode(&channel, FALLING, samples, 2);
    CHECK_INT_EQ(samples[0], INT16_MIN);
    CHECK_INT_EQ(samples[1], INT16_MIN);
}

/**
 * @brief Checks that a count that stops inside a frame writes nothing past it.
 */
static void test_decode_partial_frame(void) {
    static const uint8_t DATA[] = { 0x02, 0x12, 0x34, 0x56, 0x7F, 0x89, 0xAB, 0xCD };

    DspAdpcmChannel channel = { 0 };
    int16_t samples[5] = { 0, 0, 0, 1234, 1234 };
    dsp_adpcm_decode(&channel, DATA, samples, 3);

    CHECK_INT_EQ(samples[2], 12);
    CHECK_INT_EQ(samples[3], 1234);
    CHECK_INT_EQ(samples[4], 1234);
}

int main(void) {
    test_data_size();
    test_decode_without_prediction();
    test_decode_with_prediction();
    test_decode_clamps();
    test_decode_partial_frame();
    return TEST_RESULT();
}
