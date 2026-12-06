#include "features/transfers/transfers_tab.h"

#include <stdio.h>

#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

#define SECTION_HEIGHT 448
#define CARD_COUNT 3
#define CARD_WIDTH ((LAYOUT_CONTENT_WIDTH - LAYOUT_PANEL_GAP * (CARD_COUNT - 1)) / CARD_COUNT)
/** Column of the UMS card: MTP and FTP will take the two on its left. */
#define UMS_CARD_COLUMN 2
#define CARD_PADDING 24
#define CARD_GAP 16
#define TEXT_WIDTH (CARD_WIDTH - CARD_PADDING * 2)
#define FOCUS_GAP 4

#define ICON_TILE_SIZE 52
#define ICON_SIZE 28
#define TITLE_FONT_SIZE 24
#define SUBTITLE_FONT_SIZE 15
#define SUBTITLE_GAP 4
#define DESCRIPTION_FONT_SIZE 16

// Pill telling that Aethra closes, shaped like the mode badge of the header
#define PILL_HEIGHT 28
#define PILL_PADDING 12
#define PILL_ICON_SIZE 16
#define PILL_ICON_GAP 8
#define PILL_FONT_SIZE 14

#define MISSING_PADDING_X 14
#define MISSING_PADDING_Y 12
#define MISSING_FONT_SIZE 15
#define MISSING_ICON_SIZE 18
#define MISSING_ICON_GAP 8
#define MISSING_LINE_GAP 6

#define LINE_FONT_SIZE 15
#define LINE_PADDING 8

#define DIALOG_WIDTH 520
#define UNKNOWN_TEXT "—"
#define SD_CARD_NAME "microSD"

/**
 * @brief Lines of the UMS card.
 */
typedef enum {
    UMS_LINE_DRIVE,
    UMS_LINE_HEKATE
} UmsLine;

/**
 * @brief Gets the rectangle of the UMS card, on the right.
 * @return The rectangle.
 */
static SDL_FRect get_ums_card(void) {
    float x = LAYOUT_SCREEN_MARGIN + (CARD_WIDTH + LAYOUT_PANEL_GAP) * UMS_CARD_COLUMN;
    return (SDL_FRect){ x, LAYOUT_CONTENT_TOP, CARD_WIDTH, SECTION_HEIGHT };
}

/**
 * @brief Renders a label and its value.
 * @param line Line to render.
 * @param skin Skin providing the fonts.
 * @param label Label.
 * @param value Value, a dash when empty.
 */
static void set_line(TransfersLine *line, Skin *skin, const char *label, const char *value) {
    text_texture_set(&line->label, skin->renderer, skin_get_font(skin, LINE_FONT_SIZE, false), label, 0);
    text_texture_set(&line->value, skin->renderer, skin_get_font(skin, LINE_FONT_SIZE, true), value[0] != '\0' ? value : UNKNOWN_TEXT, 0);
}

/**
 * @brief Opens the confirmation of the restart into UMS.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_ums_dialog(TransfersTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_UMS_CONFIRM_TITLE,
        .message = STR_UMS_CONFIRM_MESSAGE,
        .confirm_label = STR_HINT_RESTART,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };
    snprintf(content.warning, sizeof(content.warning), "%s", i18n_get(STR_UMS_CONFIRM_WARNING));
    dialog_open(&tab->ums_dialog, context->skin, &content, 0);
}

/**
 * @brief Restarts into UMS once confirmed. On success the system closes Aethra, so the application quits.
 * @param tab Tab.
 * @param result What the user did with the confirmation.
 * @return What the application must do next.
 */
static TabRequest handle_ums_result(TransfersTab *tab, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    dialog_close(&tab->ums_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return TAB_REQUEST_NONE;

    LOG_INFO("Transfers: restart to Hekate UMS");
    if (platform_reboot_to_ums()) return TAB_REQUEST_QUIT;

    LOG_ERROR("Transfers: restart to Hekate UMS failed");
    sound_play(SOUND_EFFECT_ERROR);
    return TAB_REQUEST_NONE;
}

/**
 * @brief Draws the pill telling that Aethra closes.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge.
 * @param y Top edge.
 */
static void draw_closes_pill(const TransfersTab *tab, Skin *skin, const Theme *theme, float x, float y) {
    float width = PILL_PADDING * 2 + PILL_ICON_SIZE + PILL_ICON_GAP + tab->ums_closes.width;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, width, PILL_HEIGHT }, PILL_HEIGHT / 2, theme->colors.surface_raised);

    float icon_x = x + PILL_PADDING;
    draw_icon(skin, ICON_EXIT, PILL_ICON_SIZE, icon_x, y + (PILL_HEIGHT - PILL_ICON_SIZE) / 2.0f, theme->colors.text_secondary);
    float text_x = icon_x + PILL_ICON_SIZE + PILL_ICON_GAP;
    draw_text(skin->renderer, &tab->ums_closes, text_x, y + (PILL_HEIGHT - tab->ums_closes.height) / 2.0f, theme->colors.text_secondary);
}

