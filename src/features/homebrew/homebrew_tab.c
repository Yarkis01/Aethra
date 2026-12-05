#include "features/homebrew/homebrew_tab.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"
#include "shared/format.h"
#include "shared/i18n/i18n.h"
#include "shared/math_utils.h"
#include "ui/draw.h"
#include "ui/layout.h"

#define AREA_HEIGHT 448
/** Room kept around the grid so that the focus outline is never cut. */
#define AREA_PADDING 8
#define VIEW_HEIGHT (AREA_HEIGHT - AREA_PADDING)

#define COLUMN_COUNT 9
#define CELL_SIZE 112
#define CELL_GAP 20
/** Columns taken by the focused tile, which opens into a card. */
#define CARD_SPAN 3
#define NAME_GAP 8
#define NAME_HEIGHT 18
#define ROW_HEIGHT (CELL_SIZE + NAME_GAP + NAME_HEIGHT)
#define SECTION_HEADER_HEIGHT 22
#define SECTION_HEADER_GAP 12
#define SECTION_GAP 22
#define SECTION_COUNT_GAP 10

#define SECTION_TITLE_FONT_SIZE 18
#define SECTION_COUNT_FONT_SIZE 15
#define NAME_FONT_SIZE 15
#define MONOGRAM_FONT_SIZE 34
#define MONOGRAM_LENGTH 4

#define CARD_GAP 16
#define CARD_PADDING_RIGHT 18
#define CARD_FOCUS_GAP 4
#define CARD_NAME_FONT_SIZE 20
#define CARD_DETAIL_FONT_SIZE 15
#define CARD_PATH_FONT_SIZE 13
#define CARD_LINE_GAP 3
#define CARD_META_GAP 4
#define CARD_META_SPACING 14
#define CARD_VERSION_GAP 5

#define EMPTY_TITLE_FONT_SIZE 19
#define EMPTY_MESSAGE_FONT_SIZE 16
#define EMPTY_GAP 10

#define ICONS_PER_FRAME 2
#define SCROLL_SPEED 14.0f
#define TEXT_LENGTH 64

// Colors of the squares that stand in for missing icons, picked from the name so that they stay stable
static const SDL_Color MONOGRAM_COLORS[] = {
    { 0x3D, 0x5A, 0x80, 0xFF }, { 0xB0, 0x8A, 0x2E, 0xFF }, { 0x2F, 0x7D, 0x5B, 0xFF }, { 0x5B, 0x4B, 0x8A, 0xFF },
    { 0xC0, 0x62, 0x3B, 0xFF }, { 0x8A, 0x3B, 0x5B, 0xFF }, { 0x4A, 0x6B, 0x7A, 0xFF }, { 0x3B, 0x7A, 0x8A, 0xFF },
    { 0x6B, 0x5B, 0x3B, 0xFF }, { 0x2E, 0x5E, 0x8A, 0xFF }, { 0x5E, 0x6A, 0x2E, 0xFF }, { 0x7A, 0x3B, 0x3B, 0xFF },
};

#define MONOGRAM_COLOR_COUNT ((int)(sizeof(MONOGRAM_COLORS) / sizeof(MONOGRAM_COLORS[0])))

/** Library used by the sort comparison, which qsort gives no context to. */
static const HomebrewLibrary *s_sort_library = NULL;

/**
 * @brief Positions of the grid, in content coordinates (0 is the top of the grid, before scrolling).
 */
typedef struct {
    SDL_FRect tiles[HOMEBREW_MAX_APPS];
    float favorites_header_y;
    float all_header_y;
    float height;
} GridLayout;

/**
 * @brief Gets the homebrew of a tile.
 * @param tab Tab.
 * @param tile Tile.
 * @return The homebrew.
 */
static const HomebrewApp *get_app(const HomebrewTab *tab, const HomebrewTile *tile) {
    return &tab->library.apps[tile->app_index];
}

