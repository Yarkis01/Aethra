#include "features/homebrew/homebrew_tab.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "features/forwarder/title_files.h"
#include "platform/platform.h"
#include "shared/format.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "shared/math_utils.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

#define AREA_HEIGHT 448
#define DETAIL_HEIGHT 72
#define DETAIL_GAP 16
#define GRID_AREA_HEIGHT (AREA_HEIGHT - DETAIL_HEIGHT - DETAIL_GAP)
/** Room kept around the grid so that the grown focused tile and its outline are never cut. */
#define AREA_PADDING 12
#define VIEW_HEIGHT (GRID_AREA_HEIGHT - AREA_PADDING * 2)

#define COLUMN_COUNT 9
#define CELL_SIZE 112
#define CELL_GAP 20
#define NAME_GAP 8
#define NAME_HEIGHT 18
#define ROW_HEIGHT (CELL_SIZE + NAME_GAP + NAME_HEIGHT)
#define SECTION_HEADER_HEIGHT 22
#define SECTION_HEADER_GAP 12
#define SECTION_GAP 22
#define SECTION_COUNT_GAP 10
#define HIDDEN_CHEVRON_SIZE 18
#define HIDDEN_CHEVRON_GAP 8
/** Room between the title of the hidden section and its focus outline. */
#define HIDDEN_FOCUS_PADDING_X 4
#define HIDDEN_FOCUS_PADDING_Y 1
/** Hidden homebrews are drawn faded, to tell them from the others, except the focused one. */
#define HIDDEN_OPACITY 0.45f
#define HIDDEN_HINT_ICON_SIZE 22

/** Size of the focused tile, relative to the others. */
#define FOCUS_SCALE 1.08f
#define FOCUS_GAP 4
/** Icons are decoded at the focused size, so that the grown tile stays sharp. */
#define ICON_TEXTURE_SIZE ((int)(CELL_SIZE * FOCUS_SCALE + 0.5f))
#define ICON_TEXTURE_RADIUS ((int)(THEME_RADIUS_ICON * FOCUS_SCALE + 0.5f))

#define SECTION_TITLE_FONT_SIZE 18
#define SECTION_COUNT_FONT_SIZE 15
#define NAME_FONT_SIZE 15
#define MONOGRAM_FONT_SIZE 34
#define MONOGRAM_LENGTH 4

#define DETAIL_PADDING_X 14
#define DETAIL_ICON_SIZE 48
#define DETAIL_ICON_GAP 16
#define DETAIL_NAME_FONT_SIZE 19
#define DETAIL_FONT_SIZE 15
#define DETAIL_PATH_FONT_SIZE 13
#define DETAIL_MONOGRAM_FONT_SIZE 18
#define DETAIL_LINE_GAP 3
#define DETAIL_VERSION_GAP 5
#define DETAIL_META_SPACING 16
/** Widest the name may be, the rest of the strip being kept for the version, the size and the path. */
#define DETAIL_NAME_WIDTH 560
#define DETAIL_PATH_WIDTH 480

#define EMPTY_TITLE_FONT_SIZE 19
#define EMPTY_MESSAGE_FONT_SIZE 16
#define EMPTY_GAP 10

#define MENU_WIDTH 480
#define CONFIRM_WIDTH 520

#define ICONS_PER_FRAME 2
#define SCROLL_SPEED 14.0f
#define SCALE_SPEED 18.0f
/** Speed at which the tiles slide into the gap left by a deleted homebrew. */
#define REFLOW_SPEED 12.0f
/** Share of the disintegration over which the name of the deleted homebrew fades out. */
#define DISSOLVE_NAME_FADE 0.4f
/** Spring of the focus outline: stiff enough to keep up, damped a little less than critically, so that it overshoots a touch. */
#define FOCUS_STIFFNESS 420.0f
#define FOCUS_DAMPING 30.0f
#define FOCUS_STEP (1.0f / 240.0f)
#define FOCUS_REST_DISTANCE 0.3f
#define TEXT_LENGTH 64

/** Name of Aethra in its own .nro, so that it does not list itself. */
#define SELF_NAME "Aethra"

// Colors of the squares that stand in for missing icons, picked from the name so that they stay stable
static const SDL_Color MONOGRAM_COLORS[] = {
    { 0x3D, 0x5A, 0x80, 0xFF }, { 0xB0, 0x8A, 0x2E, 0xFF }, { 0x2F, 0x7D, 0x5B, 0xFF }, { 0x5B, 0x4B, 0x8A, 0xFF },
    { 0xC0, 0x62, 0x3B, 0xFF }, { 0x8A, 0x3B, 0x5B, 0xFF }, { 0x4A, 0x6B, 0x7A, 0xFF }, { 0x3B, 0x7A, 0x8A, 0xFF },
    { 0x6B, 0x5B, 0x3B, 0xFF }, { 0x2E, 0x5E, 0x8A, 0xFF }, { 0x5E, 0x6A, 0x2E, 0xFF }, { 0x7A, 0x3B, 0x3B, 0xFF },
};

#define MONOGRAM_COLOR_COUNT ((int)(sizeof(MONOGRAM_COLORS) / sizeof(MONOGRAM_COLORS[0])))

/**
 * @brief Choices of the options menu.
 */
typedef enum {
    MENU_CHOICE_LAUNCH,
    MENU_CHOICE_FAVORITE,
    MENU_CHOICE_HIDE,
    MENU_CHOICE_FORWARDER,
    MENU_CHOICE_DELETE,
    MENU_CHOICE_COUNT
} MenuChoice;

/**
 * @brief Sections of the grid, from top to bottom.
 */
typedef enum {
    GRID_SECTION_FAVORITES,
    GRID_SECTION_ALL,
    GRID_SECTION_HIDDEN,
    GRID_SECTION_COUNT
} GridSection;

/** Library used by the sort comparison, which qsort gives no context to. */
static const HomebrewLibrary *s_sort_library = NULL;

/**
 * @brief Positions of the grid, in content coordinates (0 is the top of the grid, before scrolling).
 */
