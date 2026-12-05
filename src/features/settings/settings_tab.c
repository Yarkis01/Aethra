#include "features/settings/settings_tab.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared/i18n/i18n.h"
#include "ui/components/controls.h"
#include "ui/draw.h"
#include "ui/layout.h"

#define SECTION_HEIGHT 460
#define ABOUT_WIDTH 352
#define LEFT_WIDTH (LAYOUT_CONTENT_WIDTH - ABOUT_WIDTH - LAYOUT_PANEL_GAP)

#define PANEL_PADDING_X 24
#define PANEL_PADDING_TOP 20
#define PANEL_PADDING_BOTTOM 10
#define PANEL_TITLE_FONT_SIZE 19
#define PANEL_TITLE_HEIGHT 24
#define PANEL_TITLE_GAP 8

#define ROW_HEIGHT 52
#define ROW_FONT_SIZE 17
#define ROW_VALUE_FONT_SIZE 15
#define STEPPER_FONT_SIZE 17
/** The focused row background reaches a little past the text, like on the canvas. */
#define ROW_HIGHLIGHT_OVERFLOW 12
#define ROW_FOCUS_GAP 2

#define INTERFACE_ROW_COUNT 4
#define GENERAL_ROW_COUNT 2

#define ABOUT_PADDING_Y 22
#define ABOUT_LOGO_GAP 20
#define ABOUT_LOGO_TILE_SIZE 64
#define ABOUT_LOGO_SIZE 40
#define ABOUT_NAME_FONT_SIZE 26
#define ABOUT_AUTHOR_FONT_SIZE 15
#define ABOUT_NAME_GAP 16
#define ABOUT_LINES_GAP 20
#define ABOUT_LINE_FONT_SIZE 16
#define ABOUT_LINE_PADDING 9
#define RESET_HEIGHT 52
#define RESET_ICON_SIZE 20
#define RESET_ICON_GAP 10
#define RESET_FOCUS_GAP 3

#define DIALOG_WIDTH 520
#define TEXT_LENGTH 64

#define LICENSE "GPL-3.0"

// Delays offered for the automatic screen off, in seconds; 0 keeps the screen on
static const int SCREEN_OFF_DELAYS[] = { 0, 60, 120, 300, 600, 900, 1800 };
#define SCREEN_OFF_DELAY_COUNT ((int)(sizeof(SCREEN_OFF_DELAYS) / sizeof(SCREEN_OFF_DELAYS[0])))

static const StringId ROW_LABELS[SETTINGS_LABELED_ROW_COUNT] = {
    [SETTINGS_ROW_THEME] = STR_SETTINGS_THEME,
    [SETTINGS_ROW_LANGUAGE] = STR_SETTINGS_LANGUAGE,
    [SETTINGS_ROW_ANIMATIONS] = STR_SETTINGS_ANIMATIONS,
    [SETTINGS_ROW_SOUND_EFFECTS] = STR_SETTINGS_SOUND_EFFECTS,
    [SETTINGS_ROW_STARTUP_TAB] = STR_SETTINGS_STARTUP_TAB,
    [SETTINGS_ROW_SCREEN_OFF] = STR_SETTINGS_SCREEN_OFF,
};

static const StringId THEME_LABELS[THEME_MODE_COUNT] = {
    [THEME_MODE_DARK] = STR_THEME_DARK,
    [THEME_MODE_OLED] = STR_THEME_OLED,
    [THEME_MODE_LIGHT] = STR_THEME_LIGHT,
};

static const StringId LANGUAGE_LABELS[SETTINGS_LANGUAGE_COUNT] = {
    [SETTINGS_LANGUAGE_SYSTEM] = STR_LANGUAGE_SYSTEM,
    [SETTINGS_LANGUAGE_ENGLISH] = STR_LANGUAGE_ENGLISH,
    [SETTINGS_LANGUAGE_FRENCH] = STR_LANGUAGE_FRENCH,
};

static const StringId TAB_LABELS[APP_TAB_COUNT] = {
    [APP_TAB_SETTINGS] = STR_TAB_SETTINGS,
    [APP_TAB_SYSTEM] = STR_TAB_SYSTEM,
    [APP_TAB_HOMEBREW] = STR_TAB_HOMEBREW,
};

