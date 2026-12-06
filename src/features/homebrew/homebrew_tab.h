#ifndef AETHRA_FEATURES_HOMEBREW_HOMEBREW_TAB_H
#define AETHRA_FEATURES_HOMEBREW_HOMEBREW_TAB_H

#include <stdbool.h>
#include <stdint.h>

#include <SDL.h>

#include "app/tab_context.h"
#include "features/homebrew/forwarder_page.h"
#include "features/homebrew/homebrew_library.h"
#include "features/homebrew/icon_picker.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/dissolve.h"
#include "ui/text_texture.h"

/**
 * @brief One homebrew of the grid.
 */
typedef struct {
    /** Index of the homebrew in the library. */
    int app_index;
    bool is_favorite;
    /** Hidden from the grid: listed in the folded section at its end. */
    bool is_hidden;
    /** Icon of the .nro, NULL until loaded or when it has none. */
    SDL_Texture *icon;
    bool is_icon_loaded;
    TextTexture name;
    /** Initials shown on a colored square when the homebrew has no icon. */
    TextTexture monogram;
    SDL_Color color;
    /** Size of the tile, 1 at rest, growing while it has the focus. */
    float scale;
    /** Gap between where the tile is drawn and its place in the grid, shrinking to 0 so that it slides there. */
    float offset_x;
    float offset_y;
} HomebrewTile;

/**
 * @brief Texts of the strip that describes the focused homebrew, under the grid.
 */
typedef struct {
    TextTexture name;
    TextTexture author;
    TextTexture version_label;
    TextTexture version;
    TextTexture size;
    TextTexture path;
    /** Initials at the size of the strip icon, for a homebrew without icon. */
    TextTexture monogram;
} HomebrewDetailTexts;

/**
 * @brief What the dialog of the tab is showing.
 */
typedef enum {
    HOMEBREW_DIALOG_MENU,
    HOMEBREW_DIALOG_FORWARDER_CONFIRM,
    HOMEBREW_DIALOG_DELETE_CONFIRM,
    /** A dialog that only informs, such as the result of an install. */
    HOMEBREW_DIALOG_INFORMATION,
} HomebrewDialogKind;

/**
 * @brief Homebrew tab: favorites, then every other homebrew, in a grid of tiles described by a strip below it.
 */
typedef struct {
    HomebrewLibrary library;
    /** Favorites first, then the others, then the hidden homebrews, each group in alphabetical order. */
    HomebrewTile tiles[HOMEBREW_MAX_APPS];
    int tile_count;
    /** Favorites shown in the grid, hidden ones excepted. */
    int favorite_count;
    int hidden_count;
    /** Whether the section of the hidden homebrews shows them, or only its title. */
    bool is_hidden_open;
    /** Focused tile, or tile_count when the title of the hidden section has the focus. */
    int focused_index;
    /** Vertical scroll of the grid, animated toward scroll_target. */
    float scroll;
    float scroll_target;
    /** Position of the focus outline in the grid, moved by a spring toward the focused tile. */
    float focus_x;
    float focus_y;
    float focus_velocity_x;
    float focus_velocity_y;
    /** false until the outline has been put on its first tile, which it reaches without moving. */
    bool is_focus_placed;
    /** Next tile whose icon is loaded; icons load a few per frame so that the tab opens at once. */
    int next_icon_index;
    /** Disintegration of a deleted homebrew, which leaves the grid once it is over. */
    Dissolve dissolve;
    /** Index in the library of the homebrew that disintegrates, -1 for none. */
    int dissolving_app_index;
    /** Options of the focused homebrew, opened with X. */
    Dialog menu;
    HomebrewDialogKind dialog_kind;
    /** Customization of a forwarder, shown in place of the grid while it is open. */
    ForwarderPage forwarder_page;
    /** Choice of the forwarder icon, shown in place of the customization page while it is open. */
    IconPicker icon_picker;

    TextTexture favorites_title;
    TextTexture favorites_count;
    TextTexture all_title;
    TextTexture all_count;
    TextTexture hidden_title;
    TextTexture hidden_count_text;
    /** Shown in the strip under the grid while the title of the hidden section has the focus. */
    TextTexture hidden_hint;
    TextTexture empty_title;
    TextTexture empty_message;
    HomebrewDetailTexts details;
} HomebrewTab;

/**
 * @brief Lists the homebrews of the microSD, Aethra excepted, and builds the grid.
 * @param tab Tab to initialize.
 * @param context Shared resources and settings.
 */
void homebrew_tab_init(HomebrewTab *tab, TabContext *context);

/**
 * @brief Releases the icons, the texts and the list.
 * @param tab Tab to release.
 */
void homebrew_tab_destroy(HomebrewTab *tab);

/**
 * @brief Renders the texts again, after a language change.
 * @param tab Tab to refresh.
 * @param context Shared resources and settings.
 */
void homebrew_tab_refresh_texts(HomebrewTab *tab, TabContext *context);

/**
 * @brief Loads a few icons and moves the scroll, the focus outline and the tile sizes forward.
 * @param tab Tab to update.
 * @param context Shared resources and settings.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
void homebrew_tab_update(HomebrewTab *tab, TabContext *context, float delta_time);

/**
 * @brief Handles the buttons: move in the grid, A launches, X opens the options, Y adds or removes a favorite.
 * @param tab Tab.
 * @param context Shared resources and settings, changed in place.
 * @param actions Bit mask of the triggered actions.
 * @return TAB_REQUEST_QUIT once a homebrew is set to start.
 */
TabRequest homebrew_tab_handle_actions(HomebrewTab *tab, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap: a tile is focused, the focused one is launched.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return TAB_REQUEST_QUIT once a homebrew is set to start.
 */
TabRequest homebrew_tab_handle_tap(HomebrewTab *tab, TabContext *context, float x, float y);

/**
 * @brief Tells whether the options of a homebrew are open, which keeps the tabs from changing.
 * @param tab Tab.
 * @return true while the menu is open.
 */
bool homebrew_tab_is_modal(const HomebrewTab *tab);

/**
 * @brief Checks whether the tab shows a page of its own in place of the grid, which hides the tab bar.
 * @param tab Tab.
 * @return true while a page is open.
 */
bool homebrew_tab_has_page(const HomebrewTab *tab);

/**
 * @brief Gets the buttons to list in the footer.
 * @param tab Tab.
 * @return The labels.
 */
FooterLabels homebrew_tab_get_footer_labels(const HomebrewTab *tab);

/**
 * @brief Draws the grid and the strip of the focused homebrew, or a message when the microSD has no homebrew.
 * @param tab Tab to draw.
 * @param context Shared resources and settings.
 */
void homebrew_tab_draw(const HomebrewTab *tab, TabContext *context);

/**
 * @brief Draws the options menu over everything else, when it is open.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void homebrew_tab_draw_dialog(const HomebrewTab *tab, TabContext *context);

#endif