/**
 * @brief Orders favorites before the others, then by name.
 * @param first First tile.
 * @param second Second tile.
 * @return Negative, zero or positive, like strcmp.
 */
static int compare_tiles(const void *first, const void *second) {
    const HomebrewTile *a = first;
    const HomebrewTile *b = second;
    if (a->is_favorite != b->is_favorite) return a->is_favorite ? -1 : 1;

    return SDL_strcasecmp(s_sort_library->apps[a->app_index].name, s_sort_library->apps[b->app_index].name);
}

/**
 * @brief Sorts the tiles and counts the favorites.
 * @param tab Tab.
 */
static void sort_tiles(HomebrewTab *tab) {
    s_sort_library = &tab->library;
    qsort(tab->tiles, tab->tile_count, sizeof(HomebrewTile), compare_tiles);
    s_sort_library = NULL;

    tab->favorite_count = 0;
    for (int index = 0; index < tab->tile_count; index++) {
        if (tab->tiles[index].is_favorite) tab->favorite_count++;
    }
}

/**
 * @brief Writes the initials of a name: the first letter of its first two words, or its first two letters.
 * @param buffer Buffer of MONOGRAM_LENGTH bytes.
 * @param name Name of the homebrew.
 */
static void make_monogram(char *buffer, const char *name) {
    const char *second_word = strpbrk(name, " -_");
    while (second_word != NULL && (*second_word == ' ' || *second_word == '-' || *second_word == '_')) second_word++;

    char first = name[0] != '\0' ? name[0] : '?';
    char second = second_word != NULL && *second_word != '\0' ? *second_word : (name[0] != '\0' ? name[1] : '\0');
    snprintf(buffer, MONOGRAM_LENGTH, "%c%c", first, second);
}

/**
 * @brief Picks the color of the square of a homebrew without icon from its name.
 * @param name Name of the homebrew.
 * @return The color.
 */
static SDL_Color pick_color(const char *name) {
    unsigned int hash = 0;
    for (const char *character = name; *character != '\0'; character++) hash = hash * 31 + (unsigned char)*character;

    return MONOGRAM_COLORS[hash % MONOGRAM_COLOR_COUNT];
}

/**
 * @brief Places every tile: the focused one spans three columns, a row wraps when the next tile does not fit.
 * @param tab Tab.
 * @param layout Layout to fill.
 */
static void compute_layout(const HomebrewTab *tab, GridLayout *layout) {
    float y = 0.0f;
    layout->favorites_header_y = 0.0f;
    layout->all_header_y = 0.0f;

    const int starts[2] = { 0, tab->favorite_count };
    const int ends[2] = { tab->favorite_count, tab->tile_count };
    for (int section = 0; section < 2; section++) {
        if (starts[section] >= ends[section]) continue;

        if (section == 0) layout->favorites_header_y = y;
        else layout->all_header_y = y;

        float row_y = y + SECTION_HEADER_HEIGHT + SECTION_HEADER_GAP;
        int column = 0;
        for (int index = starts[section]; index < ends[section]; index++) {
            int span = index == tab->focused_index ? CARD_SPAN : 1;
            if (column + span > COLUMN_COUNT) {
                column = 0;
                row_y += ROW_HEIGHT + CELL_GAP;
            }

            layout->tiles[index] = (SDL_FRect){
                LAYOUT_SCREEN_MARGIN + column * (CELL_SIZE + CELL_GAP),
                row_y,
                span * CELL_SIZE + (span - 1) * CELL_GAP,
                CELL_SIZE,
            };
            column += span;
        }

        y = row_y + ROW_HEIGHT + SECTION_GAP;
    }

    layout->height = y > 0.0f ? y - SECTION_GAP : 0.0f;
}

/**
 * @brief Gets the top of the grid on screen, scrolling included.
 * @param tab Tab.
 * @return The position, in screen coordinates, of the content coordinate 0.
 */
static float get_origin_y(const HomebrewTab *tab) {
    return LAYOUT_CONTENT_TOP + AREA_PADDING - tab->scroll;
}

