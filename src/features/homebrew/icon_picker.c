#include "features/homebrew/icon_picker.h"

#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL_image.h>

#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "shared/math_utils.h"
#include "ui/components/header.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

#define SCAN_FOLDER "/switch"
/** Subfolders of the switch folder looked into: homebrews keep their files one or two levels down. */
#define SCAN_DEPTH 3

// Layout, as in the design: a breadcrumb, then one card with the grid
#define PAGE_TOP (HEADER_HEIGHT + 12)
#define BREADCRUMB_FONT_SIZE 16
#define BREADCRUMB_GAP 10
#define BREADCRUMB_CHEVRON_SIZE 16
#define CARD_TOP (PAGE_TOP + 36)
#define CARD_BOTTOM (SCREEN_HEIGHT - FOOTER_HEIGHT - 16)
#define CARD_PADDING 24
#define TITLE_FONT_SIZE 18
#define COUNT_FONT_SIZE 15
#define HINT_FONT_SIZE 15
#define TITLE_GAP 18

#define COLUMN_COUNT 8
#define COLUMN_GAP 18
#define ROW_GAP 20
#define CAPTION_GAP 8
#define CAPTION_FONT_SIZE 14
#define CAPTION_HEIGHT 18
#define THUMBNAIL_RADIUS 8
#define FOCUS_GAP 3
#define PLACEHOLDER_ICON_SIZE 30

#define SCROLL_SPEED 14.0f
/** Room kept under the focused row when the grid scrolls down to it. */
#define SCROLL_MARGIN 16.0f

/** The HOME menu refuses icons larger than this. */
#define ICON_MAX_SIZE 0x20000
/** Room for one encoded icon, before it is checked against the limit. */
#define ICON_BUFFER_SIZE (512 * 1024)

#define ELLIPSIS "\xE2\x80\xA6"

/**
 * @brief Checks whether a file name ends with an extension, whatever its case.
 * @param name File name.
 * @param extension Extension with its dot.
 * @return true if it does.
 */
static bool has_extension(const char *name, const char *extension) {
    size_t length = strlen(name);
    size_t extension_length = strlen(extension);
    return length > extension_length && SDL_strcasecmp(name + length - extension_length, extension) == 0;
}

/**
 * @brief Checks whether a file is a picture the picker lists.
 * @param name File name.
 * @return true for JPG and PNG files.
 */
static bool is_picture_name(const char *name) {
    return has_extension(name, ".jpg") || has_extension(name, ".jpeg") || has_extension(name, ".png");
}

/**
 * @brief Checks whether a path is a folder.
 * @param path Path.
 * @return true for a folder.
 */
static bool is_directory(const char *path) {
    struct stat status;
    return stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

/**
 * @brief Adds the pictures of a folder and of its subfolders to the list.
 * @param picker Picker being filled.
 * @param folder Path of the folder on this platform.
 * @param name Path of the folder from the switch folder, empty for the switch folder itself.
 * @param depth Levels of subfolders still looked into.
 */
static void scan_folder(IconPicker *picker, const char *folder, const char *name, int depth) {
    DIR *directory = opendir(folder);
    if (directory == NULL) return;

    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL && picker->image_count < ICON_PICKER_MAX_IMAGES) {
        if (entry->d_name[0] == '.') continue;

        char path[ICON_PICKER_PATH_LENGTH];
        char entry_name[ICON_PICKER_NAME_LENGTH];
        int path_length = snprintf(path, sizeof(path), "%s/%s", folder, entry->d_name);
        int name_length = snprintf(entry_name, sizeof(entry_name), "%s%s%s", name, name[0] != '\0' ? "/" : "", entry->d_name);
        if (path_length <= 0 || path_length >= (int)sizeof(path) || name_length >= (int)sizeof(entry_name)) continue;

        if (is_picture_name(entry->d_name)) {
            IconPickerImage *image = &picker->images[picker->image_count++];
            *image = (IconPickerImage){ 0 };
            memcpy(image->path, path, (size_t)path_length + 1);
            memcpy(image->name, entry_name, (size_t)name_length + 1);
            continue;
        }

        if (depth > 0 && is_directory(path)) scan_folder(picker, path, entry_name, depth - 1);
    }

    closedir(directory);
}

/**
 * @brief Orders two pictures by name, the homebrew's own icon excepted.
 * @param first First picture.
 * @param second Second picture.
 * @return The order of their names.
 */
static int compare_images(const void *first, const void *second) {
    return SDL_strcasecmp(((const IconPickerImage *)first)->name, ((const IconPickerImage *)second)->name);
}

