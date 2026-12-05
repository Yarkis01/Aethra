#ifndef AETHRA_UI_NINE_SLICE_H
#define AETHRA_UI_NINE_SLICE_H

#include <stdbool.h>

#include <SDL.h>

/**
 * @brief White texture with rounded corners, stretched to any size without distorting its corners.
 * It is tinted when drawn, so that one texture serves every color and theme.
 */
typedef struct {
    SDL_Texture *texture;
    /** Size of the corner slices, in pixels. */
    int corner_size;
    /** Width and height of the square texture, in pixels. */
    int texture_size;
} NineSlice;

/**
 * @brief Creates an anti-aliased rounded rectangle.
 * @param slice Nine-slice to create.
 * @param renderer Renderer owning the texture.
 * @param radius Radius of the corners, in pixels.
 * @return true on success, false otherwise.
 */
bool nine_slice_create_rounded(NineSlice *slice, SDL_Renderer *renderer, int radius);

/**
 * @brief Creates the anti-aliased outline of a rounded rectangle.
 * @param slice Nine-slice to fill.
 * @param renderer Renderer owning the texture.
 * @param radius Radius of the outer edge of the outline.
 * @param thickness Width of the outline, in pixels.
 * @return true on success, false otherwise.
 */
bool nine_slice_create_outline(NineSlice *slice, SDL_Renderer *renderer, int radius, int thickness);

/**
 * @brief Creates a soft shadow of a rounded rectangle.
 * The drawn rectangle must be expanded by blur pixels on each side to match the casting shape.
 * @param slice Nine-slice to create.
 * @param renderer Renderer owning the texture.
 * @param radius Radius of the corners of the casting shape, in pixels.
 * @param blur Width of the shadow falloff, in pixels.
 * @return true on success, false otherwise.
 */
bool nine_slice_create_shadow(NineSlice *slice, SDL_Renderer *renderer, int radius, int blur);

/**
 * @brief Releases the texture of a nine-slice. Safe on a nine-slice that was never created.
 * @param slice Nine-slice to release.
 */
void nine_slice_destroy(NineSlice *slice);

/**
 * @brief Draws a nine-slice stretched to a rectangle.
 * @param slice Nine-slice to draw.
 * @param renderer Renderer to draw with.
 * @param destination Rectangle to fill, in logical coordinates.
 * @param color Tint, its alpha is used as opacity.
 */
void nine_slice_draw(const NineSlice *slice, SDL_Renderer *renderer, SDL_FRect destination, SDL_Color color);

#endif
