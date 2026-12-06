#include "ui/components/dialog.h"

#include "platform/platform.h"
#include "ui/draw.h"
#include "ui/sound.h"

#define PADDING 24
#define SECTION_GAP 16
#define TITLE_FONT_SIZE 22
#define MESSAGE_FONT_SIZE 17

#define ITEM_GAP 8
#define ITEM_HEIGHT 52
#define ITEM_WITH_SUBTITLE_HEIGHT 72
#define ITEM_PADDING 18
#define ITEM_ICON_SIZE 26
#define ITEM_ICON_GAP 16
#define ITEM_TITLE_FONT_SIZE 19
#define ITEM_SUBTITLE_FONT_SIZE 14
#define ITEM_SUBTITLE_GAP 2
#define ITEM_CHECK_SIZE 20
#define ITEM_FOCUS_GAP 3

#define GROUP_SPACING 10
#define SEPARATOR_THICKNESS 1

#define HEADER_IMAGE_SIZE 48
#define HEADER_IMAGE_GAP 14
#define SUBTITLE_FONT_SIZE 14
#define SUBTITLE_GAP 2

#define WARNING_FONT_SIZE 15
#define WARNING_PADDING_X 16
#define WARNING_PADDING_Y 14
#define WARNING_ICON_SIZE 22
#define WARNING_ICON_GAP 12

#define HINT_GLYPH_SIZE 26
#define HINT_GLYPH_FONT_SIZE 14
#define HINT_LABEL_FONT_SIZE 15
#define HINT_INNER_GAP 8
#define HINT_GAP 24
#define HINT_TOUCH_PADDING 10

/**
 * @brief Positions of the parts of the panel, derived from the rendered texts.
 */
typedef struct {
    float message_top;
    float items_top;
    SDL_FRect warning;
    SDL_FRect confirm_hint;
    SDL_FRect quick_hint;
    SDL_FRect cancel_hint;
} DialogLayout;

/**
 * @brief Gets the height of a choice.
 * @param item Choice to measure.
 * @return Height of its row.
 */
static float get_item_height(const DialogItem *item) {
    return item->subtitle != DIALOG_NO_TEXT ? ITEM_WITH_SUBTITLE_HEIGHT : ITEM_HEIGHT;
}

/**
 * @brief Checks whether a separator is drawn above a choice.
 * @param content Content of the dialog.
 * @param index Index of the choice.
 * @return true when the choice starts a group, after another one.
 */
static bool has_separator_above(const DialogContent *content, int index) {
    return index > 0 && content->items[index].is_group_start;
}

/**
 * @brief Gets the space between a choice and the one above it, separator included.
 * @param content Content of the dialog.
 * @param index Index of the choice.
 * @return The space, 0 for the first choice.
 */
static float get_space_above_item(const DialogContent *content, int index) {
    if (index == 0) return 0.0f;
    if (has_separator_above(content, index)) return GROUP_SPACING * 2 + SEPARATOR_THICKNESS;

    return ITEM_GAP;
}

/**
 * @brief Gets the width of a hint: its glyph and its label.
 * @param label Rendered label.
 * @return The width, in pixels.
 */
static float get_hint_width(const TextTexture *label) {
    return HINT_GLYPH_SIZE + HINT_INNER_GAP + label->width;
}

/**
 * @brief Checks whether the dialog shows a message, given by id or written by the caller.
 * @param dialog Dialog.
 * @return true when it has a message.
 */
static bool has_message(const Dialog *dialog) {
    return dialog->content.custom_message[0] != '\0' || dialog->content.message != DIALOG_NO_TEXT;
}

/**
 * @brief Gets the height of the header: the title, its subtitle and the picture beside them.
 * @param dialog Dialog with rendered texts.
 * @return The height, in pixels.
 */
static float get_header_height(const Dialog *dialog) {
    float height = dialog->title.height;
    if (dialog->content.subtitle[0] != '\0') height += SUBTITLE_GAP + dialog->subtitle.height;
    if (dialog->content.header_image != NULL && height < HEADER_IMAGE_SIZE) height = HEADER_IMAGE_SIZE;
    return height;
}

/**
 * @brief Gets the height of the warning box.
 * @param dialog Dialog with rendered texts.
 * @return The height, 0 without a warning.
 */
static float get_warning_height(const Dialog *dialog) {
    if (dialog->content.warning[0] == '\0') return 0.0f;

    float text_height = dialog->warning.height > WARNING_ICON_SIZE ? dialog->warning.height : WARNING_ICON_SIZE;
    return WARNING_PADDING_Y * 2 + text_height;
}