// Fixed dark tile behind the logo, the same in every theme like an app icon
static const SDL_Color LOGO_TILE_COLOR = { 0x16, 0x1A, 0x21, 0xFF };

/**
 * @brief Gets the rectangle of the "Interface" panel.
 * @return The rectangle.
 */
static SDL_FRect get_interface_panel(void) {
    float height = PANEL_PADDING_TOP + PANEL_TITLE_HEIGHT + PANEL_TITLE_GAP + ROW_HEIGHT * INTERFACE_ROW_COUNT + PANEL_PADDING_BOTTOM;
    return (SDL_FRect){ LAYOUT_SCREEN_MARGIN, LAYOUT_CONTENT_TOP, LEFT_WIDTH, height };
}

/**
 * @brief Gets the rectangle of the "General" panel, which fills the rest of the left column.
 * @return The rectangle.
 */
static SDL_FRect get_general_panel(void) {
    SDL_FRect interface = get_interface_panel();
    float top = interface.y + interface.h + LAYOUT_PANEL_GAP;
    return (SDL_FRect){ interface.x, top, LEFT_WIDTH, LAYOUT_CONTENT_TOP + SECTION_HEIGHT - top };
}

/**
 * @brief Gets the rectangle of the "About" panel.
 * @return The rectangle.
 */
static SDL_FRect get_about_panel(void) {
    return (SDL_FRect){ LAYOUT_SCREEN_MARGIN + LEFT_WIDTH + LAYOUT_PANEL_GAP, LAYOUT_CONTENT_TOP, ABOUT_WIDTH, SECTION_HEIGHT };
}

/**
 * @brief Gets the rectangle of a labeled row, inside its panel padding.
 * @param row Row to place.
 * @return The rectangle.
 */
static SDL_FRect get_row_rect(SettingsRow row) {
    bool is_interface = row < INTERFACE_ROW_COUNT;
    SDL_FRect panel = is_interface ? get_interface_panel() : get_general_panel();
    int index = is_interface ? (int)row : (int)row - INTERFACE_ROW_COUNT;
    float top = panel.y + PANEL_PADDING_TOP + PANEL_TITLE_HEIGHT + PANEL_TITLE_GAP + index * ROW_HEIGHT;
    return (SDL_FRect){ panel.x + PANEL_PADDING_X, top, panel.w - PANEL_PADDING_X * 2, ROW_HEIGHT };
}

/**
 * @brief Gets the rectangle of the control on the right of a row (theme selector or language combobox).
 * @param row Row of the control.
 * @return The rectangle.
 */
static SDL_FRect get_field_rect(SettingsRow row) {
    SDL_FRect rect = get_row_rect(row);
    return (SDL_FRect){
        rect.x + rect.w - CONTROLS_FIELD_WIDTH,
        rect.y + (ROW_HEIGHT - CONTROLS_FIELD_HEIGHT) / 2.0f,
        CONTROLS_FIELD_WIDTH,
        CONTROLS_FIELD_HEIGHT,
    };
}

/**
 * @brief Gets the rectangle of the reset button, at the bottom of the "About" panel.
 * @return The rectangle.
 */
static SDL_FRect get_reset_rect(void) {
    SDL_FRect panel = get_about_panel();
    return (SDL_FRect){
        panel.x + PANEL_PADDING_X,
        panel.y + panel.h - ABOUT_PADDING_Y - RESET_HEIGHT,
        panel.w - PANEL_PADDING_X * 2,
        RESET_HEIGHT,
    };
}

/**
 * @brief Finds the offered delay closest to a delay, so that a value typed in the file still steps correctly.
 * @param delay Delay in seconds.
 * @return Index in SCREEN_OFF_DELAYS.
 */
static int find_screen_off_index(int delay) {
    int best = 0;
    for (int index = 1; index < SCREEN_OFF_DELAY_COUNT; index++) {
        if (abs(SCREEN_OFF_DELAYS[index] - delay) < abs(SCREEN_OFF_DELAYS[best] - delay)) best = index;
    }

    return best;
}

/**
 * @brief Writes the build date of Aethra as day/month/year, from the compiler date ("Dec  5 2026").
 * @param buffer Buffer receiving the date.
 * @param length Size of the buffer.
 */
