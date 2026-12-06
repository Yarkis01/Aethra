#ifndef AETHRA_FEATURES_SYSTEM_SYSTEM_TAB_H
#define AETHRA_FEATURES_SYSTEM_SYSTEM_TAB_H

#include <stdbool.h>
#include <stdint.h>

#include "app/tab_context.h"
#include "features/system/hekate_boot_entries.h"
#include "platform/platform.h"
#include "platform/system_info.h"
#include "ui/components/dialog.h"
#include "ui/components/footer.h"
#include "ui/text_texture.h"

/** Lines of the console panel: firmware, Atmosphère, Hekate, serial number. */
#define SYSTEM_CONSOLE_LINE_COUNT 4

/** Lines of the network panel: Internet, DNS MITM, Wi-Fi, IP address. */
#define SYSTEM_NETWORK_LINE_COUNT 4

/** Readings at the bottom of the performance panel: chip, board, battery, fan. */
#define SYSTEM_SENSOR_COUNT 4

/** Storages shown: microSD and console memory. */
#define SYSTEM_STORAGE_COUNT 2

/**
 * @brief Text of a label and its value.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
} SystemLine;

/**
 * @brief Texts of one storage.
 */
typedef struct {
    TextTexture free_space;
    TextTexture percent;
    TextTexture name;
    TextTexture usage;
} SystemStorageTexts;

/**
 * @brief Texts of a performance gauge: label, main value, unit and percentage.
 */
typedef struct {
    TextTexture label;
    TextTexture value;
    TextTexture unit;
    TextTexture percent;
} SystemGaugeTexts;

/**
 * @brief System tab: console, storage, network and live performance, with the power menu on X.
 */
typedef struct {
    SystemInfo info;
    PerformanceInfo performance;
    float info_timer;
    float performance_timer;
    /** State of the controller, shown on the console drawing. */
    ControllerState controller;
    /** Width kept on the right of the gauges for their percentage, measured on "100 %". */
    float percent_column_width;
    Dialog power_dialog;
    bool is_hekate_available;
    /** List of the boot entries of Hekate, opened from the power menu. */
    Dialog hekate_dialog;
    HekateBootEntries hekate_entries;

    TextTexture console_title;
    TextTexture model;
    TextTexture mmc_badge;
    SystemLine console_lines[SYSTEM_CONSOLE_LINE_COUNT];

    TextTexture storage_title;
    SystemStorageTexts storages[SYSTEM_STORAGE_COUNT];

    TextTexture network_title;
    SystemLine network_lines[SYSTEM_NETWORK_LINE_COUNT];

    TextTexture performance_title;
    TextTexture performance_note;
    SystemGaugeTexts cpu;
    SystemGaugeTexts gpu;
    SystemGaugeTexts ram;
    SystemLine sensors[SYSTEM_SENSOR_COUNT];
} SystemTab;

/**
 * @brief Reads the information of the console and renders the texts.
 * @param tab Tab to initialize.
 * @param context Shared resources and settings.
 */
void system_tab_init(SystemTab *tab, TabContext *context);

/**
 * @brief Releases the texts.
 * @param tab Tab to release.
 */
void system_tab_destroy(SystemTab *tab);

/**
 * @brief Renders the texts again, after a language change.
 * @param tab Tab to refresh.
 * @param context Shared resources and settings.
 */
void system_tab_refresh_texts(SystemTab *tab, TabContext *context);

/**
 * @brief Gives the state of the controller to show on the console drawing.
 * @param tab Tab.
 * @param controller State of the controller during this frame.
 */
void system_tab_set_controller(SystemTab *tab, const ControllerState *controller);

/**
 * @brief Reads the performance every second and the rest of the information from time to time.
 * @param tab Tab to update.
 * @param context Shared resources and settings.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 * @param is_visible true when the tab is shown; readings stop while it is hidden.
 */
void system_tab_update(SystemTab *tab, TabContext *context, float delta_time, bool is_visible);

/**
 * @brief Handles the buttons: X opens the power menu, the buttons light up on the console drawing.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param actions Bit mask of the triggered actions.
 * @return What the application must do next.
 */
TabRequest system_tab_handle_actions(SystemTab *tab, TabContext *context, uint32_t actions);

/**
 * @brief Handles a tap, only used by the power menu.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the application must do next.
 */
TabRequest system_tab_handle_tap(SystemTab *tab, TabContext *context, float x, float y);

/**
 * @brief Tells whether the power menu is open, in which case the tabs cannot be switched.
 * @param tab Tab.
 * @return true while the power menu is open.
 */
bool system_tab_is_modal(const SystemTab *tab);

/**
 * @brief Gets the buttons to list in the footer.
 * @param tab Tab.
 * @return The labels.
 */
FooterLabels system_tab_get_footer_labels(const SystemTab *tab);

/**
 * @brief Draws the panels of the tab.
 * @param tab Tab to draw.
 * @param context Shared resources and settings.
 */
void system_tab_draw(const SystemTab *tab, TabContext *context);

/**
 * @brief Draws the power menu, above the footer.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
void system_tab_draw_dialog(const SystemTab *tab, TabContext *context);

#endif
