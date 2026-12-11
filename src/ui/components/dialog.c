#include "ui/components/dialog.h"

#include "platform/platform.h"
#include "ui/components/controls.h"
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

// Field of a choice, typed with the keyboard of the console
#define FIELD_WIDTH 200
#define FIELD_HEIGHT 38
#define FIELD_PADDING_LEFT 16
#define FIELD_PADDING_RIGHT 12
#define FIELD_ICON_SIZE 18
#define FIELD_ICON_GAP 8
#define FIELD_FONT_SIZE 15
#define FIELD_TEXT_WIDTH (FIELD_WIDTH - FIELD_PADDING_LEFT - FIELD_PADDING_RIGHT - FIELD_ICON_SIZE - FIELD_ICON_GAP)

#define GROUP_SPACING 10
#define SEPARATOR_THICKNESS 1

/** Tallest the list of choices gets before it scrolls; arrows beside the hints then tell what is hidden. */
#define MAX_LIST_HEIGHT 360
#define SCROLL_ARROW_SIZE 22
#define SCROLL_ARROW_GAP 4

/** Room kept around the list for the focus ring of the first and last visible choices. */
#define LIST_FOCUS_MARGIN (ITEM_FOCUS_GAP + THEME_FOCUS_WIDTH)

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

// Alert layout
#define ALERT_PADDING_TOP 32
#define ALERT_CIRCLE_SIZE 64
#define ALERT_ICON_SIZE 32
#define ALERT_CIRCLE_GAP 16
#define ALERT_TITLE_FONT_SIZE 24
#define ALERT_ITEM_ICON_SIZE 22
#define ALERT_ITEM_ICON_GAP 12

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
 * @brief Checks whether a choice has a subtitle, given by id or written by the caller.
 * @param item Choice.
 * @return true when it has a subtitle.
 */
static bool has_item_subtitle(const DialogItem *item) {
    return item->custom_subtitle[0] != '\0' || item->subtitle != DIALOG_NO_TEXT;
}

/**
 * @brief Gets the height of a choice.
 * @param item Choice to measure.
 * @return Height of its row.
 */
