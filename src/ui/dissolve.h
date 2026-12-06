#ifndef AETHRA_UI_DISSOLVE_H
#define AETHRA_UI_DISSOLVE_H

#include <stdbool.h>

#include <SDL.h>

/** Side of the grid of fragments a picture breaks into. */
#define DISSOLVE_GRID_SIZE 10

#define DISSOLVE_FRAGMENT_COUNT (DISSOLVE_GRID_SIZE * DISSOLVE_GRID_SIZE)

/**
 * @brief One piece of the picture, which breaks away and drifts off like dust.
 */
typedef struct {
    /** Distance travelled from its place in the picture. */
    float offset_x;
    float offset_y;
    float velocity_x;
    float velocity_y;
    /** Time before it breaks away, so that the picture crumbles in a wave. */
    float delay;
} DissolveFragment;

/**
 * @brief Disintegration of a picture: it crumbles into fragments that fly away and fade out.
 */
typedef struct {
    bool is_running;
    /** Picture that crumbles, owned by the effect. */
    SDL_Texture *picture;
    int picture_size;
    /** Where the picture stood when it started to crumble. */
    SDL_FRect rect;
    float elapsed;
    DissolveFragment fragments[DISSOLVE_FRAGMENT_COUNT];
} Dissolve;

/**
 * @brief Starts the disintegration of a picture.
 * @param dissolve Effect to start; a running one is stopped first.
 * @param picture Square picture that crumbles; the effect owns it from now on.
 * @param rect Where the picture stands, in the coordinates given later to dissolve_draw().
 */
void dissolve_start(Dissolve *dissolve, SDL_Texture *picture, SDL_FRect rect);

/**
 * @brief Moves the fragments, and stops the effect once they have all faded out.
 * @param dissolve Effect.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void dissolve_update(Dissolve *dissolve, float delta_time);

/**
 * @brief Gets how far the effect has gone.
 * @param dissolve Effect.
 * @return 0 when it starts, 1 when the last fragment has faded out.
 */
float dissolve_get_progress(const Dissolve *dissolve);

/**
 * @brief Draws the fragments still visible.
 * @param dissolve Effect.
 * @param renderer Renderer.
 * @param origin_x Horizontal shift added to the rectangle given at start, such as a scroll.
 * @param origin_y Vertical shift added to the rectangle given at start.
 */
void dissolve_draw(const Dissolve *dissolve, SDL_Renderer *renderer, float origin_x, float origin_y);

/**
 * @brief Stops the effect and releases its picture. Safe on a stopped effect.
 * @param dissolve Effect.
 */
void dissolve_stop(Dissolve *dissolve);

#endif