static void format_build_date(char *buffer, size_t length) {
    static const char *const MONTHS = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char month_name[4] = { 0 };
    int day = 0;
    int year = 0;
    sscanf(__DATE__, "%3s %d %d", month_name, &day, &year);

    const char *found = strstr(MONTHS, month_name);
    int month = found != NULL ? (int)(found - MONTHS) / 3 + 1 : 0;
    snprintf(buffer, length, "%02d/%02d/%04d", day, month, year);
}

/**
 * @brief Renders the values that change with the settings.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void render_values(SettingsTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    const Settings *settings = context->settings;
    char buffer[TEXT_LENGTH];

    text_texture_set(&tab->language_value, skin->renderer, skin_get_font(skin, ROW_VALUE_FONT_SIZE, true), i18n_get(LANGUAGE_LABELS[settings->language]), 0);

    TTF_Font *stepper_font = skin_get_font(skin, STEPPER_FONT_SIZE, true);
    text_texture_set(&tab->startup_tab_value, skin->renderer, stepper_font, i18n_get(TAB_LABELS[settings->startup_tab]), 0);

    if (settings->screen_off_delay <= 0) snprintf(buffer, sizeof(buffer), "%s", i18n_get(STR_SCREEN_OFF_NEVER));
    else snprintf(buffer, sizeof(buffer), i18n_get(STR_SCREEN_OFF_AFTER_FORMAT), settings->screen_off_delay / 60);
    text_texture_set(&tab->screen_off_value, skin->renderer, stepper_font, buffer, 0);
}

/**
 * @brief Renders the texts of the "About" panel.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_about(SettingsTab *tab, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    text_texture_set(&tab->about_title, renderer, skin_get_font(skin, PANEL_TITLE_FONT_SIZE, true), i18n_get(STR_SETTINGS_ABOUT), 0);
    text_texture_set(&tab->about_name, renderer, skin_get_font(skin, ABOUT_NAME_FONT_SIZE, true), "Aethra", 0);
    text_texture_set(&tab->about_author, renderer, skin_get_font(skin, ABOUT_AUTHOR_FONT_SIZE, false), i18n_get(STR_ABOUT_AUTHOR), 0);

    char build_date[TEXT_LENGTH];
    format_build_date(build_date, sizeof(build_date));

    SDL_version version;
    SDL_GetVersion(&version);
    char sdl_version[TEXT_LENGTH];
    snprintf(sdl_version, sizeof(sdl_version), "%d.%d.%d", version.major, version.minor, version.patch);

    // The library name needs no translation
    const char *labels[SETTINGS_ABOUT_LINE_COUNT] = {
        i18n_get(STR_ABOUT_VERSION),
        i18n_get(STR_ABOUT_BUILD_DATE),
        "SDL",
        i18n_get(STR_ABOUT_LICENSE),
    };
    const char *values[SETTINGS_ABOUT_LINE_COUNT] = { AETHRA_VERSION, build_date, sdl_version, LICENSE };
    TTF_Font *label_font = skin_get_font(skin, ABOUT_LINE_FONT_SIZE, false);
    TTF_Font *value_font = skin_get_font(skin, ABOUT_LINE_FONT_SIZE, true);
    for (int index = 0; index < SETTINGS_ABOUT_LINE_COUNT; index++) {
        text_texture_set(&tab->about_labels[index], renderer, label_font, labels[index], 0);
        text_texture_set(&tab->about_values[index], renderer, value_font, values[index], 0);
    }

    text_texture_set(&tab->reset_label, renderer, skin_get_font(skin, ABOUT_LINE_FONT_SIZE, true), i18n_get(STR_SETTINGS_RESET), 0);
}

/**
 * @brief Changes the value of a row with left and right, or cycles it with A.
 * @param context Shared resources and settings.
 * @param row Row to change.
 * @param step 1 for the next value, -1 for the previous one.
 * @param is_looping true to wrap around at the ends, like A does.
 */
