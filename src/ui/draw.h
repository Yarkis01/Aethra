#ifndef AETHRA_UI_DRAW_H
#define AETHRA_UI_DRAW_H

#include <SDL.h>

#include "ui/skin.h"
#include "ui/text_texture.h"

/**
 * @brief Gets a color with its alpha multiplied by an opacity.
 * @param color Color to fade.
 * @param opacity Opacity between 0 and 1.
 * @return The faded color.
 */
SDL_Color draw_fade(SDL_Color color, float opacity);

/**
 * @brief Blends two colors.
 * @param from Color when t is 0.
 * @param to Color when t is 1.
 * @param t Blend factor between 0 and 1.
 * @return The blended color.
 */
SDL_Color draw_blend(SDL_Color from, SDL_Color to, float t);

/**
 * @brief Fills a rectangle with square corners.
 * @param renderer Renderer to draw with.
 * @param rect Rectangle to fill.
 * @param color Fill color.
 */
void draw_rect(SDL_Renderer *renderer, SDL_FRect rect, SDL_Color color);

/**
 * @brief Fills a rectangle with rounded corners.
 * @param skin Skin providing the shape.
 * @param rect Rectangle to fill.
 * @param radius Radius of the corners, in pixels; a radius of half the height draws a pill.
 * @param color Fill color.
 */
void draw_rounded_rect(Skin *skin, SDL_FRect rect, int radius, SDL_Color color);

/**
 * @brief Draws the accent outline that marks the focused element, slightly away from its edge.
 * @param skin Skin providing the shape.
 * @param rect Rectangle of the focused element.
 * @param radius Radius of the corners of the element.
 * @param gap Space between the element and the outline.
 * @param color Color of the outline.
 */
void draw_focus_ring(Skin *skin, SDL_FRect rect, int radius, int gap, SDL_Color color);

/**
 * @brief Draws an icon tinted with a color.
 * @param skin Skin providing the icon.
 * @param icon Icon to draw.
 * @param height Height of the icon, in pixels.
 * @param x Left edge.
 * @param y Top edge.
 * @param color Tint; the logo ignores it except for its alpha.
 */
void draw_icon(Skin *skin, IconId icon, int height, float x, float y, SDL_Color color);

/**
 * @brief Draws only the bottom part of an icon, to show how full something is.
 * @param skin Skin providing the icon.
 * @param icon Icon to draw.
 * @param height Height of the icon, in pixels.
 * @param x Left edge of the whole icon.
 * @param y Top edge of the whole icon.
 * @param top_fraction Part of the icon cut from the top, between 0 and 1.
 * @param color Tint of the icon.
 */
void draw_icon_bottom(Skin *skin, IconId icon, int height, float x, float y, float top_fraction, SDL_Color color);

/**
 * @brief Draws a text with its top-left corner snapped to whole pixels, so that it stays sharp.
 * @param renderer Renderer to draw with.
 * @param text Text to draw.
 * @param x Left edge.
 * @param y Top edge.
 * @param color Color of the text.
 */
void draw_text(SDL_Renderer *renderer, const TextTexture *text, float x, float y, SDL_Color color);

#endif
