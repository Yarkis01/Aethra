#include "ui/components/tab_bar.h"

#include <math.h>

#include "platform/platform.h"
#include "shared/math_utils.h"
#include "ui/draw.h"
#include "ui/layout.h"

#define SHOULDER_WIDTH 44
#define SHOULDER_HEIGHT 30
#define SHOULDER_FONT_SIZE 15
#define SHOULDER_GAP 16

#define TAB_HEIGHT 48
#define TAB_ICON_SIZE 22
#define TAB_ICON_GAP 10
#define TAB_FONT_SIZE 18
#define ACTIVE_PADDING 24
#define INACTIVE_PADDING 20
#define TAB_GAP 10

/** Opacity of the first and second neighbours of the active tab. */
#define NEAR_NEIGHBOUR_OPACITY 0.75f
#define FAR_NEIGHBOUR_OPACITY 0.35f

/** Distance over which a tab fades out before it wraps to the other side of the carousel. */
#define WRAP_FADE_DISTANCE 0.5f

/** Tabs fainter than this cannot be touched. */
#define MIN_TOUCH_OPACITY 0.2f

/** Spring of the carousel: a little less damped than critical, so that the tabs settle with a small overshoot. */
#define SPRING_STIFFNESS 260.0f
#define SPRING_DAMPING 24.0f
#define SPRING_STEP (1.0f / 240.0f)
#define SPRING_REST 0.001f

/** Time the glow of a pressed shoulder takes to fade, in seconds, and how much the shoulder shrinks under the press. */
#define SHOULDER_GLOW_DURATION 0.25f
#define SHOULDER_PRESS_SCALE 0.12f

/** Tabs closer than this to the center are drawn as the active tab. */
#define ACTIVE_DISTANCE 0.5f

/**
 * @brief Wraps an integer into [0, count).
 * @param value Value to wrap.
 * @param count Size of the range.
 * @return The wrapped value.
 */
static int wrap_index(int value, int count) {
    int wrapped = value % count;
    return wrapped < 0 ? wrapped + count : wrapped;
}

/**
 * @brief Gets the signed distance of a tab from the center of the carousel, wrapped to the closest side.
 * @param bar Tab bar.
 * @param index Index of the tab.
 * @return Distance in tabs, between -count/2 and count/2.
 */
static float get_offset(const TabBar *bar, int index) {
    float half = bar->item_count / 2.0f;
    float offset = fmodf(index - bar->scroll, (float)bar->item_count);
    if (offset < -half) offset += bar->item_count;
    if (offset >= half) offset -= bar->item_count;

    return offset;
}

/**
 * @brief Gets the opacity of a tab from its distance to the center.
 * @param bar Tab bar.
 * @param offset Distance of the tab, in tabs.
 * @return Opacity between 0 and 1.
 */
static float get_opacity(const TabBar *bar, float offset) {
    float distance = fabsf(offset);
    float opacity = distance <= 1.0f
        ? math_lerp(1.0f, NEAR_NEIGHBOUR_OPACITY, distance)
        : math_lerp(NEAR_NEIGHBOUR_OPACITY, FAR_NEIGHBOUR_OPACITY, math_clamp(distance - 1.0f, 0.0f, 1.0f));

    // Fade out before reaching the point where the tab jumps to the other side
    float distance_to_wrap = bar->item_count / 2.0f - distance;
    return opacity * math_clamp(distance_to_wrap / WRAP_FADE_DISTANCE, 0.0f, 1.0f);
}

/**
 * @brief Gets the width of a tab drawn as the active one.
 * @param item Tab to measure.
 * @return Width of its pill, in pixels.
 */
static float get_active_width(const TabBarItem *item) {
    return ACTIVE_PADDING * 2 + TAB_ICON_SIZE + TAB_ICON_GAP + item->bold.width;
}

/**
 * @brief Gets the area of the middle of the bar, between the L and R shoulders.
 * @param bar Tab bar.
 * @return The area.
 */
static SDL_FRect get_tabs_area(const TabBar *bar) {
    float left = LAYOUT_SCREEN_MARGIN + SHOULDER_WIDTH + SHOULDER_GAP;
    float right = SCREEN_WIDTH - LAYOUT_SCREEN_MARGIN - SHOULDER_WIDTH - SHOULDER_GAP;
    return (SDL_FRect){ left, bar->top, right - left, TAB_BAR_HEIGHT };
}

/**
 * @brief Gets the rectangle of the L or R shoulder.
 * @param bar Tab bar.
 * @param is_next true for R, false for L.
 * @return The rectangle.
 */