/**
 * @brief Computes where the message, the choices, the warning and the hints sit in the panel.
 * @param dialog Dialog with rendered texts.
 * @return The layout.
 */
static DialogLayout compute_layout(const Dialog *dialog) {
    DialogLayout layout;
    float y = dialog->panel.y + PADDING + get_header_height(dialog) + SECTION_GAP;
    layout.message_top = y;
    if (has_message(dialog)) y += dialog->message.height + SECTION_GAP;

    float warning_height = get_warning_height(dialog);
    layout.warning = (SDL_FRect){ dialog->panel.x + PADDING, y, dialog->panel.w - PADDING * 2, warning_height };
    if (warning_height > 0.0f) y += warning_height + SECTION_GAP;
    layout.items_top = y;

    float hints_top = dialog->panel.y + dialog->panel.h - PADDING - HINT_GLYPH_SIZE;
    float right = dialog->panel.x + dialog->panel.w - PADDING;
    float cancel_width = dialog->content.is_cancel_hidden ? 0.0f : get_hint_width(&dialog->cancel_label);
    float confirm_width = get_hint_width(&dialog->confirm_label);
    layout.cancel_hint = (SDL_FRect){ right - cancel_width, hints_top, cancel_width, HINT_GLYPH_SIZE };
    float quick_right = dialog->content.is_cancel_hidden ? right : layout.cancel_hint.x - HINT_GAP;
    float quick_width = dialog->content.is_quick_shown ? get_hint_width(&dialog->quick_label) : 0.0f;
    layout.quick_hint = (SDL_FRect){ quick_right - quick_width, hints_top, quick_width, HINT_GLYPH_SIZE };
    float confirm_right = dialog->content.is_quick_shown ? layout.quick_hint.x - HINT_GAP : quick_right;
    layout.confirm_hint = (SDL_FRect){ confirm_right - confirm_width, hints_top, confirm_width, HINT_GLYPH_SIZE };
    return layout;
}

/**
 * @brief Renders every text of the dialog and sizes its panel.
 * @param dialog Dialog to render.
 * @param skin Skin providing the fonts.
 */
static void render_texts(Dialog *dialog, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    const DialogContent *content = &dialog->content;
    int text_width = (int)content->width - PADDING * 2;
    int header_width = content->header_image != NULL ? text_width - HEADER_IMAGE_SIZE - HEADER_IMAGE_GAP : text_width;

    const char *title = content->custom_title[0] != '\0' ? content->custom_title : i18n_get(content->title);
    text_texture_set(&dialog->title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), title, header_width);

    text_texture_destroy(&dialog->subtitle);
    if (content->subtitle[0] != '\0')
        text_texture_set(&dialog->subtitle, renderer, skin_get_font(skin, SUBTITLE_FONT_SIZE, false), content->subtitle, header_width);

    text_texture_destroy(&dialog->message);
    if (has_message(dialog)) {
        const char *message = content->custom_message[0] != '\0' ? content->custom_message : i18n_get(content->message);
        text_texture_set(&dialog->message, renderer, skin_get_font(skin, MESSAGE_FONT_SIZE, false), message, text_width);
    }

    text_texture_destroy(&dialog->warning);
    if (content->warning[0] != '\0') {
        int warning_width = text_width - WARNING_PADDING_X * 2 - WARNING_ICON_SIZE - WARNING_ICON_GAP;
        text_texture_set(&dialog->warning, renderer, skin_get_font(skin, WARNING_FONT_SIZE, false), content->warning, warning_width);
    }

    float items_height = 0.0f;
    for (int index = 0; index < content->item_count; index++) {
        const DialogItem *item = &content->items[index];
        DialogItemTexts *texts = &dialog->item_texts[index];
        text_texture_set(&texts->title, renderer, skin_get_font(skin, ITEM_TITLE_FONT_SIZE, true), i18n_get(item->title), 0);

        text_texture_destroy(&texts->subtitle);
        if (item->subtitle != DIALOG_NO_TEXT)
            text_texture_set(&texts->subtitle, renderer, skin_get_font(skin, ITEM_SUBTITLE_FONT_SIZE, false), i18n_get(item->subtitle), 0);

        items_height += get_space_above_item(content, index) + get_item_height(item);
    }

    TTF_Font *glyph_font = skin_get_font(skin, HINT_GLYPH_FONT_SIZE, true);
    TTF_Font *label_font = skin_get_font(skin, HINT_LABEL_FONT_SIZE, false);
    text_texture_set(&dialog->confirm_glyph, renderer, glyph_font, "A", 0);
    text_texture_set(&dialog->cancel_glyph, renderer, glyph_font, "B", 0);
    text_texture_set(&dialog->confirm_label, renderer, label_font, i18n_get(content->confirm_label), 0);
    text_texture_destroy(&dialog->cancel_label);
    if (!content->is_cancel_hidden) text_texture_set(&dialog->cancel_label, renderer, label_font, i18n_get(content->cancel_label), 0);

    text_texture_destroy(&dialog->quick_glyph);
    text_texture_destroy(&dialog->quick_label);
    if (content->is_quick_shown) {
        text_texture_set(&dialog->quick_glyph, renderer, glyph_font, "Y", 0);
        text_texture_set(&dialog->quick_label, renderer, label_font, i18n_get(content->quick_label), 0);
    }

    float height = PADDING + get_header_height(dialog) + SECTION_GAP + HINT_GLYPH_SIZE + PADDING;
    if (has_message(dialog)) height += dialog->message.height + SECTION_GAP;
    if (content->warning[0] != '\0') height += get_warning_height(dialog) + SECTION_GAP;
    if (content->item_count > 0) height += items_height + SECTION_GAP;

    dialog->panel = (SDL_FRect){
        (SCREEN_WIDTH - content->width) / 2.0f,
        (SCREEN_HEIGHT - height) / 2.0f,
        content->width,
        height,
    };
}