static void step_value(TabContext *context, SettingsRow row, int step, bool is_looping) {
    Settings *settings = context->settings;
    int count = 0;
    int current = 0;

    switch (row) {
    case SETTINGS_ROW_THEME:
        count = THEME_MODE_COUNT;
        current = settings->theme;
        break;
    case SETTINGS_ROW_STARTUP_TAB:
        count = APP_TAB_COUNT;
        current = settings->startup_tab;
        break;
    case SETTINGS_ROW_SCREEN_OFF:
        count = SCREEN_OFF_DELAY_COUNT;
        current = find_screen_off_index(settings->screen_off_delay);
        break;
    default:
        return;
    }

    int next = current + step;
    if (is_looping) next = (next + count) % count;
    if (next < 0 || next >= count) return;

    if (row == SETTINGS_ROW_THEME) settings->theme = (ThemeMode)next;
    else if (row == SETTINGS_ROW_STARTUP_TAB) settings->startup_tab = (AppTab)next;
    else settings->screen_off_delay = SCREEN_OFF_DELAYS[next];
}

/**
 * @brief Opens the list of languages, the current one checked and focused.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_language_dialog(SettingsTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_SETTINGS_LANGUAGE,
        .message = DIALOG_NO_TEXT,
        .item_count = SETTINGS_LANGUAGE_COUNT,
        .confirm_label = STR_DIALOG_CONFIRM,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };
    for (int index = 0; index < SETTINGS_LANGUAGE_COUNT; index++) {
        content.items[index] = (DialogItem){
            DIALOG_NO_ICON,
            LANGUAGE_LABELS[index],
            DIALOG_NO_TEXT,
            true,
            index == (int)context->settings->language,
        };
    }

    tab->dialog_kind = SETTINGS_DIALOG_LANGUAGE;
    dialog_open(&tab->dialog, context->skin, &content, context->settings->language);
}

/**
 * @brief Asks for a confirmation before putting every setting back to its default value.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_reset_dialog(SettingsTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_RESET_TITLE,
        .message = STR_RESET_MESSAGE,
        .item_count = 0,
        .confirm_label = STR_RESET_CONFIRM,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };

    tab->dialog_kind = SETTINGS_DIALOG_RESET;
    dialog_open(&tab->dialog, context->skin, &content, 0);
}

/**
 * @brief Applies the answer of the dialog and closes it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did.
 */
static void handle_dialog_result(SettingsTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    if (result == DIALOG_RESULT_CONFIRMED) {
        if (tab->dialog_kind == SETTINGS_DIALOG_LANGUAGE) {
            context->settings->language = (SettingsLanguage)dialog_get_focused(&tab->dialog);
        } else {
            settings_reset_keeping_favorites(context->settings);
            tab->focused_row = SETTINGS_ROW_THEME;
        }
    }

    dialog_close(&tab->dialog);
}

/**
 * @brief Does what A does on a row.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param row Row to activate.
 */
static void activate_row(SettingsTab *tab, TabContext *context, SettingsRow row) {
    Settings *settings = context->settings;

    switch (row) {
    case SETTINGS_ROW_LANGUAGE:
        open_language_dialog(tab, context);
        break;
    case SETTINGS_ROW_ANIMATIONS:
        settings->is_animations_enabled = !settings->is_animations_enabled;
        break;
    case SETTINGS_ROW_SOUND_EFFECTS:
        settings->is_sound_effects_enabled = !settings->is_sound_effects_enabled;
        break;
    case SETTINGS_ROW_RESET:
        open_reset_dialog(tab, context);
        break;
    default:
        step_value(context, row, 1, true);
        break;
    }
}

/**
 * @brief Draws the title of a panel and its background.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param panel Rectangle of the panel.
 * @param title Rendered title.
 */
static void draw_panel(Skin *skin, const Theme *theme, SDL_FRect panel, const TextTexture *title) {
    draw_rounded_rect(skin, panel, THEME_RADIUS_PANEL, theme->colors.surface);
    float title_y = panel.y + PANEL_PADDING_TOP + (PANEL_TITLE_HEIGHT - title->height) / 2.0f;
    draw_text(skin->renderer, title, panel.x + PANEL_PADDING_X, title_y, theme->colors.text_primary);
}

/**
 * @brief Draws the control of a row, on its right.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param row Row to draw.
 * @param rect Rectangle of the row.
 */
