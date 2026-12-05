#ifndef AETHRA_FEATURES_HOMEBREW_ICON_PICKER_H
#define AETHRA_FEATURES_HOMEBREW_ICON_PICKER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL.h>

#include "ui/components/footer.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Most pictures listed, the homebrew's own icon included. */
#define ICON_PICKER_MAX_IMAGES 256

/** Longest path of a picture, terminator included. */
#define ICON_PICKER_PATH_LENGTH 256

/** Longest name shown under a picture, terminator included. */
#define ICON_PICKER_NAME_LENGTH 128

/** Side of the icon made from a picture, the size the HOME menu shows. */
#define ICON_PICKER_ICON_SIZE 256

/**
 * @brief A picture of the microSD, or the homebrew's own icon for the first one.
 */
typedef struct {
    /** Path to open the file on this platform, empty for the homebrew's own icon. */
    char path[ICON_PICKER_PATH_LENGTH];
    /** Path from the switch folder, as shown under the picture. */
    char name[ICON_PICKER_NAME_LENGTH];
    /** Square thumbnail, NULL until loaded or when the file cannot be read. */
    SDL_Texture *thumbnail;
    bool is_loaded;
    TextTexture caption;
} IconPickerImage;

/**
 * @brief What the picker asks the customization page to do after an input.
 */
typedef enum {
    ICON_PICKER_REQUEST_NONE,
    /** B: back to the customization page, nothing chosen. */
    ICON_PICKER_REQUEST_BACK,
    /** A or a tap: the focused picture is chosen, see icon_picker_get_chosen_path(). */
    ICON_PICKER_REQUEST_CHOOSE,
} IconPickerRequest;

/**
 * @brief Page listing the JPG and PNG pictures of the switch folder, to choose the icon of a forwarder.
 */
typedef struct {
    bool is_open;
    IconPickerImage *images;
    int image_count;
    int focused_index;
    /** Vertical scroll of the grid, animated toward scroll_target. */
    float scroll;
    float scroll_target;
    /** Next picture whose thumbnail is loaded; they load one per frame so that the page opens at once. */
    int next_thumbnail;
    /** Thumbnail of the homebrew's own icon; not owned by the picker. */
    SDL_Texture *original_icon;

    char app_name[ICON_PICKER_NAME_LENGTH];
    TextTexture breadcrumb_root;
    TextTexture breadcrumb_app;
    TextTexture breadcrumb_customize;
    TextTexture breadcrumb_page;
    TextTexture title;
    TextTexture count;
    TextTexture hint;
} IconPicker;

/**
 * @brief Lists the pictures of the switch folder and opens the picker, focused on the homebrew's own icon.
 * @param picker Picker to open.
 * @param skin Skin providing the fonts.
 * @param app_name Name of the homebrew, for the breadcrumb.
 * @param original_icon Icon of the homebrew, shown first; not owned.
 */
void icon_picker_open(IconPicker *picker, Skin *skin, const char *app_name, SDL_Texture *original_icon);

/**
 * @brief Closes the picker and releases its thumbnails and texts. Safe on a closed picker.
 * @param picker Picker to close.
 */
void icon_picker_close(IconPicker *picker);

/**
 * @brief Renders the texts again, after a language change.
 * @param picker Picker to refresh.
 * @param skin Skin providing the fonts.
 */
void icon_picker_refresh_texts(IconPicker *picker, Skin *skin);

/**
 * @brief Loads the next thumbnail and moves the scroll toward the focused picture.
 * @param picker Open picker.
 * @param skin Skin providing the renderer and fonts.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @param is_animated false to scroll at once.
 */
void icon_picker_update(IconPicker *picker, Skin *skin, float delta_time, bool is_animated);

/**
 * @brief Moves the focus in the grid, chooses with A and leaves with B.
 * @param picker Open picker.
 * @param actions Bit mask of the triggered actions.
 * @return What the customization page has to do.
 */
IconPickerRequest icon_picker_handle_actions(IconPicker *picker, uint32_t actions);

/**
 * @brief Handles a tap: a picture is chosen.
 * @param picker Open picker.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the customization page has to do.
 */
IconPickerRequest icon_picker_handle_tap(IconPicker *picker, float x, float y);

/**
 * @brief Gets the chosen picture.
 * @param picker Picker.
 * @return Its path, NULL for the homebrew's own icon.
 */
const char *icon_picker_get_chosen_path(const IconPicker *picker);

/**
 * @brief Gets the name of the chosen picture, as shown under it.
 * @param picker Picker.
 * @return Its name.
 */
const char *icon_picker_get_chosen_name(const IconPicker *picker);

/**
 * @brief Gets the buttons shown in the footer while the picker is open.
 * @return The labels.
 */
FooterLabels icon_picker_get_footer_labels(void);

/**
 * @brief Draws the picker between the header and the footer.
 * @param picker Open picker.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
void icon_picker_draw(const IconPicker *picker, Skin *skin, const Theme *theme);

/**
 * @brief Loads a picture and crops its center to a square of a given side.
 * @param path Path of the picture.
 * @param size Side of the square, in pixels.
 * @return The square in ARGB8888, NULL when the picture cannot be read. Must be freed with SDL_FreeSurface().
 */
SDL_Surface *icon_picker_load_square(const char *path, int size);

/**
 * @brief Makes the JPEG icon of a forwarder from a picture: its center cropped to a 256 x 256 square.
 * @param path Path of the picture.
 * @param size Receives the size of the JPEG.
 * @return The JPEG, to free with free(), or NULL when the picture cannot be read or encoded.
 */
uint8_t *icon_picker_make_icon(const char *path, size_t *size);

#endif