typedef struct {
    /** Position of each tile, then of the title of the hidden section, which takes the focus like a tile. */
    SDL_FPoint tiles[HOMEBREW_MAX_APPS + 1];
    float favorites_header_y;
    float all_header_y;
    float hidden_header_y;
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
 * @brief Orders hidden homebrews last, favorites before the others, then by name.
 * @param first First tile.
 * @param second Second tile.
 * @return Negative, zero or positive, like strcmp.
 */
static int compare_tiles(const void *first, const void *second) {
    const HomebrewTile *a = first;
    const HomebrewTile *b = second;
    if (a->is_hidden != b->is_hidden) return a->is_hidden ? 1 : -1;
    if (a->is_favorite != b->is_favorite) return a->is_favorite ? -1 : 1;

    return SDL_strcasecmp(s_sort_library->apps[a->app_index].name, s_sort_library->apps[b->app_index].name);
}

/**
 * @brief Sorts the tiles and counts the favorites and the hidden homebrews.
 * @param tab Tab.
 */
static void sort_tiles(HomebrewTab *tab) {
    s_sort_library = &tab->library;
    qsort(tab->tiles, tab->tile_count, sizeof(HomebrewTile), compare_tiles);
    s_sort_library = NULL;

    tab->favorite_count = 0;
    tab->hidden_count = 0;
    for (int index = 0; index < tab->tile_count; index++) {
        if (tab->tiles[index].is_hidden) tab->hidden_count++;
        else if (tab->tiles[index].is_favorite) tab->favorite_count++;
    }

    if (tab->hidden_count == 0) tab->is_hidden_open = false;
}

/**
 * @brief Counts the homebrews shown in the grid, outside the hidden section.
 * @param tab Tab.
 * @return The count; the hidden tiles follow them.
 */
static int get_shown_count(const HomebrewTab *tab) {
    return tab->tile_count - tab->hidden_count;
}

/**
 * @brief Tells whether the title of the hidden section has the focus.
 * @param tab Tab.
 * @return true when it has.
 */
static bool is_hidden_header_focused(const HomebrewTab *tab) {
    return tab->hidden_count > 0 && tab->focused_index == tab->tile_count;
}

/**
 * @brief Tells whether the focus can go to a tile, or to the title of the hidden section (index tile_count).
 * @param tab Tab.
 * @param index Index to check.
 * @return true when it can.
 */
static bool is_focusable(const HomebrewTab *tab, int index) {
    if (index < 0 || index > tab->tile_count) return false;
    if (index < get_shown_count(tab)) return true;
    if (index == tab->tile_count) return tab->hidden_count > 0;

    return tab->is_hidden_open;
}

/**
 * @brief Gets the place of a focus index in reading order: shown tiles, title of the hidden section, hidden tiles.
 * @param tab Tab.
 * @param index Focus index.
 * @return The place.
 */
static int get_reading_place(const HomebrewTab *tab, int index) {
    int shown_count = get_shown_count(tab);
    if (index < shown_count) return index;
    if (index == tab->tile_count) return shown_count;

    return index + 1;
}

/**
 * @brief Finds the focus index next to the focused one in reading order, for the left and right buttons.
 * @param tab Tab.
 * @param step -1 for the previous one, 1 for the next one.
 * @return The index, or -1 when there is none in that direction.
 */
static int find_reading_neighbour(const HomebrewTab *tab, int step) {
    int place = get_reading_place(tab, tab->focused_index) + step;
    int shown_count = get_shown_count(tab);
    int index = place < shown_count ? place : (place == shown_count ? tab->tile_count : place - 1);

    return is_focusable(tab, index) ? index : -1;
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
 * @brief Tells whether a homebrew is Aethra itself, which would only start over if launched from here.
 * @param app Homebrew to check.
 * @return true for Aethra.
 */
static bool is_self(const HomebrewApp *app) {
    return SDL_strcasecmp(app->name, SELF_NAME) == 0;
}

/**
 * @brief Places every tile on a regular grid, each section starting on a new row under its title.
 * @param tab Tab.
 * @param layout Layout to fill.
 */
static void compute_layout(const HomebrewTab *tab, GridLayout *layout) {
    float y = 0.0f;
    float *header_ys[GRID_SECTION_COUNT] = { &layout->favorites_header_y, &layout->all_header_y, &layout->hidden_header_y };
    for (int section = 0; section < GRID_SECTION_COUNT; section++) *header_ys[section] = 0.0f;

    int shown_count = get_shown_count(tab);
    const int starts[GRID_SECTION_COUNT] = { 0, tab->favorite_count, shown_count };
    const int ends[GRID_SECTION_COUNT] = { tab->favorite_count, shown_count, tab->tile_count };
    for (int section = 0; section < GRID_SECTION_COUNT; section++) {
        if (starts[section] >= ends[section]) continue;

        *header_ys[section] = y;
        if (section == GRID_SECTION_HIDDEN) {
            layout->tiles[tab->tile_count] = (SDL_FPoint){ LAYOUT_SCREEN_MARGIN, y };

            // Folded, the section is only its title; its tiles stay on it, never drawn nor focused
            if (!tab->is_hidden_open) {
                for (int index = starts[section]; index < ends[section]; index++) layout->tiles[index] = layout->tiles[tab->tile_count];
                y += SECTION_HEADER_HEIGHT + SECTION_GAP;
                continue;
            }
        }

        float rows_top = y + SECTION_HEADER_HEIGHT + SECTION_HEADER_GAP;
        for (int index = starts[section]; index < ends[section]; index++) {
            int position = index - starts[section];
            layout->tiles[index] = (SDL_FPoint){
                LAYOUT_SCREEN_MARGIN + (position % COLUMN_COUNT) * (CELL_SIZE + CELL_GAP),
                rows_top + (position / COLUMN_COUNT) * (ROW_HEIGHT + CELL_GAP),
            };
        }

        int row_count = (ends[section] - starts[section] + COLUMN_COUNT - 1) / COLUMN_COUNT;
        y = rows_top + row_count * ROW_HEIGHT + (row_count - 1) * CELL_GAP + SECTION_GAP;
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
 * @brief Gets the rectangle of the strip that describes the focused homebrew.
 * @return The rectangle.
 */
static SDL_FRect get_detail_rect(void) {
    return (SDL_FRect){ LAYOUT_SCREEN_MARGIN, LAYOUT_CONTENT_TOP + GRID_AREA_HEIGHT + DETAIL_GAP, LAYOUT_CONTENT_WIDTH, DETAIL_HEIGHT };
}

/**
 * @brief Scrolls so that the focused tile, and its section title when it is in the first row, can be seen.
 * @param tab Tab.
 */
static void follow_focus(HomebrewTab *tab) {
    if (tab->tile_count == 0) return;

    GridLayout layout;
    compute_layout(tab, &layout);
    SDL_FPoint focused = layout.tiles[tab->focused_index];
    float header_y = layout.hidden_header_y;
    if (tab->focused_index < tab->favorite_count) header_y = layout.favorites_header_y;
    else if (tab->focused_index < get_shown_count(tab)) header_y = layout.all_header_y;
    bool is_first_row = focused.y <= header_y + SECTION_HEADER_HEIGHT + SECTION_HEADER_GAP;

    float top = is_first_row ? header_y : focused.y;
    float bottom = focused.y + ROW_HEIGHT;
    if (is_hidden_header_focused(tab)) {
        // Once unfolded, the first row of the section comes into view with its title
        bottom = header_y + SECTION_HEADER_HEIGHT + (tab->is_hidden_open ? SECTION_HEADER_GAP + ROW_HEIGHT : 0.0f);
    }
    if (top < tab->scroll_target) tab->scroll_target = top;
    if (bottom > tab->scroll_target + VIEW_HEIGHT) tab->scroll_target = bottom - VIEW_HEIGHT;

    float max_scroll = fmaxf(layout.height - VIEW_HEIGHT, 0.0f);
    tab->scroll_target = math_clamp(tab->scroll_target, 0.0f, max_scroll);
}

/**
 * @brief Renders the details of the focused homebrew, shown in the strip under the grid.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_details(HomebrewTab *tab, Skin *skin) {
    if (tab->tile_count == 0 || is_hidden_header_focused(tab)) return;

    const HomebrewApp *app = get_app(tab, &tab->tiles[tab->focused_index]);
    SDL_Renderer *renderer = skin->renderer;
    HomebrewDetailTexts *details = &tab->details;
    TTF_Font *font = skin_get_font(skin, DETAIL_FONT_SIZE, false);
    TTF_Font *bold_font = skin_get_font(skin, DETAIL_FONT_SIZE, true);
    char buffer[TEXT_LENGTH];

    text_texture_set_fitted(&details->name, renderer, skin_get_font(skin, DETAIL_NAME_FONT_SIZE, true), app->name, DETAIL_NAME_WIDTH);
    text_texture_set_fitted(&details->author, renderer, font, app->author[0] != '\0' ? app->author : i18n_get(STR_UNKNOWN), DETAIL_NAME_WIDTH);
    text_texture_set(&details->version_label, renderer, font, i18n_get(STR_HOMEBREW_VERSION), 0);
    text_texture_set(&details->version, renderer, bold_font, app->version[0] != '\0' ? app->version : "—", 0);
    format_size(buffer, sizeof(buffer), app->size);
    text_texture_set(&details->size, renderer, bold_font, buffer, 0);
    text_texture_set_fitted(&details->path, renderer, skin_get_font(skin, DETAIL_PATH_FONT_SIZE, false), app->display_path, DETAIL_PATH_WIDTH);

    make_monogram(buffer, app->name);
    text_texture_set(&details->monogram, renderer, skin_get_font(skin, DETAIL_MONOGRAM_FONT_SIZE, true), buffer, 0);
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
    snprintf(count, sizeof(count), "%d", get_shown_count(tab) - tab->favorite_count);
    text_texture_set(&tab->all_count, renderer, count_font, count, 0);

    text_texture_set(&tab->hidden_title, renderer, title_font, i18n_get(STR_HOMEBREW_HIDDEN), 0);
    snprintf(count, sizeof(count), "%d", tab->hidden_count);
    text_texture_set(&tab->hidden_count_text, renderer, count_font, count, 0);
    text_texture_set(&tab->hidden_hint, renderer, skin_get_font(skin, DETAIL_FONT_SIZE, false), i18n_get(STR_HOMEBREW_HIDDEN_HINT), 0);

    text_texture_set(&tab->empty_title, renderer, skin_get_font(skin, EMPTY_TITLE_FONT_SIZE, true), i18n_get(STR_HOMEBREW_EMPTY_TITLE), 0);
    text_texture_set(&tab->empty_message, renderer, skin_get_font(skin, EMPTY_MESSAGE_FONT_SIZE, false), i18n_get(STR_HOMEBREW_EMPTY_MESSAGE), 0);
}

/**
 * @brief Moves the focus to another tile, keeping it in view.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 * @param index Tile to focus.
 * @return false when there is no such tile, or when it already has the focus.
 */
static bool focus_tile(HomebrewTab *tab, Skin *skin, int index) {
    if (!is_focusable(tab, index) || index == tab->focused_index) return false;

    tab->focused_index = index;
    render_details(tab, skin);
    follow_focus(tab);
    sound_play(SOUND_EFFECT_GRID_FOCUS);
    return true;
}

/**
 * @brief Moves the focus with the buttons, with a sound when it cannot go further.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 * @param index Tile to focus.
 */
static void move_focus(HomebrewTab *tab, Skin *skin, int index) {
    if (!focus_tile(tab, skin, index)) sound_play(SOUND_EFFECT_GRID_LIMIT);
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
    SDL_FPoint current = layout.tiles[tab->focused_index];

    // The neighbouring row is the closest row strictly above or below; the title of the hidden section is a row of its own
    float row_y = step < 0 ? -INFINITY : INFINITY;
    for (int index = 0; index <= tab->tile_count; index++) {
        if (!is_focusable(tab, index)) continue;

        float y = layout.tiles[index].y;
        if (step < 0 && y < current.y && y > row_y) row_y = y;
        if (step > 0 && y > current.y && y < row_y) row_y = y;
    }

    if (isinf(row_y)) return tab->focused_index;

    int best = tab->focused_index;
    float best_distance = INFINITY;
    for (int index = 0; index <= tab->tile_count; index++) {
        SDL_FPoint position = layout.tiles[index];
        if (!is_focusable(tab, index) || position.y != row_y) continue;

        float distance = fabsf(position.x - current.x);
        if (distance < best_distance) {
            best = index;
            best_distance = distance;
        }
    }

    return best;
}

static void open_information(HomebrewTab *tab, TabContext *context, StringId title, const char *message, StringId confirm_label);

/**
 * @brief Checks whether a forwarder can be made for a homebrew: it needs an icon and metadata.
 * @param app Homebrew.
 * @return true when a forwarder can be installed.
 */
static bool can_install_forwarder(const HomebrewApp *app) {
    return app->icon_size > 0 && app->nacp_offset > 0;
}

/**
 * @brief Starts the focused homebrew through the loader, or tells the user that Aethra is already running.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @return TAB_REQUEST_QUIT when the loader accepted it.
 */
static TabRequest launch_focused(HomebrewTab *tab, TabContext *context) {
    if (tab->tile_count == 0) return TAB_REQUEST_NONE;

    const HomebrewApp *app = get_app(tab, &tab->tiles[tab->focused_index]);
    if (is_self(app)) {
        LOG_INFO("Launching Aethra from Aethra: politely declined");
        open_information(tab, context, STR_SELF_TITLE, i18n_get(STR_SELF_MESSAGE), STR_SELF_CONFIRM);
        return TAB_REQUEST_NONE;
    }

    LOG_INFO("Launching %s (%s)", app->name, app->display_path);
    if (!platform_launch_homebrew(app->path)) {
        LOG_ERROR("The loader cannot start %s", app->path);
        sound_play(SOUND_EFFECT_ERROR);
        return TAB_REQUEST_NONE;
    }

    return TAB_REQUEST_QUIT;
}

/**
 * @brief Opens the confirmation before installing the forwarder of the focused homebrew.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_forwarder_confirmation(HomebrewTab *tab, TabContext *context) {
    const HomebrewTile *tile = &tab->tiles[tab->focused_index];
    const HomebrewApp *app = get_app(tab, tile);
    DialogContent content = {
        .title = DIALOG_NO_TEXT,
        .message = DIALOG_NO_TEXT,
        .confirm_label = STR_DIALOG_INSTALL,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = CONFIRM_WIDTH,
        .header_image = tile->icon,
        .quick_label = STR_HINT_CUSTOMIZE,
        .is_quick_shown = true,
    };
    snprintf(content.custom_title, sizeof(content.custom_title), i18n_get(STR_FORWARDER_CONFIRM_TITLE), app->name);
    snprintf(content.custom_message, sizeof(content.custom_message), i18n_get(STR_FORWARDER_CONFIRM_MESSAGE), app->name);
    snprintf(content.warning, sizeof(content.warning), "%s", i18n_get(STR_FORWARDER_WARNING));

    tab->dialog_kind = HOMEBREW_DIALOG_FORWARDER_CONFIRM;
    dialog_open(&tab->menu, context->skin, &content, 0);
}

/**
 * @brief Opens a dialog that only informs, closed with A or B.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param title Title.
 * @param message Message, already written.
 * @param confirm_label Label of the A hint.
 */
static void open_information(HomebrewTab *tab, TabContext *context, StringId title, const char *message, StringId confirm_label) {
    DialogContent content = {
        .title = title,
        .message = DIALOG_NO_TEXT,
        .confirm_label = confirm_label,
        .cancel_label = DIALOG_NO_TEXT,
        .width = CONFIRM_WIDTH,
        .is_cancel_hidden = true,
    };
    snprintf(content.custom_message, sizeof(content.custom_message), "%s", message);

    tab->dialog_kind = HOMEBREW_DIALOG_INFORMATION;
    dialog_open(&tab->menu, context->skin, &content, 0);
}

/**
 * @brief Installs the forwarder of the focused homebrew, then tells how it went.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void install_focused_forwarder(HomebrewTab *tab, TabContext *context) {
    const HomebrewApp *app = get_app(tab, &tab->tiles[tab->focused_index]);
    uint8_t *icon = homebrew_library_read_part(app, app->icon_offset, app->icon_size);
    uint8_t *nacp = homebrew_library_read_part(app, app->nacp_offset, NACP_SIZE);
    LOG_INFO("Installing a forwarder of %s", app->display_path);

    // The settings of the customization page, when the install comes from it
    const ForwarderPage *page = &tab->forwarder_page;
    bool has_custom_icon = page->is_open && page->custom_icon != NULL;
    ForwarderRequest request = {
        .nro_path = app->display_path,
        .nacp = nacp,
        .icon = has_custom_icon ? page->custom_icon : icon,
        .icon_size = has_custom_icon ? page->custom_icon_size : app->icon_size,
        .name = page->is_open ? page->name : NULL,
        .arguments = page->is_open ? page->arguments : NULL,
        .is_user_selected_at_launch = page->is_open && page->is_user_selected_at_launch,
    };
    bool is_installed = icon != NULL && nacp != NULL && platform_install_forwarder(&request);
    free(icon);
    free(nacp);

    const char *name = page->is_open ? page->name : app->name;
    char message[DIALOG_TEXT_LENGTH];
    snprintf(message, sizeof(message), i18n_get(is_installed ? STR_FORWARDER_DONE_MESSAGE : STR_FORWARDER_FAILED_MESSAGE), name);
    if (!is_installed) {
        LOG_ERROR("The forwarder of %s was not installed", app->display_path);
        sound_play(SOUND_EFFECT_ERROR);
    }

    // Once installed, the customization is done: the result shows over the grid
    if (is_installed) forwarder_page_close(&tab->forwarder_page);

    open_information(tab, context, is_installed ? STR_FORWARDER_DONE_TITLE : STR_FORWARDER_FAILED_TITLE, message, STR_DIALOG_OK);
}

/**
 * @brief Adds the focused homebrew to the favorites or removes it, then reorders the grid around it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void toggle_focused_favorite(HomebrewTab *tab, TabContext *context) {
    if (tab->tile_count == 0 || is_hidden_header_focused(tab)) return;

    HomebrewTile *tile = &tab->tiles[tab->focused_index];
    int app_index = tile->app_index;
    tile->is_favorite = settings_toggle_favorite(context->settings, get_app(tab, tile)->display_path);
    sound_play(tile->is_favorite ? SOUND_EFFECT_FAVORITE_ADD : SOUND_EFFECT_FAVORITE_REMOVE);
    LOG_INFO("Favorite %s: %s", tile->is_favorite ? "added" : "removed", get_app(tab, tile)->display_path);
    sort_tiles(tab);

    // The focus follows the homebrew to its new place, where the outline slides to
    for (int index = 0; index < tab->tile_count; index++) {
        if (tab->tiles[index].app_index == app_index) tab->focused_index = index;
    }

    render_headers(tab, context->skin);
    follow_focus(tab);
}

/**
 * @brief Finds the homebrew next to a tile in its group, shown or hidden: the following one, else the previous one.
 * @param tab Tab.
 * @param index Tile.
 * @return Index of the homebrew in the library, or -1 when the tile is alone in its group.
 */
static int find_group_neighbour(const HomebrewTab *tab, int index) {
    bool is_hidden = tab->tiles[index].is_hidden;
    const int candidates[2] = { index + 1, index - 1 };
    for (int candidate = 0; candidate < 2; candidate++) {
        int neighbour = candidates[candidate];
        if (neighbour >= 0 && neighbour < tab->tile_count && tab->tiles[neighbour].is_hidden == is_hidden) return tab->tiles[neighbour].app_index;
    }

    return -1;
}

/**
 * @brief Finds the tile of a homebrew.
 * @param tab Tab.
 * @param app_index Index of the homebrew in the library.
 * @return Index of the tile, or -1 when there is none.
 */
static int find_tile(const HomebrewTab *tab, int app_index) {
    for (int index = 0; index < tab->tile_count; index++) {
        if (tab->tiles[index].app_index == app_index) return index;
    }

    return -1;
}

/**
 * @brief Hides the focused homebrew, or shows it again, then reorders the grid.
 *
 * The focus stays in place, on the next homebrew of the group, so that several can be hidden in a row.
 *
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void toggle_focused_hidden(HomebrewTab *tab, TabContext *context) {
    HomebrewTile *tile = &tab->tiles[tab->focused_index];
    const char *path = get_app(tab, tile)->display_path;
    bool was_hidden = tile->is_hidden;
    // Looked for before the change, among the homebrews of the group it leaves
    int neighbour = find_group_neighbour(tab, tab->focused_index);
    tile->is_hidden = settings_toggle_hidden(context->settings, path);
    if (tile->is_hidden == was_hidden) {
        LOG_WARN("Cannot hide %s: %d homebrews are hidden already", path, SETTINGS_MAX_HIDDEN);
        sound_play(SOUND_EFFECT_ERROR);
        return;
    }

    LOG_INFO("Homebrew %s: %s", tile->is_hidden ? "hidden" : "shown again", path);
    sound_play(SOUND_EFFECT_CONFIRM);
    int app_index = tile->app_index;
    sort_tiles(tab);

    // Alone in its group, a hidden homebrew leaves the focus on the title of its section, a shown one keeps it
    if (neighbour >= 0) tab->focused_index = find_tile(tab, neighbour);
    else if (was_hidden) tab->focused_index = find_tile(tab, app_index);
    else tab->focused_index = tab->tile_count;

    render_headers(tab, context->skin);
    render_details(tab, context->skin);
    follow_focus(tab);
}

/**
 * @brief Opens the confirmation before deleting the focused homebrew from the microSD.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_delete_confirmation(HomebrewTab *tab, TabContext *context) {
    const HomebrewTile *tile = &tab->tiles[tab->focused_index];
    const HomebrewApp *app = get_app(tab, tile);
    DialogContent content = {
        .title = DIALOG_NO_TEXT,
        .message = STR_DELETE_CONFIRM_MESSAGE,
        .confirm_label = STR_DIALOG_DELETE,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = CONFIRM_WIDTH,
        .header_image = tile->icon,
    };
    snprintf(content.custom_title, sizeof(content.custom_title), i18n_get(STR_DELETE_CONFIRM_TITLE), app->name);
    snprintf(content.subtitle, sizeof(content.subtitle), "%s", app->display_path);
    snprintf(content.warning, sizeof(content.warning), "%s", i18n_get(STR_DELETE_WARNING));

    tab->dialog_kind = HOMEBREW_DIALOG_DELETE_CONFIRM;
    dialog_open(&tab->menu, context->skin, &content, 0);
}

/**
 * @brief Takes a tile out of the grid and releases its textures; the homebrew stays in the library.
 * @param tab Tab.
 * @param index Tile to take out.
 */
static void remove_tile(HomebrewTab *tab, int index) {
    HomebrewTile *tile = &tab->tiles[index];
    if (tile->icon != NULL) SDL_DestroyTexture(tile->icon);
    text_texture_destroy(&tile->name);
    text_texture_destroy(&tile->monogram);

    memmove(tile, tile + 1, sizeof(HomebrewTile) * (size_t)(tab->tile_count - index - 1));
    tab->tile_count--;
    // The icons still to load moved back by one place
    if (tab->next_icon_index > index) tab->next_icon_index--;
}

/**
 * @brief Forgets a homebrew in the favorites and in the hidden list, so that no stale path is kept.
 * @param tile Tile of the homebrew.
 * @param settings Settings holding both lists.
 * @param path Path of the homebrew.
 */
static void forget_in_settings(const HomebrewTile *tile, Settings *settings, const char *path) {
    if (tile->is_favorite) settings_toggle_favorite(settings, path);
    if (tile->is_hidden) settings_toggle_hidden(settings, path);
}

/**
 * @brief Takes the deleted homebrew out of the grid, once it has disintegrated.
 *
 * The focus goes to the next homebrew of the group, like when hiding one, and the other tiles slide into the gap.
 *
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void remove_deleted_tile(HomebrewTab *tab, TabContext *context) {
    int index = find_tile(tab, tab->dissolving_app_index);
    tab->dissolving_app_index = -1;
    if (index < 0) return;

    // Where each homebrew stands before the grid closes the gap, so that it can slide from there
    static SDL_FPoint previous_by_app[HOMEBREW_MAX_APPS];
    GridLayout layout;
    compute_layout(tab, &layout);
    for (int tile = 0; tile < tab->tile_count; tile++) previous_by_app[tab->tiles[tile].app_index] = layout.tiles[tile];

    // Looked for before the removal, among the homebrews of the group it leaves
    int neighbour = find_group_neighbour(tab, index);
    remove_tile(tab, index);
    sort_tiles(tab);

    if (neighbour >= 0) tab->focused_index = find_tile(tab, neighbour);
    else tab->focused_index = get_shown_count(tab) > 0 ? 0 : tab->tile_count;

    compute_layout(tab, &layout);
    for (int tile = 0; tile < tab->tile_count; tile++) {
        HomebrewTile *moved = &tab->tiles[tile];
        SDL_FPoint previous = previous_by_app[moved->app_index];
        moved->offset_x += previous.x - layout.tiles[tile].x;
        moved->offset_y += previous.y - layout.tiles[tile].y;
    }

    render_headers(tab, context->skin);
    render_details(tab, context->skin);
    follow_focus(tab);
}

static SDL_FRect get_scaled_square(float x, float y, float scale);
static SDL_Texture *create_tile_snapshot(const HomebrewTile *tile, Skin *skin);

/**
 * @brief Makes the focused tile crumble to dust; it leaves the grid once the effect is over.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void start_dissolve(HomebrewTab *tab, TabContext *context) {
    const HomebrewTile *tile = &tab->tiles[tab->focused_index];
    tab->dissolving_app_index = tile->app_index;
    SDL_Texture *snapshot = context->settings->is_animations_enabled ? create_tile_snapshot(tile, context->skin) : NULL;
    if (snapshot == NULL) {
        remove_deleted_tile(tab, context);
        return;
    }

    GridLayout layout;
    compute_layout(tab, &layout);
    SDL_FPoint position = layout.tiles[tab->focused_index];
    dissolve_start(&tab->dissolve, snapshot, get_scaled_square(position.x, position.y, tile->scale));
}

/**
 * @brief Deletes the focused homebrew from the microSD, then makes its tile disintegrate.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void delete_focused(HomebrewTab *tab, TabContext *context) {
    const HomebrewTile *tile = &tab->tiles[tab->focused_index];
    const HomebrewApp *app = get_app(tab, tile);
    if (!homebrew_library_delete_app(app)) {
        sound_play(SOUND_EFFECT_ERROR);
        char message[DIALOG_TEXT_LENGTH];
        snprintf(message, sizeof(message), i18n_get(STR_DELETE_FAILED_MESSAGE), app->name);
        open_information(tab, context, STR_DELETE_FAILED_TITLE, message, STR_DIALOG_OK);
        return;
    }

    forget_in_settings(tile, context->settings, app->display_path);
    start_dissolve(tab, context);
}

/**
 * @brief Unfolds the section of the hidden homebrews, or folds it.
 * @param tab Tab.
 */
static void toggle_hidden_section(HomebrewTab *tab) {
    tab->is_hidden_open = !tab->is_hidden_open;
    sound_play(tab->is_hidden_open ? SOUND_EFFECT_TOGGLE_ON : SOUND_EFFECT_TOGGLE_OFF);
    follow_focus(tab);
}

/**
 * @brief Opens the options of the focused homebrew.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_menu(HomebrewTab *tab, TabContext *context) {
    const HomebrewTile *tile = &tab->tiles[tab->focused_index];
    const HomebrewApp *app = get_app(tab, tile);
    bool is_favorite = tile->is_favorite;
    DialogContent content = {
        .title = STR_HINT_OPTIONS,
        .message = DIALOG_NO_TEXT,
        .header_image = tile->icon,
        .item_count = MENU_CHOICE_COUNT,
        .confirm_label = STR_DIALOG_CONFIRM,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = MENU_WIDTH,
    };
    // Groups: launch, then organizing the grid, then the system, then what cannot be undone
    content.items[MENU_CHOICE_LAUNCH] = (DialogItem){
        .icon = ICON_PLAY,
        .title = STR_HINT_LAUNCH,
        .subtitle = DIALOG_NO_TEXT,
        .is_enabled = true,
    };
    content.items[MENU_CHOICE_FAVORITE] = (DialogItem){
        .icon = ICON_STAR,
        .title = is_favorite ? STR_HINT_REMOVE_FAVORITE : STR_HINT_ADD_FAVORITE,
        .subtitle = DIALOG_NO_TEXT,
        .is_enabled = true,
        .is_group_start = true,
    };
    content.items[MENU_CHOICE_HIDE] = (DialogItem){
        .icon = tile->is_hidden ? ICON_EYE : ICON_EYE_OFF,
        .title = tile->is_hidden ? STR_HINT_UNHIDE : STR_HINT_HIDE,
        .subtitle = DIALOG_NO_TEXT,
        .is_enabled = true,
    };
    content.items[MENU_CHOICE_FORWARDER] = (DialogItem){
        .icon = ICON_ADD_TO_HOME,
        .title = STR_HINT_INSTALL_FORWARDER,
        .subtitle = STR_FORWARDER_MENU_SUBTITLE,
        .is_enabled = can_install_forwarder(app),
        .is_group_start = true,
    };
    content.items[MENU_CHOICE_DELETE] = (DialogItem){
        .icon = ICON_TRASH,
        .title = STR_HINT_DELETE,
        .subtitle = DIALOG_NO_TEXT,
        .is_enabled = !is_self(app),
        .is_group_start = true,
        .is_destructive = true,
    };
    snprintf(content.custom_title, sizeof(content.custom_title), "%s", app->name);
    if (app->version[0] != '\0') snprintf(content.subtitle, sizeof(content.subtitle), i18n_get(STR_HOMEBREW_VERSION_LINE), app->version);

    tab->dialog_kind = HOMEBREW_DIALOG_MENU;
    dialog_open(&tab->menu, context->skin, &content, MENU_CHOICE_LAUNCH);
}

/**
 * @brief Runs the option chosen in the menu and closes it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did.
 * @return TAB_REQUEST_QUIT once a homebrew is set to start.
 */
static TabRequest handle_menu_result(HomebrewTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    MenuChoice choice = (MenuChoice)dialog_get_focused(&tab->menu);
    HomebrewDialogKind kind = tab->dialog_kind;
    dialog_close(&tab->menu);
    if (result == DIALOG_RESULT_QUICK && kind == HOMEBREW_DIALOG_FORWARDER_CONFIRM) {
        const HomebrewTile *tile = &tab->tiles[tab->focused_index];
        forwarder_page_open(&tab->forwarder_page, context->skin, get_app(tab, tile));
        return TAB_REQUEST_NONE;
    }

    if (result != DIALOG_RESULT_CONFIRMED || kind == HOMEBREW_DIALOG_INFORMATION) return TAB_REQUEST_NONE;

    if (kind == HOMEBREW_DIALOG_FORWARDER_CONFIRM) {
        install_focused_forwarder(tab, context);
        return TAB_REQUEST_NONE;
    }

    if (kind == HOMEBREW_DIALOG_DELETE_CONFIRM) {
        delete_focused(tab, context);
        return TAB_REQUEST_NONE;
    }

    if (choice == MENU_CHOICE_LAUNCH) return launch_focused(tab, context);
    if (choice == MENU_CHOICE_FORWARDER) open_forwarder_confirmation(tab, context);
    if (choice == MENU_CHOICE_FAVORITE) toggle_focused_favorite(tab, context);
    if (choice == MENU_CHOICE_HIDE) toggle_focused_hidden(tab, context);
    if (choice == MENU_CHOICE_DELETE) open_delete_confirmation(tab, context);
    return TAB_REQUEST_NONE;
}

/**
 * @brief Moves the focus outline toward the focused tile with a spring, or puts it there at once.
 * @param tab Tab.
 * @param target Position of the focused tile, in content coordinates.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @param is_animated false to put the outline in place without moving it.
 */
static void move_focus_outline(HomebrewTab *tab, SDL_FPoint target, float delta_time, bool is_animated) {
    if (!is_animated || !tab->is_focus_placed) {
        tab->focus_x = target.x;
        tab->focus_y = target.y;
        tab->focus_velocity_x = 0.0f;
        tab->focus_velocity_y = 0.0f;
        tab->is_focus_placed = true;
        return;
    }

    // Small fixed steps keep the spring stable whatever the frame rate
    for (float remaining = delta_time; remaining > 0.0f; remaining -= FOCUS_STEP) {
        float step = fminf(remaining, FOCUS_STEP);
        tab->focus_velocity_x += ((target.x - tab->focus_x) * FOCUS_STIFFNESS - tab->focus_velocity_x * FOCUS_DAMPING) * step;
        tab->focus_velocity_y += ((target.y - tab->focus_y) * FOCUS_STIFFNESS - tab->focus_velocity_y * FOCUS_DAMPING) * step;
        tab->focus_x += tab->focus_velocity_x * step;
        tab->focus_y += tab->focus_velocity_y * step;
    }

    bool is_at_rest = fabsf(target.x - tab->focus_x) < FOCUS_REST_DISTANCE
        && fabsf(target.y - tab->focus_y) < FOCUS_REST_DISTANCE
        && fabsf(tab->focus_velocity_x) < FOCUS_REST_DISTANCE
        && fabsf(tab->focus_velocity_y) < FOCUS_REST_DISTANCE;
    if (is_at_rest) move_focus_outline(tab, target, 0.0f, false);
}

/**
 * @brief Gets the square of a tile grown to a scale, around its center.
 * @param x Left edge of the tile at rest.
 * @param y Top edge of the tile at rest.
 * @param scale Scale of the tile.
 * @return The square.
 */
static SDL_FRect get_scaled_square(float x, float y, float scale) {
    float size = CELL_SIZE * scale;
    float offset = (size - CELL_SIZE) / 2.0f;
    return (SDL_FRect){ x - offset, y - offset, size, size };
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
 * @brief Gets the area of the title of the hidden section: title, count and chevron.
 * @param tab Tab.
 * @param y Top of the section, on screen.
 * @return The area.
 */
static SDL_FRect get_hidden_header_rect(const HomebrewTab *tab, float y) {
    float width = tab->hidden_title.width + SECTION_COUNT_GAP + tab->hidden_count_text.width + HIDDEN_CHEVRON_GAP + HIDDEN_CHEVRON_SIZE;
    return (SDL_FRect){ LAYOUT_SCREEN_MARGIN, y, width, SECTION_HEADER_HEIGHT };
}

/**
 * @brief Draws the title of the hidden section, with a chevron that tells whether it is unfolded.
 * @param tab Tab.
 * @param skin Skin providing the fonts and the icons.
 * @param theme Theme providing the colors.
 * @param y Top of the section, on screen.
 */
static void draw_hidden_header(const HomebrewTab *tab, Skin *skin, const Theme *theme, float y) {
    draw_section_header(skin, theme, &tab->hidden_title, &tab->hidden_count_text, y);

    SDL_FRect area = get_hidden_header_rect(tab, y);
    IconId chevron = tab->is_hidden_open ? ICON_CHEVRON_DOWN : ICON_CHEVRON_RIGHT;
    float chevron_y = y + SECTION_HEADER_HEIGHT - tab->hidden_title.height / 2.0f - HIDDEN_CHEVRON_SIZE / 2.0f;
    draw_icon(skin, chevron, HIDDEN_CHEVRON_SIZE, area.x + area.w - HIDDEN_CHEVRON_SIZE, chevron_y, theme->colors.text_secondary);
}

/**
 * @brief Draws the icon of a homebrew, or its colored initials when it has none.
 * @param tile Tile of the homebrew.
 * @param skin Skin providing the shapes.
 * @param rect Square of the icon.
 * @param radius Radius of the corners of the colored square.
 * @param monogram Initials to center on the colored square.
 * @param opacity Opacity of the icon, 1 for opaque.
 */
static void draw_icon_square(const HomebrewTile *tile, Skin *skin, SDL_FRect rect, int radius, const TextTexture *monogram, float opacity) {
    if (tile->icon != NULL) {
        // The texture is shared with the menu header, which draws it opaque
        SDL_SetTextureAlphaMod(tile->icon, (Uint8)(opacity * 0xFF));
        SDL_RenderCopyF(skin->renderer, tile->icon, NULL, &rect);
        SDL_SetTextureAlphaMod(tile->icon, 0xFF);
        return;
    }

    draw_rounded_rect(skin, rect, radius, draw_fade(tile->color, opacity));
    SDL_Color white = draw_fade((SDL_Color){ 0xFF, 0xFF, 0xFF, 0xFF }, opacity);
    draw_text(skin->renderer, monogram, rect.x + (rect.w - monogram->width) / 2.0f, rect.y + (rect.h - monogram->height) / 2.0f, white);
}

/**
 * @brief Draws a tile, icon or colored initials, into a texture of its own, so that it can crumble.
 * @param tile Tile to draw.
 * @param skin Skin providing the renderer and the shapes.
 * @return The texture, or NULL when the renderer cannot draw into one. Must be destroyed with SDL_DestroyTexture().
 */
static SDL_Texture *create_tile_snapshot(const HomebrewTile *tile, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    SDL_Texture *snapshot = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGBA8888, SDL_TEXTUREACCESS_TARGET, ICON_TEXTURE_SIZE, ICON_TEXTURE_SIZE);
    if (snapshot == NULL) return NULL;

    SDL_Texture *previous_target = SDL_GetRenderTarget(renderer);
    if (SDL_SetRenderTarget(renderer, snapshot) != 0) {
        SDL_DestroyTexture(snapshot);
        return NULL;
    }

    SDL_SetTextureBlendMode(snapshot, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 0);
    SDL_RenderClear(renderer);
    SDL_FRect square = { 0.0f, 0.0f, ICON_TEXTURE_SIZE, ICON_TEXTURE_SIZE };
    draw_icon_square(tile, skin, square, ICON_TEXTURE_RADIUS, &tile->monogram, 1.0f);
    SDL_SetRenderTarget(renderer, previous_target);
    return snapshot;
}

/**
 * @brief Draws the strip of the focused homebrew: icon, name and author on the left, version, size and path on the right.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_details(const HomebrewTab *tab, Skin *skin, const Theme *theme) {
    const HomebrewDetailTexts *details = &tab->details;
    SDL_FRect strip = get_detail_rect();
    draw_rounded_rect(skin, strip, THEME_RADIUS_PANEL, theme->colors.surface);

    float center_y = strip.y + strip.h / 2.0f;
    if (is_hidden_header_focused(tab)) {
        // The title of the hidden section describes no homebrew: the strip tells how to show one again
        float icon_x = strip.x + DETAIL_PADDING_X + 4;
        draw_icon(skin, ICON_EYE_OFF, HIDDEN_HINT_ICON_SIZE, icon_x, center_y - HIDDEN_HINT_ICON_SIZE / 2.0f, theme->colors.text_secondary);
        float text_x = icon_x + icons_get_width(ICON_EYE_OFF, HIDDEN_HINT_ICON_SIZE) + DETAIL_ICON_GAP;
        draw_text(skin->renderer, &tab->hidden_hint, text_x, center_y - tab->hidden_hint.height / 2.0f, theme->colors.text_secondary);
        return;
    }

    SDL_FRect icon = { strip.x + DETAIL_PADDING_X + 4, center_y - DETAIL_ICON_SIZE / 2.0f, DETAIL_ICON_SIZE, DETAIL_ICON_SIZE };
    draw_icon_square(&tab->tiles[tab->focused_index], skin, icon, THEME_RADIUS_ICON_SMALL, &details->monogram, 1.0f);

    float text_x = icon.x + DETAIL_ICON_SIZE + DETAIL_ICON_GAP;
    float block_height = details->name.height + DETAIL_LINE_GAP + details->author.height;
    float top = center_y - block_height / 2.0f;
    draw_text(skin->renderer, &details->name, text_x, top, theme->colors.text_primary);
    draw_text(skin->renderer, &details->author, text_x, top + details->name.height + DETAIL_LINE_GAP, theme->colors.text_secondary);

    float right = strip.x + strip.w - DETAIL_PADDING_X - 6;
    float meta_height = details->version.height + DETAIL_LINE_GAP + details->path.height;
    float meta_y = center_y - meta_height / 2.0f;
    float size_x = right - details->size.width;
    float version_x = size_x - DETAIL_META_SPACING - details->version.width;
    float label_x = version_x - DETAIL_VERSION_GAP - details->version_label.width;
    draw_text(skin->renderer, &details->version_label, label_x, meta_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &details->version, version_x, meta_y, theme->colors.text_primary);
    draw_text(skin->renderer, &details->size, size_x, meta_y, theme->colors.text_primary);
    draw_text(skin->renderer, &details->path, right - details->path.width, meta_y + details->version.height + DETAIL_LINE_GAP, theme->colors.text_secondary);
}

/**
 * @brief Draws the focus outline, sliding from the previous focus to the new one.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param origin_y Top of the grid on screen, scroll included.
 */
static void draw_focus_outline(const HomebrewTab *tab, Skin *skin, const Theme *theme, float origin_y) {
    if (is_hidden_header_focused(tab)) {
        // Around the title of the hidden section, the outline takes its shape
        SDL_FRect header = get_hidden_header_rect(tab, tab->focus_y + origin_y);
        header.x = tab->focus_x - HIDDEN_FOCUS_PADDING_X;
        header.y -= HIDDEN_FOCUS_PADDING_Y;
        header.w += HIDDEN_FOCUS_PADDING_X * 2;
        header.h += HIDDEN_FOCUS_PADDING_Y * 2;
        draw_focus_ring(skin, header, THEME_RADIUS_SMALL, FOCUS_GAP, theme->colors.accent);
        return;
    }

    SDL_FRect outline = get_scaled_square(tab->focus_x, tab->focus_y + origin_y, FOCUS_SCALE);
    draw_focus_ring(skin, outline, ICON_TEXTURE_RADIUS, FOCUS_GAP, theme->colors.accent);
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
    tab->dissolving_app_index = -1;
    Uint32 scan_start = SDL_GetTicks();
    if (!homebrew_library_scan(&tab->library, i18n_get_language())) LOG_WARN("The homebrew folder cannot be read");

    for (int index = 0; index < tab->library.count; index++) {
        const HomebrewApp *app = &tab->library.apps[index];

        HomebrewTile *tile = &tab->tiles[tab->tile_count];
        tile->app_index = index;
        tile->is_favorite = settings_is_favorite(context->settings, app->display_path);
        tile->is_hidden = settings_is_hidden(context->settings, app->display_path);
        tile->color = pick_color(app->name);
        tile->scale = 1.0f;
        tab->tile_count++;
    }

    sort_tiles(tab);
    // When every homebrew is hidden, the title of their section is all there is to focus
    if (get_shown_count(tab) == 0) tab->focused_index = tab->tile_count;
    LOG_INFO(
        "%d homebrew(s) found in %u ms, %d favorite(s), %d hidden",
        tab->tile_count,
        SDL_GetTicks() - scan_start,
        tab->favorite_count,
        tab->hidden_count
    );
    homebrew_tab_refresh_texts(tab, context);
}

void homebrew_tab_destroy(HomebrewTab *tab) {
    dialog_close(&tab->menu);
    dissolve_stop(&tab->dissolve);
    icon_picker_close(&tab->icon_picker);
    forwarder_page_close(&tab->forwarder_page);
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
    text_texture_destroy(&tab->hidden_title);
    text_texture_destroy(&tab->hidden_count_text);
    text_texture_destroy(&tab->hidden_hint);
    text_texture_destroy(&tab->empty_title);
    text_texture_destroy(&tab->empty_message);
    text_texture_destroy(&tab->details.name);
    text_texture_destroy(&tab->details.author);
    text_texture_destroy(&tab->details.version_label);
    text_texture_destroy(&tab->details.version);
    text_texture_destroy(&tab->details.size);
    text_texture_destroy(&tab->details.path);
    text_texture_destroy(&tab->details.monogram);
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
    render_details(tab, skin);
    dialog_refresh_texts(&tab->menu, skin);
    forwarder_page_refresh_texts(&tab->forwarder_page, skin);
    icon_picker_refresh_texts(&tab->icon_picker, skin);
}

void homebrew_tab_update(HomebrewTab *tab, TabContext *context, float delta_time) {
    if (tab->icon_picker.is_open) icon_picker_update(&tab->icon_picker, context->skin, delta_time, context->settings->is_animations_enabled);

    // Icons load a few at a time, in grid order, so that the first ones show up at once
    for (int loaded = 0; loaded < ICONS_PER_FRAME && tab->next_icon_index < tab->tile_count; tab->next_icon_index++) {
        HomebrewTile *tile = &tab->tiles[tab->next_icon_index];
        if (tile->is_icon_loaded) continue;

        tile->is_icon_loaded = true;
        SDL_Surface *surface = homebrew_library_load_icon(get_app(tab, tile), ICON_TEXTURE_SIZE, ICON_TEXTURE_RADIUS);
        if (surface == NULL) continue;

        tile->icon = SDL_CreateTextureFromSurface(context->skin->renderer, surface);
        if (tile->icon != NULL) SDL_SetTextureBlendMode(tile->icon, SDL_BLENDMODE_BLEND);
        SDL_FreeSurface(surface);
        loaded++;
    }

    if (tab->dissolve.is_running) {
        dissolve_update(&tab->dissolve, delta_time);
        if (!tab->dissolve.is_running) remove_deleted_tile(tab, context);
    }

    if (tab->tile_count == 0) return;

    bool is_animated = context->settings->is_animations_enabled;
    float scale_factor = is_animated ? math_smooth_factor(SCALE_SPEED, delta_time) : 1.0f;
    float reflow_factor = is_animated ? math_smooth_factor(REFLOW_SPEED, delta_time) : 1.0f;
    for (int index = 0; index < tab->tile_count; index++) {
        HomebrewTile *tile = &tab->tiles[index];
        float target = index == tab->focused_index ? FOCUS_SCALE : 1.0f;
        tile->scale = math_lerp(tile->scale, target, scale_factor);
        tile->offset_x = math_lerp(tile->offset_x, 0.0f, reflow_factor);
        tile->offset_y = math_lerp(tile->offset_y, 0.0f, reflow_factor);
    }

    GridLayout layout;
    compute_layout(tab, &layout);
    move_focus_outline(tab, layout.tiles[tab->focused_index], delta_time, is_animated);

    if (!is_animated || fabsf(tab->scroll_target - tab->scroll) < 0.5f) {
        tab->scroll = tab->scroll_target;
        return;
    }

    tab->scroll = math_lerp(tab->scroll, tab->scroll_target, math_smooth_factor(SCROLL_SPEED, delta_time));
}

/**
 * @brief Runs what the customization page asks for.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param request Request of the page.
 */
static void handle_page_request(HomebrewTab *tab, TabContext *context, ForwarderPageRequest request) {
    if (request == FORWARDER_PAGE_REQUEST_BACK) forwarder_page_close(&tab->forwarder_page);
    if (request == FORWARDER_PAGE_REQUEST_INSTALL) install_focused_forwarder(tab, context);
    if (request == FORWARDER_PAGE_REQUEST_CHOOSE_ICON) {
        const ForwarderPage *page = &tab->forwarder_page;
        icon_picker_open(&tab->icon_picker, context->skin, page->app->name, page->original_icon);
    }
}

/**
 * @brief Runs what the icon picker asks for: back to the customization page, with the chosen icon if any.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param request Request of the picker.
 */
static void handle_picker_request(HomebrewTab *tab, TabContext *context, IconPickerRequest request) {
    if (request == ICON_PICKER_REQUEST_NONE) return;

    IconPicker *picker = &tab->icon_picker;
    if (request == ICON_PICKER_REQUEST_CHOOSE) {
        const char *name = icon_picker_get_chosen_name(picker);
        if (!forwarder_page_set_icon(&tab->forwarder_page, context->skin, icon_picker_get_chosen_path(picker), name)) {
            // The picture cannot be used: stay in the picker to choose another one
            LOG_WARN("The picture %s cannot be used as an icon", name);
            sound_play(SOUND_EFFECT_ERROR);
            return;
        }
    }

    icon_picker_close(picker);
}

TabRequest homebrew_tab_handle_actions(HomebrewTab *tab, TabContext *context, uint32_t actions) {
    if (tab->menu.is_open) return handle_menu_result(tab, context, dialog_handle_actions(&tab->menu, actions));
    if (tab->icon_picker.is_open) {
        handle_picker_request(tab, context, icon_picker_handle_actions(&tab->icon_picker, actions));
        return TAB_REQUEST_NONE;
    }
    if (tab->forwarder_page.is_open) {
        handle_page_request(tab, context, forwarder_page_handle_actions(&tab->forwarder_page, context->skin, actions));
        return TAB_REQUEST_NONE;
    }

    // The grid waits for the deleted homebrew to be gone
    if (tab->tile_count == 0 || tab->dissolve.is_running) return TAB_REQUEST_NONE;

    Skin *skin = context->skin;
    if (actions & (1u << ACTION_LEFT)) move_focus(tab, skin, find_reading_neighbour(tab, -1));
    if (actions & (1u << ACTION_RIGHT)) move_focus(tab, skin, find_reading_neighbour(tab, 1));
    if (actions & (1u << ACTION_UP)) move_focus(tab, skin, find_vertical_neighbour(tab, -1));
    if (actions & (1u << ACTION_DOWN)) move_focus(tab, skin, find_vertical_neighbour(tab, 1));
    if (is_hidden_header_focused(tab)) {
        if (actions & (1u << ACTION_CONFIRM)) toggle_hidden_section(tab);
        return TAB_REQUEST_NONE;
    }

    if (actions & (1u << ACTION_QUICK)) toggle_focused_favorite(tab, context);
    if (actions & (1u << ACTION_MENU)) open_menu(tab, context);
    if (actions & (1u << ACTION_CONFIRM)) return launch_focused(tab, context);

    return TAB_REQUEST_NONE;
}

TabRequest homebrew_tab_handle_tap(HomebrewTab *tab, TabContext *context, float x, float y) {
    if (tab->menu.is_open) return handle_menu_result(tab, context, dialog_handle_tap(&tab->menu, x, y));
    if (tab->icon_picker.is_open) {
        handle_picker_request(tab, context, icon_picker_handle_tap(&tab->icon_picker, x, y));
        return TAB_REQUEST_NONE;
    }
    if (tab->forwarder_page.is_open) {
        handle_page_request(tab, context, forwarder_page_handle_tap(&tab->forwarder_page, context->skin, x, y));
        return TAB_REQUEST_NONE;
    }

    if (tab->tile_count == 0 || tab->dissolve.is_running) return TAB_REQUEST_NONE;
    if (y < LAYOUT_CONTENT_TOP || y > LAYOUT_CONTENT_TOP + GRID_AREA_HEIGHT) return TAB_REQUEST_NONE;

    GridLayout layout;
    compute_layout(tab, &layout);
    float origin_y = get_origin_y(tab);
    SDL_FPoint point = { x, y };

    // The whole row of the hidden title answers, so that it is easy to touch; one tap folds or unfolds it
    SDL_FRect header = { LAYOUT_SCREEN_MARGIN, layout.hidden_header_y + origin_y, LAYOUT_CONTENT_WIDTH, SECTION_HEADER_HEIGHT + SECTION_HEADER_GAP };
    if (tab->hidden_count > 0 && SDL_PointInFRect(&point, &header)) {
        focus_tile(tab, context->skin, tab->tile_count);
        toggle_hidden_section(tab);
        return TAB_REQUEST_NONE;
    }

    for (int index = 0; index < tab->tile_count; index++) {
        if (!is_focusable(tab, index)) continue;

        // The name under an icon belongs to its tile
        SDL_FRect rect = { layout.tiles[index].x, layout.tiles[index].y + origin_y, CELL_SIZE, ROW_HEIGHT };
        if (!SDL_PointInFRect(&point, &rect)) continue;

        // A first tap selects, a tap on the selected homebrew starts it
        if (index == tab->focused_index) return launch_focused(tab, context);

        focus_tile(tab, context->skin, index);
        return TAB_REQUEST_NONE;
    }

    return TAB_REQUEST_NONE;
}

bool homebrew_tab_is_modal(const HomebrewTab *tab) {
    return tab->menu.is_open;
}

bool homebrew_tab_has_page(const HomebrewTab *tab) {
    return tab->forwarder_page.is_open || tab->icon_picker.is_open;
}

FooterLabels homebrew_tab_get_footer_labels(const HomebrewTab *tab) {
    if (tab->icon_picker.is_open) return icon_picker_get_footer_labels();
    if (tab->forwarder_page.is_open) return forwarder_page_get_footer_labels();
    if (tab->tile_count == 0) return (FooterLabels){ FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
    if (is_hidden_header_focused(tab)) {
        StringId toggle = tab->is_hidden_open ? STR_HINT_FOLD : STR_HINT_UNFOLD;
        return (FooterLabels){ toggle, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
    }

    bool is_favorite = tab->tiles[tab->focused_index].is_favorite;
    StringId favorite = is_favorite ? STR_HINT_REMOVE_FAVORITE : STR_HINT_ADD_FAVORITE;
    return (FooterLabels){ STR_HINT_LAUNCH, FOOTER_NO_LABEL, STR_HINT_OPTIONS, favorite };
}

void homebrew_tab_draw(const HomebrewTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    if (tab->icon_picker.is_open) {
        icon_picker_draw(&tab->icon_picker, skin, theme);
        return;
    }
    if (tab->forwarder_page.is_open) {
        forwarder_page_draw(&tab->forwarder_page, skin, theme);
        return;
    }
    if (tab->tile_count == 0) {
        draw_empty_state(tab, skin, theme);
        return;
    }

    GridLayout layout;
    compute_layout(tab, &layout);
    float origin_y = get_origin_y(tab);

    // The grid scrolls under the tab bar, the clip keeps it inside its area
    SDL_Rect clip = { LAYOUT_SCREEN_MARGIN - AREA_PADDING, LAYOUT_CONTENT_TOP, LAYOUT_CONTENT_WIDTH + AREA_PADDING * 2, GRID_AREA_HEIGHT };
    SDL_RenderSetClipRect(skin->renderer, &clip);

    if (tab->favorite_count > 0)
        draw_section_header(skin, theme, &tab->favorites_title, &tab->favorites_count, origin_y + layout.favorites_header_y);
    if (tab->favorite_count < get_shown_count(tab))
        draw_section_header(skin, theme, &tab->all_title, &tab->all_count, origin_y + layout.all_header_y);
    if (tab->hidden_count > 0) draw_hidden_header(tab, skin, theme, origin_y + layout.hidden_header_y);

    for (int index = 0; index < tab->tile_count; index++) {
        if (!is_focusable(tab, index)) continue;

        const HomebrewTile *tile = &tab->tiles[index];
        float x = layout.tiles[index].x + tile->offset_x;
        float y = layout.tiles[index].y + tile->offset_y + origin_y;
        if (y > LAYOUT_CONTENT_TOP + GRID_AREA_HEIGHT || y + ROW_HEIGHT < LAYOUT_CONTENT_TOP) continue;

        bool is_focused = index == tab->focused_index;
        float opacity = tile->is_hidden && !is_focused ? HIDDEN_OPACITY : 1.0f;
        bool is_dissolving = tab->dissolve.is_running && tile->app_index == tab->dissolving_app_index;
        int radius = (int)(THEME_RADIUS_ICON * tile->scale + 0.5f);
        // The icon of a deleted homebrew is drawn by its fragments, its name fades out
        if (is_dissolving) opacity *= 1.0f - math_clamp(dissolve_get_progress(&tab->dissolve) / DISSOLVE_NAME_FADE, 0.0f, 1.0f);
        else draw_icon_square(tile, skin, get_scaled_square(x, y, tile->scale), radius, &tile->monogram, opacity);

        // The name moves down with the bottom of the grown icon
        float name_y = y + CELL_SIZE * (1.0f + tile->scale) / 2.0f + NAME_GAP;
        SDL_Color name_color = is_focused ? theme->colors.text_primary : theme->colors.text_secondary;
        draw_text(skin->renderer, &tile->name, x, name_y, draw_fade(name_color, opacity));
    }

    dissolve_draw(&tab->dissolve, skin->renderer, 0.0f, origin_y);

    // The outline is drawn last, sliding over the tiles; it waits for a deleted homebrew to be gone
    if (!tab->dissolve.is_running) draw_focus_outline(tab, skin, theme, origin_y);

    SDL_RenderSetClipRect(skin->renderer, NULL);
    draw_details(tab, skin, theme);
}

void homebrew_tab_draw_dialog(const HomebrewTab *tab, TabContext *context) {
    dialog_draw(&tab->menu, context->skin, context->theme);
}
