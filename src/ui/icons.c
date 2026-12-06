#include "ui/icons.h"

#include <stdio.h>

#include <SDL_image.h>

#include "shared/logger.h"

#define ICON_SVG_MAX_LENGTH 2048

/**
 * @brief Source of an icon: its viewBox and the SVG elements drawn inside it.
 */
typedef struct {
    int view_width;
    int view_height;
    /** Stroke width in viewBox units, 0 when the elements set their own style. */
    float stroke_width;
    const char *body;
} IconSource;

// Paths copied from the design canvas; stroked icons are white so that they can be tinted
static const IconSource SOURCES[ICON_COUNT] = {
    [ICON_LOGO] = {
        48, 48, 0.0f,
        "<path d='M10 40 L24 8 L38 40' fill='none' stroke='#EEF1F5' stroke-width='6.5' stroke-linejoin='miter'/>"
        "<path d='M1 32 Q24 21 47 32' fill='none' stroke='#2BD4E6' stroke-width='5' stroke-linecap='round'/>",
    },
    [ICON_WIFI] = {
        24, 24, 2.0f,
        "<path d='M2 9a15 15 0 0 1 20 0M5 12.5a10 10 0 0 1 14 0M8.5 16a5 5 0 0 1 7 0M12 19.5h.01'/>",
    },
    [ICON_WIFI_OFF] = {
        24, 24, 2.0f,
        "<path d='M2 9a15 15 0 0 1 20 0M5 12.5a10 10 0 0 1 14 0M8.5 16a5 5 0 0 1 7 0M12 19.5h.01M3 3l18 18'/>",
    },
    [ICON_BATTERY] = {
        26, 24, 2.0f,
        "<rect x='2' y='7' width='19' height='10' rx='2.5'/><path d='M24 10.5v3'/>",
    },
    [ICON_TAB_SETTINGS] = {
        24, 24, 1.8f,
        "<circle cx='12' cy='12' r='3'/>"
        "<path d='M12 2v3M12 19v3M2 12h3M19 12h3M4.9 4.9 7 7M17 17l2.1 2.1M4.9 19.1 7 17M17 7l2.1-2.1'/>",
    },
    [ICON_TAB_SYSTEM] = {
        24, 24, 1.8f,
        "<rect x='3' y='4' width='18' height='14' rx='2'/><path d='M7 9h4M7 13h7'/>",
    },
    [ICON_TAB_HOMEBREW] = {
        24, 24, 1.8f,
        "<path d='M12 3 3 7.5v9L12 21l9-4.5v-9z'/><path d='M3 7.5 12 12l9-4.5M12 12v9'/>",
    },
    [ICON_TAB_TRANSFERS] = {
        24, 24, 1.8f,
        "<path d='M8 7h11M15 3l4 4-4 4M16 17H5M9 13l-4 4 4 4' stroke-linejoin='round'/>",
    },
    [ICON_TRANSFER_UMS] = { 24, 24, 2.0f, "<path d='M3 12a9 9 0 1 0 3-6.7M3 4v5h5M12 8v4l3 2'/>" },
    [ICON_USB] = {
        24, 24, 2.0f,
        "<path d='M12 3v15M9.5 5.5 12 3l2.5 2.5M12 15l-5-3V9M12 13l5-3V7.5'/><circle cx='12' cy='19.5' r='1.5'/>"
        "<circle cx='7' cy='7.5' r='1.5'/><rect x='15.5' y='4.5' width='3' height='3'/>",
    },
    [ICON_EXIT] = { 24, 24, 2.0f, "<path d='M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4M16 17l5-5-5-5M21 12H9'/>" },
    [ICON_CHECK] = { 24, 24, 2.5f, "<path d='m5 12 5 5 9-10'/>" },
    [ICON_EDIT] = { 24, 24, 2.0f, "<path d='M4 20h4L19 9l-4-4L4 16zM13 7l4 4'/>" },
    [ICON_CHOICE] = { 24, 24, 2.0f, "<path d='m8 9 4-4 4 4M8 15l4 4 4-4'/>" },
    [ICON_ARROW_UP] = { 24, 24, 2.2f, "<path d='M12 20V6M6 12l6-6 6 6'/>" },
    [ICON_ARROW_DOWN] = { 24, 24, 2.2f, "<path d='M12 4v14M6 12l6 6 6-6'/>" },
    [ICON_INFO] = { 24, 24, 2.0f, "<circle cx='12' cy='12' r='9'/><path d='M12 11v5M12 8h.01'/>" },
    [ICON_INSTALL] = { 24, 24, 2.2f, "<path d='M12 3v11M7 9l5 5 5-5M4 17v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2'/>" },
    [ICON_CHEVRON_UP] = { 24, 24, 2.0f, "<path d='m6 15 6-6 6 6'/>" },
    [ICON_CHEVRON_DOWN] = { 24, 24, 2.0f, "<path d='m6 9 6 6 6-6'/>" },
    [ICON_CHEVRON_LEFT] = { 24, 24, 2.0f, "<path d='m15 5-7 7 7 7'/>" },
    [ICON_CHEVRON_RIGHT] = { 24, 24, 2.0f, "<path d='m9 5 7 7-7 7'/>" },
    [ICON_POWER_OFF] = { 24, 24, 2.0f, "<path d='M12 3v9'/><path d='M6.3 6.8a8 8 0 1 0 11.4 0'/>" },
    [ICON_RESTART] = { 24, 24, 2.0f, "<path d='M20 12a8 8 0 1 1-2.3-5.7'/><path d='M20 4v5h-5'/>" },
    [ICON_PLAY] = { 24, 24, 2.0f, "<path d='M8 5.5v13l10.5-6.5z' stroke-linejoin='round'/>" },
    [ICON_STAR] = {
        24, 24, 2.0f,
        "<path d='M12 3.5l2.6 5.3 5.9.9-4.3 4.1 1 5.8-5.2-2.7-5.2 2.7 1-5.8-4.3-4.1 5.9-.9z' stroke-linejoin='round'/>",
    },
    [ICON_ADD_TO_HOME] = {
        24, 24, 2.0f,
        "<rect x='3' y='3' width='7' height='7' rx='1.5'/><rect x='14' y='3' width='7' height='7' rx='1.5'/>"
        "<rect x='3' y='14' width='7' height='7' rx='1.5'/><path d='M17.5 14v7M14 17.5h7'/>",
    },
    [ICON_WARNING] = { 24, 24, 2.0f, "<path d='M12 3 2 20h20z' stroke-linejoin='round'/><path d='M12 10v4M12 17h.01'/>" },
    [ICON_IMAGE] = {
        24, 24, 1.8f,
        "<rect x='3' y='4' width='18' height='16' rx='2'/><circle cx='9' cy='10' r='1.8'/><path d='m4 18 5-5 4 4 3-3 4 4'/>",
    },
    [ICON_EYE] = { 24, 24, 2.0f, "<path d='M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z'/><circle cx='12' cy='12' r='3'/>" },
    [ICON_EYE_OFF] = {
        24, 24, 2.0f,
        "<path d='M2 12s3.6-7 10-7 10 7 10 7-3.6 7-10 7S2 12 2 12z'/><circle cx='12' cy='12' r='3'/><path d='m3 3 18 18'/>",
    },
    [ICON_TRASH] = {
        24, 24, 2.0f,
        "<path d='M4 7h16M10 3h4M6 7l1 12.5A1.5 1.5 0 0 0 8.5 21h7a1.5 1.5 0 0 0 1.5-1.5L18 7' stroke-linejoin='round'/>"
        "<path d='M10 11v6M14 11v6'/>",
    },
    [ICON_REBOOT_HEKATE] = {
        24, 24, 2.0f,
        "<rect x='3' y='4' width='18' height='14' rx='2'/><path d='M8 21h8M9 9l3 3-3 3M13 15h3'/>",
    },
    [ICON_SD_CARD] = {
        80, 100, 0.0f,
        "<path d='M10 4 H56 V20 L66 30 V44 L62 48 V90 Q62 96 56 96 H10 Q4 96 4 90 V10 Q4 4 10 4 Z' fill='#FFFFFF' stroke='none'/>",
    },
    [ICON_CHIP_BODY] = {
        80, 100, 0.0f,
        "<rect x='14' y='24' width='52' height='52' rx='8' fill='#FFFFFF' stroke='none'/>",
    },
    [ICON_CHIP_PINS] = {
        80, 100, 5.0f,
        "<path d='M24 24 V16 M34 24 V16 M46 24 V16 M56 24 V16 M24 76 V84 M34 76 V84 M46 76 V84 M56 76 V84 "
        "M14 34 H6 M14 46 H6 M14 58 H6 M14 68 H6 M66 34 H74 M66 46 H74 M66 58 H74 M66 68 H74'/>",
    },
    [ICON_CONSOLE_BODY] = {
        304, 118, 0.0f,
        "<g fill='#FFFFFF' stroke='none'>"
        "<path d='M60 3 H30 A27 27 0 0 0 3 30 V88 A27 27 0 0 0 30 115 H60 Z'/>"
        "<path d='M244 3 H274 A27 27 0 0 1 301 30 V88 A27 27 0 0 1 274 115 H244 Z'/>"
        "<rect x='60' y='3' width='184' height='112'/>"
        "</g>",
    },
    [ICON_CONSOLE_WELLS] = {
        304, 118, 0.0f,
        "<g fill='#FFFFFF' stroke='none'>"
        "<rect x='69' y='11' width='166' height='96' rx='4'/>"
        "<circle cx='31' cy='34' r='11'/><circle cx='273' cy='80' r='11'/>"
        "<circle cx='31' cy='64' r='4'/><circle cx='31' cy='84' r='4'/><circle cx='21' cy='74' r='4'/><circle cx='41' cy='74' r='4'/>"
        "<circle cx='273' cy='24' r='4'/><circle cx='273' cy='44' r='4'/><circle cx='263' cy='34' r='4'/><circle cx='283' cy='34' r='4'/>"
        "</g>",
    },
    [ICON_CONSOLE_OUTLINE] = {
        304, 118, 1.5f,
        "<path d='M60 3 H30 A27 27 0 0 0 3 30 V88 A27 27 0 0 0 30 115 H60 Z'/>"
        "<path d='M244 3 H274 A27 27 0 0 1 301 30 V88 A27 27 0 0 1 274 115 H244 Z'/>"
        "<rect x='60' y='3' width='184' height='112'/>"
        "<circle cx='31' cy='34' r='11'/><circle cx='273' cy='80' r='11'/>"
        "<circle cx='31' cy='64' r='4'/><circle cx='31' cy='84' r='4'/><circle cx='21' cy='74' r='4'/><circle cx='41' cy='74' r='4'/>"
        "<circle cx='273' cy='24' r='4'/><circle cx='273' cy='44' r='4'/><circle cx='263' cy='34' r='4'/><circle cx='283' cy='34' r='4'/>",
    },
};