/**
 * @brief Scrolls so that the focused tile, and its section title when it is in the first row, can be seen.
 * @param tab Tab.
 */
static void follow_focus(HomebrewTab *tab) {
    if (tab->tile_count == 0) return;

    GridLayout layout;
    compute_layout(tab, &layout);
    SDL_FRect focused = layout.tiles[tab->focused_index];
    bool is_favorite = tab->focused_index < tab->favorite_count;
    float header_y = is_favorite ? layout.favorites_header_y : layout.all_header_y;
    bool is_first_row = focused.y <= header_y + SECTION_HEADER_HEIGHT + SECTION_HEADER_GAP;

    float top = is_first_row ? header_y : focused.y - AREA_PADDING;
    float bottom = focused.y + ROW_HEIGHT;
    if (top < tab->scroll_target) tab->scroll_target = top;
    if (bottom > tab->scroll_target + VIEW_HEIGHT) tab->scroll_target = bottom - VIEW_HEIGHT;

    float max_scroll = fmaxf(layout.height - VIEW_HEIGHT, 0.0f);
    tab->scroll_target = math_clamp(tab->scroll_target, 0.0f, max_scroll);
}

/**
 * @brief Renders the details of the focused homebrew, shown in its card.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_card(HomebrewTab *tab, Skin *skin) {
    if (tab->tile_count == 0) return;

    const HomebrewApp *app = get_app(tab, &tab->tiles[tab->focused_index]);
    SDL_Renderer *renderer = skin->renderer;
    int text_width = CARD_SPAN * CELL_SIZE + (CARD_SPAN - 1) * CELL_GAP - CELL_SIZE - CARD_GAP - CARD_PADDING_RIGHT;
    TTF_Font *detail = skin_get_font(skin, CARD_DETAIL_FONT_SIZE, false);
    TTF_Font *detail_bold = skin_get_font(skin, CARD_DETAIL_FONT_SIZE, true);
    char size[TEXT_LENGTH];
    format_size(size, sizeof(size), app->size);

    text_texture_set_fitted(&tab->card.name, renderer, skin_get_font(skin, CARD_NAME_FONT_SIZE, true), app->name, text_width);
    text_texture_set_fitted(&tab->card.author, renderer, detail, app->author[0] != '\0' ? app->author : i18n_get(STR_UNKNOWN), text_width);
    text_texture_set(&tab->card.version_label, renderer, detail, i18n_get(STR_HOMEBREW_VERSION), 0);
    text_texture_set(&tab->card.version, renderer, detail_bold, app->version[0] != '\0' ? app->version : "—", 0);
    text_texture_set(&tab->card.size, renderer, detail_bold, size, 0);
    text_texture_set_fitted(&tab->card.path, renderer, skin_get_font(skin, CARD_PATH_FONT_SIZE, false), app->display_path, text_width);
}

/**
 * @brief Renders the section titles, their counts and the empty state.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_headers(HomebrewTab *tab, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *title_font = skin_get_font(skin, SECTION_TITLE_FONT_SIZE, true);
    TTF_Font *count_font = skin_get_font(skin, SECTION_COUNT_FONT_SIZE, false);
    char count[TEXT_LENGTH];

    text_texture_set(&tab->favorites_title, renderer, title_font, i18n_get(STR_HOMEBREW_FAVORITES), 0);
    snprintf(count, sizeof(count), "%d", tab->favorite_count);
    text_texture_set(&tab->favorites_count, renderer, count_font, count, 0);

    text_texture_set(&tab->all_title, renderer, title_font, i18n_get(STR_HOMEBREW_ALL), 0);
    snprintf(count, sizeof(count), "%d", tab->tile_count - tab->favorite_count);
    text_texture_set(&tab->all_count, renderer, count_font, count, 0);

    text_texture_set(&tab->empty_title, renderer, skin_get_font(skin, EMPTY_TITLE_FONT_SIZE, true), i18n_get(STR_HOMEBREW_EMPTY_TITLE), 0);
    text_texture_set(&tab->empty_message, renderer, skin_get_font(skin, EMPTY_MESSAGE_FONT_SIZE, false), i18n_get(STR_HOMEBREW_EMPTY_MESSAGE), 0);
}

/**
 * @brief Moves the focus to another tile, keeping it in view.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 * @param index Tile to focus.
 */