/**
 * @brief Moves the focus to the next enabled choice in a direction, staying put at the ends.
 * @param dialog Dialog.
 * @param step 1 to go down, -1 to go up.
 */
static void move_focus(Dialog *dialog, int step) {
    if (dialog->content.item_count == 0) return;

    for (int index = dialog->focused_index + step; index >= 0 && index < dialog->content.item_count; index += step) {
        if (!dialog->content.items[index].is_enabled) continue;

        dialog->focused_index = index;
        sound_play(SOUND_EFFECT_LIST_FOCUS);
        return;
    }

    sound_play(SOUND_EFFECT_LIST_LIMIT);
}

/**
 * @brief Plays the sound of an answer to the dialog.
 * @param result What the user did.
 * @return The same result, so that it can be returned at once.
 */
static DialogResult play_result(DialogResult result) {
    if (result == DIALOG_RESULT_CONFIRMED || result == DIALOG_RESULT_QUICK) sound_play(SOUND_EFFECT_CONFIRM);
    if (result == DIALOG_RESULT_CANCELLED) sound_play(SOUND_EFFECT_BACK);
    return result;
}

/**
 * @brief Draws a hint of the panel: a glyph in a circle followed by its label.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param rect Area of the hint.
 * @param glyph Rendered glyph.
 * @param label Rendered label.
 */
static void draw_hint(Skin *skin, const Theme *theme, SDL_FRect rect, const TextTexture *glyph, const TextTexture *label) {
    float center_y = rect.y + HINT_GLYPH_SIZE / 2.0f;
    SDL_FRect circle = { rect.x, rect.y, HINT_GLYPH_SIZE, HINT_GLYPH_SIZE };
    draw_rounded_rect(skin, circle, HINT_GLYPH_SIZE / 2, theme->colors.inverse_background);
    draw_text(skin->renderer, glyph, circle.x + (HINT_GLYPH_SIZE - glyph->width) / 2.0f, center_y - glyph->height / 2.0f, theme->colors.inverse_text);
    draw_text(skin->renderer, label, circle.x + HINT_GLYPH_SIZE + HINT_INNER_GAP, center_y - label->height / 2.0f, theme->colors.text_secondary);
}

/**
 * @brief Draws one choice of the list.
 * @param dialog Dialog.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param index Index of the choice.
 * @param rect Row of the choice.
 */
