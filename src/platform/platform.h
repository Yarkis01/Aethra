#ifndef AETHRA_PLATFORM_H
#define AETHRA_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

#include <SDL.h>
#include <SDL_ttf.h>

#include "platform/system_info.h"
#include "shared/i18n/i18n.h"

/** Logical width of the screen, every coordinate of the UI is expressed in this space. */
#define SCREEN_WIDTH 1280

/** Logical height of the screen. */
#define SCREEN_HEIGHT 720

/** Maximum number of pointer events kept for a single frame. */
#define PLATFORM_MAX_POINTER_EVENTS 16

/**
 * @brief Actions of the application. Each one keeps the same role on every screen.
 */
typedef enum {
    ACTION_UP,
    ACTION_DOWN,
    ACTION_LEFT,
    ACTION_RIGHT,
    /** A: confirm or start. */
    ACTION_CONFIRM,
    /** B: cancel or go back. */
    ACTION_BACK,
    /** X: context menu of the focused element. */
    ACTION_MENU,
    /** Y: quick action of the screen. */
    ACTION_QUICK,
    /** L: previous tab. */
    ACTION_PREVIOUS_TAB,
    /** R: next tab. */
    ACTION_NEXT_TAB,
    /** Minus: turns the screen off. */
    ACTION_SCREEN_OFF,
    /** Plus: quits the application. */
    ACTION_QUIT,
    ACTION_COUNT
} Action;

/**
 * @brief Physical buttons of the controller, read as they are, whatever the action they trigger.
 */
typedef enum {
    CONTROLLER_BUTTON_A,
    CONTROLLER_BUTTON_B,
    CONTROLLER_BUTTON_X,
    CONTROLLER_BUTTON_Y,
    CONTROLLER_BUTTON_UP,
    CONTROLLER_BUTTON_DOWN,
    CONTROLLER_BUTTON_LEFT,
    CONTROLLER_BUTTON_RIGHT,
    CONTROLLER_BUTTON_LEFT_STICK,
    CONTROLLER_BUTTON_RIGHT_STICK,
    CONTROLLER_BUTTON_L,
    CONTROLLER_BUTTON_R,
    CONTROLLER_BUTTON_ZL,
    CONTROLLER_BUTTON_ZR,
    CONTROLLER_BUTTON_MINUS,
    CONTROLLER_BUTTON_PLUS,
    CONTROLLER_BUTTON_COUNT
} ControllerButton;

/**
 * @brief Raw state of the controller, shown on the console drawing of the system tab.
 */
typedef struct {
    /** Bit mask of the buttons held, one bit per ControllerButton. */
    uint32_t held_buttons;
    /** Position of the sticks, from -1 to 1, y pointing down. */
    float left_x;
    float left_y;
    float right_x;
    float right_y;
} ControllerState;

/**
 * @brief Kinds of pointer events (touch screen on Switch, mouse on desktop).
 */
typedef enum {
    POINTER_DOWN,
    POINTER_MOVE,
    POINTER_UP
} PointerEventType;

/**
 * @brief Pointer event, in logical screen coordinates.
 */
typedef struct {
    PointerEventType type;
    float x;
    float y;
} PointerEvent;

/**
 * @brief Input state gathered during one frame.
 */
typedef struct {
    /** Bit mask of the actions currently held, one bit per Action. */
    uint32_t held_actions;
    ControllerState controller;
    bool is_quit_requested;
    PointerEvent pointer_events[PLATFORM_MAX_POINTER_EVENTS];
    int pointer_event_count;
} PlatformInput;

/**
 * @brief State of the console shown in the header.
 */
typedef struct {
    /** true when launched over a game (full memory), false when launched from the album (applet). */
    bool is_application_mode;
    bool is_internet_connected;
    /** Battery level, from 0 to 100. */
    int battery_percent;
    bool is_charging;
    /** Local time of the console. */
    int hour;
    int minute;
} PlatformStatus;

/**
 * @brief Window and renderer created by the platform.
 */
typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
} PlatformContext;

/**
 * @brief Initializes SDL, the system services, the window and the renderer.
 * @param context Context to fill.
 * @return true on success, false otherwise (the context is then cleaned up).
 */
bool platform_init(PlatformContext *context);

