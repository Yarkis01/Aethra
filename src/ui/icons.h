#ifndef AETHRA_UI_ICONS_H
#define AETHRA_UI_ICONS_H

#include <SDL.h>

/**
 * @brief Icons of the interface, drawn from the SVG paths of the design canvas.
 */
typedef enum {
    /** Logo of Aethra, keeps its own colors instead of being tinted. */
    ICON_LOGO,
    ICON_WIFI,
    ICON_WIFI_OFF,
    /** Outline of the battery, the level is drawn on top of it. */
    ICON_BATTERY,
    ICON_TAB_SETTINGS,
    ICON_TAB_SYSTEM,
    ICON_TAB_HOMEBREW,
    ICON_TAB_TRANSFERS,
    ICON_TRANSFER_UMS,
    ICON_USB,
    /** Arrow leaving a frame: the action closes Aethra. */
    ICON_EXIT,
    ICON_EDIT,
    ICON_CHOICE,
    ICON_ARROW_UP,
    ICON_ARROW_DOWN,
    ICON_INFO,
    ICON_INSTALL,
    ICON_CHECK,
    ICON_CHEVRON_UP,
    ICON_CHEVRON_DOWN,
    ICON_CHEVRON_LEFT,
    ICON_CHEVRON_RIGHT,
    ICON_POWER_OFF,
    ICON_RESTART,
    ICON_REBOOT_HEKATE,
    ICON_PLAY,
    ICON_STAR,
    ICON_ADD_TO_HOME,
    ICON_WARNING,
    ICON_IMAGE,
    ICON_EYE,
    ICON_EYE_OFF,
    ICON_TRASH,
    /** Shape of a microSD card, filled; drawn twice to show how full it is. */
    ICON_SD_CARD,
    /** Body of a memory chip, filled. */
    ICON_CHIP_BODY,
    /** Pins of a memory chip. */
    ICON_CHIP_PINS,
    /** Console drawing, layer of the shells. */
    ICON_CONSOLE_BODY,
    /** Console drawing, layer of the screen and the button wells. */
    ICON_CONSOLE_WELLS,
    /** Console drawing, layer of the outlines. */
    ICON_CONSOLE_OUTLINE,
    ICON_COUNT
} IconId;

/** Inner area of the battery outline filled by the level, in viewBox units. */
#define ICON_BATTERY_LEVEL_X 4.0f
#define ICON_BATTERY_LEVEL_Y 10.0f
#define ICON_BATTERY_LEVEL_WIDTH 15.0f
#define ICON_BATTERY_LEVEL_HEIGHT 4.0f

/**
 * @brief Rasterizes an icon into a texture. Icons are white so that they can be tinted when drawn.
 * @param renderer Renderer owning the texture.
 * @param icon Icon to render.
 * @param height Height of the texture, in pixels; the width follows the proportions of the icon.
 * @return The texture, or NULL on failure. Must be destroyed with SDL_DestroyTexture().
 */
SDL_Texture *icons_render(SDL_Renderer *renderer, IconId icon, int height);

/**
 * @brief Gets the width of an icon rendered at a given height.
 * @param icon Icon to measure.
 * @param height Height of the icon, in pixels.
 * @return The width, in pixels.
 */
int icons_get_width(IconId icon, int height);

/**
 * @brief Gets the scale between the viewBox units of an icon and the pixels of its texture.
 * @param icon Icon to measure.
 * @param height Height of the icon, in pixels.
 * @return Number of pixels per viewBox unit.
 */
float icons_get_scale(IconId icon, int height);

#endif
