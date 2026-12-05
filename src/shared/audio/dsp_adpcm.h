#ifndef AETHRA_SHARED_AUDIO_DSP_ADPCM_H
#define AETHRA_SHARED_AUDIO_DSP_ADPCM_H

#include <stdint.h>

/** Samples held by one 8-byte frame of DSP-ADPCM data. */
#define DSP_ADPCM_SAMPLES_PER_FRAME 14

/** Bytes of one frame: a header byte, then 14 samples of 4 bits. */
#define DSP_ADPCM_FRAME_SIZE 8

/** Coefficients of a DSP-ADPCM channel: 8 pairs, one per predictor. */
#define DSP_ADPCM_COEFFICIENT_COUNT 16

/**
 * @brief Decoding state and parameters of one DSP-ADPCM channel.
 */
typedef struct {
    int16_t coefficients[DSP_ADPCM_COEFFICIENT_COUNT];
    /** The two previous samples, which every new sample is predicted from. */
    int16_t history1;
    int16_t history2;
} DspAdpcmChannel;

/**
 * @brief Gets the size of the encoded data that holds a number of samples.
 * @param sample_count Number of samples.
 * @return The size, in bytes.
 */
uint32_t dsp_adpcm_get_data_size(uint32_t sample_count);

/**
 * @brief Decodes DSP-ADPCM data (the sound format of Nintendo consoles) to 16-bit samples.
 * @param channel Coefficients and starting history of the channel, updated as it decodes.
 * @param data Encoded data, at least dsp_adpcm_get_data_size(sample_count) bytes.
 * @param samples Buffer receiving sample_count samples.
 * @param sample_count Number of samples to decode.
 */
void dsp_adpcm_decode(DspAdpcmChannel *channel, const uint8_t *data, int16_t *samples, uint32_t sample_count);

#endif