/**
 * @brief Releases everything created by platform_init(). Safe on a partially initialized context.
 * @param context Context to release.
 */
void platform_shutdown(PlatformContext *context);

/**
 * @brief Tells whether the system lets the application keep running.
 * @return false when the system asks the application to exit.
 */
bool platform_is_running(void);

/**
 * @brief Processes pending events and reads the state of the controls.
 * @param input Input state to fill for the current frame.
 */
void platform_poll_input(PlatformInput *input);

/**
 * @brief Shows the frame drawn with the renderer.
 * @param context Context holding the renderer.
 */
void platform_present(PlatformContext *context);

/**
 * @brief Opens the user interface font at a given size.
 * @param point_size Size of the font, in points.
 * @param is_bold true for the bold weight (synthesized when the platform font has none).
 * @return The font, or NULL on failure. Must be closed with TTF_CloseFont().
 */
TTF_Font *platform_open_font(int point_size, bool is_bold);

/**
 * @brief Gets the root of the microSD: "sdmc:" on the Switch, an sdmc folder next to the executable on desktop.
 * @return Path of the root, with '/' separators and no trailing slash.
 */
const char *platform_get_sd_root(void);

/**
 * @brief Gets the folder where Aethra keeps its settings: sdmc:/config/Aethra on the Switch,
 * an sdmc/config/Aethra folder next to the executable on desktop.
 * @return Path of the folder, with '/' separators and no trailing slash.
 */
const char *platform_get_config_directory(void);

/**
 * @brief Gets the language configured on the system.
 * @return The matching supported language, English if unsupported.
 */
Language platform_get_system_language(void);

/**
 * @brief Reads the state of the console shown in the header. Simulated on desktop.
 * @param status Status to fill.
 */
void platform_get_status(PlatformStatus *status);

/**
 * @brief Turns the backlight of the screen on or off, for Aethra only: other screens keep theirs. Does nothing on desktop.
 * @param is_on true to turn the backlight on.
 */
void platform_set_backlight(bool is_on);

/**
 * @brief Keeps the console from going to sleep on its own, or lets it sleep again. Does nothing on desktop.
 * @param is_awake true to keep the console awake.
 */
void platform_set_keep_awake(bool is_awake);

/**
 * @brief Keeps Aethra running while the HOME menu covers it, so that a server goes on. Only in application mode: an
 * applet is paused by the system anyway.
 * @param is_running true while a server runs.
 */
void platform_set_background_running(bool is_running);

/**
 * @brief Tells whether Aethra is on screen.
 * @return false while the HOME menu or another applet covers it and it keeps running behind; always true on desktop.
 */
bool platform_is_in_focus(void);

/**
 * @brief Reads the information shown in the system tab. Simulated on desktop.
 * @param info Information to fill.
 */
void platform_read_system_info(SystemInfo *info);

/**
 * @brief Reads only the network part of the system information: connection, network name and IP address.
 * Simulated on desktop, where the AETHRA_NO_WIFI variable disconnects it.
 * @param info Information whose network fields are filled; the other fields are left as they are.
 */
void platform_read_network(SystemInfo *info);

/**
 * @brief Opens the screen of the console that connects to a Wi-Fi network, and waits for it to close.
 * @return false when it cannot be opened, always on desktop.
 */
bool platform_open_wifi_settings(void);

/**
 * @brief Reads only the size and free space of the microSD, which a thread may ask for. Simulated on desktop.
 * @param total Receives the size, in bytes.
 * @param free_space Receives the free space, in bytes.
 * @return false when they cannot be read.
 */
bool platform_read_sd_space(uint64_t *total, uint64_t *free_space);

/**
 * @brief Reads only the size and free space of the memory of the console, where games can be installed.
 * Simulated on desktop.
 * @param total Receives the size, in bytes.
 * @param free_space Receives the free space, in bytes.
 * @return false when they cannot be read.
 */
bool platform_read_console_space(uint64_t *total, uint64_t *free_space);

/**
 * @brief Reads the clocks, loads, temperatures and memory use. Simulated on desktop.
 *
 * The CPU load is measured since the previous call, so it should be called at a steady pace.
 *
 * @param info Readings to fill.
 */
void platform_read_performance(PerformanceInfo *info);