/**
 * @brief Draws the box telling that Hekate is missing.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge.
 * @param y Top edge.
 */
static void draw_missing_box(const TransfersTab *tab, Skin *skin, const Theme *theme, float x, float y) {
    float title_height = tab->missing_title.height > MISSING_ICON_SIZE ? tab->missing_title.height : MISSING_ICON_SIZE;
    float height = MISSING_PADDING_Y * 2 + title_height + MISSING_LINE_GAP + tab->missing_message.height;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, TEXT_WIDTH, height }, THEME_RADIUS_INNER, theme->colors.warning_soft);

    float left = x + MISSING_PADDING_X;
    float title_y = y + MISSING_PADDING_Y;
    draw_icon(skin, ICON_WARNING, MISSING_ICON_SIZE, left, title_y + (title_height - MISSING_ICON_SIZE) / 2.0f, theme->colors.warning);
    float title_x = left + MISSING_ICON_SIZE + MISSING_ICON_GAP;
    draw_text(skin->renderer, &tab->missing_title, title_x, title_y + (title_height - tab->missing_title.height) / 2.0f, theme->colors.warning);
    draw_text(skin->renderer, &tab->missing_message, left, title_y + title_height + MISSING_LINE_GAP, theme->colors.warning);
}

/**
 * @brief Draws the lines of the UMS card, the last one ending at the bottom padding, each with a separator above.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_ums_lines(const TransfersTab *tab, Skin *skin, const Theme *theme, SDL_FRect card) {
    float left = card.x + CARD_PADDING;
    float right = card.x + card.w - CARD_PADDING;
    float line_height = tab->ums_lines[0].label.height + LINE_PADDING * 2;
    float y = card.y + card.h - CARD_PADDING - line_height * TRANSFERS_UMS_LINE_COUNT;

    for (int index = 0; index < TRANSFERS_UMS_LINE_COUNT; index++) {
        const TransfersLine *line = &tab->ums_lines[index];
        bool is_missing = index == UMS_LINE_HEKATE && !tab->is_hekate_available;
        SDL_Color value_color = is_missing ? theme->colors.warning : theme->colors.text_primary;
        draw_rect(skin->renderer, (SDL_FRect){ left, y, right - left, 1 }, theme->colors.line);
        draw_text(skin->renderer, &line->label, left, y + LINE_PADDING, theme->colors.text_secondary);
        draw_text(skin->renderer, &line->value, right - line->value.width, y + LINE_PADDING, value_color);
        y += line_height;
    }
}

/**
 * @brief Draws the UMS card: its icon, title, description or missing Hekate, and lines.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_ums_card(const TransfersTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect card = get_ums_card();
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    draw_focus_ring(skin, card, THEME_RADIUS_PANEL, FOCUS_GAP, theme->colors.accent);

    float x = card.x + CARD_PADDING;
    float y = card.y + CARD_PADDING;

    // Without Hekate the card has nothing to start, so its icon is dimmed
    SDL_Color tile_color = tab->is_hekate_available ? theme->colors.accent_soft : theme->colors.surface_raised;
    SDL_Color icon_color = tab->is_hekate_available ? theme->colors.accent : theme->colors.text_secondary;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, ICON_TILE_SIZE, ICON_TILE_SIZE }, THEME_RADIUS_INNER, tile_color);
    float icon_offset = (ICON_TILE_SIZE - ICON_SIZE) / 2.0f;
    draw_icon(skin, ICON_TRANSFER_UMS, ICON_SIZE, x + icon_offset, y + icon_offset, icon_color);
    y += ICON_TILE_SIZE + CARD_GAP;

    draw_text(skin->renderer, &tab->ums_title, x, y, theme->colors.text_primary);
    y += tab->ums_title.height + SUBTITLE_GAP;
    draw_text(skin->renderer, &tab->ums_subtitle, x, y, theme->colors.text_secondary);
    y += tab->ums_subtitle.height + CARD_GAP;

    if (tab->is_hekate_available) {
        draw_text(skin->renderer, &tab->ums_description, x, y, theme->colors.text_secondary);
        draw_closes_pill(tab, skin, theme, x, y + tab->ums_description.height + CARD_GAP);
    } else {
        draw_missing_box(tab, skin, theme, x, y);
    }

    draw_ums_lines(tab, skin, theme, card);
}

/**
 * @brief Tells whether a point is inside a rectangle.
 * @param rect Rectangle.
 * @param x Horizontal position.
 * @param y Vertical position.
 * @return true if the point is inside.
 */