/**
 * @brief Gets the side of a thumbnail, the width of a column.
 * @return The side, in pixels.
 */
static float get_cell_size(void) {
    float width = LAYOUT_CONTENT_WIDTH - CARD_PADDING * 2;
    return (width - COLUMN_GAP * (COLUMN_COUNT - 1)) / COLUMN_COUNT;
}

/**
 * @brief Gets the distance between the tops of two rows.
 * @return The distance, in pixels.
 */
static float get_row_pitch(void) {
    return get_cell_size() + CAPTION_GAP + CAPTION_HEIGHT + ROW_GAP;
}

/**
 * @brief Gets the top of the grid on the screen, before scrolling.
 * @param picker Picker with rendered texts.
 * @return The top, in pixels.
 */
static float get_grid_top(const IconPicker *picker) {
    return CARD_TOP + CARD_PADDING + picker->title.height + TITLE_GAP;
}

/**
 * @brief Gets the rectangle of a thumbnail on the screen, scroll included.
 * @param picker Picker.
 * @param index Index of the picture.
 * @return The rectangle.
 */
static SDL_FRect get_thumbnail_rect(const IconPicker *picker, int index) {
    float cell = get_cell_size();
    float x = LAYOUT_SCREEN_MARGIN + CARD_PADDING + (index % COLUMN_COUNT) * (cell + COLUMN_GAP);
    float y = get_grid_top(picker) + (index / COLUMN_COUNT) * get_row_pitch() - picker->scroll;
    return (SDL_FRect){ x, y, cell, cell };
}

/**
 * @brief Moves the scroll target so that the focused row is fully visible.
 * @param picker Picker.
 */
static void follow_focus(IconPicker *picker) {
    float row_top = (picker->focused_index / COLUMN_COUNT) * get_row_pitch();
    float row_bottom = row_top + get_cell_size() + CAPTION_GAP + CAPTION_HEIGHT;
    float visible_height = CARD_BOTTOM - get_grid_top(picker);
    if (row_top < picker->scroll_target) picker->scroll_target = row_top;
    if (row_bottom + SCROLL_MARGIN > picker->scroll_target + visible_height) picker->scroll_target = row_bottom + SCROLL_MARGIN - visible_height;
}

/**
 * @brief Writes a name cut with an ellipsis so that it fits a width.
 * @param font Font of the name.
 * @param name Name to fit.
 * @param width Width available, in pixels.
 * @param out Buffer of ICON_PICKER_NAME_LENGTH bytes receiving the name.
 */
static void fit_name(TTF_Font *font, const char *name, int width, char *out) {
    snprintf(out, ICON_PICKER_NAME_LENGTH, "%s", name);
    int text_width = 0;
    if (TTF_SizeUTF8(font, out, &text_width, NULL) != 0 || text_width <= width) return;

    size_t length = strlen(out);
    while (length > 0) {
        // Never cut inside a UTF-8 character
        do length--; while (length > 0 && (out[length] & 0xC0) == 0x80);
        snprintf(out + length, ICON_PICKER_NAME_LENGTH - length, "%s", ELLIPSIS);
        if (TTF_SizeUTF8(font, out, &text_width, NULL) == 0 && text_width <= width) return;
    }
}

/**
 * @brief Renders the caption of a picture.
 * @param image Picture.
 * @param skin Skin providing the fonts.
 */
static void render_caption(IconPickerImage *image, Skin *skin) {
    TTF_Font *font = skin_get_font(skin, CAPTION_FONT_SIZE, false);
    char fitted[ICON_PICKER_NAME_LENGTH];
    fit_name(font, image->name, (int)get_cell_size(), fitted);
    text_texture_set(&image->caption, skin->renderer, font, fitted, 0);
}

/**
 * @brief Renders the texts of the page and of every caption.
 * @param picker Picker.
 * @param skin Skin providing the fonts.
 */
