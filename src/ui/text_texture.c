#include "ui/text_texture.h"

#include <stdio.h>
#include <string.h>

#include "shared/logger.h"

bool text_texture_set(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int wrap_width) {
    text_texture_destroy(text_texture);

    // An empty string cannot be rendered by SDL_ttf, it simply draws nothing
    if (text[0] == '\0') return true;

    SDL_Color white = { 0xFF, 0xFF, 0xFF, 0xFF };
    SDL_Surface *surface = wrap_width > 0
        ? TTF_RenderUTF8_Blended_Wrapped(font, text, white, (Uint32)wrap_width)
        : TTF_RenderUTF8_Blended(font, text, white);
    if (surface == NULL) {
        LOG_ERROR("Cannot render text \"%s\": %s", text, TTF_GetError());
        return false;
    }

    text_texture->texture = SDL_CreateTextureFromSurface(renderer, surface);
    text_texture->width = surface->w;
    text_texture->height = surface->h;
    SDL_FreeSurface(surface);
    if (text_texture->texture == NULL) {
        LOG_ERROR("SDL_CreateTextureFromSurface failed: %s", SDL_GetError());
        return false;
    }

    return true;
}

bool text_texture_set_centered(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int wrap_width) {
    // The fonts are shared: the alignment goes back to the left for the other texts
    TTF_SetFontWrappedAlign(font, TTF_WRAPPED_ALIGN_CENTER);
    bool is_set = text_texture_set(text_texture, renderer, font, text, wrap_width);
    TTF_SetFontWrappedAlign(font, TTF_WRAPPED_ALIGN_LEFT);
    return is_set;
}

void text_texture_destroy(TextTexture *text_texture) {
    if (text_texture->texture != NULL) SDL_DestroyTexture(text_texture->texture);

    text_texture->texture = NULL;
    text_texture->width = 0;
    text_texture->height = 0;
}

void text_texture_draw(const TextTexture *text_texture, SDL_Renderer *renderer, float x, float y, SDL_Color color) {
    if (text_texture->texture == NULL) return;

    SDL_SetTextureColorMod(text_texture->texture, color.r, color.g, color.b);
    SDL_SetTextureAlphaMod(text_texture->texture, color.a);

    SDL_FRect destination = { x, y, (float)text_texture->width, (float)text_texture->height };
    SDL_RenderCopyF(renderer, text_texture->texture, NULL, &destination);
}

/**
 * @brief Moves back to the start of the UTF-8 character that holds a byte, so that a cut never splits a character.
 * @param text Text.
 * @param length Position of the cut.
 * @return The position of the cut, on a character boundary.
 */
static size_t align_to_character(const char *text, size_t length) {
    // Continuation bytes look like 10xxxxxx
    while (length > 0 && ((unsigned char)text[length] & 0xC0) == 0x80) length--;
    return length;
}

bool text_texture_set_fitted(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int max_width) {
    int width = 0;
    if (TTF_SizeUTF8(font, text, &width, NULL) != 0 || width <= max_width)
        return text_texture_set(text_texture, renderer, font, text, 0);

    // Keep the longest beginning that still fits with the ellipsis after it
    char buffer[TEXT_TEXTURE_MAX_FITTED_LENGTH];
    size_t low = 0;
    size_t high = strlen(text);
    if (high > sizeof(buffer) - sizeof(TEXT_TEXTURE_ELLIPSIS)) high = sizeof(buffer) - sizeof(TEXT_TEXTURE_ELLIPSIS);

    while (low < high) {
        size_t middle = align_to_character(text, (low + high + 1) / 2);
        if (middle <= low) break;

        snprintf(buffer, sizeof(buffer), "%.*s" TEXT_TEXTURE_ELLIPSIS, (int)middle, text);
        if (TTF_SizeUTF8(font, buffer, &width, NULL) == 0 && width <= max_width) low = middle;
        else high = middle - 1;
    }

    low = align_to_character(text, low);
    snprintf(buffer, sizeof(buffer), "%.*s" TEXT_TEXTURE_ELLIPSIS, (int)low, text);
    return text_texture_set(text_texture, renderer, font, buffer, 0);
}
