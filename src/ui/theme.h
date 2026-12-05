#ifndef AETHRA_UI_THEME_H
#define AETHRA_UI_THEME_H

#include <SDL.h>

/** Corner radius of panels and dialogs, in pixels. */
#define THEME_RADIUS_PANEL 12

/** Corner radius of the elements placed inside a panel (rows, fields, inner boxes), in pixels. */
#define THEME_RADIUS_INNER 8

/** Corner radius of small elements (segments of a selector), in pixels. */
#define THEME_RADIUS_SMALL 6

/** Corner radius of app and game icons of 64 pixels and more. */
#define THEME_RADIUS_ICON 16

/** Corner radius of app and game icons of 48 pixels and less. */
#define THEME_RADIUS_ICON_SMALL 10

/** Width of the focus outline, in pixels. */
#define THEME_FOCUS_WIDTH 3

/**
 * @brief Available themes, in the order shown in the settings.
 */
typedef enum {
    THEME_MODE_DARK,
    THEME_MODE_OLED,
    THEME_MODE_LIGHT,
    THEME_MODE_COUNT
} ThemeMode;

/**
 * @brief Colors used by the user interface.
 *
 * Only SDL_Color members are allowed: the transition walks through them as an array.
 */
typedef struct {
    /** Background of the screen. */
    SDL_Color background;
    /** Background of the panels. */
    SDL_Color surface;
    /** Background of the elements inside a panel, and of the focused row. */
    SDL_Color surface_raised;
    /** Separators between rows. */
    SDL_Color line;
    /** Background of an editable field when its row is focused. */
    SDL_Color field;
    SDL_Color text_primary;
    SDL_Color text_secondary;
    /** Focus, selection and progress. */
    SDL_Color accent;
    /** Tinted background behind an accent element. */
    SDL_Color accent_soft;
    /** Text and icons drawn on the accent color. */
    SDL_Color on_accent;
    /** Bars of a chart that are not highlighted. */
    SDL_Color accent_muted;
    SDL_Color success;
    SDL_Color success_soft;
    SDL_Color warning;
    SDL_Color warning_soft;
    SDL_Color danger;
    /** Background of the button glyphs and toasts, the opposite of the screen background. */
    SDL_Color inverse_background;
    SDL_Color inverse_text;
    /** Layer drawn behind a dialog, its alpha gives the dimming strength. */
    SDL_Color scrim;
    /** Shadow color, its alpha gives the shadow strength. */
    SDL_Color shadow;
} ThemeColors;

/**
 * @brief Current theme. Colors blend smoothly toward the palette of the selected mode.
 */
typedef struct {
    ThemeMode mode;
    ThemeColors colors;
} Theme;

/**
 * @brief Initializes the theme with the palette of a mode, without transition.
 * @param theme Theme to initialize.
 * @param mode Initial mode, an invalid mode falls back to the dark theme.
 */
void theme_init(Theme *theme, ThemeMode mode);

/**
 * @brief Selects a mode, the colors then blend toward its palette.
 * @param theme Theme to change.
 * @param mode Mode to select, an invalid mode is ignored.
 */
void theme_set_mode(Theme *theme, ThemeMode mode);

/**
 * @brief Moves the current colors toward the palette of the selected mode.
 * @param theme Theme to update.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void theme_update(Theme *theme, float delta_time);

#endif
