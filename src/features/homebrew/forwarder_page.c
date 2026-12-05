#include "features/homebrew/forwarder_page.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "features/forwarder/forwarder_builder.h"
#include "features/homebrew/icon_picker.h"
#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "ui/components/controls.h"
#include "ui/components/header.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

// Layout of the page, as in the design: a breadcrumb, then a preview card and a settings card
#define PAGE_TOP (HEADER_HEIGHT + 12)
#define BREADCRUMB_FONT_SIZE 16
#define BREADCRUMB_GAP 10
#define BREADCRUMB_CHEVRON_SIZE 16
#define SECTION_TOP (PAGE_TOP + 36)
#define SECTION_BOTTOM (SCREEN_HEIGHT - FOOTER_HEIGHT - 16)
#define CARD_PADDING 24

#define PREVIEW_WIDTH 352
#define PREVIEW_TITLE_FONT_SIZE 15
#define PREVIEW_ICON_SIZE 168
#define PREVIEW_ICON_GAP 18
#define PREVIEW_ICON_RING_GAP 4
/** The HOME menu rounds its icons only slightly. */
#define PREVIEW_ICON_RADIUS 4
#define PREVIEW_NAME_FONT_SIZE 18
#define PREVIEW_NAME_GAP 20
#define DETAIL_FONT_SIZE 15
#define DETAIL_ROW_HEIGHT 38

#define SETTINGS_TITLE_FONT_SIZE 18
#define SETTINGS_TITLE_GAP 14
#define ROW_HEIGHT 72
#define ROW_GAP 6
#define ROW_PADDING 16
#define ROW_TITLE_FONT_SIZE 17
#define ROW_SUBTITLE_FONT_SIZE 14
#define ROW_SUBTITLE_GAP 4
#define ROW_VALUE_FONT_SIZE 17
#define ROW_VALUE_GAP 16
#define ROW_CHEVRON_SIZE 20
#define ROW_ICON_SIZE 32
#define ROW_ICON_GAP 10
#define FOCUS_GAP 3

#define BUTTON_HEIGHT 52
#define BUTTON_PADDING_LEFT 16
#define BUTTON_PADDING_RIGHT 22
#define BUTTON_ICON_SIZE 22
#define BUTTON_GAP 12
#define BUTTON_FONT_SIZE 17
#define BUTTON_GLYPH_SIZE 24
#define BUTTON_GLYPH_FONT_SIZE 13

#define TITLE_ID_LENGTH 24

/**
 * @brief Positions of the parts of the page, derived from the rendered texts.
 */
typedef struct {
    SDL_FRect preview;
    SDL_FRect settings;
    SDL_FRect rows[FORWARDER_ROW_INSTALL];
    SDL_FRect install_button;
} PageLayout;

/**
 * @brief Gets the width of the install button: its icon, label and Y glyph.
 * @param page Page with rendered texts.
 * @return The width, in pixels.
 */
static float get_button_width(const ForwarderPage *page) {
    return BUTTON_PADDING_LEFT + BUTTON_ICON_SIZE + BUTTON_GAP + page->install_label.width + BUTTON_GAP + BUTTON_GLYPH_SIZE + BUTTON_PADDING_RIGHT;
}

/**
 * @brief Computes where the cards, the rows and the button sit.
 * @param page Page with rendered texts.
 * @return The layout.
 */
static PageLayout compute_layout(const ForwarderPage *page) {
    PageLayout layout;
    float height = SECTION_BOTTOM - SECTION_TOP;
    layout.preview = (SDL_FRect){ LAYOUT_SCREEN_MARGIN, SECTION_TOP, PREVIEW_WIDTH, height };

    float settings_x = LAYOUT_SCREEN_MARGIN + PREVIEW_WIDTH + LAYOUT_PANEL_GAP;
    layout.settings = (SDL_FRect){ settings_x, SECTION_TOP, LAYOUT_CONTENT_WIDTH - PREVIEW_WIDTH - LAYOUT_PANEL_GAP, height };

    float y = SECTION_TOP + CARD_PADDING + page->settings_title.height + SETTINGS_TITLE_GAP;
    float row_width = layout.settings.w - CARD_PADDING * 2;
    for (int row = 0; row < FORWARDER_ROW_INSTALL; row++) {
        layout.rows[row] = (SDL_FRect){ settings_x + CARD_PADDING, y, row_width, ROW_HEIGHT };
        y += ROW_HEIGHT + ROW_GAP;
    }

    float button_width = get_button_width(page);
    layout.install_button = (SDL_FRect){
        layout.settings.x + layout.settings.w - CARD_PADDING - button_width,
        layout.settings.y + layout.settings.h - CARD_PADDING - BUTTON_HEIGHT,
        button_width,
        BUTTON_HEIGHT,
    };
    return layout;
}

