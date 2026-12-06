#include "ui/dissolve.h"

#include <stdint.h>

#include "shared/math_utils.h"

/** Time for the wave to cross the picture, from its bottom left corner to its top right one. */
#define SWEEP_DURATION 0.32f
/** Random part of the delay of each fragment, so that the wave edge is ragged. */
#define DELAY_JITTER 0.06f
/** Time a fragment takes to fade out once it has broken away. */
#define FRAGMENT_LIFETIME 0.5f
#define TOTAL_DURATION (SWEEP_DURATION + DELAY_JITTER + FRAGMENT_LIFETIME)

// Fragments are blown up and to the right, in pixels per second
#define VELOCITY_X_MIN 50.0f
#define VELOCITY_X_RANGE 110.0f
#define VELOCITY_Y_MIN -40.0f
#define VELOCITY_Y_RANGE -100.0f
/** Upward pull, so that the dust rises like smoke. */
#define LIFT -140.0f
/** Size of a fragment when it disappears, relative to its size in the picture. */
#define END_SCALE 0.35f

/**
 * @brief Gives a stable pseudo-random number for a seed, so that the effect needs no random state.
 * @param seed Seed.
 * @return A number between 0 and 1.
 */
static float hash_to_unit(uint32_t seed) {
    seed ^= seed >> 16;
    seed *= 0x7FEB352Du;
    seed ^= seed >> 15;
    seed *= 0x846CA68Bu;
    seed ^= seed >> 16;
    return (float)(seed & 0xFFFFu) / (float)0xFFFFu;
}

/**
 * @brief Gets the time a fragment has spent away from the picture.
 * @param dissolve Effect.
 * @param fragment Fragment.
 * @return The time, 0 while it is still in place.
 */
static float get_fragment_age(const Dissolve *dissolve, const DissolveFragment *fragment) {
    float age = dissolve->elapsed - fragment->delay;
    return age > 0.0f ? age : 0.0f;
}

void dissolve_start(Dissolve *dissolve, SDL_Texture *picture, SDL_FRect rect) {
    dissolve_stop(dissolve);

    int width = 0;
    SDL_QueryTexture(picture, NULL, NULL, &width, NULL);
    dissolve->is_running = true;
    dissolve->picture = picture;
    dissolve->picture_size = width;
    dissolve->rect = rect;
    dissolve->elapsed = 0.0f;

    int last = DISSOLVE_GRID_SIZE - 1;
    for (int row = 0; row < DISSOLVE_GRID_SIZE; row++) {
        for (int column = 0; column < DISSOLVE_GRID_SIZE; column++) {
            uint32_t seed = (uint32_t)(row * DISSOLVE_GRID_SIZE + column) * 3u;
            DissolveFragment *fragment = &dissolve->fragments[row * DISSOLVE_GRID_SIZE + column];

            // The wave starts at the bottom left corner and reaches the top right one last
            float wave = (float)(column + (last - row)) / (float)(last * 2);
            fragment->delay = wave * SWEEP_DURATION + hash_to_unit(seed) * DELAY_JITTER;
            fragment->velocity_x = VELOCITY_X_MIN + hash_to_unit(seed + 1u) * VELOCITY_X_RANGE;
            fragment->velocity_y = VELOCITY_Y_MIN + hash_to_unit(seed + 2u) * VELOCITY_Y_RANGE;
            fragment->offset_x = 0.0f;
            fragment->offset_y = 0.0f;
        }
    }
}

void dissolve_update(Dissolve *dissolve, float delta_time) {
    if (!dissolve->is_running) return;

    dissolve->elapsed += delta_time;
    if (dissolve->elapsed >= TOTAL_DURATION) {
        dissolve_stop(dissolve);
        return;
    }

    for (int index = 0; index < DISSOLVE_FRAGMENT_COUNT; index++) {
        DissolveFragment *fragment = &dissolve->fragments[index];
        if (get_fragment_age(dissolve, fragment) <= 0.0f) continue;

        fragment->velocity_y += LIFT * delta_time;
        fragment->offset_x += fragment->velocity_x * delta_time;
        fragment->offset_y += fragment->velocity_y * delta_time;
    }
}

float dissolve_get_progress(const Dissolve *dissolve) {
    if (!dissolve->is_running) return 1.0f;

    return math_clamp(dissolve->elapsed / TOTAL_DURATION, 0.0f, 1.0f);
}

void dissolve_draw(const Dissolve *dissolve, SDL_Renderer *renderer, float origin_x, float origin_y) {
    if (!dissolve->is_running) return;

    float cell = dissolve->rect.w / DISSOLVE_GRID_SIZE;
    for (int index = 0; index < DISSOLVE_FRAGMENT_COUNT; index++) {
        const DissolveFragment *fragment = &dissolve->fragments[index];
        float life = math_clamp(get_fragment_age(dissolve, fragment) / FRAGMENT_LIFETIME, 0.0f, 1.0f);
        if (life >= 1.0f) continue;

        int row = index / DISSOLVE_GRID_SIZE;
        int column = index % DISSOLVE_GRID_SIZE;
        int source_x = column * dissolve->picture_size / DISSOLVE_GRID_SIZE;
        int source_y = row * dissolve->picture_size / DISSOLVE_GRID_SIZE;
        SDL_Rect source = {
            source_x,
            source_y,
            (column + 1) * dissolve->picture_size / DISSOLVE_GRID_SIZE - source_x,
            (row + 1) * dissolve->picture_size / DISSOLVE_GRID_SIZE - source_y,
        };

        // A fragment shrinks around its center while it drifts away
        float size = cell * math_lerp(1.0f, END_SCALE, life);
        float center_x = origin_x + dissolve->rect.x + (column + 0.5f) * cell + fragment->offset_x;
        float center_y = origin_y + dissolve->rect.y + (row + 0.5f) * cell + fragment->offset_y;
        SDL_FRect target = { center_x - size / 2.0f, center_y - size / 2.0f, size, size };

        // Faster at first, so that a fragment fades as soon as it breaks away
        float opacity = (1.0f - life) * (1.0f - life);
        SDL_SetTextureAlphaMod(dissolve->picture, (Uint8)(opacity * 0xFF));
        SDL_RenderCopyF(renderer, dissolve->picture, &source, &target);
    }

    SDL_SetTextureAlphaMod(dissolve->picture, 0xFF);
}

void dissolve_stop(Dissolve *dissolve) {
    if (dissolve->picture != NULL) SDL_DestroyTexture(dissolve->picture);
    dissolve->picture = NULL;
    dissolve->is_running = false;
}