static void draw_row_control(const SettingsTab *tab, TabContext *context, SettingsRow row, SDL_FRect rect) {
    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    const Settings *settings = context->settings;
    float right = rect.x + rect.w;
    float center_y = rect.y + rect.h / 2.0f;

    switch (row) {
    case SETTINGS_ROW_THEME:
        controls_draw_segmented(skin, theme, get_field_rect(row), tab->theme_regular, tab->theme_bold, THEME_MODE_COUNT, settings->theme);
        break;
    case SETTINGS_ROW_LANGUAGE:
        controls_draw_combobox(skin, theme, get_field_rect(row), &tab->language_value);
        break;
    case SETTINGS_ROW_ANIMATIONS:
        controls_draw_switch(skin, theme, right, center_y, settings->is_animations_enabled);
        break;
    case SETTINGS_ROW_SOUND_EFFECTS:
        controls_draw_switch(skin, theme, right, center_y, settings->is_sound_effects_enabled);
        break;
    case SETTINGS_ROW_STARTUP_TAB:
        controls_draw_stepper(skin, theme, right, center_y, &tab->startup_tab_value);
        break;
    case SETTINGS_ROW_SCREEN_OFF:
        controls_draw_stepper(skin, theme, right, center_y, &tab->screen_off_value);
        break;
    default:
        break;
    }
}

/**
 * @brief Draws a labeled row: its highlight when focused, the separator above it, its label and its control.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param row Row to draw.
 */
static void draw_row(const SettingsTab *tab, TabContext *context, SettingsRow row) {
    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    SDL_FRect rect = get_row_rect(row);
    bool is_focused = row == tab->focused_row;
    bool is_first_of_panel = row == 0 || row == INTERFACE_ROW_COUNT;

    if (is_focused) {
        SDL_FRect highlight = { rect.x - ROW_HIGHLIGHT_OVERFLOW, rect.y, rect.w + ROW_HIGHLIGHT_OVERFLOW * 2, rect.h };
        draw_rounded_rect(skin, highlight, THEME_RADIUS_INNER, theme->colors.surface_raised);
        draw_focus_ring(skin, highlight, THEME_RADIUS_INNER, ROW_FOCUS_GAP, theme->colors.accent);
    } else if (!is_first_of_panel && row - 1 != tab->focused_row) {
        // The separator disappears next to the highlight, which already sets the row apart
        draw_rect(skin->renderer, (SDL_FRect){ rect.x, rect.y, rect.w, 1 }, theme->colors.line);
    }

    const TextTexture *label = is_focused ? &tab->row_bold_labels[row] : &tab->row_labels[row];
    draw_text(skin->renderer, label, rect.x, rect.y + (rect.h - label->height) / 2.0f, theme->colors.text_primary);
    draw_row_control(tab, context, row, rect);
}