static void render_texts(IconPicker *picker, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *breadcrumb_font = skin_get_font(skin, BREADCRUMB_FONT_SIZE, false);
    text_texture_set(&picker->breadcrumb_root, renderer, breadcrumb_font, i18n_get(STR_TAB_HOMEBREW), 0);
    text_texture_set(&picker->breadcrumb_app, renderer, breadcrumb_font, picker->app_name, 0);
    text_texture_set(&picker->breadcrumb_customize, renderer, breadcrumb_font, i18n_get(STR_FORWARDER_PAGE_TITLE), 0);
    text_texture_set(&picker->breadcrumb_page, renderer, skin_get_font(skin, BREADCRUMB_FONT_SIZE, true), i18n_get(STR_FORWARDER_ICON), 0);

    text_texture_set(&picker->title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), i18n_get(STR_ICON_PICKER_TITLE), 0);
    char count[16];
    snprintf(count, sizeof(count), "%d", picker->image_count - 1);
    text_texture_set(&picker->count, renderer, skin_get_font(skin, COUNT_FONT_SIZE, false), count, 0);
    text_texture_set(&picker->hint, renderer, skin_get_font(skin, HINT_FONT_SIZE, false), i18n_get(STR_ICON_PICKER_HINT), 0);

    snprintf(picker->images[0].name, sizeof(picker->images[0].name), "%s", i18n_get(STR_ICON_PICKER_ORIGINAL));
    for (int index = 0; index < picker->image_count; index++) render_caption(&picker->images[index], skin);
}

SDL_Surface *icon_picker_load_square(const char *path, int size) {
    SDL_Surface *loaded = IMG_Load(path);
    if (loaded == NULL) return NULL;

    // Smooth scaling needs both images in the same 32-bit format
    SDL_Surface *source = SDL_ConvertSurfaceFormat(loaded, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(loaded);
    if (source == NULL) return NULL;

    int side = source->w < source->h ? source->w : source->h;
    SDL_Rect crop = { (source->w - side) / 2, (source->h - side) / 2, side, side };
    SDL_Surface *square = SDL_CreateRGBSurfaceWithFormat(0, size, size, 32, SDL_PIXELFORMAT_ARGB8888);
    if (square != NULL && SDL_SoftStretchLinear(source, &crop, square, NULL) != 0) {
        SDL_FreeSurface(square);
        square = NULL;
    }

    SDL_FreeSurface(source);
    return square;
}

uint8_t *icon_picker_make_icon(const char *path, size_t *size) {
    SDL_Surface *square = icon_picker_load_square(path, ICON_PICKER_ICON_SIZE);
    if (square == NULL) {
        LOG_WARN("Cannot read the picture %s: %s", path, IMG_GetError());
        return NULL;
    }

    uint8_t *buffer = malloc(ICON_BUFFER_SIZE);
    static const int QUALITIES[] = { 92, 80, 65, 50 };
    size_t encoded_size = 0;
    for (size_t index = 0; buffer != NULL && index < sizeof(QUALITIES) / sizeof(QUALITIES[0]); index++) {
        SDL_RWops *stream = SDL_RWFromMem(buffer, ICON_BUFFER_SIZE);
        if (stream == NULL) break;

        // A busy picture may not fit the limit of the HOME menu: lower the quality until it does
        bool is_saved = IMG_SaveJPG_RW(square, stream, 0, QUALITIES[index]) == 0;
        Sint64 position = SDL_RWtell(stream);
        SDL_RWclose(stream);
        if (!is_saved) {
            LOG_WARN("Cannot encode the icon from %s: %s", path, IMG_GetError());
            break;
        }

        if (position > 0 && position <= ICON_MAX_SIZE) {
            encoded_size = (size_t)position;
            break;
        }
    }

    SDL_FreeSurface(square);
    if (encoded_size == 0) {
        free(buffer);
        return NULL;
    }

    *size = encoded_size;
    return buffer;
}

void icon_picker_open(IconPicker *picker, Skin *skin, const char *app_name, SDL_Texture *original_icon) {
    icon_picker_close(picker);

    picker->images = calloc(ICON_PICKER_MAX_IMAGES, sizeof(IconPickerImage));
    if (picker->images == NULL) return;

    picker->is_open = true;
    picker->original_icon = original_icon;
    snprintf(picker->app_name, sizeof(picker->app_name), "%s", app_name);

    // The homebrew's own icon comes first, then the pictures in alphabetical order
    picker->image_count = 1;
    picker->images[0].is_loaded = true;
    char folder[ICON_PICKER_PATH_LENGTH];
    snprintf(folder, sizeof(folder), "%s%s", platform_get_sd_root(), SCAN_FOLDER);
    Uint32 start = SDL_GetTicks();
    scan_folder(picker, folder, "", SCAN_DEPTH - 1);
    qsort(picker->images + 1, (size_t)(picker->image_count - 1), sizeof(IconPickerImage), compare_images);
    LOG_INFO("%d picture(s) found for the icon in %u ms", picker->image_count - 1, SDL_GetTicks() - start);

    picker->focused_index = 0;
    picker->scroll = 0.0f;
    picker->scroll_target = 0.0f;
    picker->next_thumbnail = 1;
    render_texts(picker, skin);
}

void icon_picker_close(IconPicker *picker) {
    for (int index = 0; index < picker->image_count; index++) {
        IconPickerImage *image = &picker->images[index];
        if (image->thumbnail != NULL) SDL_DestroyTexture(image->thumbnail);
        text_texture_destroy(&image->caption);
    }

    TextTexture *texts[] = {
        &picker->breadcrumb_root, &picker->breadcrumb_app, &picker->breadcrumb_customize, &picker->breadcrumb_page,
        &picker->title, &picker->count, &picker->hint,
    };
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++) text_texture_destroy(texts[index]);

    free(picker->images);
    picker->images = NULL;
    picker->image_count = 0;
    picker->is_open = false;
}