static bool is_inside(SDL_FRect rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

void transfers_tab_init(TransfersTab *tab, TabContext *context) {
    *tab = (TransfersTab){ 0 };
    tab->is_hekate_available = platform_is_hekate_available();

    SystemInfo info;
    platform_read_system_info(&info);
    snprintf(tab->hekate_version, sizeof(tab->hekate_version), "%s", info.hekate);

    transfers_tab_refresh_texts(tab, context);
}

void transfers_tab_destroy(TransfersTab *tab) {
    dialog_close(&tab->ums_dialog);
    text_texture_destroy(&tab->ums_title);
    text_texture_destroy(&tab->ums_subtitle);
    text_texture_destroy(&tab->ums_description);
    text_texture_destroy(&tab->ums_closes);
    text_texture_destroy(&tab->missing_title);
    text_texture_destroy(&tab->missing_message);
    for (int index = 0; index < TRANSFERS_UMS_LINE_COUNT; index++) {
        text_texture_destroy(&tab->ums_lines[index].label);
        text_texture_destroy(&tab->ums_lines[index].value);
    }
}

void transfers_tab_refresh_texts(TransfersTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    SDL_Renderer *renderer = skin->renderer;
    text_texture_set(&tab->ums_title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), i18n_get(STR_TRANSFERS_UMS_TITLE), 0);
    text_texture_set(&tab->ums_subtitle, renderer, skin_get_font(skin, SUBTITLE_FONT_SIZE, false), i18n_get(STR_TRANSFERS_UMS_SUBTITLE), 0);
    text_texture_set(
        &tab->ums_description,
        renderer,
        skin_get_font(skin, DESCRIPTION_FONT_SIZE, false),
        i18n_get(STR_TRANSFERS_UMS_DESCRIPTION),
        TEXT_WIDTH
    );
    text_texture_set(&tab->ums_closes, renderer, skin_get_font(skin, PILL_FONT_SIZE, true), i18n_get(STR_TRANSFERS_UMS_CLOSES), 0);
    text_texture_set(&tab->missing_title, renderer, skin_get_font(skin, MISSING_FONT_SIZE, true), i18n_get(STR_TRANSFERS_HEKATE_MISSING), 0);
    text_texture_set(
        &tab->missing_message,
        renderer,
        skin_get_font(skin, MISSING_FONT_SIZE, false),
        i18n_get(STR_TRANSFERS_HEKATE_MISSING_MESSAGE),
        TEXT_WIDTH - MISSING_PADDING_X * 2
    );

    set_line(&tab->ums_lines[UMS_LINE_DRIVE], skin, i18n_get(STR_TRANSFERS_DRIVE), SD_CARD_NAME);
    const char *hekate = tab->is_hekate_available ? tab->hekate_version : i18n_get(STR_TRANSFERS_NOT_FOUND);
    set_line(&tab->ums_lines[UMS_LINE_HEKATE], skin, i18n_get(STR_SYSTEM_HEKATE), hekate);

    dialog_refresh_texts(&tab->ums_dialog, skin);
}

TabRequest transfers_tab_handle_actions(TransfersTab *tab, TabContext *context, uint32_t actions) {
    if (tab->ums_dialog.is_open) return handle_ums_result(tab, dialog_handle_actions(&tab->ums_dialog, actions));

    if ((actions & (1u << ACTION_CONFIRM)) && tab->is_hekate_available) open_ums_dialog(tab, context);
    return TAB_REQUEST_NONE;
}

TabRequest transfers_tab_handle_tap(TransfersTab *tab, TabContext *context, float x, float y) {
    if (tab->ums_dialog.is_open) return handle_ums_result(tab, dialog_handle_tap(&tab->ums_dialog, x, y));

    if (tab->is_hekate_available && is_inside(get_ums_card(), x, y)) open_ums_dialog(tab, context);
    return TAB_REQUEST_NONE;
}

bool transfers_tab_is_modal(const TransfersTab *tab) {
    return tab->ums_dialog.is_open;
}

FooterLabels transfers_tab_get_footer_labels(const TransfersTab *tab) {
    // Without Hekate there is nothing to start, so A is hidden instead of leading to an error
    StringId confirm = tab->is_hekate_available ? STR_HINT_RESTART : FOOTER_NO_LABEL;
    return (FooterLabels){ confirm, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

void transfers_tab_draw(const TransfersTab *tab, TabContext *context) {
    draw_ums_card(tab, context->skin, context->theme);
}

void transfers_tab_draw_dialog(const TransfersTab *tab, TabContext *context) {
    dialog_draw(&tab->ums_dialog, context->skin, context->theme);
}