static void focus_tile(HomebrewTab *tab, Skin *skin, int index) {
    if (index < 0 || index >= tab->tile_count || index == tab->focused_index) return;

    tab->focused_index = index;
    render_card(tab, skin);
    follow_focus(tab);
}

/**
 * @brief Finds the tile above or below the focused one: in the next row, the one closest horizontally.
 * @param tab Tab.
 * @param step -1 for the row above, 1 for the row below.
 * @return Index of the tile, or the focused one when there is no row in that direction.
 */
static int find_vertical_neighbour(const HomebrewTab *tab, int step) {
    GridLayout layout;
    compute_layout(tab, &layout);
    SDL_FRect current = layout.tiles[tab->focused_index];
    float current_center = current.x + current.w / 2.0f;

    // The neighbouring row is the closest row strictly above or below
    float row_y = step < 0 ? -INFINITY : INFINITY;
    for (int index = 0; index < tab->tile_count; index++) {
        float y = layout.tiles[index].y;
        if (step < 0 && y < current.y && y > row_y) row_y = y;
        if (step > 0 && y > current.y && y < row_y) row_y = y;
    }

    if (isinf(row_y)) return tab->focused_index;

    int best = tab->focused_index;
    float best_distance = INFINITY;
    for (int index = 0; index < tab->tile_count; index++) {
        SDL_FRect rect = layout.tiles[index];
        if (rect.y != row_y) continue;

        float distance = fabsf(rect.x + rect.w / 2.0f - current_center);
        if (distance < best_distance) {
            best = index;
            best_distance = distance;
        }
    }

    return best;
}

/**
 * @brief Starts the focused homebrew through the loader.
 * @param tab Tab.
 * @return TAB_REQUEST_QUIT when the loader accepted it.
 */
static TabRequest launch_focused(const HomebrewTab *tab) {
    if (tab->tile_count == 0) return TAB_REQUEST_NONE;

    const HomebrewApp *app = get_app(tab, &tab->tiles[tab->focused_index]);
    if (!platform_launch_homebrew(app->path)) {
        SDL_Log("The loader cannot start %s", app->path);
        return TAB_REQUEST_NONE;
    }

    return TAB_REQUEST_QUIT;
}

/**
 * @brief Adds the focused homebrew to the favorites or removes it, then reorders the grid around it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void toggle_focused_favorite(HomebrewTab *tab, TabContext *context) {
    if (tab->tile_count == 0) return;

    HomebrewTile *tile = &tab->tiles[tab->focused_index];
    int app_index = tile->app_index;
    tile->is_favorite = settings_toggle_favorite(context->settings, get_app(tab, tile)->display_path);
    sort_tiles(tab);

    // The focus follows the homebrew to its new place
    for (int index = 0; index < tab->tile_count; index++) {
        if (tab->tiles[index].app_index == app_index) tab->focused_index = index;
    }

    render_headers(tab, context->skin);
    follow_focus(tab);
}

/**
 * @brief Draws the title and count of a section.
 * @param skin Skin providing the fonts.
 * @param theme Theme providing the colors.
 * @param title Rendered title.
 * @param count Rendered count.
 * @param y Top of the section, on screen.
 */
static void draw_section_header(Skin *skin, const Theme *theme, const TextTexture *title, const TextTexture *count, float y) {
    float x = LAYOUT_SCREEN_MARGIN;
    float baseline = y + SECTION_HEADER_HEIGHT;
    draw_text(skin->renderer, title, x, baseline - title->height, theme->colors.text_primary);
    draw_text(skin->renderer, count, x + title->width + SECTION_COUNT_GAP, baseline - count->height - 1, theme->colors.text_secondary);
}