static SDL_FRect get_shoulder_rect(const TabBar *bar, bool is_next) {
    float x = is_next ? SCREEN_WIDTH - LAYOUT_SCREEN_MARGIN - SHOULDER_WIDTH : LAYOUT_SCREEN_MARGIN;
    float y = bar->top + (TAB_BAR_HEIGHT - SHOULDER_HEIGHT) / 2.0f;
    return (SDL_FRect){ x, y, SHOULDER_WIDTH, SHOULDER_HEIGHT };
}

/**
 * @brief Renders the labels of every tab and the spacing that fits the widest one.
 * @param bar Tab bar.
 * @param skin Skin providing the fonts.
 */
static void render_texts(TabBar *bar, Skin *skin) {
    TTF_Font *regular = skin_get_font(skin, TAB_FONT_SIZE, false);
    TTF_Font *bold = skin_get_font(skin, TAB_FONT_SIZE, true);
    TTF_Font *shoulder = skin_get_font(skin, SHOULDER_FONT_SIZE, true);

    bar->spacing = 0.0f;
    for (int index = 0; index < bar->item_count; index++) {
        TabBarItem *item = &bar->items[index];
        const char *label = i18n_get(item->source.label);
        text_texture_set(&item->regular, skin->renderer, regular, label, 0);
        text_texture_set(&item->bold, skin->renderer, bold, label, 0);
        bar->spacing = fmaxf(bar->spacing, get_active_width(item) + TAB_GAP);
    }

    text_texture_set(&bar->previous_glyph, skin->renderer, shoulder, "L", 0);
    text_texture_set(&bar->next_glyph, skin->renderer, shoulder, "R", 0);
}

/**
 * @brief Draws the L or R shoulder.
 * @param bar Tab bar.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param is_next true for R, false for L.
 */
static void draw_shoulder(const TabBar *bar, Skin *skin, const Theme *theme, bool is_next) {
    SDL_FRect rect = get_shoulder_rect(bar, is_next);
    const TextTexture *glyph = is_next ? &bar->next_glyph : &bar->previous_glyph;

    // A press lights the shoulder in the accent color and pushes it in a little
    float glow = is_next ? bar->next_glow : bar->previous_glow;
    float shrink = glow * SHOULDER_PRESS_SCALE;
    SDL_FRect pressed = { rect.x + rect.w * shrink / 2.0f, rect.y + rect.h * shrink / 2.0f, rect.w * (1.0f - shrink), rect.h * (1.0f - shrink) };
    SDL_Color background = draw_blend(theme->colors.surface_raised, theme->colors.accent, glow);
    SDL_Color text = draw_blend(theme->colors.text_primary, theme->colors.on_accent, glow);

    draw_rounded_rect(skin, pressed, (int)(pressed.h / 2.0f + 0.5f), background);
    draw_text(
        skin->renderer,
        glyph,
        rect.x + (rect.w - glyph->width) / 2.0f,
        rect.y + (rect.h - glyph->height) / 2.0f,
        text
    );
}

/**
 * @brief Draws the pill behind the centered tab, as wide as the widest tab so that it keeps its size.
 * @param bar Tab bar.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_active_pill(const TabBar *bar, Skin *skin, const Theme *theme) {
    float width = bar->spacing - TAB_GAP;

    float center_x = SCREEN_WIDTH / 2.0f;
    SDL_FRect pill = { center_x - width / 2.0f, bar->top + (TAB_BAR_HEIGHT - TAB_HEIGHT) / 2.0f, width, TAB_HEIGHT };
    draw_rounded_rect(skin, pill, TAB_HEIGHT / 2, theme->colors.inverse_background);
}

/**
 * @brief Draws the icon and label of a tab, centered on its position in the carousel.
 * @param bar Tab bar.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 * @param index Index of the tab.
 */
static void draw_item(const TabBar *bar, Skin *skin, const Theme *theme, int index) {
    const TabBarItem *item = &bar->items[index];
    float offset = get_offset(bar, index);
    float opacity = get_opacity(bar, offset);
    if (opacity <= 0.0f) return;

    float distance = fabsf(offset);
    const TextTexture *label = distance < ACTIVE_DISTANCE ? &item->bold : &item->regular;
    // The color turns to the pill text color as the tab reaches the center
    float activeness = math_clamp(1.0f - distance, 0.0f, 1.0f);
    SDL_Color color = draw_fade(draw_blend(theme->colors.text_primary, theme->colors.inverse_text, activeness), opacity);

    float content_width = TAB_ICON_SIZE + TAB_ICON_GAP + label->width;
    float left = SCREEN_WIDTH / 2.0f + offset * bar->spacing - content_width / 2.0f;
    float center_y = bar->top + TAB_BAR_HEIGHT / 2.0f;

    draw_icon(skin, item->source.icon, TAB_ICON_SIZE, left, center_y - TAB_ICON_SIZE / 2.0f, color);
    draw_text(skin->renderer, label, left + TAB_ICON_SIZE + TAB_ICON_GAP, center_y - label->height / 2.0f, color);
}

