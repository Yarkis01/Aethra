#include "app/app.h"

#include <math.h>
#include <stdbool.h>
#include <stdlib.h>

#include "app/settings.h"
#include "app/tab_context.h"
#include "features/homebrew/homebrew_tab.h"
#include "features/settings/settings_tab.h"
#include "features/system/system_tab.h"
#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "shared/math_utils.h"
#include "ui/components/footer.h"
#include "ui/components/header.h"
#include "ui/components/tab_bar.h"
#include "ui/navigation.h"
#include "ui/skin.h"
#include "ui/theme.h"

/** Longest frame taken into account, so that animations do not jump after a pause. */
#define MAX_DELTA_TIME 0.1f

/** Gap between the header and the tab bar. */
#define TAB_BAR_MARGIN_TOP 16

/** Farthest a finger can move between touching and lifting for the touch to count as a tap. */
#define TAP_MAX_DISTANCE 24.0f

// Icons and labels of the tabs, in the order of AppTab
static const TabBarSource TAB_SOURCES[APP_TAB_COUNT] = {
    [APP_TAB_SETTINGS] = { ICON_TAB_SETTINGS, STR_TAB_SETTINGS },
    [APP_TAB_SYSTEM] = { ICON_TAB_SYSTEM, STR_TAB_SYSTEM },
    [APP_TAB_HOMEBREW] = { ICON_TAB_HOMEBREW, STR_TAB_HOMEBREW },
};


/**
 * @brief Finger or mouse button currently down, used to tell a tap from a drag.
 */
typedef struct {
    bool is_down;
    float start_x;
    float start_y;
} Pointer;

/**
 * @brief State of the whole application.
 */
typedef struct {
    PlatformContext platform;
    Settings settings;
    /** Settings as they were last applied and saved, to notice what a tab changed. */
    Settings applied_settings;
    TabContext tab_context;
    SettingsTab settings_tab;
    SystemTab system_tab;
    HomebrewTab homebrew_tab;
    Skin skin;
    Theme theme;
    Navigation navigation;
    Header header;
    TabBar tab_bar;
    Footer footer;
    Pointer pointer;
    bool is_screen_off;
    /** Time without any input, in seconds, for the automatic screen off. */
    float idle_time;
    bool is_running;
} App;

/**
 * @brief Logs the strings missing from each translation. Debug builds only.
 */
static void log_missing_translations(void) {
#ifndef NDEBUG
    for (int language = 0; language < LANGUAGE_COUNT; language++) {
        int missing_count = i18n_count_missing((Language)language);
        if (missing_count > 0) SDL_Log("Language %d: %d missing string(s)", language, missing_count);
    }
#endif
}

/**
 * @brief Gets the language to display for a language setting.
 * @param setting Language chosen in the settings.
 * @return The chosen language, or the language of the console (English when it is not supported).
 */
static Language resolve_language(SettingsLanguage setting) {
    switch (setting) {
    case SETTINGS_LANGUAGE_ENGLISH: return LANGUAGE_EN;
    case SETTINGS_LANGUAGE_FRENCH: return LANGUAGE_FR;
    default: return platform_get_system_language();
    }
}

/**
 * @brief Gets the active tab.
 * @param app Application.
 * @return The active tab.
 */
static AppTab get_active_tab(const App *app) {
    return (AppTab)tab_bar_get_active(&app->tab_bar);
}

/**
 * @brief Gets the buttons of the active tab.
 * @param app Application.
 * @return The labels to show in the footer.
 */
static FooterLabels get_active_footer_labels(const App *app) {
    switch (get_active_tab(app)) {
    case APP_TAB_SETTINGS: return settings_tab_get_footer_labels(&app->settings_tab);
    case APP_TAB_SYSTEM: return system_tab_get_footer_labels(&app->system_tab);
    default: return homebrew_tab_get_footer_labels(&app->homebrew_tab);
    }
}

/**
 * @brief Tells whether the active tab shows a dialog, which keeps the tabs from changing.
 * @param app Application.
 * @return true while a dialog is open.
 */
static bool is_active_tab_modal(const App *app) {
    switch (get_active_tab(app)) {
    case APP_TAB_SETTINGS: return settings_tab_is_modal(&app->settings_tab);
    case APP_TAB_SYSTEM: return system_tab_is_modal(&app->system_tab);
    default: return homebrew_tab_is_modal(&app->homebrew_tab);
    }
}