/**
 * @brief Draws the icon of a homebrew, or its colored initials when it has none.
 * @param tile Tile of the homebrew.
 * @param skin Skin providing the shapes.
 * @param x Left edge.
 * @param y Top edge.
 */
static void draw_icon_square(const HomebrewTile *tile, Skin *skin, float x, float y) {
    SDL_FRect rect = { x, y, CELL_SIZE, CELL_SIZE };
    if (tile->icon != NULL) {
        SDL_RenderCopyF(skin->renderer, tile->icon, NULL, &rect);
        return;
    }

    draw_rounded_rect(skin, rect, THEME_RADIUS_ICON, tile->color);
    SDL_Color white = { 0xFF, 0xFF, 0xFF, 0xFF };
    draw_text(skin->renderer, &tile->monogram, x + (CELL_SIZE - tile->monogram.width) / 2.0f, y + (CELL_SIZE - tile->monogram.height) / 2.0f, white);
}

/**
 * @brief Draws the card of the focused homebrew: icon, name, author, version, size and path.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param rect Rectangle of the card, on screen.
 */
static void draw_card(const HomebrewTab *tab, Skin *skin, const Theme *theme, SDL_FRect rect) {
    const HomebrewCardTexts *card = &tab->card;
    draw_rounded_rect(skin, rect, THEME_RADIUS_ICON, theme->colors.surface);
    draw_focus_ring(skin, rect, THEME_RADIUS_ICON, CARD_FOCUS_GAP, theme->colors.accent);
    draw_icon_square(&tab->tiles[tab->focused_index], skin, rect.x, rect.y);

    float x = rect.x + CELL_SIZE + CARD_GAP;
    float meta_height = card->version.height;
    float block_height = card->name.height + CARD_LINE_GAP + card->author.height + CARD_META_GAP + meta_height + CARD_LINE_GAP + card->path.height;
    float y = rect.y + (rect.h - block_height) / 2.0f;

    draw_text(skin->renderer, &card->name, x, y, theme->colors.text_primary);
    y += card->name.height + CARD_LINE_GAP;
    draw_text(skin->renderer, &card->author, x, y, theme->colors.text_secondary);
    y += card->author.height + CARD_META_GAP;

    draw_text(skin->renderer, &card->version_label, x, y, theme->colors.text_secondary);
    float version_x = x + card->version_label.width + CARD_VERSION_GAP;
    draw_text(skin->renderer, &card->version, version_x, y, theme->colors.text_primary);
    draw_text(skin->renderer, &card->size, version_x + card->version.width + CARD_META_SPACING, y, theme->colors.text_primary);
    y += meta_height + CARD_LINE_GAP;

    draw_text(skin->renderer, &card->path, x, y, theme->colors.text_secondary);
}

/**
 * @brief Tells what to say when the microSD holds no homebrew.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 * @param theme Theme providing the colors.
 */
static void draw_empty_state(const HomebrewTab *tab, Skin *skin, const Theme *theme) {
    float center_x = SCREEN_WIDTH / 2.0f;
    float block_height = tab->empty_title.height + EMPTY_GAP + tab->empty_message.height;
    float y = LAYOUT_CONTENT_TOP + (AREA_HEIGHT - block_height) / 2.0f;

    draw_text(skin->renderer, &tab->empty_title, center_x - tab->empty_title.width / 2.0f, y, theme->colors.text_primary);
    draw_text(skin->renderer, &tab->empty_message, center_x - tab->empty_message.width / 2.0f, y + tab->empty_title.height + EMPTY_GAP, theme->colors.text_secondary);
}

