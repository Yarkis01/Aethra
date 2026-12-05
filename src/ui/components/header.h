#ifndef AETHRA_UI_COMPONENTS_HEADER_H
#define AETHRA_UI_COMPONENTS_HEADER_H

#include <SDL.h>

#include "platform/platform.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Height of the header, at the top of every screen. */
#define HEADER_HEIGHT 72

/**
 * @brief Top bar: logo, launch mode, connection, battery and clock.
 */
typedef struct {
    PlatformStatus status;
    /** Time left before the status is read again, in seconds. */
    float refresh_timer;
    TextTexture title;
    TextTexture mode;
    TextTexture connection;
    TextTexture battery;
    TextTexture clock;
} Header;

/**
 * @brief Reads the status of the console and renders the texts.
 * @param header Header to initialize.
 * @param skin Skin providing the fonts.
 */
void header_init(Header *header, Skin *skin);

/**
 * @brief Releases the texts.
 * @param header Header to release.
 */
void header_destroy(Header *header);

/**
 * @brief Renders the texts again, after a language change.
 * @param header Header to refresh.
 * @param skin Skin providing the fonts.
 */
void header_refresh_texts(Header *header, Skin *skin);

/**
 * @brief Reads the status of the console from time to time and updates the texts that changed.
 * @param header Header to update.
 * @param skin Skin providing the fonts.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void header_update(Header *header, Skin *skin, float delta_time);

/**
 * @brief Draws the header at the top of the screen.
 * @param header Header to draw.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
void header_draw(const Header *header, Skin *skin, const Theme *theme);

#endif