/**
 * @brief Gives the buttons of the frame to the active tab.
 * @param app Application.
 * @param actions Bit mask of the triggered actions.
 * @return What the tab asks for.
 */
static TabRequest dispatch_actions(App *app, uint32_t actions) {
    switch (get_active_tab(app)) {
    case APP_TAB_SETTINGS: return settings_tab_handle_actions(&app->settings_tab, &app->tab_context, actions);
    case APP_TAB_SYSTEM: return system_tab_handle_actions(&app->system_tab, &app->tab_context, actions);
    default: return homebrew_tab_handle_actions(&app->homebrew_tab, &app->tab_context, actions);
    }
}

/**
 * @brief Gives a tap to the active tab.
 * @param app Application.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 * @return What the tab asks for.
 */
static TabRequest dispatch_tap(App *app, float x, float y) {
    switch (get_active_tab(app)) {
    case APP_TAB_SETTINGS: return settings_tab_handle_tap(&app->settings_tab, &app->tab_context, x, y);
    case APP_TAB_SYSTEM: return system_tab_handle_tap(&app->system_tab, &app->tab_context, x, y);
    default: return homebrew_tab_handle_tap(&app->homebrew_tab, &app->tab_context, x, y);
    }
}

/**
 * @brief Initializes the platform, the settings, the language, the skin and the shell.
 * @param app Application to initialize.
 * @return true on success, false otherwise (everything is then cleaned up).
 */
static bool app_init(App *app) {
    *app = (App){ 0 };
    if (!platform_init(&app->platform)) return false;

    settings_set_defaults(&app->settings);
    if (!settings_load(&app->settings)) SDL_Log("No settings file yet, using the defaults");

    i18n_set_language(resolve_language(app->settings.language));
    log_missing_translations();

    if (!skin_create(&app->skin, app->platform.renderer)) {
        skin_destroy(&app->skin);
        platform_shutdown(&app->platform);
        return false;
    }

    theme_init(&app->theme, app->settings.theme);
    navigation_init(&app->navigation);
    header_init(&app->header, &app->skin);
    tab_bar_init(
        &app->tab_bar,
        &app->skin,
        HEADER_HEIGHT + TAB_BAR_MARGIN_TOP,
        TAB_SOURCES,
        APP_TAB_COUNT,
        app->settings.startup_tab
    );
    app->applied_settings = app->settings;
    app->tab_context = (TabContext){ &app->skin, &app->theme, &app->settings };
    settings_tab_init(&app->settings_tab, &app->tab_context);
    system_tab_init(&app->system_tab, &app->tab_context);
    homebrew_tab_init(&app->homebrew_tab, &app->tab_context);

    FooterLabels labels = get_active_footer_labels(app);
    footer_init(&app->footer, &app->skin, &labels);
    app->is_running = true;

    return true;
}

/**
 * @brief Moves to another tab and shows its buttons in the footer.
 * @param app Application.
 * @param delta Number of tabs to move by, negative to go left.
 */
static void app_move_tab(App *app, int delta) {
    if (delta == 0) return;

    tab_bar_move(&app->tab_bar, delta);
}

/**
 * @brief Renders every text again, after a language change.
 * @param app Application.
 */
static void app_refresh_texts(App *app) {
    header_refresh_texts(&app->header, &app->skin);
    tab_bar_refresh_texts(&app->tab_bar, &app->skin);
    footer_refresh_texts(&app->footer, &app->skin);
    settings_tab_refresh_texts(&app->settings_tab, &app->tab_context);
    system_tab_refresh_texts(&app->system_tab, &app->tab_context);
    homebrew_tab_refresh_texts(&app->homebrew_tab, &app->tab_context);
}

/**
 * @brief Applies and saves what the tabs changed in the settings.
 * @param app Application.
 */
static void app_apply_settings(App *app) {
    if (settings_equals(&app->settings, &app->applied_settings)) return;

    Settings *settings = &app->settings;
    if (settings->theme != app->applied_settings.theme) theme_set_mode(&app->theme, settings->theme);
    if (settings->language != app->applied_settings.language) {
        i18n_set_language(resolve_language(settings->language));
        app_refresh_texts(app);
    }

    app->applied_settings = *settings;
    if (!settings_save(settings)) SDL_Log("The settings could not be saved");
}