/**
 * @brief Draws the "About" panel and its reset button.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void draw_about(const SettingsTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    SDL_FRect panel = get_about_panel();
    draw_rounded_rect(skin, panel, THEME_RADIUS_PANEL, theme->colors.surface);

    float x = panel.x + PANEL_PADDING_X;
    float y = panel.y + ABOUT_PADDING_Y;
    draw_text(skin->renderer, &tab->about_title, x, y, theme->colors.text_primary);
    y += PANEL_TITLE_HEIGHT + ABOUT_LOGO_GAP;

    SDL_FRect tile = { x, y, ABOUT_LOGO_TILE_SIZE, ABOUT_LOGO_TILE_SIZE };
    draw_rounded_rect(skin, tile, THEME_RADIUS_ICON, LOGO_TILE_COLOR);
    float logo_offset = (ABOUT_LOGO_TILE_SIZE - ABOUT_LOGO_SIZE) / 2.0f;
    draw_icon(skin, ICON_LOGO, ABOUT_LOGO_SIZE, tile.x + logo_offset, tile.y + logo_offset, theme->colors.text_primary);

    float name_x = tile.x + ABOUT_LOGO_TILE_SIZE + ABOUT_NAME_GAP;
    float block_height = tab->about_name.height + tab->about_author.height;
    float name_y = tile.y + (ABOUT_LOGO_TILE_SIZE - block_height) / 2.0f;
    draw_text(skin->renderer, &tab->about_name, name_x, name_y, theme->colors.text_primary);
    draw_text(skin->renderer, &tab->about_author, name_x, name_y + tab->about_name.height, theme->colors.text_secondary);

    float line_y = tile.y + ABOUT_LOGO_TILE_SIZE + ABOUT_LINES_GAP;
    float right = panel.x + panel.w - PANEL_PADDING_X;
    for (int index = 0; index < SETTINGS_ABOUT_LINE_COUNT; index++) {
        const TextTexture *label = &tab->about_labels[index];
        const TextTexture *value = &tab->about_values[index];
        float line_height = label->height + ABOUT_LINE_PADDING * 2;
        draw_rect(skin->renderer, (SDL_FRect){ x, line_y, right - x, 1 }, theme->colors.line);
        draw_text(skin->renderer, label, x, line_y + ABOUT_LINE_PADDING, theme->colors.text_secondary);
        draw_text(skin->renderer, value, right - value->width, line_y + ABOUT_LINE_PADDING, theme->colors.text_primary);
        line_y += line_height;
    }

    SDL_FRect reset = get_reset_rect();
    if (tab->focused_row == SETTINGS_ROW_RESET) {
        draw_rounded_rect(skin, reset, THEME_RADIUS_INNER, theme->colors.surface_raised);
        draw_focus_ring(skin, reset, THEME_RADIUS_INNER, RESET_FOCUS_GAP, theme->colors.accent);
    } else {
        const NineSlice *border = skin_get_outline(skin, THEME_RADIUS_INNER, 1);
        if (border != NULL) nine_slice_draw(border, skin->renderer, reset, theme->colors.line);
    }

    float content_width = RESET_ICON_SIZE + RESET_ICON_GAP + tab->reset_label.width;
    float content_x = reset.x + (reset.w - content_width) / 2.0f;
    float center_y = reset.y + reset.h / 2.0f;
    draw_icon(skin, ICON_RESET, RESET_ICON_SIZE, content_x, center_y - RESET_ICON_SIZE / 2.0f, theme->colors.danger);
    draw_text(skin->renderer, &tab->reset_label, content_x + RESET_ICON_SIZE + RESET_ICON_GAP, center_y - tab->reset_label.height / 2.0f, theme->colors.danger);
}

void settings_tab_init(SettingsTab *tab, TabContext *context) {
    *tab = (SettingsTab){ 0 };
    tab->focused_row = SETTINGS_ROW_THEME;
    settings_tab_refresh_texts(tab, context);
}

void settings_tab_destroy(SettingsTab *tab) {
    dialog_close(&tab->dialog);
    text_texture_destroy(&tab->interface_title);
    text_texture_destroy(&tab->general_title);
    for (int index = 0; index < SETTINGS_LABELED_ROW_COUNT; index++) {
        text_texture_destroy(&tab->row_labels[index]);
        text_texture_destroy(&tab->row_bold_labels[index]);
    }

    for (int index = 0; index < THEME_MODE_COUNT; index++) {
        text_texture_destroy(&tab->theme_regular[index]);
        text_texture_destroy(&tab->theme_bold[index]);
    }

    text_texture_destroy(&tab->language_value);
    text_texture_destroy(&tab->startup_tab_value);
    text_texture_destroy(&tab->screen_off_value);
    text_texture_destroy(&tab->about_title);
    text_texture_destroy(&tab->about_name);
    text_texture_destroy(&tab->about_author);
    for (int index = 0; index < SETTINGS_ABOUT_LINE_COUNT; index++) {
        text_texture_destroy(&tab->about_labels[index]);
        text_texture_destroy(&tab->about_values[index]);
    }

    text_texture_destroy(&tab->reset_label);
}

void settings_tab_refresh_texts(SettingsTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *title_font = skin_get_font(skin, PANEL_TITLE_FONT_SIZE, true);
    text_texture_set(&tab->interface_title, renderer, title_font, i18n_get(STR_SETTINGS_INTERFACE), 0);
    text_texture_set(&tab->general_title, renderer, title_font, i18n_get(STR_SETTINGS_GENERAL), 0);

    TTF_Font *row_font = skin_get_font(skin, ROW_FONT_SIZE, false);
    TTF_Font *row_bold_font = skin_get_font(skin, ROW_FONT_SIZE, true);
    for (int index = 0; index < SETTINGS_LABELED_ROW_COUNT; index++) {
        text_texture_set(&tab->row_labels[index], renderer, row_font, i18n_get(ROW_LABELS[index]), 0);
        text_texture_set(&tab->row_bold_labels[index], renderer, row_bold_font, i18n_get(ROW_LABELS[index]), 0);
    }

    TTF_Font *segment_font = skin_get_font(skin, ROW_VALUE_FONT_SIZE, false);
    TTF_Font *segment_bold_font = skin_get_font(skin, ROW_VALUE_FONT_SIZE, true);
    for (int index = 0; index < THEME_MODE_COUNT; index++) {
        text_texture_set(&tab->theme_regular[index], renderer, segment_font, i18n_get(THEME_LABELS[index]), 0);
        text_texture_set(&tab->theme_bold[index], renderer, segment_bold_font, i18n_get(THEME_LABELS[index]), 0);
    }

    render_values(tab, context);
    render_about(tab, skin);
    dialog_refresh_texts(&tab->dialog, skin);
}

TabRequest settings_tab_handle_actions(SettingsTab *tab, TabContext *context, uint32_t actions) {
    if (tab->dialog.is_open) {
        handle_dialog_result(tab, context, dialog_handle_actions(&tab->dialog, actions));
        render_values(tab, context);
        return TAB_REQUEST_NONE;
    }

    if ((actions & (1u << ACTION_UP)) && tab->focused_row > 0) tab->focused_row--;
    if ((actions & (1u << ACTION_DOWN)) && tab->focused_row < SETTINGS_ROW_COUNT - 1) tab->focused_row++;
    if (actions & (1u << ACTION_LEFT)) step_value(context, tab->focused_row, -1, false);
    if (actions & (1u << ACTION_RIGHT)) step_value(context, tab->focused_row, 1, false);
    if (actions & (1u << ACTION_CONFIRM)) activate_row(tab, context, tab->focused_row);

    render_values(tab, context);
    return TAB_REQUEST_NONE;
}

TabRequest settings_tab_handle_tap(SettingsTab *tab, TabContext *context, float x, float y) {
    if (tab->dialog.is_open) {
        handle_dialog_result(tab, context, dialog_handle_tap(&tab->dialog, x, y));
        render_values(tab, context);
        return TAB_REQUEST_NONE;
    }

    SDL_FPoint point = { x, y };
    SDL_FRect reset = get_reset_rect();
    if (SDL_PointInFRect(&point, &reset)) {
        tab->focused_row = SETTINGS_ROW_RESET;
        activate_row(tab, context, SETTINGS_ROW_RESET);
        return TAB_REQUEST_NONE;
    }

    for (int row = 0; row < SETTINGS_LABELED_ROW_COUNT; row++) {
        SDL_FRect rect = get_row_rect((SettingsRow)row);
        if (!SDL_PointInFRect(&point, &rect)) continue;

        tab->focused_row = (SettingsRow)row;
        // A theme segment is chosen directly, the other rows behave like A
        int segment = row == SETTINGS_ROW_THEME ? controls_hit_segmented(get_field_rect(SETTINGS_ROW_THEME), THEME_MODE_COUNT, x) : -1;
        if (segment >= 0) context->settings->theme = (ThemeMode)segment;
        else activate_row(tab, context, (SettingsRow)row);

        render_values(tab, context);
        break;
    }

    return TAB_REQUEST_NONE;
}

bool settings_tab_is_modal(const SettingsTab *tab) {
    return tab->dialog.is_open;
}

FooterLabels settings_tab_get_footer_labels(const SettingsTab *tab) {
    (void)tab;
    return (FooterLabels){ STR_HINT_CHANGE, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

void settings_tab_draw(const SettingsTab *tab, TabContext *context) {
    draw_panel(context->skin, context->theme, get_interface_panel(), &tab->interface_title);
    draw_panel(context->skin, context->theme, get_general_panel(), &tab->general_title);
    for (int row = 0; row < SETTINGS_LABELED_ROW_COUNT; row++) {
        draw_row(tab, context, (SettingsRow)row);
    }

    draw_about(tab, context);
}

void settings_tab_draw_dialog(const SettingsTab *tab, TabContext *context) {
    dialog_draw(&tab->dialog, context->skin, context->theme);
}
