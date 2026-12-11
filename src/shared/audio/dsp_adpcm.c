#include "shared/audio/dsp_adpcm.h"

/** Fixed-point precision of the coefficients. */
#define COEFFICIENT_SHIFT 11
#define COEFFICIENT_ONE (1 << COEFFICIENT_SHIFT)
#define ROUNDING (1 << (COEFFICIENT_SHIFT - 1))

/**
 * @brief Clamps a value to the range of a 16-bit sample.
 * @param value Value to clamp.
 * @return The clamped sample.
 */
static int16_t clamp_sample(int32_t value) {
    if (value > INT16_MAX) return INT16_MAX;
    if (value < INT16_MIN) return INT16_MIN;

    return (int16_t)value;
}

uint32_t dsp_adpcm_get_data_size(uint32_t sample_count) {
    uint32_t frame_count = (sample_count + DSP_ADPCM_SAMPLES_PER_FRAME - 1) / DSP_ADPCM_SAMPLES_PER_FRAME;
    return frame_count * DSP_ADPCM_FRAME_SIZE;
}

void dsp_adpcm_decode(DspAdpcmChannel *channel, const uint8_t *data, int16_t *samples, uint32_t sample_count) {
    uint32_t decoded = 0;
    while (decoded < sample_count) {
        // The header picks the pair of coefficients and the scale of the 14 samples that follow
        uint8_t header = *data++;
        int predictor = (header >> 4) & 0x7;
        int32_t scale = 1 << (header & 0xF);
        int32_t coefficient1 = channel->coefficients[predictor * 2];
        int32_t coefficient2 = channel->coefficients[predictor * 2 + 1];

        for (int index = 0; index < DSP_ADPCM_SAMPLES_PER_FRAME && decoded < sample_count; index++) {
            uint8_t byte = data[index / 2];
            int32_t nibble = index % 2 == 0 ? byte >> 4 : byte & 0xF;
            // The 4 bits are signed
            if (nibble >= 8) nibble -= 16;

            int32_t prediction = coefficient1 * channel->history1 + coefficient2 * channel->history2;
            // Multiplied rather than shifted: shifting a negative value to the left is undefined in C
            int16_t sample = clamp_sample((nibble * scale * COEFFICIENT_ONE + ROUNDING + prediction) >> COEFFICIENT_SHIFT);

            channel->history2 = channel->history1;
            channel->history1 = sample;
            samples[decoded++] = sample;
        }

        data += DSP_ADPCM_FRAME_SIZE - 1;
    }
}