/**
 * @brief Turns the screen off. Any button or touch turns it back on.
 * @param app Application.
 */
static void app_turn_screen_off(App *app) {
    app->is_screen_off = true;
    platform_set_backlight(false);
}

/**
 * @brief Turns the screen back on.
 * @param app Application.
 */
static void app_turn_screen_on(App *app) {
    app->is_screen_off = false;
    app->idle_time = 0.0f;
    platform_set_backlight(true);
}

/**
 * @brief Runs the actions that the shell handles itself, whatever the tab.
 * @param app Application.
 * @param actions Bit mask of the triggered actions.
 */
static void app_handle_actions(App *app, uint32_t actions) {
    if (actions & (1u << ACTION_QUIT)) {
        app->is_running = false;
        return;
    }

    if (actions & (1u << ACTION_SCREEN_OFF)) {
        app_turn_screen_off(app);
        return;
    }

    TabRequest request = dispatch_actions(app, actions);
    if (request == TAB_REQUEST_QUIT) {
        app->is_running = false;
        return;
    }

    // A dialog keeps the focus until it is answered
    if (is_active_tab_modal(app)) return;

    if (actions & (1u << ACTION_PREVIOUS_TAB)) app_move_tab(app, -1);
    if (actions & (1u << ACTION_NEXT_TAB)) app_move_tab(app, 1);
}

/**
 * @brief Handles a tap: a button of the footer acts like the button itself, a tab opens it.
 * @param app Application.
 * @param x Horizontal position of the tap.
 * @param y Vertical position of the tap.
 */
static void app_handle_tap(App *app, float x, float y) {
    // An open dialog covers everything, the tab handles every tap
    if (is_active_tab_modal(app)) {
        if (dispatch_tap(app, x, y) == TAB_REQUEST_QUIT) app->is_running = false;
        return;
    }

    Action action = footer_hit_test(&app->footer, x, y);
    if (action != ACTION_COUNT) {
        app_handle_actions(app, 1u << action);
        return;
    }

    int delta = tab_bar_hit_test(&app->tab_bar, x, y);
    if (delta != 0) {
        app_move_tab(app, delta);
        return;
    }

    if (dispatch_tap(app, x, y) == TAB_REQUEST_QUIT) app->is_running = false;
}

/**
 * @brief Follows the finger or the mouse and turns short touches into taps.
 * @param app Application.
 * @param event Pointer event to handle.
 */
static void app_handle_pointer(App *app, const PointerEvent *event) {
    Pointer *pointer = &app->pointer;

    switch (event->type) {
    case POINTER_DOWN:
        *pointer = (Pointer){ true, event->x, event->y };
        break;

    case POINTER_UP:
        if (!pointer->is_down) break;

        pointer->is_down = false;
        if (hypotf(event->x - pointer->start_x, event->y - pointer->start_y) <= TAP_MAX_DISTANCE)
            app_handle_tap(app, event->x, event->y);
        break;

    default:
        break;
    }
}

/**
 * @brief Checks whether a frame holds any input from the user.
 * @param actions Bit mask of the triggered actions.
 * @param input Input state of the frame.
 * @return true if a button was pressed or the screen touched.
 */
static bool has_user_input(uint32_t actions, const PlatformInput *input) {
    if (actions != 0) return true;

    for (int index = 0; index < input->pointer_event_count; index++) {
        if (input->pointer_events[index].type == POINTER_DOWN) return true;
    }

    return false;
}

/**
 * @brief Reads the inputs of the frame and dispatches them.
 * @param app Application.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
static void app_handle_input(App *app, float delta_time) {
    PlatformInput input;
    platform_poll_input(&input);
    system_tab_set_controller(&app->system_tab, &input.controller);
    if (input.is_quit_requested) {
        app->is_running = false;
        return;
    }

    uint32_t actions = navigation_update(&app->navigation, input.held_actions, delta_time);
    if (has_user_input(actions, &input)) {
        app->idle_time = 0.0f;

        // The input that wakes the screen up does nothing else, so that nothing happens unseen
        if (app->is_screen_off) {
            app_turn_screen_on(app);
            app->pointer.is_down = false;
            return;
        }
    }

    app_handle_actions(app, actions);
    for (int index = 0; index < input.pointer_event_count; index++) {
        app_handle_pointer(app, &input.pointer_events[index]);
    }

    app_apply_settings(app);
    FooterLabels labels = get_active_footer_labels(app);
    footer_set_labels(&app->footer, &app->skin, &labels);
}

/**
 * @brief Moves the animations forward and turns the screen off after the idle delay.
 * @param app Application.
 * @param delta_time Time elapsed since the previous frame, in seconds.
 */
