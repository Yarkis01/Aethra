#include "ui/draw.h"

#include <math.h>

#include "shared/math_utils.h"
#include "ui/theme.h"

SDL_Color draw_fade(SDL_Color color, float opacity) {
    color.a = (Uint8)(color.a * math_clamp(opacity, 0.0f, 1.0f) + 0.5f);
    return color;
}

SDL_Color draw_blend(SDL_Color from, SDL_Color to, float t) {
    t = math_clamp(t, 0.0f, 1.0f);
    return (SDL_Color){
        (Uint8)(math_lerp(from.r, to.r, t) + 0.5f),
        (Uint8)(math_lerp(from.g, to.g, t) + 0.5f),
        (Uint8)(math_lerp(from.b, to.b, t) + 0.5f),
        (Uint8)(math_lerp(from.a, to.a, t) + 0.5f),
    };
}

void draw_rect(SDL_Renderer *renderer, SDL_FRect rect, SDL_Color color) {
    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRectF(renderer, &rect);
}

void draw_rounded_rect(Skin *skin, SDL_FRect rect, int radius, SDL_Color color) {
    const NineSlice *shape = skin_get_shape(skin, radius);
    if (shape == NULL) {
        draw_rect(skin->renderer, rect, color);
        return;
    }

    nine_slice_draw(shape, skin->renderer, rect, color);
}

void draw_focus_ring(Skin *skin, SDL_FRect rect, int radius, int gap, SDL_Color color) {
    // The outline follows the element: its radius grows by the distance it stands away from it
    int spread = gap + THEME_FOCUS_WIDTH;
    const NineSlice *outline = skin_get_outline(skin, radius + spread, THEME_FOCUS_WIDTH);
    if (outline == NULL) return;

    SDL_FRect ring = { rect.x - spread, rect.y - spread, rect.w + spread * 2, rect.h + spread * 2 };
    nine_slice_draw(outline, skin->renderer, ring, color);
}

void draw_icon(Skin *skin, IconId icon, int height, float x, float y, SDL_Color color) {
    SDL_Texture *texture = skin_get_icon(skin, icon, height);
    if (texture == NULL) return;

    // The logo has its own colors, only its opacity follows the requested color
    if (icon == ICON_LOGO) SDL_SetTextureColorMod(texture, 0xFF, 0xFF, 0xFF);
    else SDL_SetTextureColorMod(texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(texture, color.a);

    SDL_FRect destination = { floorf(x), floorf(y), (float)icons_get_width(icon, height), (float)height };
    SDL_RenderCopyF(skin->renderer, texture, NULL, &destination);
}

void draw_icon_bottom(Skin *skin, IconId icon, int height, float x, float y, float top_fraction, SDL_Color color) {
    SDL_Texture *texture = skin_get_icon(skin, icon, height);
    if (texture == NULL) return;

    int width = icons_get_width(icon, height);
    int top = (int)(math_clamp(top_fraction, 0.0f, 1.0f) * height + 0.5f);
    if (top >= height) return;

    SDL_SetTextureColorMod(texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(texture, color.a);

    SDL_Rect source = { 0, top, width, height - top };
    SDL_FRect destination = { floorf(x), floorf(y) + top, (float)width, (float)(height - top) };
    SDL_RenderCopyF(skin->renderer, texture, &source, &destination);
}

void draw_text(SDL_Renderer *renderer, const TextTexture *text, float x, float y, SDL_Color color) {
    text_texture_draw(text, renderer, floorf(x), floorf(y), color);
}
