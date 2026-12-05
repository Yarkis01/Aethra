#include "ui/components/controls.h"

#include "ui/draw.h"

#define SWITCH_HEIGHT 28
#define SWITCH_PADDING 3
#define SWITCH_KNOB_SIZE 22

#define SEGMENT_PADDING 3
#define SEGMENT_GAP 4

#define COMBOBOX_PADDING_LEFT 16
#define COMBOBOX_PADDING_RIGHT 12
#define CHEVRON_SIZE 18
#define STEPPER_GAP 12

void controls_draw_switch(Skin *skin, const Theme *theme, float right, float center_y, bool is_on) {
    SDL_FRect track = { right - CONTROLS_SWITCH_WIDTH, center_y - SWITCH_HEIGHT / 2.0f, CONTROLS_SWITCH_WIDTH, SWITCH_HEIGHT };
    draw_rounded_rect(skin, track, SWITCH_HEIGHT / 2, is_on ? theme->colors.accent : theme->colors.field);

    float knob_x = is_on ? track.x + track.w - SWITCH_PADDING - SWITCH_KNOB_SIZE : track.x + SWITCH_PADDING;
    SDL_FRect knob = { knob_x, track.y + SWITCH_PADDING, SWITCH_KNOB_SIZE, SWITCH_KNOB_SIZE };
    draw_rounded_rect(skin, knob, SWITCH_KNOB_SIZE / 2, is_on ? theme->colors.on_accent : theme->colors.text_secondary);
}

/**
 * @brief Gets the rectangle of one segment.
 * @param rect Area of the selector.
 * @param count Number of options.
 * @param index Index of the segment.
 * @return The rectangle.
 */
static SDL_FRect get_segment_rect(SDL_FRect rect, int count, int index) {
    float width = (rect.w - SEGMENT_PADDING * 2 - SEGMENT_GAP * (count - 1)) / count;
    return (SDL_FRect){
        rect.x + SEGMENT_PADDING + index * (width + SEGMENT_GAP),
        rect.y + SEGMENT_PADDING,
        width,
        rect.h - SEGMENT_PADDING * 2,
    };
}

void controls_draw_segmented(
    Skin *skin,
    const Theme *theme,
    SDL_FRect rect,
    const TextTexture *regular_labels,
    const TextTexture *bold_labels,
    int count,
    int selected
) {
    draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.background);

    for (int index = 0; index < count; index++) {
        SDL_FRect segment = get_segment_rect(rect, count, index);
        bool is_selected = index == selected;
        if (is_selected) draw_rounded_rect(skin, segment, THEME_RADIUS_SMALL, theme->colors.accent);

        const TextTexture *label = is_selected ? &bold_labels[index] : &regular_labels[index];
        SDL_Color color = is_selected ? theme->colors.on_accent : theme->colors.text_secondary;
        draw_text(
            skin->renderer,
            label,
            segment.x + (segment.w - label->width) / 2.0f,
            segment.y + (segment.h - label->height) / 2.0f,
            color
        );
    }
}

int controls_hit_segmented(SDL_FRect rect, int count, float x) {
    for (int index = 0; index < count; index++) {
        SDL_FRect segment = get_segment_rect(rect, count, index);
        if (x >= segment.x - SEGMENT_GAP / 2.0f && x <= segment.x + segment.w + SEGMENT_GAP / 2.0f) return index;
    }

    return -1;
}

void controls_draw_combobox(Skin *skin, const Theme *theme, SDL_FRect rect, const TextTexture *value) {
    draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.surface_raised);

    float center_y = rect.y + rect.h / 2.0f;
    draw_text(skin->renderer, value, rect.x + COMBOBOX_PADDING_LEFT, center_y - value->height / 2.0f, theme->colors.text_primary);

    float chevron_x = rect.x + rect.w - COMBOBOX_PADDING_RIGHT - CHEVRON_SIZE;
    draw_icon(skin, ICON_CHEVRON_DOWN, CHEVRON_SIZE, chevron_x, center_y - CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
}

void controls_draw_stepper(Skin *skin, const Theme *theme, float right, float center_y, const TextTexture *value) {
    float icon_y = center_y - CHEVRON_SIZE / 2.0f;
    float next_x = right - CHEVRON_SIZE;
    float value_x = next_x - STEPPER_GAP - value->width;
    float previous_x = value_x - STEPPER_GAP - CHEVRON_SIZE;

    draw_icon(skin, ICON_CHEVRON_LEFT, CHEVRON_SIZE, previous_x, icon_y, theme->colors.text_secondary);
    draw_text(skin->renderer, value, value_x, center_y - value->height / 2.0f, theme->colors.text_primary);
    draw_icon(skin, ICON_CHEVRON_RIGHT, CHEVRON_SIZE, next_x, icon_y, theme->colors.text_secondary);
}