/**
 * @brief Renders the values that change with the settings: the name, in the preview and its row, and the arguments.
 * @param page Page.
 * @param skin Skin providing the fonts.
 */
static void render_values(ForwarderPage *page, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    text_texture_set(&page->preview_name, renderer, skin_get_font(skin, PREVIEW_NAME_FONT_SIZE, true), page->name, PREVIEW_WIDTH - CARD_PADDING * 2);

    TTF_Font *value_font = skin_get_font(skin, ROW_VALUE_FONT_SIZE, true);
    TTF_Font *empty_font = skin_get_font(skin, ROW_VALUE_FONT_SIZE, false);
    text_texture_set(&page->rows[FORWARDER_ROW_NAME].value, renderer, value_font, page->name, 0);
    const char *icon_name = page->custom_icon != NULL ? page->custom_icon_name : i18n_get(STR_FORWARDER_ICON_ORIGINAL);
    text_texture_set(&page->rows[FORWARDER_ROW_ICON].value, renderer, value_font, icon_name, 0);

    bool has_arguments = page->arguments[0] != '\0';
    const char *arguments = has_arguments ? page->arguments : i18n_get(STR_FORWARDER_ARGUMENTS_NONE);
    text_texture_set(&page->rows[FORWARDER_ROW_ARGUMENTS].value, renderer, has_arguments ? value_font : empty_font, arguments, 0);
}

/**
 * @brief Renders every text of the page.
 * @param page Page.
 * @param skin Skin providing the fonts.
 */
static void render_texts(ForwarderPage *page, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *breadcrumb_font = skin_get_font(skin, BREADCRUMB_FONT_SIZE, false);
    text_texture_set(&page->breadcrumb_root, renderer, breadcrumb_font, i18n_get(STR_TAB_HOMEBREW), 0);
    text_texture_set(&page->breadcrumb_app, renderer, breadcrumb_font, page->app->name, 0);
    text_texture_set(&page->breadcrumb_page, renderer, skin_get_font(skin, BREADCRUMB_FONT_SIZE, true), i18n_get(STR_FORWARDER_PAGE_TITLE), 0);

    text_texture_set(&page->preview_title, renderer, skin_get_font(skin, PREVIEW_TITLE_FONT_SIZE, true), i18n_get(STR_FORWARDER_PREVIEW), 0);

    TTF_Font *detail_font = skin_get_font(skin, DETAIL_FONT_SIZE, false);
    TTF_Font *detail_bold_font = skin_get_font(skin, DETAIL_FONT_SIZE, true);
    char title_id[TITLE_ID_LENGTH];
    snprintf(title_id, sizeof(title_id), "%016llX", (unsigned long long)forwarder_get_title_id(page->app->display_path));
    // The file is shown without "sdmc:/", which every homebrew shares
    const char *file = strncmp(page->app->display_path, "sdmc:/", 6) == 0 ? page->app->display_path + 6 : page->app->display_path;
    int value_width = PREVIEW_WIDTH - CARD_PADDING * 2 - 120;
    text_texture_set(&page->file_label, renderer, detail_font, i18n_get(STR_FORWARDER_FILE), 0);
    text_texture_set(&page->file_value, renderer, detail_bold_font, file, value_width);
    text_texture_set(&page->title_id_label, renderer, detail_font, i18n_get(STR_FORWARDER_TITLE_ID), 0);
    text_texture_set(&page->title_id_value, renderer, detail_bold_font, title_id, 0);

    text_texture_set(&page->settings_title, renderer, skin_get_font(skin, SETTINGS_TITLE_FONT_SIZE, true), i18n_get(STR_FORWARDER_SETTINGS), 0);

    static const StringId TITLES[FORWARDER_ROW_INSTALL] = {
        STR_FORWARDER_NAME, STR_FORWARDER_ICON, STR_FORWARDER_ARGUMENTS, STR_FORWARDER_USER,
    };
    static const StringId SUBTITLES[FORWARDER_ROW_INSTALL] = {
        STR_FORWARDER_NAME_HINT, STR_FORWARDER_ICON_HINT, STR_FORWARDER_ARGUMENTS_HINT, STR_FORWARDER_USER_HINT,
    };
    TTF_Font *title_font = skin_get_font(skin, ROW_TITLE_FONT_SIZE, true);
    TTF_Font *subtitle_font = skin_get_font(skin, ROW_SUBTITLE_FONT_SIZE, false);
    for (int row = 0; row < FORWARDER_ROW_INSTALL; row++) {
        text_texture_set(&page->rows[row].title, renderer, title_font, i18n_get(TITLES[row]), 0);
        text_texture_set(&page->rows[row].subtitle, renderer, subtitle_font, i18n_get(SUBTITLES[row]), 0);
    }

    text_texture_set(&page->install_label, renderer, skin_get_font(skin, BUTTON_FONT_SIZE, true), i18n_get(STR_FORWARDER_INSTALL_BUTTON), 0);
    text_texture_set(&page->install_glyph, renderer, skin_get_font(skin, BUTTON_GLYPH_FONT_SIZE, true), "Y", 0);
    render_values(page, skin);
}