void homebrew_tab_init(HomebrewTab *tab, TabContext *context) {
    *tab = (HomebrewTab){ 0 };
    if (!homebrew_library_scan(&tab->library, i18n_get_language())) SDL_Log("The homebrew folder cannot be read");

    for (int index = 0; index < tab->library.count; index++) {
        const HomebrewApp *app = &tab->library.apps[index];
        HomebrewTile *tile = &tab->tiles[index];
        tile->app_index = index;
        tile->is_favorite = settings_is_favorite(context->settings, app->display_path);
        tile->color = pick_color(app->name);
    }

    tab->tile_count = tab->library.count;
    sort_tiles(tab);
    homebrew_tab_refresh_texts(tab, context);
}

void homebrew_tab_destroy(HomebrewTab *tab) {
    for (int index = 0; index < tab->tile_count; index++) {
        HomebrewTile *tile = &tab->tiles[index];
        if (tile->icon != NULL) SDL_DestroyTexture(tile->icon);
        text_texture_destroy(&tile->name);
        text_texture_destroy(&tile->monogram);
    }

    text_texture_destroy(&tab->favorites_title);
    text_texture_destroy(&tab->favorites_count);
    text_texture_destroy(&tab->all_title);
    text_texture_destroy(&tab->all_count);
    text_texture_destroy(&tab->empty_title);
    text_texture_destroy(&tab->empty_message);
    text_texture_destroy(&tab->card.name);
    text_texture_destroy(&tab->card.author);
    text_texture_destroy(&tab->card.version_label);
    text_texture_destroy(&tab->card.version);
    text_texture_destroy(&tab->card.size);
    text_texture_destroy(&tab->card.path);
    homebrew_library_free(&tab->library);
}

void homebrew_tab_refresh_texts(HomebrewTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    TTF_Font *name_font = skin_get_font(skin, NAME_FONT_SIZE, false);
    TTF_Font *monogram_font = skin_get_font(skin, MONOGRAM_FONT_SIZE, true);

    for (int index = 0; index < tab->tile_count; index++) {
        HomebrewTile *tile = &tab->tiles[index];
        const HomebrewApp *app = get_app(tab, tile);
        char monogram[MONOGRAM_LENGTH];
        make_monogram(monogram, app->name);
        text_texture_set_fitted(&tile->name, skin->renderer, name_font, app->name, CELL_SIZE);
        text_texture_set(&tile->monogram, skin->renderer, monogram_font, monogram, 0);
    }

    render_headers(tab, skin);
    render_card(tab, skin);
}

void homebrew_tab_update(HomebrewTab *tab, TabContext *context, float delta_time) {
    // Icons load a few at a time, in grid order, so that the first ones show up at once
    for (int loaded = 0; loaded < ICONS_PER_FRAME && tab->next_icon_index < tab->tile_count; tab->next_icon_index++) {
        HomebrewTile *tile = &tab->tiles[tab->next_icon_index];
        if (tile->is_icon_loaded) continue;

        tile->is_icon_loaded = true;
        SDL_Surface *surface = homebrew_library_load_icon(get_app(tab, tile), CELL_SIZE, THEME_RADIUS_ICON);
        if (surface == NULL) continue;

        tile->icon = SDL_CreateTextureFromSurface(context->skin->renderer, surface);
        if (tile->icon != NULL) SDL_SetTextureBlendMode(tile->icon, SDL_BLENDMODE_BLEND);
        SDL_FreeSurface(surface);
        loaded++;
    }

    if (!context->settings->is_animations_enabled || fabsf(tab->scroll_target - tab->scroll) < 0.5f) {
        tab->scroll = tab->scroll_target;
        return;
    }

    tab->scroll = math_lerp(tab->scroll, tab->scroll_target, math_smooth_factor(SCROLL_SPEED, delta_time));
}

