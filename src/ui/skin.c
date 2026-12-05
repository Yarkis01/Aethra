#include "ui/skin.h"

#include <string.h>

#include "platform/platform.h"
#include "shared/logger.h"

// Opened at startup only to check that the platform font is available
#define SKIN_CHECK_FONT_SIZE 16

bool skin_create(Skin *skin, SDL_Renderer *renderer) {
    memset(skin, 0, sizeof(*skin));
    skin->renderer = renderer;

    return skin_get_font(skin, SKIN_CHECK_FONT_SIZE, false) != NULL;
}

void skin_destroy(Skin *skin) {
    for (int index = 0; index < skin->font_count; index++) {
        TTF_CloseFont(skin->fonts[index].font);
    }

    for (int index = 0; index < skin->shape_count; index++) {
        nine_slice_destroy(&skin->shapes[index].slice);
    }

    for (int index = 0; index < skin->icon_count; index++) {
        SDL_DestroyTexture(skin->icons[index].texture);
    }

    skin->font_count = 0;
    skin->shape_count = 0;
    skin->icon_count = 0;
}

TTF_Font *skin_get_font(Skin *skin, int size, bool is_bold) {
    for (int index = 0; index < skin->font_count; index++) {
        SkinFont *entry = &skin->fonts[index];
        if (entry->size == size && entry->is_bold == is_bold) return entry->font;
    }

    if (skin->font_count >= SKIN_MAX_FONTS) {
        LOG_ERROR("Too many font variants, raise SKIN_MAX_FONTS");
        return NULL;
    }

    TTF_Font *font = platform_open_font(size, is_bold);
    if (font == NULL) return NULL;

    skin->fonts[skin->font_count] = (SkinFont){ size, is_bold, font };
    skin->font_count++;
    return font;
}

/**
 * @brief Finds a shape in the cache, or renders it.
 * @param skin Skin holding the shapes.
 * @param radius Radius of the corners.
 * @param thickness Width of the outline, 0 for a filled shape.
 * @return The shape, or NULL if it cannot be rendered.
 */
static const NineSlice *find_or_create_shape(Skin *skin, int radius, int thickness) {
    for (int index = 0; index < skin->shape_count; index++) {
        SkinShape *entry = &skin->shapes[index];
        if (entry->radius == radius && entry->thickness == thickness) return &entry->slice;
    }

    if (skin->shape_count >= SKIN_MAX_SHAPES) {
        LOG_ERROR("Too many shapes, raise SKIN_MAX_SHAPES");
        return NULL;
    }

    SkinShape *entry = &skin->shapes[skin->shape_count];
    bool is_created = thickness > 0
        ? nine_slice_create_outline(&entry->slice, skin->renderer, radius, thickness)
        : nine_slice_create_rounded(&entry->slice, skin->renderer, radius);
    if (!is_created) return NULL;

    entry->radius = radius;
    entry->thickness = thickness;
    skin->shape_count++;
    return &entry->slice;
}

const NineSlice *skin_get_shape(Skin *skin, int radius) {
    return find_or_create_shape(skin, radius, 0);
}

const NineSlice *skin_get_outline(Skin *skin, int radius, int thickness) {
    return find_or_create_shape(skin, radius, thickness);
}

SDL_Texture *skin_get_icon(Skin *skin, IconId icon, int height) {
    for (int index = 0; index < skin->icon_count; index++) {
        SkinIcon *entry = &skin->icons[index];
        if (entry->icon == icon && entry->height == height) return entry->texture;
    }

    if (skin->icon_count >= SKIN_MAX_ICONS) {
        LOG_ERROR("Too many icon variants, raise SKIN_MAX_ICONS");
        return NULL;
    }

    SDL_Texture *texture = icons_render(skin->renderer, icon, height);
    if (texture == NULL) return NULL;

    skin->icons[skin->icon_count] = (SkinIcon){ icon, height, texture };
    skin->icon_count++;
    return texture;
}