void icon_picker_refresh_texts(IconPicker *picker, Skin *skin) {
    if (picker->is_open) render_texts(picker, skin);
}

void icon_picker_update(IconPicker *picker, Skin *skin, float delta_time, bool is_animated) {
    // One picture per frame: a large photo takes a while to decode
    if (picker->next_thumbnail < picker->image_count) {
        IconPickerImage *image = &picker->images[picker->next_thumbnail++];
        image->is_loaded = true;
        SDL_Surface *square = icon_picker_load_square(image->path, (int)get_cell_size());
        if (square != NULL) {
            image->thumbnail = SDL_CreateTextureFromSurface(skin->renderer, square);
            SDL_FreeSurface(square);
        }
    }

    if (!is_animated || fabsf(picker->scroll_target - picker->scroll) < 0.5f) {
        picker->scroll = picker->scroll_target;
        return;
    }

    picker->scroll = math_lerp(picker->scroll, picker->scroll_target, math_smooth_factor(SCROLL_SPEED, delta_time));
}

/**
 * @brief Moves the focus to another picture, staying put past the edges of the grid.
 * @param picker Picker.
 * @param index Picture to focus, possibly outside the grid.
 * @param is_inside false when the move leaves its row sideways.
 */
static void move_focus(IconPicker *picker, int index, bool is_inside) {
    if (!is_inside || index < 0 || index >= picker->image_count) {
        sound_play(SOUND_EFFECT_GRID_LIMIT);
        return;
    }

    picker->focused_index = index;
    sound_play(SOUND_EFFECT_GRID_FOCUS);
    follow_focus(picker);
}

IconPickerRequest icon_picker_handle_actions(IconPicker *picker, uint32_t actions) {
    if (actions & (1u << ACTION_BACK)) {
        sound_play(SOUND_EFFECT_BACK);
        return ICON_PICKER_REQUEST_BACK;
    }

    if (actions & (1u << ACTION_CONFIRM)) {
        sound_play(SOUND_EFFECT_CONFIRM);
        return ICON_PICKER_REQUEST_CHOOSE;
    }

    int focused = picker->focused_index;
    int column = focused % COLUMN_COUNT;
    if (actions & (1u << ACTION_LEFT)) move_focus(picker, focused - 1, column > 0);
    if (actions & (1u << ACTION_RIGHT)) move_focus(picker, focused + 1, column < COLUMN_COUNT - 1);
    if (actions & (1u << ACTION_UP)) move_focus(picker, focused - COLUMN_COUNT, true);
    if (actions & (1u << ACTION_DOWN)) {
        // The last row may be shorter: going down lands on its last picture
        int below = focused + COLUMN_COUNT;
        int last_row_start = (picker->image_count - 1) / COLUMN_COUNT * COLUMN_COUNT;
        if (below >= picker->image_count && focused < last_row_start) below = picker->image_count - 1;
        move_focus(picker, below, true);
    }

    return ICON_PICKER_REQUEST_NONE;
}

IconPickerRequest icon_picker_handle_tap(IconPicker *picker, float x, float y) {
    SDL_FPoint point = { x, y };
    if (y < get_grid_top(picker) || y > CARD_BOTTOM) return ICON_PICKER_REQUEST_NONE;

    for (int index = 0; index < picker->image_count; index++) {
        SDL_FRect rect = get_thumbnail_rect(picker, index);
        rect.h += CAPTION_GAP + CAPTION_HEIGHT;
        if (!SDL_PointInFRect(&point, &rect)) continue;

        picker->focused_index = index;
        sound_play(SOUND_EFFECT_CONFIRM);
        return ICON_PICKER_REQUEST_CHOOSE;
    }

    return ICON_PICKER_REQUEST_NONE;
}

const char *icon_picker_get_chosen_path(const IconPicker *picker) {
    return picker->focused_index == 0 ? NULL : picker->images[picker->focused_index].path;
}