/**
 * @brief Moves the focus to another row, staying put at the ends.
 * @param page Page.
 * @param step 1 to go down, -1 to go up.
 */
static void move_focus(ForwarderPage *page, int step) {
    int row = page->focused_row + step;
    if (row < 0 || row >= FORWARDER_ROW_COUNT) {
        sound_play(SOUND_EFFECT_LIST_LIMIT);
        return;
    }

    page->focused_row = row;
    sound_play(SOUND_EFFECT_LIST_FOCUS);
}

/**
 * @brief Opens the keyboard on a text setting and keeps what the user typed.
 * @param page Page.
 * @param skin Skin providing the fonts.
 * @param guide Description shown in the keyboard.
 * @param text Text to edit.
 * @param length Size of the text buffer.
 * @param is_empty_allowed false to keep the old text when the user confirms an empty one.
 */
static void edit_text(ForwarderPage *page, Skin *skin, StringId guide, char *text, size_t length, bool is_empty_allowed) {
    char typed[FORWARDER_ARGUMENTS_LENGTH];
    if (!platform_show_keyboard(i18n_get(guide), text, typed, length < sizeof(typed) ? length : sizeof(typed))) return;
    if (!is_empty_allowed && typed[0] == '\0') return;

    // The keyboard was limited to the size of the text, the copy stays within it all the same
    size_t typed_length = strnlen(typed, length - 1);
    memcpy(text, typed, typed_length);
    text[typed_length] = '\0';
    render_values(page, skin);
}

/**
 * @brief Uses the focused row, as A does.
 * @param page Page.
 * @param skin Skin providing the fonts.
 * @return What the homebrew tab has to do.
 */
static ForwarderPageRequest activate_focused_row(ForwarderPage *page, Skin *skin) {
    switch (page->focused_row) {
    case FORWARDER_ROW_NAME:
        edit_text(page, skin, STR_FORWARDER_KEYBOARD_NAME, page->name, sizeof(page->name), false);
        return FORWARDER_PAGE_REQUEST_NONE;
    case FORWARDER_ROW_ICON:
        return FORWARDER_PAGE_REQUEST_CHOOSE_ICON;
    case FORWARDER_ROW_ARGUMENTS:
        edit_text(page, skin, STR_FORWARDER_KEYBOARD_ARGUMENTS, page->arguments, sizeof(page->arguments), true);
        return FORWARDER_PAGE_REQUEST_NONE;
    case FORWARDER_ROW_USER:
        page->is_user_selected_at_launch = !page->is_user_selected_at_launch;
        sound_play(page->is_user_selected_at_launch ? SOUND_EFFECT_TOGGLE_ON : SOUND_EFFECT_TOGGLE_OFF);
        return FORWARDER_PAGE_REQUEST_NONE;
    default:
        return FORWARDER_PAGE_REQUEST_INSTALL;
    }
}

/**
 * @brief Decodes the icon of the homebrew at the size of the preview.
 * @param renderer Renderer creating the texture.
 * @param app Homebrew.
 * @return The texture, NULL when the homebrew has no icon.
 */
static SDL_Texture *load_preview_icon(SDL_Renderer *renderer, const HomebrewApp *app) {
    SDL_Surface *surface = homebrew_library_load_icon(app, PREVIEW_ICON_SIZE, PREVIEW_ICON_RADIUS);
    if (surface == NULL) return NULL;

    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture != NULL) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    return texture;
}

/**
 * @brief Drops the chosen icon, so that the homebrew's own one is used again.
 * @param page Page.
 */