int icons_get_width(IconId icon, int height) {
    const IconSource *source = &SOURCES[icon];
    return (height * source->view_width + source->view_height / 2) / source->view_height;
}

float icons_get_scale(IconId icon, int height) {
    return (float)height / (float)SOURCES[icon].view_height;
}

SDL_Texture *icons_render(SDL_Renderer *renderer, IconId icon, int height) {
    if (icon < 0 || icon >= ICON_COUNT) return NULL;

    const IconSource *source = &SOURCES[icon];
    char svg[ICON_SVG_MAX_LENGTH];
    // width and height set the raster size, the viewBox scales the paths to it
    int length = snprintf(
        svg,
        sizeof(svg),
        "<svg xmlns='http://www.w3.org/2000/svg' width='%d' height='%d' viewBox='0 0 %d %d' "
        "fill='none' stroke='#FFFFFF' stroke-width='%.2f' stroke-linecap='round' stroke-linejoin='round'>%s</svg>",
        icons_get_width(icon, height),
        height,
        source->view_width,
        source->view_height,
        source->stroke_width,
        source->body
    );
    if (length <= 0 || length >= (int)sizeof(svg)) return NULL;

    SDL_RWops *stream = SDL_RWFromConstMem(svg, length);
    if (stream == NULL) return NULL;

    SDL_Surface *surface = IMG_LoadSVG_RW(stream);
    SDL_RWclose(stream);
    if (surface == NULL) {
        LOG_ERROR("Cannot render icon %d: %s", icon, IMG_GetError());
        return NULL;
    }

    SDL_Texture *texture = SDL_CreateTextureFromSurface(renderer, surface);
    SDL_FreeSurface(surface);
    if (texture != NULL) SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);

    return texture;
}