TabRequest homebrew_tab_handle_actions(HomebrewTab *tab, TabContext *context, uint32_t actions) {
    if (tab->tile_count == 0) return TAB_REQUEST_NONE;

    Skin *skin = context->skin;
    if (actions & (1u << ACTION_LEFT)) focus_tile(tab, skin, tab->focused_index - 1);
    if (actions & (1u << ACTION_RIGHT)) focus_tile(tab, skin, tab->focused_index + 1);
    if (actions & (1u << ACTION_UP)) focus_tile(tab, skin, find_vertical_neighbour(tab, -1));
    if (actions & (1u << ACTION_DOWN)) focus_tile(tab, skin, find_vertical_neighbour(tab, 1));
    if (actions & (1u << ACTION_QUICK)) toggle_focused_favorite(tab, context);
    if (actions & (1u << ACTION_CONFIRM)) return launch_focused(tab);

    return TAB_REQUEST_NONE;
}

TabRequest homebrew_tab_handle_tap(HomebrewTab *tab, TabContext *context, float x, float y) {
    if (tab->tile_count == 0 || y < LAYOUT_CONTENT_TOP || y > LAYOUT_CONTENT_TOP + AREA_HEIGHT) return TAB_REQUEST_NONE;

    GridLayout layout;
    compute_layout(tab, &layout);
    float origin_y = get_origin_y(tab);
    SDL_FPoint point = { x, y };

    for (int index = 0; index < tab->tile_count; index++) {
        SDL_FRect rect = layout.tiles[index];
        rect.y += origin_y;
        // The name under an icon belongs to its tile
        if (index != tab->focused_index) rect.h = ROW_HEIGHT;
        if (!SDL_PointInFRect(&point, &rect)) continue;

        // A first tap selects, a tap on the selected homebrew starts it
        if (index == tab->focused_index) return launch_focused(tab);

        focus_tile(tab, context->skin, index);
        return TAB_REQUEST_NONE;
    }

    return TAB_REQUEST_NONE;
}

FooterLabels homebrew_tab_get_footer_labels(const HomebrewTab *tab) {
    if (tab->tile_count == 0) return (FooterLabels){ FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };

    bool is_favorite = tab->tiles[tab->focused_index].is_favorite;
    StringId favorite = is_favorite ? STR_HINT_REMOVE_FAVORITE : STR_HINT_ADD_FAVORITE;
    return (FooterLabels){ STR_HINT_LAUNCH, FOOTER_NO_LABEL, FOOTER_NO_LABEL, favorite };
}

void homebrew_tab_draw(const HomebrewTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    if (tab->tile_count == 0) {
        draw_empty_state(tab, skin, theme);
        return;
    }

    GridLayout layout;
    compute_layout(tab, &layout);
    float origin_y = get_origin_y(tab);

    // The grid scrolls under the tab bar, the clip keeps it inside its area
    SDL_Rect clip = { LAYOUT_SCREEN_MARGIN - AREA_PADDING, LAYOUT_CONTENT_TOP, LAYOUT_CONTENT_WIDTH + AREA_PADDING * 2, AREA_HEIGHT };
    SDL_RenderSetClipRect(skin->renderer, &clip);

    if (tab->favorite_count > 0)
        draw_section_header(skin, theme, &tab->favorites_title, &tab->favorites_count, origin_y + layout.favorites_header_y);
    if (tab->favorite_count < tab->tile_count)
        draw_section_header(skin, theme, &tab->all_title, &tab->all_count, origin_y + layout.all_header_y);

    for (int index = 0; index < tab->tile_count; index++) {
        SDL_FRect rect = layout.tiles[index];
        rect.y += origin_y;
        if (rect.y > LAYOUT_CONTENT_TOP + AREA_HEIGHT || rect.y + ROW_HEIGHT < LAYOUT_CONTENT_TOP) continue;

        if (index == tab->focused_index) {
            draw_card(tab, skin, theme, rect);
            continue;
        }

        const HomebrewTile *tile = &tab->tiles[index];
        draw_icon_square(tile, skin, rect.x, rect.y);
        draw_text(skin->renderer, &tile->name, rect.x, rect.y + CELL_SIZE + NAME_GAP, theme->colors.text_secondary);
    }

    SDL_RenderSetClipRect(skin->renderer, NULL);
}
