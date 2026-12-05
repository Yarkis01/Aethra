#include "ui/components/header.h"

#include <stdio.h>

#include "shared/i18n/i18n.h"
#include "ui/draw.h"
#include "ui/layout.h"

/** The status changes slowly, reading it twice a second is enough for the clock and the battery. */
#define STATUS_REFRESH_INTERVAL 0.5f

#define LOGO_TILE_SIZE 34
#define LOGO_TILE_RADIUS 6
#define LOGO_SIZE 22
#define TITLE_GAP 12
#define TITLE_FONT_SIZE 26

#define MODE_GAP 18
#define MODE_HEIGHT 28
#define MODE_PADDING 12
#define MODE_DOT_SIZE 8
#define MODE_DOT_GAP 8
#define MODE_FONT_SIZE 14

#define STATUS_FONT_SIZE 17
#define STATUS_ICON_SIZE 20
#define STATUS_ICON_GAP 8
#define STATUS_GROUP_GAP 24

#define TEXT_BUFFER_LENGTH 32

// Fixed dark tile behind the logo, the same in every theme like an app icon
static const SDL_Color LOGO_TILE_COLOR = { 0x16, 0x1A, 0x21, 0xFF };

/**
 * @brief Renders the texts that depend on the status of the console.
 * @param header Header holding the status.
 * @param skin Skin providing the fonts.
 */
static void render_status_texts(Header *header, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *regular = skin_get_font(skin, STATUS_FONT_SIZE, false);
    TTF_Font *bold = skin_get_font(skin, STATUS_FONT_SIZE, true);
    char buffer[TEXT_BUFFER_LENGTH];

    StringId mode = header->status.is_application_mode ? STR_HEADER_MODE_APPLICATION : STR_HEADER_MODE_APPLET;
    text_texture_set(&header->mode, renderer, skin_get_font(skin, MODE_FONT_SIZE, true), i18n_get(mode), 0);

    StringId connection = header->status.is_internet_connected ? STR_HEADER_WIFI : STR_HEADER_OFFLINE;
    text_texture_set(&header->connection, renderer, regular, i18n_get(connection), 0);

    snprintf(buffer, sizeof(buffer), i18n_get(STR_PERCENT_FORMAT), header->status.battery_percent);
    text_texture_set(&header->battery, renderer, regular, buffer, 0);

    snprintf(buffer, sizeof(buffer), "%02d:%02d", header->status.hour, header->status.minute);
    text_texture_set(&header->clock, renderer, bold, buffer, 0);
}

/**
 * @brief Checks whether something shown in the header differs between two statuses.
 * @param previous Status shown until now.
 * @param current Status just read.
 * @return true if the texts must be rendered again.
 */
static bool has_visible_change(const PlatformStatus *previous, const PlatformStatus *current) {
    return previous->is_application_mode != current->is_application_mode
        || previous->is_internet_connected != current->is_internet_connected
        || previous->battery_percent != current->battery_percent
        || previous->hour != current->hour
        || previous->minute != current->minute;
}

/**
 * @brief Draws an icon followed by a text, ending at a right edge.
 * @param skin Skin providing the icon.
 * @param icon Icon to draw.
 * @param text Text drawn after the icon.
 * @param right Right edge of the group.
 * @param color Color of the icon and the text.
 * @return The left edge of the group.
 */
static float draw_status_group(Skin *skin, IconId icon, const TextTexture *text, float right, SDL_Color color) {
    float center_y = HEADER_HEIGHT / 2.0f;
    float text_x = right - text->width;
    float icon_x = text_x - STATUS_ICON_GAP - icons_get_width(icon, STATUS_ICON_SIZE);

    draw_icon(skin, icon, STATUS_ICON_SIZE, icon_x, center_y - STATUS_ICON_SIZE / 2.0f, color);
    draw_text(skin->renderer, text, text_x, center_y - text->height / 2.0f, color);
    return icon_x;
}

/**
 * @brief Fills the battery outline up to the current level.
 * @param header Header holding the status.
 * @param skin Skin providing the shapes.
 * @param icon_x Left edge of the battery icon.
 * @param theme Theme providing the colors.
 */
static void draw_battery_level(const Header *header, Skin *skin, float icon_x, const Theme *theme) {
    float scale = icons_get_scale(ICON_BATTERY, STATUS_ICON_SIZE);
    float icon_y = HEADER_HEIGHT / 2.0f - STATUS_ICON_SIZE / 2.0f;
    float level = header->status.battery_percent / 100.0f;
    SDL_FRect rect = {
        icon_x + ICON_BATTERY_LEVEL_X * scale,
        icon_y + ICON_BATTERY_LEVEL_Y * scale,
        ICON_BATTERY_LEVEL_WIDTH * scale * level,
        ICON_BATTERY_LEVEL_HEIGHT * scale,
    };
    SDL_Color color = header->status.is_charging ? theme->colors.success : theme->colors.text_secondary;

    draw_rounded_rect(skin, rect, 1, color);
}