/**
 * @brief Tells whether the console has the Mariko chip, whose modchip starts Hekate on every reboot.
 * @return true on Mariko consoles (and when the type cannot be read).
 */
bool platform_is_mariko(void);

/**
 * @brief Tells whether the console can restart into Hekate.
 * @return true when Hekate is found on the microSD (or the console boots Hekate by itself).
 */
bool platform_is_hekate_available(void);

/**
 * @brief Gets the size of the parts of a file too large for the microSD: the FAT32 of the Switch stops at 4 GB,
 * so a larger file is a folder of parts that the system reads as one file (a concatenation file).
 * @return 0xFFFF0000 on the Switch, the size the system gives each part; 0 on desktop, which needs no parts.
 */
uint64_t platform_get_file_part_size(void);

/**
 * @brief Marks a folder holding the parts "00", "01"… of a file as that file, for the system and the homebrews.
 * @param path Path of the folder.
 * @return false when the mark cannot be set, or on desktop.
 */
bool platform_set_concatenation_file(const char *path);

/**
 * @brief Turns the console off.
 * @return false if the request failed; on success the application is closed by the system.
 */
bool platform_power_off(void);

/**
 * @brief Restarts the console.
 * @return false if the request failed; on success the application is closed by the system.
 */
bool platform_reboot(void);

/**
 * @brief Restarts the console into the Hekate menu.
 * @return false if the request failed; on success the application is closed by the system.
 */
bool platform_reboot_to_hekate(void);

/**
 * @brief Restarts the console into Hekate, which opens the microSD as a drive on the PC (USB mass storage).
 * @return false if the request failed; on success the application is closed by the system.
 */
bool platform_reboot_to_ums(void);

/**
 * @brief Restarts the console into Hekate, which starts one of its boot entries at once.
 * @param index Number of the entry in its list, from 1 (on Mariko, 15 at most).
 * @param is_in_ini_folder true for an entry of the ini folder, false for one of hekate_ipl.ini.
 * @return false if the request failed; on success the application is closed by the system.
 */
bool platform_reboot_to_hekate_entry(int index, bool is_in_ini_folder);

/**
 * @brief Asks the homebrew loader to start a homebrew once Aethra has quit.
 * @param path Path of the .nro file.
 * @return true if the loader accepted it, false when Aethra was not started by a loader that can do it.
 */
bool platform_launch_homebrew(const char *path);

/**
 * @brief What a forwarder is made of, as the user set it.
 */
typedef struct {
    /** Path of the homebrew as the console opens it ("sdmc:/switch/…"). */
    const char *nro_path;
    /** NACP of the homebrew, 0x4000 bytes. */
    const uint8_t *nacp;
    /** JPEG icon shown on the HOME menu. */
    const uint8_t *icon;
    size_t icon_size;
    /** Name shown on the HOME menu, NULL or empty to keep the one of the homebrew. */
    const char *name;
    /** Arguments given to the homebrew after its path, NULL or empty for none. */
    const char *arguments;
    /** Shows the user selector of the console when the forwarder starts. */
    bool is_user_selected_at_launch;
} ForwarderRequest;

/**
 * @brief Installs a forwarder: a title on the HOME menu that opens a homebrew.
 *
 * Needs sigpatches on the console. Installing the same homebrew again replaces its forwarder.
 *
 * @param request What the forwarder is made of.
 * @return true once the forwarder is on the HOME menu.
 */
bool platform_install_forwarder(const ForwarderRequest *request);

/**
 * @brief Shows the keyboard of the console to type a text, and waits for the user.
 * @param guide Text shown in the empty field, describing what to type.
 * @param initial Text the field starts with.
 * @param out Buffer receiving the text typed.
 * @param length Size of the buffer, terminator included.
 * @return true if the user confirmed a text, false when cancelled or unavailable.
 */
bool platform_show_keyboard(const char *guide, const char *initial, char *out, size_t length);

/**
 * @brief Gives access to the sound archive of the system menu, where the sound effects come from.
 * @param path Buffer receiving the path of the archive.
 * @param length Size of the buffer.
 * @return false when the archive cannot be reached; on success, platform_close_system_sounds() must follow.
 */
bool platform_open_system_sounds(char *path, size_t length);

/**
 * @brief Releases the access given by platform_open_system_sounds().
 */
void platform_close_system_sounds(void);

#endif