static void app_update(App *app, float delta_time) {
    theme_update(&app->theme, delta_time);
    header_update(&app->header, &app->skin, delta_time);
    tab_bar_update(&app->tab_bar, delta_time, app->settings.is_animations_enabled);
    system_tab_update(&app->system_tab, &app->tab_context, delta_time, get_active_tab(app) == APP_TAB_SYSTEM);
    homebrew_tab_update(&app->homebrew_tab, &app->tab_context, delta_time);

    if (app->is_screen_off || app->settings.screen_off_delay <= 0) return;

    app->idle_time += delta_time;
    if (app->idle_time >= app->settings.screen_off_delay) app_turn_screen_off(app);
}

/**
 * @brief Draws the frame and presents it. A turned off screen stays black, for the TV in docked mode.
 * @param app Application.
 */
static void app_draw(App *app) {
    SDL_Renderer *renderer = app->platform.renderer;
    SDL_Color background = app->is_screen_off ? (SDL_Color){ 0, 0, 0, 0xFF } : app->theme.colors.background;

    SDL_SetRenderDrawColor(renderer, background.r, background.g, background.b, 0xFF);
    SDL_RenderClear(renderer);

    if (!app->is_screen_off) {
        header_draw(&app->header, &app->skin, &app->theme);
        tab_bar_draw(&app->tab_bar, &app->skin, &app->theme);

        AppTab tab = get_active_tab(app);
        if (tab == APP_TAB_SETTINGS) settings_tab_draw(&app->settings_tab, &app->tab_context);
        if (tab == APP_TAB_SYSTEM) system_tab_draw(&app->system_tab, &app->tab_context);
        if (tab == APP_TAB_HOMEBREW) homebrew_tab_draw(&app->homebrew_tab, &app->tab_context);

        footer_draw(&app->footer, &app->skin, &app->theme);

        // Dialogs cover the whole screen, footer included
        if (tab == APP_TAB_SETTINGS) settings_tab_draw_dialog(&app->settings_tab, &app->tab_context);
        if (tab == APP_TAB_SYSTEM) system_tab_draw_dialog(&app->system_tab, &app->tab_context);
        if (tab == APP_TAB_HOMEBREW) homebrew_tab_draw_dialog(&app->homebrew_tab, &app->tab_context);
    }

    platform_present(&app->platform);
}

/**
 * @brief Releases everything, in the reverse order of the initialization.
 * @param app Application.
 */
static void app_shutdown(App *app) {
    if (app->is_screen_off) platform_set_backlight(true);

    homebrew_tab_destroy(&app->homebrew_tab);
    system_tab_destroy(&app->system_tab);
    settings_tab_destroy(&app->settings_tab);
    footer_destroy(&app->footer);
    tab_bar_destroy(&app->tab_bar);
    header_destroy(&app->header);
    skin_destroy(&app->skin);
    platform_shutdown(&app->platform);
}

int app_run(void) {
    // The application holds every tab and its texts: it lives on the heap rather than on the stack
    App *app = malloc(sizeof(App));
    if (app == NULL) return EXIT_FAILURE;

    if (!app_init(app)) {
        free(app);
        return EXIT_FAILURE;
    }

    Uint64 frequency = SDL_GetPerformanceFrequency();
    Uint64 previous_counter = SDL_GetPerformanceCounter();

    while (app->is_running && platform_is_running()) {
        Uint64 counter = SDL_GetPerformanceCounter();
        float delta_time = math_clamp((float)(counter - previous_counter) / (float)frequency, 0.0f, MAX_DELTA_TIME);
        previous_counter = counter;

        app_handle_input(app, delta_time);
        app_update(app, delta_time);
        app_draw(app);
    }

    app_shutdown(app);
    free(app);
    return EXIT_SUCCESS;
}
