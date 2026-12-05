#ifndef AETHRA_FEATURES_HOMEBREW_FORWARDER_PAGE_H
#define AETHRA_FEATURES_HOMEBREW_FORWARDER_PAGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <SDL.h>

#include "features/homebrew/homebrew_library.h"
#include "ui/components/footer.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Longest name shown on the HOME menu, terminator included. */
#define FORWARDER_NAME_LENGTH 128

/** Longest arguments given to the homebrew, terminator included. */
#define FORWARDER_ARGUMENTS_LENGTH 256

/**
 * @brief Rows of the page that can take the focus, from top to bottom.
 */
typedef enum {
    FORWARDER_ROW_NAME,
    FORWARDER_ROW_ICON,
    FORWARDER_ROW_ARGUMENTS,
    FORWARDER_ROW_USER,
    FORWARDER_ROW_INSTALL,
    FORWARDER_ROW_COUNT
} ForwarderRow;

/**
 * @brief What the page asks the homebrew tab to do after an input.
 */
typedef enum {
    FORWARDER_PAGE_REQUEST_NONE,
    /** B: leave the page without installing. */
    FORWARDER_PAGE_REQUEST_BACK,
    /** Y or the install button: install the forwarder as set. */
    FORWARDER_PAGE_REQUEST_INSTALL,
    /** A on the icon row: open the picture chooser. */
    FORWARDER_PAGE_REQUEST_CHOOSE_ICON,
} ForwarderPageRequest;

/**
 * @brief Rendered texts of one setting row.
 */
typedef struct {
    TextTexture title;
    TextTexture subtitle;
    /** Current value shown on the right, empty for the switch row. */
    TextTexture value;
} ForwarderRowTexts;

/**
 * @brief Page that customizes the forwarder of a homebrew before installing it: name, icon, arguments and user selection.
 */
typedef struct {
    bool is_open;
    /** Homebrew the forwarder opens. */
    const HomebrewApp *app;
    /** Icon of the homebrew, decoded at the size of the preview with square corners as on the HOME menu. NULL without icon. */
    SDL_Texture *original_icon;
    /** Icon made from a picture the user chose, as installed (JPEG) and as shown. NULL when the original one is kept. */
    uint8_t *custom_icon;
    size_t custom_icon_size;
    SDL_Texture *custom_icon_texture;
    char custom_icon_name[FORWARDER_NAME_LENGTH];
    char name[FORWARDER_NAME_LENGTH];
    char arguments[FORWARDER_ARGUMENTS_LENGTH];
    bool is_user_selected_at_launch;
    int focused_row;

    TextTexture breadcrumb_root;
    TextTexture breadcrumb_app;
    TextTexture breadcrumb_page;
    TextTexture preview_title;
    TextTexture preview_name;
    TextTexture file_label;
    TextTexture file_value;
    TextTexture title_id_label;
    TextTexture title_id_value;
    TextTexture settings_title;
    ForwarderRowTexts rows[FORWARDER_ROW_INSTALL];
    TextTexture install_label;
    TextTexture install_glyph;
} ForwarderPage;

/**
 * @brief Opens the page for a homebrew, with its own name and no arguments.
 * @param page Page to open.
 * @param skin Skin providing the fonts.
 * @param app Homebrew the forwarder opens; must stay valid while the page is open.
 */
void forwarder_page_open(ForwarderPage *page, Skin *skin, const HomebrewApp *app);

/**
 * @brief Uses a picture of the microSD as the icon, or goes back to the homebrew's own icon.
 * @param page Open page.
 * @param skin Skin providing the renderer and fonts.
 * @param path Path of the picture, NULL for the homebrew's own icon.
 * @param name Name of the picture, shown on its row.
 * @return true on success, false when the picture cannot be read or encoded (the icon is then unchanged).
 */
bool forwarder_page_set_icon(ForwarderPage *page, Skin *skin, const char *path, const char *name);

/**
 * @brief Gets the icon shown in the preview: the chosen one, else the homebrew's own.
 * @param page Page.
 * @return The texture, NULL when there is none.
 */
SDL_Texture *forwarder_page_get_icon(const ForwarderPage *page);

/**
 * @brief Closes the page and releases its texts. Safe on a closed page.
 * @param page Page to close.
 */
void forwarder_page_close(ForwarderPage *page);

/**
 * @brief Renders the texts again, after a language change.
 * @param page Page to refresh.
 * @param skin Skin providing the fonts.
 */
void forwarder_page_refresh_texts(ForwarderPage *page, Skin *skin);

/**
 * @brief Moves the focus with up and down, edits the focused setting with A, installs with Y and leaves with B.
 * @param page Open page.
 * @param skin Skin providing the fonts.
 * @param actions Bit mask of the triggered actions.
 * @return What the homebrew tab has to do.
 */
ForwarderPageRequest forwarder_page_handle_actions(ForwarderPage *page, Skin *skin, uint32_t actions);

/**
 * @brief Handles a tap: a row is focused and used like A, the install button installs.
 * @param page Open page.
 * @param skin Skin providing the fonts.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the homebrew tab has to do.
 */
ForwarderPageRequest forwarder_page_handle_tap(ForwarderPage *page, Skin *skin, float x, float y);

/**
 * @brief Gets the buttons shown in the footer while the page is open.
 * @return The labels.
 */
FooterLabels forwarder_page_get_footer_labels(void);

/**
 * @brief Draws the page between the header and the footer, in place of the tab bar and the grid.
 * @param page Open page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
void forwarder_page_draw(const ForwarderPage *page, Skin *skin, const Theme *theme);

#endif