void tab_bar_init(TabBar *bar, Skin *skin, float top, const TabBarSource *sources, int count, int active_index) {
    *bar = (TabBar){ 0 };
    bar->top = top;
    bar->item_count = count < TAB_BAR_MAX_TABS ? count : TAB_BAR_MAX_TABS;
    for (int index = 0; index < bar->item_count; index++) {
        bar->items[index].source = sources[index];
    }

    bar->target_position = wrap_index(active_index, bar->item_count);
    bar->scroll = (float)bar->target_position;
    render_texts(bar, skin);
}

void tab_bar_destroy(TabBar *bar) {
    for (int index = 0; index < bar->item_count; index++) {
        text_texture_destroy(&bar->items[index].regular);
        text_texture_destroy(&bar->items[index].bold);
    }

    text_texture_destroy(&bar->previous_glyph);
    text_texture_destroy(&bar->next_glyph);
}

void tab_bar_refresh_texts(TabBar *bar, Skin *skin) {
    render_texts(bar, skin);
}

void tab_bar_move(TabBar *bar, int delta) {
    bar->target_position += delta;
    if (delta < 0) bar->previous_glow = 1.0f;
    if (delta > 0) bar->next_glow = 1.0f;
}

int tab_bar_get_active(const TabBar *bar) {
    return wrap_index(bar->target_position, bar->item_count);
}

void tab_bar_update(TabBar *bar, float delta_time, bool is_animated) {
    float fade = delta_time / SHOULDER_GLOW_DURATION;
    bar->previous_glow = is_animated ? fmaxf(bar->previous_glow - fade, 0.0f) : 0.0f;
    bar->next_glow = is_animated ? fmaxf(bar->next_glow - fade, 0.0f) : 0.0f;

    float target = (float)bar->target_position;
    if (!is_animated) {
        bar->scroll = target;
        bar->velocity = 0.0f;
        return;
    }

    // Small fixed steps keep the spring stable whatever the frame rate
    for (float remaining = delta_time; remaining > 0.0f; remaining -= SPRING_STEP) {
        float step = fminf(remaining, SPRING_STEP);
        bar->velocity += ((target - bar->scroll) * SPRING_STIFFNESS - bar->velocity * SPRING_DAMPING) * step;
        bar->scroll += bar->velocity * step;
    }

    if (fabsf(target - bar->scroll) < SPRING_REST && fabsf(bar->velocity) < SPRING_REST) {
        bar->scroll = target;
        bar->velocity = 0.0f;
    }
}

int tab_bar_hit_test(const TabBar *bar, float x, float y) {
    SDL_FPoint point = { x, y };
    SDL_FRect previous = get_shoulder_rect(bar, false);
    SDL_FRect next = get_shoulder_rect(bar, true);
    if (SDL_PointInFRect(&point, &previous)) return -1;
    if (SDL_PointInFRect(&point, &next)) return 1;

    if (y < bar->top || y > bar->top + TAB_BAR_HEIGHT) return 0;

    for (int index = 0; index < bar->item_count; index++) {
        float offset = get_offset(bar, index);
        if (get_opacity(bar, offset) < MIN_TOUCH_OPACITY) continue;

        float center_x = SCREEN_WIDTH / 2.0f + offset * bar->spacing;
        if (fabsf(x - center_x) <= bar->spacing / 2.0f) return (int)roundf(offset);
    }

    return 0;
}

void tab_bar_draw(const TabBar *bar, Skin *skin, const Theme *theme) {
    draw_shoulder(bar, skin, theme, false);
    draw_shoulder(bar, skin, theme, true);

    SDL_FRect area = get_tabs_area(bar);
    SDL_Rect clip = { (int)area.x, (int)area.y, (int)area.w, (int)area.h };
    SDL_RenderSetClipRect(skin->renderer, &clip);

    draw_active_pill(bar, skin, theme);
    for (int index = 0; index < bar->item_count; index++) {
        draw_item(bar, skin, theme, index);
    }

    SDL_RenderSetClipRect(skin->renderer, NULL);
}
