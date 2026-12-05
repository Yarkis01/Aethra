#include "ui/nine_slice.h"

#include "shared/logger.h"
#include "shared/math_utils.h"

// Width of the stretched middle slices, any uniform strip works
#define MIDDLE_SLICE_SIZE 2

/**
 * @brief Computes the signed distance from a point to a rounded rectangle centered on the origin.
 * @param x Horizontal position of the point, relative to the center.
 * @param y Vertical position of the point, relative to the center.
 * @param half_size Half of the side of the square rectangle.
 * @param radius Radius of the corners.
 * @return The distance, negative inside the rectangle.
 */
static float rounded_rect_distance(float x, float y, float half_size, float radius) {
    float qx = fabsf(x) - (half_size - radius);
    float qy = fabsf(y) - (half_size - radius);
    float outside_x = fmaxf(qx, 0.0f);
    float outside_y = fmaxf(qy, 0.0f);

    return sqrtf(outside_x * outside_x + outside_y * outside_y) + fminf(fmaxf(qx, qy), 0.0f) - radius;
}

/**
 * @brief Renders a white rounded square into a texture, with an alpha falloff around its edge.
 * @param slice Nine-slice to fill.
 * @param renderer Renderer owning the texture.
 * @param corner_size Size of the corner slices.
 * @param inset Margin between the texture border and the rounded square.
 * @param radius Radius of the corners of the rounded square.
 * @param softness Width of the alpha falloff: 1 for anti-aliasing, larger for a shadow.
 * @param thickness Width of the outline, 0 to fill the whole square.
 * @return true on success, false otherwise.
 */
static bool create_rounded_texture(
    NineSlice *slice,
    SDL_Renderer *renderer,
    int corner_size,
    int inset,
    int radius,
    float softness,
    int thickness
) {
    slice->texture = NULL;
    slice->corner_size = corner_size;
    slice->texture_size = corner_size * 2 + MIDDLE_SLICE_SIZE;

    int size = slice->texture_size;
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface == NULL) {
        LOG_ERROR("SDL_CreateRGBSurfaceWithFormat failed: %s", SDL_GetError());
        return false;
    }

    float center = size / 2.0f;
    float half_size = center - inset;
    for (int y = 0; y < size; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + y * surface->pitch);
        for (int x = 0; x < size; x++) {
            // Sample at the center of the pixel
            float distance = rounded_rect_distance(x + 0.5f - center, y + 0.5f - center, half_size, (float)radius);
            float coverage = math_clamp(0.5f - distance / softness, 0.0f, 1.0f);
            // An outline keeps only the band between the edge and the edge moved inward by the thickness
            if (thickness > 0) coverage *= math_clamp(0.5f + (distance + thickness) / softness, 0.0f, 1.0f);
            Uint32 alpha = (Uint32)(coverage * 255.0f + 0.5f);
            row[x] = (alpha << 24) | 0x00FFFFFFu;
        }
    }

    slice->texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (slice->texture == NULL) {
        LOG_ERROR("SDL_CreateTextureFromSurface failed: %s", SDL_GetError());
        return false;
    }

    SDL_SetTextureBlendMode(slice->texture, SDL_BLENDMODE_BLEND);
    return true;
}

bool nine_slice_create_rounded(NineSlice *slice, SDL_Renderer *renderer, int radius) {
    return create_rounded_texture(slice, renderer, radius, 0, radius, 1.0f, 0);
}

bool nine_slice_create_outline(NineSlice *slice, SDL_Renderer *renderer, int radius, int thickness) {
    // The corner slices must hold the whole band, even when the radius is smaller than the thickness
    int corner_size = radius > thickness ? radius : thickness;
    return create_rounded_texture(slice, renderer, corner_size, 0, radius, 1.0f, thickness);
}

bool nine_slice_create_shadow(NineSlice *slice, SDL_Renderer *renderer, int radius, int blur) {
    return create_rounded_texture(slice, renderer, radius + blur, blur, radius, blur * 2.0f, 0);
}

void nine_slice_destroy(NineSlice *slice) {
    if (slice->texture == NULL) return;

    SDL_DestroyTexture(slice->texture);
    slice->texture = NULL;
}

void nine_slice_draw(const NineSlice *slice, SDL_Renderer *renderer, SDL_FRect destination, SDL_Color color) {
    if (slice->texture == NULL || destination.w <= 0.0f || destination.h <= 0.0f) return;

    SDL_SetTextureColorMod(slice->texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(slice->texture, color.a);

    // Shrink the corners when the rectangle is smaller than two corners
    float corner = fminf((float)slice->corner_size, fminf(destination.w, destination.h) / 2.0f);
    int source_corner = slice->corner_size;
    int source_middle = slice->texture_size - source_corner * 2;

    int source_x[3] = { 0, source_corner, source_corner + source_middle };
    int source_w[3] = { source_corner, source_middle, source_corner };
    float destination_x[3] = { destination.x, destination.x + corner, destination.x + destination.w - corner };
    float destination_w[3] = { corner, destination.w - corner * 2.0f, corner };
    float destination_y[3] = { destination.y, destination.y + corner, destination.y + destination.h - corner };
    float destination_h[3] = { corner, destination.h - corner * 2.0f, corner };

    for (int row = 0; row < 3; row++) {
        for (int column = 0; column < 3; column++) {
            if (destination_w[column] <= 0.0f || destination_h[row] <= 0.0f) continue;

            SDL_Rect source = { source_x[column], source_x[row], source_w[column], source_w[row] };
            SDL_FRect target = { destination_x[column], destination_y[row], destination_w[column], destination_h[row] };
            SDL_RenderCopyF(renderer, slice->texture, &source, &target);
        }
    }
}
