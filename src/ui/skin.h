#ifndef AETHRA_UI_SKIN_H
#define AETHRA_UI_SKIN_H

#include <stdbool.h>

#include <SDL.h>
#include <SDL_ttf.h>

#include "ui/icons.h"
#include "ui/nine_slice.h"

/** Most font variants (size and weight) kept open at once. */
#define SKIN_MAX_FONTS 24

/** Most shapes (corner radius and outline width) kept rendered at once. */
#define SKIN_MAX_SHAPES 32

/** Most icon variants (icon and size) kept as textures at once. */
#define SKIN_MAX_ICONS 32

/**
 * @brief Font opened at one size and weight.
 */
typedef struct {
    int size;
    bool is_bold;
    TTF_Font *font;
} SkinFont;

/**
 * @brief Rounded rectangle, filled or outlined, rendered for one corner radius.
 */
typedef struct {
    int radius;
    /** Width of the outline, 0 for a filled shape. */
    int thickness;
    NineSlice slice;
} SkinShape;

/**
 * @brief Icon rendered at one height.
 */
typedef struct {
    IconId icon;
    int height;
    SDL_Texture *texture;
} SkinIcon;

/**
 * @brief Fonts, shapes and icons shared by every screen, created the first time they are asked for.
 */
typedef struct {
    SDL_Renderer *renderer;
    SkinFont fonts[SKIN_MAX_FONTS];
    int font_count;
    SkinShape shapes[SKIN_MAX_SHAPES];
    int shape_count;
    SkinIcon icons[SKIN_MAX_ICONS];
    int icon_count;
} Skin;

/**
 * @brief Prepares an empty skin.
 * @param skin Skin to prepare.
 * @param renderer Renderer owning the textures of the skin.
 * @return true if the font of the platform can be opened, false otherwise.
 */
bool skin_create(Skin *skin, SDL_Renderer *renderer);

/**
 * @brief Releases every font, shape and icon. Safe on a partially created skin.
 * @param skin Skin to release.
 */
void skin_destroy(Skin *skin);

/**
 * @brief Gets the interface font at a size and weight.
 * @param skin Skin holding the fonts.
 * @param size Size of the font, in pixels.
 * @param is_bold true for the bold weight.
 * @return The font, or NULL if it cannot be opened.
 */
TTF_Font *skin_get_font(Skin *skin, int size, bool is_bold);

/**
 * @brief Gets the white rounded rectangle of a corner radius.
 * @param skin Skin holding the shapes.
 * @param radius Radius of the corners, in pixels.
 * @return The shape, or NULL if it cannot be rendered.
 */
const NineSlice *skin_get_shape(Skin *skin, int radius);

/**
 * @brief Gets the white outline of a rounded rectangle.
 * @param skin Skin holding the shapes.
 * @param radius Radius of the outer edge, in pixels.
 * @param thickness Width of the outline, in pixels.
 * @return The shape, or NULL if it cannot be rendered.
 */
const NineSlice *skin_get_outline(Skin *skin, int radius, int thickness);

/**
 * @brief Gets the white texture of an icon at a height.
 * @param skin Skin holding the icons.
 * @param icon Icon to get.
 * @param height Height of the icon, in pixels.
 * @return The texture, or NULL if it cannot be rendered.
 */
SDL_Texture *skin_get_icon(Skin *skin, IconId icon, int height);

#endif
