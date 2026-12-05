#ifndef AETHRA_UI_COMPONENTS_TAB_BAR_H
#define AETHRA_UI_COMPONENTS_TAB_BAR_H

#include <stdbool.h>

#include <SDL.h>

#include "shared/i18n/i18n.h"
#include "ui/icons.h"
#include "ui/skin.h"
#include "ui/text_texture.h"
#include "ui/theme.h"

/** Height of the tab bar. */
#define TAB_BAR_HEIGHT 52

/** Most tabs the bar can hold. */
#define TAB_BAR_MAX_TABS 6

/**
 * @brief Icon and label of a tab.
 */
typedef struct {
    IconId icon;
    StringId label;
} TabBarSource;

/**
 * @brief Rendered tab.
 */
typedef struct {
    TabBarSource source;
    TextTexture regular;
    TextTexture bold;
} TabBarItem;

/**
 * @brief Looping carousel of tabs: the active tab is centered, its neighbours fade out toward the edges.
 */
typedef struct {
    float top;
    TabBarItem items[TAB_BAR_MAX_TABS];
    int item_count;
    /** Position the carousel moves to; it is not wrapped, so that moving across the end keeps its direction. */
    int target_position;
    /** Animated position, pulled toward target_position by a spring. */
    float scroll;
    /** Speed of the carousel, in tabs per second. */
    float velocity;
    /** Glow of the L and R shoulders, 1 right after a press, fading to 0. */
    float previous_glow;
    float next_glow;
    /** Distance between the centers of two neighbouring tabs. */
    float spacing;
    TextTexture previous_glyph;
    TextTexture next_glyph;
} TabBar;

/**
 * @brief Initializes the tab bar.
 * @param bar Tab bar to initialize.
 * @param skin Skin providing the fonts.
 * @param top Top edge of the bar.
 * @param sources Icons and labels of the tabs, in carousel order.
 * @param count Number of tabs, at most TAB_BAR_MAX_TABS.
 * @param active_index Index of the tab shown first.
 */
void tab_bar_init(TabBar *bar, Skin *skin, float top, const TabBarSource *sources, int count, int active_index);

/**
 * @brief Releases the texts.
 * @param bar Tab bar to release.
 */
void tab_bar_destroy(TabBar *bar);

/**
 * @brief Renders the texts again, after a language change.
 * @param bar Tab bar to refresh.
 * @param skin Skin providing the fonts.
 */
void tab_bar_refresh_texts(TabBar *bar, Skin *skin);

/**
 * @brief Moves the active tab, looping at both ends.
 * @param bar Tab bar to move.
 * @param delta Number of tabs to move by, negative to go left.
 */
void tab_bar_move(TabBar *bar, int delta);

/**
 * @brief Gets the active tab.
 * @param bar Tab bar.
 * @return Index of the active tab.
 */
int tab_bar_get_active(const TabBar *bar);

/**
 * @brief Moves the carousel toward the active tab.
 * @param bar Tab bar to update.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @param is_animated false to jump to the active tab at once.
 */
void tab_bar_update(TabBar *bar, float delta_time, bool is_animated);

/**
 * @brief Finds what a touch selects in the bar.
 * @param bar Tab bar to test.
 * @param x Horizontal position of the touch.
 * @param y Vertical position of the touch.
 * @return Number of tabs to move by to reach the touched tab (L and R move by one), 0 when nothing new is touched.
 */
int tab_bar_hit_test(const TabBar *bar, float x, float y);

/**
 * @brief Draws the tab bar.
 * @param bar Tab bar to draw.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
void tab_bar_draw(const TabBar *bar, Skin *skin, const Theme *theme);

#endif