static void clear_custom_icon(ForwarderPage *page) {
    free(page->custom_icon);
    page->custom_icon = NULL;
    page->custom_icon_size = 0;
    if (page->custom_icon_texture != NULL) SDL_DestroyTexture(page->custom_icon_texture);
    page->custom_icon_texture = NULL;
}

bool forwarder_page_set_icon(ForwarderPage *page, Skin *skin, const char *path, const char *name) {
    if (path == NULL) {
        clear_custom_icon(page);
        render_values(page, skin);
        return true;
    }

    size_t size = 0;
    uint8_t *icon = icon_picker_make_icon(path, &size);
    if (icon == NULL) return false;

    // The preview shows the same square as the icon, at its own size
    SDL_Surface *preview = icon_picker_load_square(path, PREVIEW_ICON_SIZE);
    SDL_Texture *texture = preview != NULL ? SDL_CreateTextureFromSurface(skin->renderer, preview) : NULL;
    SDL_FreeSurface(preview);

    clear_custom_icon(page);
    page->custom_icon = icon;
    page->custom_icon_size = size;
    page->custom_icon_texture = texture;
    snprintf(page->custom_icon_name, sizeof(page->custom_icon_name), "%s", name);
    render_values(page, skin);
    LOG_INFO("Forwarder icon: %s (%u bytes)", name, (unsigned)size);
    return true;
}

SDL_Texture *forwarder_page_get_icon(const ForwarderPage *page) {
    return page->custom_icon_texture != NULL ? page->custom_icon_texture : page->original_icon;
}

void forwarder_page_open(ForwarderPage *page, Skin *skin, const HomebrewApp *app) {
    forwarder_page_close(page);

    page->is_open = true;
    page->app = app;
    page->original_icon = load_preview_icon(skin->renderer, app);
    snprintf(page->name, sizeof(page->name), "%s", app->name);
    page->arguments[0] = '\0';
    page->is_user_selected_at_launch = false;
    page->focused_row = FORWARDER_ROW_NAME;
    render_texts(page, skin);
    LOG_INFO("Customizing the forwarder of %s", app->display_path);
}

void forwarder_page_close(ForwarderPage *page) {
    TextTexture *texts[] = {
        &page->breadcrumb_root, &page->breadcrumb_app, &page->breadcrumb_page, &page->preview_title, &page->preview_name,
        &page->file_label, &page->file_value, &page->title_id_label, &page->title_id_value, &page->settings_title,
        &page->install_label, &page->install_glyph,
    };
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++) text_texture_destroy(texts[index]);

    for (int row = 0; row < FORWARDER_ROW_INSTALL; row++) {
        text_texture_destroy(&page->rows[row].title);
        text_texture_destroy(&page->rows[row].subtitle);
        text_texture_destroy(&page->rows[row].value);
    }

    if (page->original_icon != NULL) SDL_DestroyTexture(page->original_icon);
    page->original_icon = NULL;
    clear_custom_icon(page);
    page->is_open = false;
}

void forwarder_page_refresh_texts(ForwarderPage *page, Skin *skin) {
    if (page->is_open) render_texts(page, skin);
}

ForwarderPageRequest forwarder_page_handle_actions(ForwarderPage *page, Skin *skin, uint32_t actions) {
    if (actions & (1u << ACTION_BACK)) {
        sound_play(SOUND_EFFECT_BACK);
        return FORWARDER_PAGE_REQUEST_BACK;
    }

    if (actions & (1u << ACTION_QUICK)) return FORWARDER_PAGE_REQUEST_INSTALL;
    if (actions & (1u << ACTION_CONFIRM)) return activate_focused_row(page, skin);

    if (actions & (1u << ACTION_UP)) move_focus(page, -1);
    if (actions & (1u << ACTION_DOWN)) move_focus(page, 1);
    return FORWARDER_PAGE_REQUEST_NONE;
}

ForwarderPageRequest forwarder_page_handle_tap(ForwarderPage *page, Skin *skin, float x, float y) {
    SDL_FPoint point = { x, y };
    PageLayout layout = compute_layout(page);
    if (SDL_PointInFRect(&point, &layout.install_button)) {
        page->focused_row = FORWARDER_ROW_INSTALL;
        return FORWARDER_PAGE_REQUEST_INSTALL;
    }

    for (int row = 0; row < FORWARDER_ROW_INSTALL; row++) {
        if (!SDL_PointInFRect(&point, &layout.rows[row])) continue;

        page->focused_row = row;
        return activate_focused_row(page, skin);
    }

    return FORWARDER_PAGE_REQUEST_NONE;
}