static float get_item_height(const DialogItem *item) {
    return has_item_subtitle(item) ? ITEM_WITH_SUBTITLE_HEIGHT : ITEM_HEIGHT;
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
 * @brief Gets the top of a choice, from the top of the list, scrolling left aside.
 * @param content Content of the dialog.
 * @param index Index of the choice.
 * @return The distance, in pixels.
 */
static float get_item_top(const DialogContent *content, int index) {
    float top = 0.0f;
    for (int previous = 0; previous < index; previous++) top += get_space_above_item(content, previous) + get_item_height(&content->items[previous]);

    return top + get_space_above_item(content, index);
}

/**
 * @brief Gets the full height of the list of choices.
 * @param content Content of the dialog.
 * @return The height, 0 without choices.
 */
static float get_items_height(const DialogContent *content) {
    if (content->item_count == 0) return 0.0f;

    int last = content->item_count - 1;
    return get_item_top(content, last) + get_item_height(&content->items[last]);
}

/**
 * @brief Scrolls the list just enough for the focused choice and its focus ring to be in view.
 * @param dialog Dialog with rendered texts.
 */
static void keep_focus_in_view(Dialog *dialog) {
    const DialogContent *content = &dialog->content;
    float max_scroll = get_items_height(content) - dialog->list_height;
    if (max_scroll <= 0.0f || dialog->focused_index < 0) {
        dialog->scroll = 0.0f;
        return;
    }

    float top = get_item_top(content, dialog->focused_index) - LIST_FOCUS_MARGIN;
    float bottom = top + get_item_height(&content->items[dialog->focused_index]) + LIST_FOCUS_MARGIN * 2;
    if (top < dialog->scroll) dialog->scroll = top;
    if (bottom > dialog->scroll + dialog->list_height) dialog->scroll = bottom - dialog->list_height;
    if (dialog->scroll < 0.0f) dialog->scroll = 0.0f;
    if (dialog->scroll > max_scroll) dialog->scroll = max_scroll;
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
    if (dialog->content.is_alert) return ALERT_CIRCLE_SIZE + ALERT_CIRCLE_GAP + dialog->title.height;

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
 * @brief Gets the space above the header, larger above the circle of an alert.
 * @param dialog Dialog.
 * @return The space, in pixels.
 */
static float get_top_padding(const Dialog *dialog) {
    return dialog->content.is_alert ? ALERT_PADDING_TOP : PADDING;
}

/**
 * @brief Computes where the message, the choices, the warning and the hints sit in the panel.
 * @param dialog Dialog with rendered texts.
 * @return The layout.
 */
static DialogLayout compute_layout(const Dialog *dialog) {
    DialogLayout layout;
    float y = dialog->panel.y + get_top_padding(dialog) + get_header_height(dialog) + SECTION_GAP;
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
    if (content->is_alert) text_texture_set_centered(&dialog->title, renderer, skin_get_font(skin, ALERT_TITLE_FONT_SIZE, true), title, text_width);
    else text_texture_set(&dialog->title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), title, header_width);

    text_texture_destroy(&dialog->subtitle);
    if (content->subtitle[0] != '\0')
        text_texture_set(&dialog->subtitle, renderer, skin_get_font(skin, SUBTITLE_FONT_SIZE, false), content->subtitle, header_width);

    text_texture_destroy(&dialog->message);
    if (has_message(dialog)) {
        const char *message = content->custom_message[0] != '\0' ? content->custom_message : i18n_get(content->message);
        TTF_Font *message_font = skin_get_font(skin, MESSAGE_FONT_SIZE, false);
        if (content->is_alert) text_texture_set_centered(&dialog->message, renderer, message_font, message, text_width);
        else text_texture_set(&dialog->message, renderer, message_font, message, text_width);
    }

    text_texture_destroy(&dialog->warning);
    if (content->warning[0] != '\0') {
        int warning_width = text_width - WARNING_PADDING_X * 2 - WARNING_ICON_SIZE - WARNING_ICON_GAP;
        text_texture_set(&dialog->warning, renderer, skin_get_font(skin, WARNING_FONT_SIZE, false), content->warning, warning_width);
    }

    for (int index = 0; index < content->item_count; index++) {
        const DialogItem *item = &content->items[index];
        DialogItemTexts *texts = &dialog->item_texts[index];
        const char *item_title = item->custom_title[0] != '\0' ? item->custom_title : i18n_get(item->title);
        text_texture_set(&texts->title, renderer, skin_get_font(skin, ITEM_TITLE_FONT_SIZE, true), item_title, 0);

        text_texture_destroy(&texts->subtitle);
        if (has_item_subtitle(item)) {
            const char *item_subtitle = item->custom_subtitle[0] != '\0' ? item->custom_subtitle : i18n_get(item->subtitle);
            text_texture_set(&texts->subtitle, renderer, skin_get_font(skin, ITEM_SUBTITLE_FONT_SIZE, false), item_subtitle, 0);
        }

        text_texture_destroy(&texts->value);
        bool has_field = item->control == DIALOG_CONTROL_FIELD || item->control == DIALOG_CONTROL_CHOICE;
        if (has_field && item->value[0] != '\0')
            text_texture_set_fitted(&texts->value, renderer, skin_get_font(skin, FIELD_FONT_SIZE, true), item->value, FIELD_TEXT_WIDTH);
    }

    float items_height = get_items_height(content);
    dialog->list_height = items_height > MAX_LIST_HEIGHT ? MAX_LIST_HEIGHT : items_height;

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

    float height = get_top_padding(dialog) + get_header_height(dialog) + SECTION_GAP + HINT_GLYPH_SIZE + PADDING;
    if (has_message(dialog)) height += dialog->message.height + SECTION_GAP;
    if (content->warning[0] != '\0') height += get_warning_height(dialog) + SECTION_GAP;
    if (content->item_count > 0) height += dialog->list_height + SECTION_GAP;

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
        keep_focus_in_view(dialog);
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
 * @brief Draws the field of a choice: its value, and a pencil telling the keyboard opens or arrows telling A picks
 * the next value.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param item Choice.
 * @param value Rendered value.
 * @param right Right edge of the field.
 * @param center_y Vertical center of the field.
 * @param is_focused true when the choice is focused, which lights the field up.
 */
static void draw_field(
    Skin *skin,
    const Theme *theme,
    const DialogItem *item,
    const TextTexture *value,
    float right,
    float center_y,
    bool is_focused
) {
    SDL_FRect field = { right - FIELD_WIDTH, center_y - FIELD_HEIGHT / 2.0f, FIELD_WIDTH, FIELD_HEIGHT };
    draw_rounded_rect(skin, field, THEME_RADIUS_INNER, is_focused ? theme->colors.field : theme->colors.surface_raised);

    float icon_x = field.x + field.w - FIELD_PADDING_RIGHT - FIELD_ICON_SIZE;
    IconId icon = item->control == DIALOG_CONTROL_CHOICE ? ICON_CHOICE : ICON_EDIT;
    draw_icon(skin, icon, FIELD_ICON_SIZE, icon_x, center_y - FIELD_ICON_SIZE / 2.0f, theme->colors.text_secondary);

    SDL_Color color = item->is_value_placeholder ? theme->colors.text_secondary : theme->colors.text_primary;
    draw_text(skin->renderer, value, field.x + FIELD_PADDING_LEFT, center_y - value->height / 2.0f, color);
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

    // An alert centers its choices, as buttons: the icon, then the title
    if (dialog->content.is_alert) {
        bool has_icon = item->icon != DIALOG_NO_ICON;
        float width = texts->title.width + (has_icon ? ALERT_ITEM_ICON_SIZE + ALERT_ITEM_ICON_GAP : 0.0f);
        float start = rect.x + (rect.w - width) / 2.0f;
        if (has_icon) draw_icon(skin, item->icon, ALERT_ITEM_ICON_SIZE, start, center_y - ALERT_ITEM_ICON_SIZE / 2.0f, color);
        float title_x = start + (has_icon ? ALERT_ITEM_ICON_SIZE + ALERT_ITEM_ICON_GAP : 0.0f);
        draw_text(skin->renderer, &texts->title, title_x, center_y - texts->title.height / 2.0f, color);
        return;
    }

    if (item->icon != DIALOG_NO_ICON) {
        draw_icon(skin, item->icon, ITEM_ICON_SIZE, x, center_y - ITEM_ICON_SIZE / 2.0f, color);
        x += ITEM_ICON_SIZE + ITEM_ICON_GAP;
    }

    float block_height = texts->title.height;
    if (has_item_subtitle(item)) block_height += ITEM_SUBTITLE_GAP + texts->subtitle.height;

    float y = center_y - block_height / 2.0f;
    draw_text(skin->renderer, &texts->title, x, y, color);
    if (has_item_subtitle(item))
        draw_text(skin->renderer, &texts->subtitle, x, y + texts->title.height + ITEM_SUBTITLE_GAP, theme->colors.text_secondary);

    if (item->is_checked) {
        float check_x = rect.x + rect.w - ITEM_PADDING - ITEM_CHECK_SIZE;
        draw_icon(skin, ICON_CHECK, ITEM_CHECK_SIZE, check_x, center_y - ITEM_CHECK_SIZE / 2.0f, theme->colors.accent);
    }

    float right = rect.x + rect.w - ITEM_PADDING;
    if (item->control == DIALOG_CONTROL_SWITCH) controls_draw_switch(skin, theme, right, center_y, item->is_on);
    if (item->control == DIALOG_CONTROL_FIELD || item->control == DIALOG_CONTROL_CHOICE)
        draw_field(skin, theme, item, &texts->value, right, center_y, is_focused);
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
    if (dialog->content.is_alert) {
        float center_x = dialog->panel.x + dialog->panel.w / 2.0f;
        SDL_FRect circle = { center_x - ALERT_CIRCLE_SIZE / 2.0f, y, ALERT_CIRCLE_SIZE, ALERT_CIRCLE_SIZE };
        draw_rounded_rect(skin, circle, ALERT_CIRCLE_SIZE / 2, theme->colors.surface_raised);
        float icon_offset = (ALERT_CIRCLE_SIZE - ALERT_ICON_SIZE) / 2.0f;
        draw_icon(skin, dialog->content.alert_icon, ALERT_ICON_SIZE, circle.x + icon_offset, y + icon_offset, theme->colors.text_secondary);
        float title_y = y + ALERT_CIRCLE_SIZE + ALERT_CIRCLE_GAP;
        draw_text(skin->renderer, &dialog->title, center_x - dialog->title.width / 2.0f, title_y, theme->colors.text_primary);
        return;
    }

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

/**
 * @brief Draws arrows left of the hints, up when choices are hidden above, down when some are hidden below.
 * @param dialog Dialog with a list that scrolls.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 * @param layout Layout of the panel.
 */
static void draw_scroll_arrows(const Dialog *dialog, Skin *skin, const Theme *theme, DialogLayout layout) {
    float x = dialog->panel.x + PADDING;
    float y = layout.confirm_hint.y + (HINT_GLYPH_SIZE - SCROLL_ARROW_SIZE) / 2.0f;
    float max_scroll = get_items_height(&dialog->content) - dialog->list_height;
    SDL_Color shown = theme->colors.text_secondary;
    SDL_Color hidden = theme->colors.line;

    draw_icon(skin, ICON_CHEVRON_UP, SCROLL_ARROW_SIZE, x, y, dialog->scroll > 0.0f ? shown : hidden);
    draw_icon(skin, ICON_CHEVRON_DOWN, SCROLL_ARROW_SIZE, x + SCROLL_ARROW_SIZE + SCROLL_ARROW_GAP, y, dialog->scroll < max_scroll ? shown : hidden);
}

void dialog_open(Dialog *dialog, Skin *skin, const DialogContent *content, int focused_index) {
    dialog_close(dialog);

    sound_play(SOUND_EFFECT_POPUP);
    dialog->is_open = true;
    dialog->content = *content;
    dialog->scroll = 0.0f;
    render_texts(dialog, skin);

    dialog->focused_index = content->item_count > 0 ? focused_index : -1;
    if (content->item_count > 0 && !content->items[focused_index].is_enabled) {
        dialog->focused_index = -1;
        move_focus(dialog, 1);
    }

    keep_focus_in_view(dialog);
}

void dialog_close(Dialog *dialog) {
    text_texture_destroy(&dialog->title);
    text_texture_destroy(&dialog->subtitle);
    text_texture_destroy(&dialog->message);
    text_texture_destroy(&dialog->warning);
    for (int index = 0; index < DIALOG_MAX_ITEMS; index++) {
        text_texture_destroy(&dialog->item_texts[index].title);
        text_texture_destroy(&dialog->item_texts[index].subtitle);
        text_texture_destroy(&dialog->item_texts[index].value);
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
    if (!dialog->is_open) return;

    render_texts(dialog, skin);
    keep_focus_in_view(dialog);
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

    // Choices scrolled out of the list cannot be touched
    if (y < layout.items_top || y >= layout.items_top + dialog->list_height) return DIALOG_RESULT_NONE;

    for (int index = 0; index < dialog->content.item_count; index++) {
        const DialogItem *item = &dialog->content.items[index];
        float row_y = layout.items_top + get_item_top(&dialog->content, index) - dialog->scroll;
        SDL_FRect row = { dialog->panel.x + PADDING, row_y, dialog->panel.w - PADDING * 2, get_item_height(item) };
        if (item->is_enabled && SDL_PointInFRect(&point, &row)) {
            dialog->focused_index = index;
            return play_result(DIALOG_RESULT_CONFIRMED);
        }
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
    draw_header(dialog, skin, theme, x, dialog->panel.y + get_top_padding(dialog));

    // The message of an alert is centered and dimmed under its title
    DialogLayout layout = compute_layout(dialog);
    bool is_alert = dialog->content.is_alert;
    float message_x = is_alert ? dialog->panel.x + (dialog->panel.w - dialog->message.width) / 2.0f : x;
    SDL_Color message_color = is_alert ? theme->colors.text_secondary : theme->colors.text_primary;
    if (has_message(dialog)) draw_text(skin->renderer, &dialog->message, message_x, layout.message_top, message_color);
    if (dialog->content.warning[0] != '\0') draw_warning(dialog, skin, theme, layout.warning);

    // A list taller than its room is cut to it, with space left for the focus ring
    bool is_scrolling = get_items_height(&dialog->content) > dialog->list_height;
    if (is_scrolling) {
        SDL_Rect clip = {
            (int)dialog->panel.x,
            (int)(layout.items_top - LIST_FOCUS_MARGIN),
            (int)dialog->panel.w,
            (int)(dialog->list_height + LIST_FOCUS_MARGIN * 2),
        };
        SDL_RenderSetClipRect(skin->renderer, &clip);
    }

    float row_width = dialog->panel.w - PADDING * 2;
    for (int index = 0; index < dialog->content.item_count; index++) {
        float row_y = layout.items_top + get_item_top(&dialog->content, index) - dialog->scroll;
        if (has_separator_above(&dialog->content, index)) {
            float separator_y = row_y - GROUP_SPACING - SEPARATOR_THICKNESS;
            draw_rect(skin->renderer, (SDL_FRect){ x, separator_y, row_width, SEPARATOR_THICKNESS }, theme->colors.line);
        }

        float height = get_item_height(&dialog->content.items[index]);
        draw_item(dialog, skin, theme, index, (SDL_FRect){ x, row_y, row_width, height });
    }

    if (is_scrolling) {
        SDL_RenderSetClipRect(skin->renderer, NULL);
        draw_scroll_arrows(dialog, skin, theme, layout);
    }

    draw_hint(skin, theme, layout.confirm_hint, &dialog->confirm_glyph, &dialog->confirm_label);
    if (dialog->content.is_quick_shown) draw_hint(skin, theme, layout.quick_hint, &dialog->quick_glyph, &dialog->quick_label);
    if (!dialog->content.is_cancel_hidden) draw_hint(skin, theme, layout.cancel_hint, &dialog->cancel_glyph, &dialog->cancel_label);
}
