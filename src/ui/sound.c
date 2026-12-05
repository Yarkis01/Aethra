#include "ui/sound.h"

#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "platform/platform.h"
#include "shared/audio/sound_archive.h"
#include "shared/logger.h"

#define OUTPUT_RATE 48000
#define OUTPUT_CHANNELS 2
/** Frames mixed at once: about 10 ms, short enough for a click to feel immediate. */
#define OUTPUT_FRAMES 512
#define VOICE_COUNT 4
/**
 * Quiet time after a blocked move: a held direction tries again every 90 ms at the end of a list,
 * and each try pushes the end of the quiet time, so that the limit is heard once per press.
 */
#define LIMIT_QUIET_MS 150
#define PATH_LENGTH 512

/**
 * @brief Where an effect comes from in the sound archive of the system menu.
 */
typedef struct {
    /** Name of the sound in the archive, the one the system menu plays for the same gesture. */
    const char *name;
    /** Volume, 1 for the level of the archive. */
    float volume;
} EffectSource;

/**
 * @brief Effect ready to play: mono samples at the output rate.
 */
typedef struct {
    int16_t *samples;
    int sample_count;
    float volume;
} Clip;

/**
 * @brief One sound being played.
 */
typedef struct {
    const Clip *clip;
    int position;
} Voice;

static const EffectSource EFFECT_SOURCES[SOUND_EFFECT_COUNT] = {
    [SOUND_EFFECT_GRID_FOCUS] = { "SeGameIconFocus", 0.5f },
    [SOUND_EFFECT_GRID_LIMIT] = { "SeGameIconLimit", 1.0f },
    [SOUND_EFFECT_LIST_FOCUS] = { "SeBtnFocus", 1.0f },
    [SOUND_EFFECT_LIST_LIMIT] = { "SeKeyErrorCursor", 1.0f },
    [SOUND_EFFECT_VALUE] = { "SeSliderTickOver", 1.0f },
    [SOUND_EFFECT_TOGGLE_ON] = { "SeToggleBtnOn", 1.0f },
    [SOUND_EFFECT_TOGGLE_OFF] = { "SeToggleBtnOff", 1.0f },
    [SOUND_EFFECT_TAB] = { "SeGameIconScroll", 1.0f },
    [SOUND_EFFECT_POPUP] = { "SeDialogOpen", 1.0f },
    [SOUND_EFFECT_CONFIRM] = { "SeBtnDecide", 1.0f },
    [SOUND_EFFECT_BACK] = { "SeFooterDecideBack", 1.0f },
    [SOUND_EFFECT_FAVORITE_ADD] = { "SeGameIconAdd", 1.0f },
    [SOUND_EFFECT_FAVORITE_REMOVE] = { "SeSelectUncheck", 1.0f },
    [SOUND_EFFECT_ERROR] = { "SeInsertError", 1.0f },
};

static const char *const EFFECT_NAMES[SOUND_EFFECT_COUNT] = {
    [SOUND_EFFECT_GRID_FOCUS] = "grid_focus",
    [SOUND_EFFECT_GRID_LIMIT] = "grid_limit",
    [SOUND_EFFECT_LIST_FOCUS] = "list_focus",
    [SOUND_EFFECT_LIST_LIMIT] = "list_limit",
    [SOUND_EFFECT_VALUE] = "value",
    [SOUND_EFFECT_TOGGLE_ON] = "toggle_on",
    [SOUND_EFFECT_TOGGLE_OFF] = "toggle_off",
    [SOUND_EFFECT_TAB] = "tab",
    [SOUND_EFFECT_POPUP] = "popup",
    [SOUND_EFFECT_CONFIRM] = "confirm",
    [SOUND_EFFECT_BACK] = "back",
    [SOUND_EFFECT_FAVORITE_ADD] = "favorite_add",
    [SOUND_EFFECT_FAVORITE_REMOVE] = "favorite_remove",
    [SOUND_EFFECT_ERROR] = "error",
};

static SDL_AudioDeviceID s_device = 0;
static Clip s_clips[SOUND_EFFECT_COUNT];
static Voice s_voices[VOICE_COUNT];
static bool s_is_enabled = true;
/** Time of the last blocked move, heard or not. */
static Uint32 s_last_limit_ticks = 0;

/**
 * @brief Mixes the voices into the output buffer; called by SDL on its audio thread.
 * @param user_data Unused.
 * @param stream Output buffer, interleaved stereo 16-bit samples.
 * @param length Size of the buffer, in bytes.
 */
static void mix_voices(void *user_data, Uint8 *stream, int length) {
    (void)user_data;
    int16_t *output = (int16_t *)stream;
    int frame_count = length / (int)(sizeof(int16_t) * OUTPUT_CHANNELS);

    for (int frame = 0; frame < frame_count; frame++) {
        float mixed = 0.0f;
        for (int index = 0; index < VOICE_COUNT; index++) {
            Voice *voice = &s_voices[index];
            if (voice->clip == NULL) continue;

            mixed += voice->clip->samples[voice->position] * voice->clip->volume;
            voice->position++;
            if (voice->position >= voice->clip->sample_count) voice->clip = NULL;
        }

        int16_t sample = (int16_t)SDL_clamp(mixed, (float)INT16_MIN, (float)INT16_MAX);
        output[frame * OUTPUT_CHANNELS] = sample;
        output[frame * OUTPUT_CHANNELS + 1] = sample;
    }
}

/**
 * @brief Turns a decoded wave into a clip at the output rate, with a linear interpolation.
 * @param wave Decoded wave.
 * @param volume Volume of the clip.
 * @param clip Clip to fill.
 * @return true on success.
 */