const char *icon_picker_get_chosen_name(const IconPicker *picker) {
    return picker->images[picker->focused_index].name;
}

FooterLabels icon_picker_get_footer_labels(void) {
    return (FooterLabels){ STR_HINT_CHOOSE, STR_HINT_BACK, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

/**
 * @brief Draws the breadcrumb: Homebrew, the homebrew, the customization, then this page.
 * @param picker Picker.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 */
static void draw_breadcrumb(const IconPicker *picker, Skin *skin, const Theme *theme) {
    const TextTexture *parts[] = { &picker->breadcrumb_root, &picker->breadcrumb_app, &picker->breadcrumb_customize, &picker->breadcrumb_page };
    int count = (int)(sizeof(parts) / sizeof(parts[0]));
    float x = LAYOUT_SCREEN_MARGIN;
    float center_y = PAGE_TOP + picker->breadcrumb_root.height / 2.0f;
    for (int index = 0; index < count; index++) {
        bool is_last = index == count - 1;
        draw_text(skin->renderer, parts[index], x, center_y - parts[index]->height / 2.0f, is_last ? theme->colors.text_primary : theme->colors.text_secondary);
        x += parts[index]->width + BREADCRUMB_GAP;
        if (is_last) break;

        draw_icon(skin, ICON_CHEVRON_RIGHT, BREADCRUMB_CHEVRON_SIZE, x, center_y - BREADCRUMB_CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
        x += BREADCRUMB_CHEVRON_SIZE + BREADCRUMB_GAP;
    }
}

/**
 * @brief Draws one picture: its thumbnail, or a placeholder while it loads, then its name.
 * @param picker Picker.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param index Index of the picture.
 */
static void draw_image(const IconPicker *picker, Skin *skin, const Theme *theme, int index) {
    const IconPickerImage *image = &picker->images[index];
    SDL_FRect rect = get_thumbnail_rect(picker, index);
    bool is_focused = index == picker->focused_index;

    SDL_Texture *thumbnail = index == 0 ? picker->original_icon : image->thumbnail;
    if (thumbnail != NULL) {
        SDL_RenderCopyF(skin->renderer, thumbnail, NULL, &rect);
    } else {
        draw_rounded_rect(skin, rect, THUMBNAIL_RADIUS, theme->colors.surface_raised);
        float icon_offset = (rect.w - PLACEHOLDER_ICON_SIZE) / 2.0f;
        draw_icon(skin, ICON_IMAGE, PLACEHOLDER_ICON_SIZE, rect.x + icon_offset, rect.y + icon_offset, theme->colors.text_secondary);
    }

    if (is_focused) draw_focus_ring(skin, rect, THUMBNAIL_RADIUS, FOCUS_GAP, theme->colors.accent);

    SDL_Color caption_color = is_focused ? theme->colors.text_primary : theme->colors.text_secondary;
    draw_text(skin->renderer, &image->caption, rect.x, rect.y + rect.h + CAPTION_GAP, caption_color);
}

void icon_picker_draw(const IconPicker *picker, Skin *skin, const Theme *theme) {
    draw_breadcrumb(picker, skin, theme);

    SDL_FRect card = { LAYOUT_SCREEN_MARGIN, CARD_TOP, LAYOUT_CONTENT_WIDTH, CARD_BOTTOM - CARD_TOP };
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);

    float left = card.x + CARD_PADDING;
    float title_y = card.y + CARD_PADDING;
    draw_text(skin->renderer, &picker->title, left, title_y, theme->colors.text_primary);
    float baseline_y = title_y + picker->title.height - picker->count.height;
    draw_text(skin->renderer, &picker->count, left + picker->title.width + 10, baseline_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &picker->hint, card.x + card.w - CARD_PADDING - picker->hint.width, baseline_y, theme->colors.text_secondary);

    // The grid scrolls inside the card, under its title; the focus ring needs a little room around it
    float grid_top = get_grid_top(picker);
    SDL_Rect clip = { (int)card.x, (int)grid_top - FOCUS_GAP - 4, (int)card.w, (int)(card.y + card.h - grid_top) + FOCUS_GAP + 4 };
    SDL_RenderSetClipRect(skin->renderer, &clip);
    for (int index = 0; index < picker->image_count; index++) {
        SDL_FRect rect = get_thumbnail_rect(picker, index);
        if (rect.y > card.y + card.h || rect.y + rect.h + CAPTION_GAP + CAPTION_HEIGHT < grid_top - FOCUS_GAP) continue;

        draw_image(picker, skin, theme, index);
    }
    SDL_RenderSetClipRect(skin->renderer, NULL);
}
