#include "ui/theme.h"

#include <stdbool.h>
#include <stddef.h>

#include "shared/math_utils.h"

#define THEME_TRANSITION_SPEED 10.0f

/** Number of colors in a palette, the transition walks through them as an array. */
#define THEME_COLOR_COUNT (sizeof(ThemeColors) / sizeof(SDL_Color))

_Static_assert(sizeof(ThemeColors) % sizeof(SDL_Color) == 0, "ThemeColors must only contain SDL_Color members");

// Values shared with the design canvas, keep both in sync
static const ThemeColors PALETTES[THEME_MODE_COUNT] = {
    [THEME_MODE_DARK] = {
        .background = { 0x0F, 0x11, 0x15, 0xFF },
        .surface = { 0x1B, 0x1F, 0x27, 0xFF },
        .surface_raised = { 0x2A, 0x30, 0x3B, 0xFF },
        .line = { 0x2A, 0x30, 0x3B, 0xFF },
        .field = { 0x35, 0x3C, 0x49, 0xFF },
        .text_primary = { 0xEE, 0xF1, 0xF5, 0xFF },
        .text_secondary = { 0x8A, 0x93, 0xA0, 0xFF },
        .accent = { 0x2B, 0xD4, 0xE6, 0xFF },
        .accent_soft = { 0x12, 0x3A, 0x40, 0xFF },
        .on_accent = { 0x0F, 0x11, 0x15, 0xFF },
        .accent_muted = { 0x1E, 0x6E, 0x78, 0xFF },
        .success = { 0x5F, 0xD6, 0x8A, 0xFF },
        .success_soft = { 0x16, 0x32, 0x1F, 0xFF },
        .warning = { 0xF5, 0xB6, 0x42, 0xFF },
        .warning_soft = { 0x3A, 0x2A, 0x10, 0xFF },
        .danger = { 0xFF, 0x7A, 0x7A, 0xFF },
        .inverse_background = { 0xEE, 0xF1, 0xF5, 0xFF },
        .inverse_text = { 0x0F, 0x11, 0x15, 0xFF },
        .scrim = { 0x05, 0x06, 0x08, 0xB8 },
        .shadow = { 0x00, 0x00, 0x00, 0x80 },
    },
    [THEME_MODE_OLED] = {
        .background = { 0x00, 0x00, 0x00, 0xFF },
        .surface = { 0x11, 0x13, 0x17, 0xFF },
        .surface_raised = { 0x1E, 0x22, 0x29, 0xFF },
        .line = { 0x1E, 0x22, 0x29, 0xFF },
        .field = { 0x2A, 0x30, 0x3B, 0xFF },
        .text_primary = { 0xEE, 0xF1, 0xF5, 0xFF },
        .text_secondary = { 0x8A, 0x93, 0xA0, 0xFF },
        .accent = { 0x2B, 0xD4, 0xE6, 0xFF },
        .accent_soft = { 0x0E, 0x2E, 0x33, 0xFF },
        .on_accent = { 0x00, 0x00, 0x00, 0xFF },
        .accent_muted = { 0x1A, 0x5F, 0x68, 0xFF },
        .success = { 0x5F, 0xD6, 0x8A, 0xFF },
        .success_soft = { 0x10, 0x26, 0x17, 0xFF },
        .warning = { 0xF5, 0xB6, 0x42, 0xFF },
        .warning_soft = { 0x2E, 0x21, 0x0B, 0xFF },
        .danger = { 0xFF, 0x7A, 0x7A, 0xFF },
        .inverse_background = { 0xEE, 0xF1, 0xF5, 0xFF },
        .inverse_text = { 0x00, 0x00, 0x00, 0xFF },
        .scrim = { 0x00, 0x00, 0x00, 0xCC },
        .shadow = { 0x00, 0x00, 0x00, 0x80 },
    },
    [THEME_MODE_LIGHT] = {
        .background = { 0xEE, 0xF1, 0xF5, 0xFF },
        .surface = { 0xFF, 0xFF, 0xFF, 0xFF },
        .surface_raised = { 0xE3, 0xE7, 0xED, 0xFF },
        .line = { 0xE3, 0xE7, 0xED, 0xFF },
        .field = { 0xD3, 0xD9, 0xE1, 0xFF },
        .text_primary = { 0x14, 0x18, 0x21, 0xFF },
        .text_secondary = { 0x5B, 0x64, 0x70, 0xFF },
        .accent = { 0x0E, 0x7C, 0x8F, 0xFF },
        .accent_soft = { 0xD5, 0xF3, 0xF7, 0xFF },
        .on_accent = { 0xFF, 0xFF, 0xFF, 0xFF },
        .accent_muted = { 0x7F, 0xBE, 0xC8, 0xFF },
        .success = { 0x1E, 0x7A, 0x42, 0xFF },
        .success_soft = { 0xDD, 0xF3, 0xE5, 0xFF },
        .warning = { 0x7A, 0x4F, 0x00, 0xFF },
        .warning_soft = { 0xFF, 0xED, 0xC7, 0xFF },
        .danger = { 0xB4, 0x23, 0x18, 0xFF },
        .inverse_background = { 0x14, 0x18, 0x21, 0xFF },
        .inverse_text = { 0xFF, 0xFF, 0xFF, 0xFF },
        .scrim = { 0x14, 0x18, 0x21, 0x73 },
        .shadow = { 0x1B, 0x2A, 0x45, 0x30 },
    },
};

/**
 * @brief Checks that a mode names an existing palette.
 * @param mode Mode to check.
 * @return true if the mode is valid, false otherwise.
 */
static bool is_mode_valid(ThemeMode mode) {
    return mode >= 0 && mode < THEME_MODE_COUNT;
}

/**
 * @brief Moves one color channel toward a target value, by at least one unit so that it always converges.
 * @param channel Current value.
 * @param target Target value.
 * @param factor Interpolation factor.
 * @return The new value.
 */
static Uint8 blend_channel(Uint8 channel, Uint8 target, float factor) {
    if (channel == target) return target;

    Uint8 blended = (Uint8)(math_lerp(channel, target, factor) + 0.5f);
    if (blended != channel) return blended;

    return channel < target ? channel + 1 : channel - 1;
}

/**
 * @brief Moves one color toward a target color.
 * @param color Color to move.
 * @param target Target color.
 * @param factor Interpolation factor.
 */
static void blend_color(SDL_Color *color, SDL_Color target, float factor) {
    color->r = blend_channel(color->r, target.r, factor);
    color->g = blend_channel(color->g, target.g, factor);
    color->b = blend_channel(color->b, target.b, factor);
    color->a = blend_channel(color->a, target.a, factor);
}

void theme_init(Theme *theme, ThemeMode mode) {
    theme->mode = is_mode_valid(mode) ? mode : THEME_MODE_DARK;
    theme->colors = PALETTES[theme->mode];
}

void theme_set_mode(Theme *theme, ThemeMode mode) {
    if (!is_mode_valid(mode)) return;

    theme->mode = mode;
}

void theme_update(Theme *theme, float delta_time) {
    SDL_Color *colors = (SDL_Color *)&theme->colors;
    const SDL_Color *targets = (const SDL_Color *)&PALETTES[theme->mode];
    float factor = math_smooth_factor(THEME_TRANSITION_SPEED, delta_time);

    for (size_t index = 0; index < THEME_COLOR_COUNT; index++) {
        blend_color(&colors[index], targets[index], factor);
    }
}