FooterLabels forwarder_page_get_footer_labels(void) {
    return (FooterLabels){ STR_HINT_EDIT, STR_HINT_BACK, FOOTER_NO_LABEL, STR_DIALOG_INSTALL };
}

/**
 * @brief Draws the breadcrumb: Homebrew, the homebrew, then the page.
 * @param page Page.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 */
static void draw_breadcrumb(const ForwarderPage *page, Skin *skin, const Theme *theme) {
    const TextTexture *parts[] = { &page->breadcrumb_root, &page->breadcrumb_app, &page->breadcrumb_page };
    float x = LAYOUT_SCREEN_MARGIN;
    float center_y = PAGE_TOP + page->breadcrumb_root.height / 2.0f;
    for (int index = 0; index < 3; index++) {
        bool is_last = index == 2;
        draw_text(skin->renderer, parts[index], x, center_y - parts[index]->height / 2.0f, is_last ? theme->colors.text_primary : theme->colors.text_secondary);
        x += parts[index]->width + BREADCRUMB_GAP;
        if (is_last) break;

        draw_icon(skin, ICON_CHEVRON_RIGHT, BREADCRUMB_CHEVRON_SIZE, x, center_y - BREADCRUMB_CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
        x += BREADCRUMB_CHEVRON_SIZE + BREADCRUMB_GAP;
    }
}

/**
 * @brief Draws one line of the details: a label on the left, a value on the right, under a separator.
 * @param skin Skin providing the renderer.
 * @param theme Theme providing the colors.
 * @param card Preview card.
 * @param y Top of the line.
 * @param label Rendered label.
 * @param value Rendered value.
 */
static void draw_detail(Skin *skin, const Theme *theme, SDL_FRect card, float y, const TextTexture *label, const TextTexture *value) {
    float left = card.x + CARD_PADDING;
    float right = card.x + card.w - CARD_PADDING;
    draw_rect(skin->renderer, (SDL_FRect){ left, y, right - left, 1 }, theme->colors.line);

    float center_y = y + DETAIL_ROW_HEIGHT / 2.0f;
    draw_text(skin->renderer, label, left, center_y - label->height / 2.0f, theme->colors.text_secondary);
    draw_text(skin->renderer, value, right - value->width, center_y - value->height / 2.0f, theme->colors.text_primary);
}

/**
 * @brief Draws the preview card: the icon as on the HOME menu, its name, then the file and the title id.
 * @param page Page.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_preview(const ForwarderPage *page, Skin *skin, const Theme *theme, SDL_FRect card) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);

    float y = card.y + CARD_PADDING;
    draw_text(skin->renderer, &page->preview_title, card.x + CARD_PADDING, y, theme->colors.text_secondary);
    y += page->preview_title.height + PREVIEW_ICON_GAP;

    // The HOME menu shows square icons with a cyan ring around the selected one
    SDL_FRect icon = { card.x + (card.w - PREVIEW_ICON_SIZE) / 2.0f, y, PREVIEW_ICON_SIZE, PREVIEW_ICON_SIZE };
    SDL_Texture *texture = forwarder_page_get_icon(page);
    if (texture != NULL) SDL_RenderCopyF(skin->renderer, texture, NULL, &icon);
    else draw_rounded_rect(skin, icon, THEME_RADIUS_INNER, theme->colors.surface_raised);
    draw_focus_ring(skin, icon, 4, PREVIEW_ICON_RING_GAP, theme->colors.accent);

    y += PREVIEW_ICON_SIZE + PREVIEW_NAME_GAP;
    draw_text(skin->renderer, &page->preview_name, card.x + (card.w - page->preview_name.width) / 2.0f, y, theme->colors.text_primary);

    float details_y = card.y + card.h - CARD_PADDING - DETAIL_ROW_HEIGHT * 2;
    draw_detail(skin, theme, card, details_y, &page->file_label, &page->file_value);
    draw_detail(skin, theme, card, details_y + DETAIL_ROW_HEIGHT, &page->title_id_label, &page->title_id_value);
}

/**
 * @brief Draws one setting row: its title and subtitle, then its value and a chevron, or a switch.
 * @param page Page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param row Row to draw.
 * @param rect Rectangle of the row.
 */
static void draw_row(const ForwarderPage *page, Skin *skin, const Theme *theme, int row, SDL_FRect rect) {
    const ForwarderRowTexts *texts = &page->rows[row];
    if (row == page->focused_row) {
        draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.surface_raised);
        draw_focus_ring(skin, rect, THEME_RADIUS_INNER, FOCUS_GAP, theme->colors.accent);
    }

    float center_y = rect.y + rect.h / 2.0f;
    float text_y = center_y - (texts->title.height + ROW_SUBTITLE_GAP + texts->subtitle.height) / 2.0f;
    draw_text(skin->renderer, &texts->title, rect.x + ROW_PADDING, text_y, theme->colors.text_primary);
    draw_text(skin->renderer, &texts->subtitle, rect.x + ROW_PADDING, text_y + texts->title.height + ROW_SUBTITLE_GAP, theme->colors.text_secondary);

    float right = rect.x + rect.w - ROW_PADDING;
    if (row == FORWARDER_ROW_USER) {
        controls_draw_switch(skin, theme, right, center_y, page->is_user_selected_at_launch);
        return;
    }

    draw_icon(skin, ICON_CHEVRON_RIGHT, ROW_CHEVRON_SIZE, right - ROW_CHEVRON_SIZE, center_y - ROW_CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
    float value_right = right - ROW_CHEVRON_SIZE - ROW_VALUE_GAP;
    bool is_empty_arguments = row == FORWARDER_ROW_ARGUMENTS && page->arguments[0] == '\0';
    SDL_Color value_color = is_empty_arguments ? theme->colors.text_secondary : theme->colors.text_primary;
    draw_text(skin->renderer, &texts->value, value_right - texts->value.width, center_y - texts->value.height / 2.0f, value_color);

    SDL_Texture *texture = forwarder_page_get_icon(page);
    if (row == FORWARDER_ROW_ICON && texture != NULL) {
        float icon_x = value_right - texts->value.width - ROW_ICON_GAP - ROW_ICON_SIZE;
        SDL_FRect icon = { icon_x, center_y - ROW_ICON_SIZE / 2.0f, ROW_ICON_SIZE, ROW_ICON_SIZE };
        SDL_RenderCopyF(skin->renderer, texture, NULL, &icon);
    }
}

/**
 * @brief Draws the install button: an accent pill with an icon, a label and the Y glyph.
 * @param page Page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param rect Rectangle of the button.
 */
static void draw_install_button(const ForwarderPage *page, Skin *skin, const Theme *theme, SDL_FRect rect) {
    draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.accent);
    if (page->focused_row == FORWARDER_ROW_INSTALL) draw_focus_ring(skin, rect, THEME_RADIUS_INNER, FOCUS_GAP, theme->colors.accent);

    float center_y = rect.y + rect.h / 2.0f;
    float x = rect.x + BUTTON_PADDING_LEFT;
    draw_icon(skin, ICON_ADD_TO_HOME, BUTTON_ICON_SIZE, x, center_y - BUTTON_ICON_SIZE / 2.0f, theme->colors.on_accent);
    x += BUTTON_ICON_SIZE + BUTTON_GAP;
    draw_text(skin->renderer, &page->install_label, x, center_y - page->install_label.height / 2.0f, theme->colors.on_accent);
    x += page->install_label.width + BUTTON_GAP;

    SDL_FRect glyph = { x, center_y - BUTTON_GLYPH_SIZE / 2.0f, BUTTON_GLYPH_SIZE, BUTTON_GLYPH_SIZE };
    draw_rounded_rect(skin, glyph, BUTTON_GLYPH_SIZE / 2, theme->colors.on_accent);
    const TextTexture *letter = &page->install_glyph;
    draw_text(skin->renderer, letter, glyph.x + (glyph.w - letter->width) / 2.0f, center_y - letter->height / 2.0f, theme->colors.accent);
}

void forwarder_page_draw(const ForwarderPage *page, Skin *skin, const Theme *theme) {
    PageLayout layout = compute_layout(page);
    draw_breadcrumb(page, skin, theme);
    draw_preview(page, skin, theme, layout.preview);

    draw_rounded_rect(skin, layout.settings, THEME_RADIUS_PANEL, theme->colors.surface);
    draw_text(skin->renderer, &page->settings_title, layout.settings.x + CARD_PADDING, layout.settings.y + CARD_PADDING, theme->colors.text_primary);
    for (int row = 0; row < FORWARDER_ROW_INSTALL; row++) draw_row(page, skin, theme, row, layout.rows[row]);
    draw_install_button(page, skin, theme, layout.install_button);
}
