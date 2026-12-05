#include "ui/components/footer.h"

#include "ui/draw.h"
#include "ui/layout.h"

#define GLYPH_SIZE 28
#define GLYPH_FONT_SIZE 15
#define GLYPH_GAP 8
#define LABEL_FONT_SIZE 16
#define HINT_GAP 28

/** Extra margin around a hint that still counts as touching it. */
#define TOUCH_PADDING 10

// Order of the hints, from left to right
static const Action HINT_ACTIONS[FOOTER_HINT_COUNT] = {
    ACTION_CONFIRM,
    ACTION_BACK,
    ACTION_MENU,
    ACTION_QUICK,
    ACTION_SCREEN_OFF,
    ACTION_QUIT,
};

// Switch button names, shown on desktop too so that the simulator matches the console
static const char *const HINT_GLYPHS[FOOTER_HINT_COUNT] = {
    "A",
    "B",
    "X",
    "Y",
    "−",
    "+",
};

/**
 * @brief Gets the label of a hint.
 * @param labels Labels of the changing buttons.
 * @param index Index of the hint.
 * @return The label, FOOTER_NO_LABEL to hide the hint.
 */
static StringId get_label(const FooterLabels *labels, int index) {
    switch (HINT_ACTIONS[index]) {
    case ACTION_CONFIRM: return labels->confirm;
    case ACTION_BACK: return labels->back;
    case ACTION_MENU: return labels->menu;
    case ACTION_QUICK: return labels->quick;
    case ACTION_SCREEN_OFF: return STR_HINT_SCREEN_OFF;
    case ACTION_QUIT: return STR_HINT_QUIT;
    default: return FOOTER_NO_LABEL;
    }
}

/**
 * @brief Places the hints from the right edge of the screen and stores their touch areas.
 * @param footer Footer to lay out.
 */
static void layout_hints(Footer *footer) {
    float right = SCREEN_WIDTH - LAYOUT_SCREEN_MARGIN;
    float top = SCREEN_HEIGHT - FOOTER_HEIGHT;

    for (int index = FOOTER_HINT_COUNT - 1; index >= 0; index--) {
        FooterHint *hint = &footer->hints[index];
        if (!hint->is_visible) continue;

        float width = GLYPH_SIZE + GLYPH_GAP + hint->label.width;
        float left = right - width;
        hint->touch_area = (SDL_FRect){
            left - TOUCH_PADDING,
            top,
            width + TOUCH_PADDING * 2,
            FOOTER_HEIGHT,
        };
        right = left - HINT_GAP;
    }
}

/**
 * @brief Renders the glyphs and labels of every hint, then lays them out.
 * @param footer Footer to render.
 * @param skin Skin providing the fonts.
 */
static void render_hints(Footer *footer, Skin *skin) {
    TTF_Font *glyph_font = skin_get_font(skin, GLYPH_FONT_SIZE, true);
    TTF_Font *label_font = skin_get_font(skin, LABEL_FONT_SIZE, false);

    for (int index = 0; index < FOOTER_HINT_COUNT; index++) {
        FooterHint *hint = &footer->hints[index];
        StringId label = get_label(&footer->labels, index);

        hint->action = HINT_ACTIONS[index];
        hint->is_visible = label != FOOTER_NO_LABEL;
        if (!hint->is_visible) {
            text_texture_destroy(&hint->glyph);
            text_texture_destroy(&hint->label);
            continue;
        }

        text_texture_set(&hint->glyph, skin->renderer, glyph_font, HINT_GLYPHS[index], 0);
        text_texture_set(&hint->label, skin->renderer, label_font, i18n_get(label), 0);
    }

    layout_hints(footer);
}

/**
 * @brief Checks whether two sets of labels are the same.
 * @param first First set.
 * @param second Second set.
 * @return true if every label is the same.
 */
static bool is_same_labels(const FooterLabels *first, const FooterLabels *second) {
    return first->confirm == second->confirm
        && first->back == second->back
        && first->menu == second->menu
        && first->quick == second->quick;
}

void footer_init(Footer *footer, Skin *skin, const FooterLabels *labels) {
    *footer = (Footer){ 0 };
    footer->labels = *labels;
    render_hints(footer, skin);
}

void footer_destroy(Footer *footer) {
    for (int index = 0; index < FOOTER_HINT_COUNT; index++) {
        text_texture_destroy(&footer->hints[index].glyph);
        text_texture_destroy(&footer->hints[index].label);
    }
}

void footer_set_labels(Footer *footer, Skin *skin, const FooterLabels *labels) {
    if (is_same_labels(&footer->labels, labels)) return;

    footer->labels = *labels;
    render_hints(footer, skin);
}

void footer_refresh_texts(Footer *footer, Skin *skin) {
    render_hints(footer, skin);
}

Action footer_hit_test(const Footer *footer, float x, float y) {
    SDL_FPoint point = { x, y };

    for (int index = 0; index < FOOTER_HINT_COUNT; index++) {
        const FooterHint *hint = &footer->hints[index];
        if (hint->is_visible && SDL_PointInFRect(&point, &hint->touch_area)) return hint->action;
    }

    return ACTION_COUNT;
}

void footer_draw(const Footer *footer, Skin *skin, const Theme *theme) {
    float center_y = SCREEN_HEIGHT - FOOTER_HEIGHT / 2.0f;

    for (int index = 0; index < FOOTER_HINT_COUNT; index++) {
        const FooterHint *hint = &footer->hints[index];
        if (!hint->is_visible) continue;

        float left = hint->touch_area.x + TOUCH_PADDING;
        SDL_FRect circle = { left, center_y - GLYPH_SIZE / 2.0f, GLYPH_SIZE, GLYPH_SIZE };
        draw_rounded_rect(skin, circle, GLYPH_SIZE / 2, theme->colors.inverse_background);

        float glyph_x = circle.x + (GLYPH_SIZE - hint->glyph.width) / 2.0f;
        draw_text(skin->renderer, &hint->glyph, glyph_x, center_y - hint->glyph.height / 2.0f, theme->colors.inverse_text);

        float label_x = circle.x + GLYPH_SIZE + GLYPH_GAP;
        draw_text(skin->renderer, &hint->label, label_x, center_y - hint->label.height / 2.0f, theme->colors.text_secondary);
    }
}