static void draw_item(const Dialog *dialog, Skin *skin, const Theme *theme, int index, SDL_FRect rect) {
    const DialogItem *item = &dialog->content.items[index];
    const DialogItemTexts *texts = &dialog->item_texts[index];
    bool is_focused = index == dialog->focused_index;

    if (is_focused) {
        draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.surface_raised);
        draw_focus_ring(skin, rect, THEME_RADIUS_INNER, ITEM_FOCUS_GAP, theme->colors.accent);
    }

    SDL_Color color = item->is_destructive ? theme->colors.danger : theme->colors.text_primary;
    if (!item->is_enabled) color = theme->colors.text_secondary;

    float center_y = rect.y + rect.h / 2.0f;
    float x = rect.x + ITEM_PADDING;
    if (item->icon != DIALOG_NO_ICON) {
        draw_icon(skin, item->icon, ITEM_ICON_SIZE, x, center_y - ITEM_ICON_SIZE / 2.0f, color);
        x += ITEM_ICON_SIZE + ITEM_ICON_GAP;
    }

    float block_height = texts->title.height;
    if (item->subtitle != DIALOG_NO_TEXT) block_height += ITEM_SUBTITLE_GAP + texts->subtitle.height;

    float y = center_y - block_height / 2.0f;
    draw_text(skin->renderer, &texts->title, x, y, color);
    if (item->subtitle != DIALOG_NO_TEXT)
        draw_text(skin->renderer, &texts->subtitle, x, y + texts->title.height + ITEM_SUBTITLE_GAP, theme->colors.text_secondary);

    if (item->is_checked) {
        float check_x = rect.x + rect.w - ITEM_PADDING - ITEM_CHECK_SIZE;
        draw_icon(skin, ICON_CHECK, ITEM_CHECK_SIZE, check_x, center_y - ITEM_CHECK_SIZE / 2.0f, theme->colors.accent);
    }
}

/**
 * @brief Draws the header: the picture, then the title and its subtitle, centered beside it.
 * @param dialog Dialog.
 * @param skin Skin providing the renderer.
 * @param theme Theme providing the colors.
 * @param x Left of the header.
 * @param y Top of the header.
 */
static void draw_header(const Dialog *dialog, Skin *skin, const Theme *theme, float x, float y) {
    float height = get_header_height(dialog);
    if (dialog->content.header_image != NULL) {
        SDL_FRect image = { x, y + (height - HEADER_IMAGE_SIZE) / 2.0f, HEADER_IMAGE_SIZE, HEADER_IMAGE_SIZE };
        SDL_RenderCopyF(skin->renderer, dialog->content.header_image, NULL, &image);
        x += HEADER_IMAGE_SIZE + HEADER_IMAGE_GAP;
    }

    float text_height = dialog->title.height;
    if (dialog->content.subtitle[0] != '\0') text_height += SUBTITLE_GAP + dialog->subtitle.height;

    float text_y = y + (height - text_height) / 2.0f;
    draw_text(skin->renderer, &dialog->title, x, text_y, theme->colors.text_primary);
    if (dialog->content.subtitle[0] != '\0')
        draw_text(skin->renderer, &dialog->subtitle, x, text_y + dialog->title.height + SUBTITLE_GAP, theme->colors.text_secondary);
}

/**
 * @brief Draws the warning: a colored box with a warning sign and the text.
 * @param dialog Dialog.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param rect Box of the warning.
 */
static void draw_warning(const Dialog *dialog, Skin *skin, const Theme *theme, SDL_FRect rect) {
    draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.warning_soft);

    float x = rect.x + WARNING_PADDING_X;
    float y = rect.y + WARNING_PADDING_Y;
    draw_icon(skin, ICON_WARNING, WARNING_ICON_SIZE, x, y, theme->colors.warning);
    draw_text(skin->renderer, &dialog->warning, x + WARNING_ICON_SIZE + WARNING_ICON_GAP, y, theme->colors.warning);
}

void dialog_open(Dialog *dialog, Skin *skin, const DialogContent *content, int focused_index) {
    dialog_close(dialog);

    sound_play(SOUND_EFFECT_POPUP);
    dialog->is_open = true;
    dialog->content = *content;
    dialog->focused_index = content->item_count > 0 ? focused_index : -1;
    if (content->item_count > 0 && !content->items[focused_index].is_enabled) {
        dialog->focused_index = -1;
        move_focus(dialog, 1);
    }

    render_texts(dialog, skin);
}

void dialog_close(Dialog *dialog) {
    text_texture_destroy(&dialog->title);
    text_texture_destroy(&dialog->subtitle);
    text_texture_destroy(&dialog->message);
    text_texture_destroy(&dialog->warning);
    for (int index = 0; index < DIALOG_MAX_ITEMS; index++) {
        text_texture_destroy(&dialog->item_texts[index].title);
        text_texture_destroy(&dialog->item_texts[index].subtitle);
    }

    text_texture_destroy(&dialog->confirm_glyph);
    text_texture_destroy(&dialog->cancel_glyph);
    text_texture_destroy(&dialog->confirm_label);
    text_texture_destroy(&dialog->cancel_label);
    text_texture_destroy(&dialog->quick_glyph);
    text_texture_destroy(&dialog->quick_label);
    dialog->is_open = false;
}

void dialog_refresh_texts(Dialog *dialog, Skin *skin) {
    if (dialog->is_open) render_texts(dialog, skin);
}