static bool make_clip(const SoundWave *wave, float volume, Clip *clip) {
    int count = (int)((int64_t)wave->sample_count * OUTPUT_RATE / wave->sample_rate);
    if (count <= 0) return false;

    clip->samples = malloc((size_t)count * sizeof(int16_t));
    if (clip->samples == NULL) return false;

    double step = (double)wave->sample_rate / OUTPUT_RATE;
    for (int index = 0; index < count; index++) {
        double position = index * step;
        int first = (int)position;
        int second = first + 1 < wave->sample_count ? first + 1 : first;
        double weight = position - first;
        clip->samples[index] = (int16_t)(wave->samples[first] * (1.0 - weight) + wave->samples[second] * weight);
    }

    clip->sample_count = count;
    clip->volume = volume;
    return true;
}

/**
 * @brief Loads an effect from the archive.
 * @param archive Open sound archive.
 * @param effect Effect to load.
 * @return The name that was loaded, NULL when it is missing.
 */
static const char *load_effect(const SoundArchive *archive, SoundEffect effect) {
    const EffectSource *source = &EFFECT_SOURCES[effect];
    SoundWave wave;
    if (!sound_archive_load_wave(archive, source->name, &wave)) return NULL;

    bool is_made = make_clip(&wave, source->volume, &s_clips[effect]);
    sound_wave_free(&wave);
    return is_made ? source->name : NULL;
}

/**
 * @brief Loads every effect from the sound archive of the system menu.
 * @return true if at least one effect was loaded.
 */
static bool load_effects(void) {
    char path[PATH_LENGTH];
    if (!platform_open_system_sounds(path, sizeof(path))) {
        LOG_WARN("The sound archive of the system menu cannot be reached");
        return false;
    }

    SoundArchive archive;
    if (!sound_archive_open(&archive, path)) {
        LOG_WARN("The sound archive %s cannot be read", path);
        platform_close_system_sounds();
        return false;
    }

    int loaded_count = 0;
    for (int effect = 0; effect < SOUND_EFFECT_COUNT; effect++) {
        if (load_effect(&archive, (SoundEffect)effect) != NULL) loaded_count++;
        else LOG_WARN("Sound effect %s missing: %s not found", EFFECT_NAMES[effect], EFFECT_SOURCES[effect].name);
    }

    LOG_INFO("%d of %d sound effects loaded", loaded_count, SOUND_EFFECT_COUNT);
    sound_archive_close(&archive);
    platform_close_system_sounds();
    return loaded_count > 0;
}

/**
 * @brief Releases the samples of every effect.
 */
static void free_clips(void) {
    for (int effect = 0; effect < SOUND_EFFECT_COUNT; effect++) {
        free(s_clips[effect].samples);
        s_clips[effect] = (Clip){ 0 };
    }
}

void sound_init(void) {
    memset(s_clips, 0, sizeof(s_clips));
    memset(s_voices, 0, sizeof(s_voices));
    if (!load_effects()) {
        LOG_WARN("No sound effect could be loaded, the interface stays silent");
        free_clips();
        return;
    }

    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
        LOG_ERROR("SDL audio failed: %s", SDL_GetError());
        free_clips();
        return;
    }

    SDL_AudioSpec wanted = { 0 };
    wanted.freq = OUTPUT_RATE;
    wanted.format = AUDIO_S16SYS;
    wanted.channels = OUTPUT_CHANNELS;
    wanted.samples = OUTPUT_FRAMES;
    wanted.callback = mix_voices;
    s_device = SDL_OpenAudioDevice(NULL, 0, &wanted, NULL, 0);
    if (s_device == 0) {
        LOG_ERROR("SDL_OpenAudioDevice failed: %s", SDL_GetError());
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        free_clips();
        return;
    }

    SDL_PauseAudioDevice(s_device, 0);
}

void sound_shutdown(void) {
    if (s_device != 0) {
        SDL_CloseAudioDevice(s_device);
        SDL_QuitSubSystem(SDL_INIT_AUDIO);
        s_device = 0;
    }

    free_clips();
}

void sound_set_enabled(bool is_enabled) {
    s_is_enabled = is_enabled;
}

/**
 * @brief Tells whether a blocked move comes from a direction still held, and records it.
 * @param effect Effect about to play.
 * @return true when the effect is a limit repeated by a held direction.
 */
static bool is_held_limit(SoundEffect effect) {
    if (effect != SOUND_EFFECT_GRID_LIMIT && effect != SOUND_EFFECT_LIST_LIMIT) return false;

    Uint32 now = SDL_GetTicks();
    bool is_repeat = s_last_limit_ticks != 0 && now - s_last_limit_ticks < LIMIT_QUIET_MS;
    s_last_limit_ticks = now;
    return is_repeat;
}

void sound_play(SoundEffect effect) {
    const Clip *clip = &s_clips[effect];
    if (is_held_limit(effect)) return;
    if (!s_is_enabled || s_device == 0 || clip->samples == NULL) return;

    SDL_LockAudioDevice(s_device);

    // The same effect starts over rather than piling up; otherwise a free voice, or the one closest to its end
    Voice *chosen = NULL;
    for (int index = 0; index < VOICE_COUNT && chosen == NULL; index++) {
        if (s_voices[index].clip == clip) chosen = &s_voices[index];
    }

    for (int index = 0; index < VOICE_COUNT && chosen == NULL; index++) {
        if (s_voices[index].clip == NULL) chosen = &s_voices[index];
    }

    if (chosen == NULL) {
        chosen = &s_voices[0];
        for (int index = 1; index < VOICE_COUNT; index++) {
            int remaining = s_voices[index].clip->sample_count - s_voices[index].position;
            if (remaining < chosen->clip->sample_count - chosen->position) chosen = &s_voices[index];
        }
    }

    chosen->clip = clip;
    chosen->position = 0;
    SDL_UnlockAudioDevice(s_device);
}
