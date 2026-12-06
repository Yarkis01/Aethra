#ifndef AETHRA_UI_TEXT_TEXTURE_H
#define AETHRA_UI_TEXT_TEXTURE_H

#include <stdbool.h>

#include <SDL.h>
#include <SDL_ttf.h>

/**
 * @brief Text rendered once in white, then tinted when drawn.
 * Text is rendered when it changes (language switch), never every frame.
 */
typedef struct {
    SDL_Texture *texture;
    int width;
    int height;
} TextTexture;

/**
 * @brief Renders a text into a texture, replacing the previous one.
 * @param text_texture Text texture to fill.
 * @param renderer Renderer owning the texture.
 * @param font Font to render with.
 * @param text UTF-8 text to render.
 * @param wrap_width Maximum width before wrapping to a new line, 0 to disable wrapping.
 * @return true on success, false otherwise.
 */
bool text_texture_set(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int wrap_width);

/**
 * @brief Renders a text wrapped at a width, each line centered, replacing the previous one.
 * @param text_texture Text texture to fill.
 * @param renderer Renderer owning the texture.
 * @param font Font to render with.
 * @param text UTF-8 text to render.
 * @param wrap_width Maximum width before wrapping to a new line.
 * @return true on success, false otherwise.
 */
bool text_texture_set_centered(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int wrap_width);

/** Mark added at the end of a text that had to be cut. */
#define TEXT_TEXTURE_ELLIPSIS "…"

/** Longest text that text_texture_set_fitted() can cut, in bytes. */
#define TEXT_TEXTURE_MAX_FITTED_LENGTH 512

/**
 * @brief Renders a text on one line, cut with an ellipsis when it is wider than a width.
 * @param text_texture Text texture to fill.
 * @param renderer Renderer owning the texture.
 * @param font Font of the text.
 * @param text Text to render.
 * @param max_width Widest the text can be, in pixels.
 * @return true on success, false otherwise.
 */
bool text_texture_set_fitted(TextTexture *text_texture, SDL_Renderer *renderer, TTF_Font *font, const char *text, int max_width);

/**
 * @brief Releases the texture. Safe on a text texture that was never filled.
 * @param text_texture Text texture to release.
 */
void text_texture_destroy(TextTexture *text_texture);

/**
 * @brief Draws the text with its top-left corner at a position.
 * @param text_texture Text texture to draw.
 * @param renderer Renderer to draw with.
 * @param x Horizontal position, in logical coordinates.
 * @param y Vertical position, in logical coordinates.
 * @param color Tint, its alpha is used as opacity.
 */
void text_texture_draw(const TextTexture *text_texture, SDL_Renderer *renderer, float x, float y, SDL_Color color);

#endif