DialogResult dialog_handle_actions(Dialog *dialog, uint32_t actions) {
    if (actions & (1u << ACTION_BACK)) return play_result(DIALOG_RESULT_CANCELLED);
    if (actions & (1u << ACTION_CONFIRM)) return play_result(DIALOG_RESULT_CONFIRMED);
    if (dialog->content.is_quick_shown && (actions & (1u << ACTION_QUICK))) return play_result(DIALOG_RESULT_QUICK);

    if (actions & (1u << ACTION_UP)) move_focus(dialog, -1);
    if (actions & (1u << ACTION_DOWN)) move_focus(dialog, 1);

    return DIALOG_RESULT_NONE;
}

DialogResult dialog_handle_tap(Dialog *dialog, float x, float y) {
    SDL_FPoint point = { x, y };
    DialogLayout layout = compute_layout(dialog);

    SDL_FRect confirm = layout.confirm_hint;
    SDL_FRect cancel = layout.cancel_hint;
    confirm.y -= HINT_TOUCH_PADDING;
    confirm.h += HINT_TOUCH_PADDING * 2;
    cancel.y -= HINT_TOUCH_PADDING;
    cancel.h += HINT_TOUCH_PADDING * 2;
    SDL_FRect quick = layout.quick_hint;
    quick.y -= HINT_TOUCH_PADDING;
    quick.h += HINT_TOUCH_PADDING * 2;
    if (!dialog->content.is_cancel_hidden && SDL_PointInFRect(&point, &cancel)) return play_result(DIALOG_RESULT_CANCELLED);
    if (dialog->content.is_quick_shown && SDL_PointInFRect(&point, &quick)) return play_result(DIALOG_RESULT_QUICK);
    if (SDL_PointInFRect(&point, &confirm)) return play_result(DIALOG_RESULT_CONFIRMED);

    // Touching outside the panel dismisses it, like B
    if (!SDL_PointInFRect(&point, &dialog->panel)) return play_result(DIALOG_RESULT_CANCELLED);

    float row_y = layout.items_top;
    for (int index = 0; index < dialog->content.item_count; index++) {
        const DialogItem *item = &dialog->content.items[index];
        float height = get_item_height(item);
        row_y += get_space_above_item(&dialog->content, index);
        SDL_FRect row = { dialog->panel.x + PADDING, row_y, dialog->panel.w - PADDING * 2, height };
        if (item->is_enabled && SDL_PointInFRect(&point, &row)) {
            dialog->focused_index = index;
            return play_result(DIALOG_RESULT_CONFIRMED);
        }

        row_y += height;
    }

    return DIALOG_RESULT_NONE;
}

int dialog_get_focused(const Dialog *dialog) {
    return dialog->focused_index;
}

void dialog_draw(const Dialog *dialog, Skin *skin, const Theme *theme) {
    if (!dialog->is_open) return;

    draw_rect(skin->renderer, (SDL_FRect){ 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT }, theme->colors.scrim);
    draw_rounded_rect(skin, dialog->panel, THEME_RADIUS_PANEL, theme->colors.surface);

    float x = dialog->panel.x + PADDING;
    draw_header(dialog, skin, theme, x, dialog->panel.y + PADDING);

    DialogLayout layout = compute_layout(dialog);
    if (has_message(dialog)) draw_text(skin->renderer, &dialog->message, x, layout.message_top, theme->colors.text_primary);
    if (dialog->content.warning[0] != '\0') draw_warning(dialog, skin, theme, layout.warning);

    float row_y = layout.items_top;
    float row_width = dialog->panel.w - PADDING * 2;
    for (int index = 0; index < dialog->content.item_count; index++) {
        if (has_separator_above(&dialog->content, index))
            draw_rect(skin->renderer, (SDL_FRect){ x, row_y + GROUP_SPACING, row_width, SEPARATOR_THICKNESS }, theme->colors.line);

        row_y += get_space_above_item(&dialog->content, index);
        float height = get_item_height(&dialog->content.items[index]);
        draw_item(dialog, skin, theme, index, (SDL_FRect){ x, row_y, row_width, height });
        row_y += height;
    }

    draw_hint(skin, theme, layout.confirm_hint, &dialog->confirm_glyph, &dialog->confirm_label);
    if (dialog->content.is_quick_shown) draw_hint(skin, theme, layout.quick_hint, &dialog->quick_glyph, &dialog->quick_label);
    if (!dialog->content.is_cancel_hidden) draw_hint(skin, theme, layout.cancel_hint, &dialog->cancel_glyph, &dialog->cancel_label);
}