/**
 * @brief Draws the logo, the name and the launch mode, on the left.
 * @param header Header to draw.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
static void draw_brand(const Header *header, Skin *skin, const Theme *theme) {
    float center_y = HEADER_HEIGHT / 2.0f;
    SDL_FRect tile = { LAYOUT_SCREEN_MARGIN, center_y - LOGO_TILE_SIZE / 2.0f, LOGO_TILE_SIZE, LOGO_TILE_SIZE };
    draw_rounded_rect(skin, tile, LOGO_TILE_RADIUS, LOGO_TILE_COLOR);

    float logo_offset = (LOGO_TILE_SIZE - LOGO_SIZE) / 2.0f;
    draw_icon(skin, ICON_LOGO, LOGO_SIZE, tile.x + logo_offset, tile.y + logo_offset, theme->colors.text_primary);

    float title_x = tile.x + LOGO_TILE_SIZE + TITLE_GAP;
    draw_text(skin->renderer, &header->title, title_x, center_y - header->title.height / 2.0f, theme->colors.text_primary);

    // Applet mode has far less memory: amber makes the user notice it
    bool is_application = header->status.is_application_mode;
    SDL_Color background = is_application ? theme->colors.success_soft : theme->colors.warning_soft;
    SDL_Color foreground = is_application ? theme->colors.success : theme->colors.warning;
    SDL_FRect pill = {
        title_x + header->title.width + MODE_GAP,
        center_y - MODE_HEIGHT / 2.0f,
        MODE_PADDING * 2 + MODE_DOT_SIZE + MODE_DOT_GAP + header->mode.width,
        MODE_HEIGHT,
    };
    draw_rounded_rect(skin, pill, MODE_HEIGHT / 2, background);

    SDL_FRect dot = { pill.x + MODE_PADDING, center_y - MODE_DOT_SIZE / 2.0f, MODE_DOT_SIZE, MODE_DOT_SIZE };
    draw_rounded_rect(skin, dot, MODE_DOT_SIZE / 2, foreground);

    float mode_x = dot.x + MODE_DOT_SIZE + MODE_DOT_GAP;
    draw_text(skin->renderer, &header->mode, mode_x, center_y - header->mode.height / 2.0f, foreground);
}

void header_init(Header *header, Skin *skin) {
    *header = (Header){ 0 };
    platform_get_status(&header->status);
    header->refresh_timer = STATUS_REFRESH_INTERVAL;
    header_refresh_texts(header, skin);
}

void header_destroy(Header *header) {
    text_texture_destroy(&header->title);
    text_texture_destroy(&header->mode);
    text_texture_destroy(&header->connection);
    text_texture_destroy(&header->battery);
    text_texture_destroy(&header->clock);
}

void header_refresh_texts(Header *header, Skin *skin) {
    text_texture_set(&header->title, skin->renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), "Aethra", 0);
    render_status_texts(header, skin);
}

void header_update(Header *header, Skin *skin, float delta_time) {
    header->refresh_timer -= delta_time;
    if (header->refresh_timer > 0.0f) return;

    header->refresh_timer = STATUS_REFRESH_INTERVAL;

    PlatformStatus status;
    platform_get_status(&status);
    if (!has_visible_change(&header->status, &status)) return;

    header->status = status;
    render_status_texts(header, skin);
}

void header_draw(const Header *header, Skin *skin, const Theme *theme) {
    draw_brand(header, skin, theme);

    float right = SCREEN_WIDTH - LAYOUT_SCREEN_MARGIN;
    float clock_x = right - header->clock.width;
    draw_text(skin->renderer, &header->clock, clock_x, HEADER_HEIGHT / 2.0f - header->clock.height / 2.0f, theme->colors.text_primary);

    SDL_Color secondary = theme->colors.text_secondary;
    float battery_x = draw_status_group(skin, ICON_BATTERY, &header->battery, clock_x - STATUS_GROUP_GAP, secondary);
    draw_battery_level(header, skin, battery_x, theme);

    IconId connection_icon = header->status.is_internet_connected ? ICON_WIFI : ICON_WIFI_OFF;
    draw_status_group(skin, connection_icon, &header->connection, battery_x - STATUS_GROUP_GAP, secondary);
}
