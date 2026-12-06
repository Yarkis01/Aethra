#include "platform/platform.h"

#include <switch.h>

#include "shared/logger.h"

// Joystick button indexes exposed by the SDL2 Switch port
#define JOY_A 0
#define JOY_B 1
#define JOY_X 2
#define JOY_Y 3
#define JOY_LEFT_STICK 4
#define JOY_RIGHT_STICK 5
#define JOY_L 6
#define JOY_R 7
#define JOY_ZL 8
#define JOY_ZR 9
#define JOY_PLUS 10
#define JOY_MINUS 11
#define JOY_DPAD_LEFT 12
#define JOY_DPAD_UP 13
#define JOY_DPAD_RIGHT 14
#define JOY_DPAD_DOWN 15

#define JOY_AXIS_LEFT_X 0
#define JOY_AXIS_LEFT_Y 1
#define JOY_AXIS_RIGHT_X 2
#define JOY_AXIS_RIGHT_Y 3
#define STICK_DEAD_ZONE 16000
#define STICK_MAX 32767.0f

#define SD_ROOT "sdmc:"
#define CONFIG_DIRECTORY SD_ROOT "/config/Aethra"

static SDL_Joystick *s_joystick = NULL;
static PlFontData s_shared_font;
static bool s_is_shared_font_loaded = false;

// Services read by the header; each one is optional, a missing one only hides its information
static bool s_is_psm_ready = false;
static bool s_is_nifm_ready = false;
static bool s_is_lbl_ready = false;

/** Identifier of the finger driving the pointer, -1 when no finger is down. */
static SDL_FingerID s_active_finger = -1;

/**
 * @brief Adds a pointer event to the input of the frame, if there is room left.
 * @param input Input state of the frame.
 * @param type Kind of event.
 * @param x Horizontal position, normalized between 0 and 1.
 * @param y Vertical position, normalized between 0 and 1.
 */
static void push_pointer_event(PlatformInput *input, PointerEventType type, float x, float y) {
    if (input->pointer_event_count >= PLATFORM_MAX_POINTER_EVENTS) return;

    input->pointer_events[input->pointer_event_count] = (PointerEvent){ type, x * SCREEN_WIDTH, y * SCREEN_HEIGHT };
    input->pointer_event_count++;
}

/**
 * @brief Handles one SDL event. Only the first finger on the touch screen drives the pointer.
 * @param event Event to handle.
 * @param input Input state of the frame.
 */
static void handle_event(const SDL_Event *event, PlatformInput *input) {
    switch (event->type) {
    case SDL_QUIT:
        input->is_quit_requested = true;
        break;

    case SDL_FINGERDOWN:
        if (s_active_finger != -1) break;

        s_active_finger = event->tfinger.fingerId;
        push_pointer_event(input, POINTER_DOWN, event->tfinger.x, event->tfinger.y);
        break;

    case SDL_FINGERMOTION:
        if (event->tfinger.fingerId == s_active_finger)
            push_pointer_event(input, POINTER_MOVE, event->tfinger.x, event->tfinger.y);
        break;

    case SDL_FINGERUP:
        if (event->tfinger.fingerId != s_active_finger) break;

        s_active_finger = -1;
        push_pointer_event(input, POINTER_UP, event->tfinger.x, event->tfinger.y);
        break;

    default:
        break;
    }
}

// Joystick button of each ControllerButton
static const int JOYSTICK_BUTTONS[CONTROLLER_BUTTON_COUNT] = {
    [CONTROLLER_BUTTON_A] = JOY_A,
    [CONTROLLER_BUTTON_B] = JOY_B,
    [CONTROLLER_BUTTON_X] = JOY_X,
    [CONTROLLER_BUTTON_Y] = JOY_Y,
    [CONTROLLER_BUTTON_UP] = JOY_DPAD_UP,
    [CONTROLLER_BUTTON_DOWN] = JOY_DPAD_DOWN,
    [CONTROLLER_BUTTON_LEFT] = JOY_DPAD_LEFT,
    [CONTROLLER_BUTTON_RIGHT] = JOY_DPAD_RIGHT,
    [CONTROLLER_BUTTON_LEFT_STICK] = JOY_LEFT_STICK,
    [CONTROLLER_BUTTON_RIGHT_STICK] = JOY_RIGHT_STICK,
    [CONTROLLER_BUTTON_L] = JOY_L,
    [CONTROLLER_BUTTON_R] = JOY_R,
    [CONTROLLER_BUTTON_ZL] = JOY_ZL,
    [CONTROLLER_BUTTON_ZR] = JOY_ZR,
    [CONTROLLER_BUTTON_MINUS] = JOY_MINUS,
    [CONTROLLER_BUTTON_PLUS] = JOY_PLUS,
};

/**
 * @brief Reads the buttons and sticks of the controller (handheld or first player).
 * @param controller State to fill; left empty when no controller is open.
 */
static void read_controller_state(ControllerState *controller) {
    *controller = (ControllerState){ 0 };
    if (s_joystick == NULL) return;

    for (int button = 0; button < CONTROLLER_BUTTON_COUNT; button++) {
        if (SDL_JoystickGetButton(s_joystick, JOYSTICK_BUTTONS[button])) controller->held_buttons |= 1u << button;
    }

    controller->left_x = SDL_JoystickGetAxis(s_joystick, JOY_AXIS_LEFT_X) / STICK_MAX;
    controller->left_y = SDL_JoystickGetAxis(s_joystick, JOY_AXIS_LEFT_Y) / STICK_MAX;
    controller->right_x = SDL_JoystickGetAxis(s_joystick, JOY_AXIS_RIGHT_X) / STICK_MAX;
    controller->right_y = SDL_JoystickGetAxis(s_joystick, JOY_AXIS_RIGHT_Y) / STICK_MAX;
}

/**
 * @brief Turns the state of the controller into actions; the left stick moves like the directional buttons.
 * @param controller State of the controller.
 * @return Bit mask of the held actions.
 */
static uint32_t get_controller_actions(const ControllerState *controller) {
    const float dead_zone = STICK_DEAD_ZONE / STICK_MAX;
    uint32_t buttons = controller->held_buttons;
    uint32_t held = 0;

    if ((buttons & (1u << CONTROLLER_BUTTON_UP)) || controller->left_y < -dead_zone) held |= 1u << ACTION_UP;
    if ((buttons & (1u << CONTROLLER_BUTTON_DOWN)) || controller->left_y > dead_zone) held |= 1u << ACTION_DOWN;
    if ((buttons & (1u << CONTROLLER_BUTTON_LEFT)) || controller->left_x < -dead_zone) held |= 1u << ACTION_LEFT;
    if ((buttons & (1u << CONTROLLER_BUTTON_RIGHT)) || controller->left_x > dead_zone) held |= 1u << ACTION_RIGHT;
    if (buttons & (1u << CONTROLLER_BUTTON_A)) held |= 1u << ACTION_CONFIRM;
    if (buttons & (1u << CONTROLLER_BUTTON_B)) held |= 1u << ACTION_BACK;
    if (buttons & (1u << CONTROLLER_BUTTON_X)) held |= 1u << ACTION_MENU;
    if (buttons & (1u << CONTROLLER_BUTTON_Y)) held |= 1u << ACTION_QUICK;
    if (buttons & (1u << CONTROLLER_BUTTON_L)) held |= 1u << ACTION_PREVIOUS_TAB;
    if (buttons & (1u << CONTROLLER_BUTTON_R)) held |= 1u << ACTION_NEXT_TAB;
    if (buttons & (1u << CONTROLLER_BUTTON_MINUS)) held |= 1u << ACTION_SCREEN_OFF;
    if (buttons & (1u << CONTROLLER_BUTTON_PLUS)) held |= 1u << ACTION_QUIT;

    return held;
}

/**
 * @brief Loads the system shared font, so that no font has to be shipped with the application.
 */
static void load_shared_font(void) {
    Result result = plInitialize(PlServiceType_User);
    if (R_FAILED(result)) {
        LOG_ERROR("plInitialize failed: 0x%x", result);
        return;
    }

    result = plGetSharedFontByType(&s_shared_font, PlSharedFontType_Standard);
    if (R_FAILED(result)) {
        LOG_ERROR("plGetSharedFontByType failed: 0x%x", result);
        plExit();
        return;
    }

    s_is_shared_font_loaded = true;
}

/**
 * @brief Opens the services used for the header status and the backlight.
 */
static void open_status_services(void) {
    s_is_psm_ready = R_SUCCEEDED(psmInitialize());
    s_is_nifm_ready = R_SUCCEEDED(nifmInitialize(NifmServiceType_User));
    s_is_lbl_ready = R_SUCCEEDED(lblInitialize());
}

/**
 * @brief Closes the services opened by open_status_services(), turning the backlight back on first.
 */
static void close_status_services(void) {
    if (s_is_lbl_ready) {
        lblSwitchBacklightOn(0);
        lblExit();
        s_is_lbl_ready = false;
    }

    if (s_is_nifm_ready) {
        nifmExit();
        s_is_nifm_ready = false;
    }

    if (s_is_psm_ready) {
        psmExit();
        s_is_psm_ready = false;
    }
}

bool platform_init(PlatformContext *context) {
    context->window = NULL;
    context->renderer = NULL;

    load_shared_font();
    open_status_services();

    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    // Touches are handled through finger events, synthetic mouse events would duplicate them
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_JOYSTICK) != 0) {
        LOG_ERROR("SDL_Init failed: %s", SDL_GetError());
        platform_shutdown(context);
        return false;
    }

    if (TTF_Init() != 0) {
        LOG_ERROR("TTF_Init failed: %s", TTF_GetError());
        platform_shutdown(context);
        return false;
    }

    context->window = SDL_CreateWindow(
        "Aethra",
        SDL_WINDOWPOS_UNDEFINED,
        SDL_WINDOWPOS_UNDEFINED,
        SCREEN_WIDTH,
        SCREEN_HEIGHT,
        0
    );
    if (context->window == NULL) {
        LOG_ERROR("SDL_CreateWindow failed: %s", SDL_GetError());
        platform_shutdown(context);
        return false;
    }

    context->renderer = SDL_CreateRenderer(
        context->window,
        -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC
    );
    if (context->renderer == NULL) {
        LOG_ERROR("SDL_CreateRenderer failed: %s", SDL_GetError());
        platform_shutdown(context);
        return false;
    }

    SDL_RenderSetLogicalSize(context->renderer, SCREEN_WIDTH, SCREEN_HEIGHT);
    SDL_SetRenderDrawBlendMode(context->renderer, SDL_BLENDMODE_BLEND);

    // Joystick 0 combines the handheld mode and the first player
    s_joystick = SDL_JoystickOpen(0);
    if (s_joystick == NULL) LOG_WARN("SDL_JoystickOpen failed: %s", SDL_GetError());

    return true;
}

void platform_shutdown(PlatformContext *context) {
    close_status_services();

    if (s_joystick != NULL) {
        SDL_JoystickClose(s_joystick);
        s_joystick = NULL;
    }

    if (context->renderer != NULL) {
        SDL_DestroyRenderer(context->renderer);
        context->renderer = NULL;
    }

    if (context->window != NULL) {
        SDL_DestroyWindow(context->window);
        context->window = NULL;
    }

    if (TTF_WasInit()) TTF_Quit();
    SDL_Quit();

    // The shared font memory stays mapped as long as the pl service is open
    if (s_is_shared_font_loaded) {
        plExit();
        s_is_shared_font_loaded = false;
    }
}

bool platform_is_running(void) {
    return appletMainLoop();
}

void platform_poll_input(PlatformInput *input) {
    input->is_quit_requested = false;
    input->pointer_event_count = 0;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        handle_event(&event, input);
    }

    read_controller_state(&input->controller);
    input->held_actions = get_controller_actions(&input->controller);
}

void platform_present(PlatformContext *context) {
    SDL_RenderPresent(context->renderer);
}

TTF_Font *platform_open_font(int point_size, bool is_bold) {
    if (!s_is_shared_font_loaded) return NULL;

    SDL_RWops *stream = SDL_RWFromConstMem(s_shared_font.address, (int)s_shared_font.size);
    if (stream == NULL) {
        LOG_ERROR("SDL_RWFromConstMem failed: %s", SDL_GetError());
        return NULL;
    }

    TTF_Font *font = TTF_OpenFontRW(stream, 1, point_size);
    if (font == NULL) LOG_ERROR("TTF_OpenFontRW failed: %s", TTF_GetError());
    // The shared font has a single weight, bold is synthesized
    else if (is_bold) TTF_SetFontStyle(font, TTF_STYLE_BOLD);

    return font;
}

const char *platform_get_sd_root(void) {
    return SD_ROOT;
}

const char *platform_get_config_directory(void) {
    return CONFIG_DIRECTORY;
}

Language platform_get_system_language(void) {
    if (R_FAILED(setInitialize())) return LANGUAGE_EN;

    u64 language_code = 0;
    SetLanguage set_language = SetLanguage_ENUS;
    Result result = setGetSystemLanguage(&language_code);
    if (R_SUCCEEDED(result)) result = setMakeLanguage(language_code, &set_language);
    setExit();

    if (R_FAILED(result)) return LANGUAGE_EN;
    if (set_language == SetLanguage_FR || set_language == SetLanguage_FRCA) return LANGUAGE_FR;

    return LANGUAGE_EN;
}

void platform_get_status(PlatformStatus *status) {
    status->is_application_mode = appletGetAppletType() == AppletType_Application
        || appletGetAppletType() == AppletType_SystemApplication;

    NifmInternetConnectionStatus connection_status;
    status->is_internet_connected = s_is_nifm_ready
        && R_SUCCEEDED(nifmGetInternetConnectionStatus(NULL, NULL, &connection_status))
        && connection_status == NifmInternetConnectionStatus_Connected;

    u32 percent = 0;
    PsmChargerType charger = PsmChargerType_Unconnected;
    if (!s_is_psm_ready || R_FAILED(psmGetBatteryChargePercentage(&percent))) percent = 0;
    if (s_is_psm_ready) psmGetChargerType(&charger);

    status->battery_percent = (int)percent;
    status->is_charging = charger != PsmChargerType_Unconnected;

    // time() is in UTC on the Switch, the time zone of the console comes from the time service
    u64 timestamp = 0;
    TimeCalendarTime calendar_time = { 0 };
    TimeCalendarAdditionalInfo additional_info;
    if (R_SUCCEEDED(timeGetCurrentTime(TimeType_UserSystemClock, &timestamp)))
        timeToCalendarTimeWithMyRule(timestamp, &calendar_time, &additional_info);

    status->hour = calendar_time.hour;
    status->minute = calendar_time.minute;
}

void platform_set_backlight(bool is_on) {
    // Through the applet service, the backlight is off for Aethra only: the system lights it again on the HOME menu
    Result result = appletSetLcdBacklightOffEnabled(!is_on);
    if (R_SUCCEEDED(result)) return;

    // lbl sets the backlight of the whole console, which stays off after leaving Aethra
    LOG_WARN("The applet service cannot set the backlight (0x%X), lbl is used instead", (unsigned int)result);
    if (!s_is_lbl_ready) return;

    if (is_on) lblSwitchBacklightOn(0);
    else lblSwitchBacklightOff(0);
}

void platform_set_background_running(bool is_running) {
    AppletType type = appletGetAppletType();
    if (type != AppletType_Application && type != AppletType_SystemApplication) return;

    // Without suspension the threads go on behind the HOME menu; the default suspends them there
    AppletFocusHandlingMode mode = is_running ? AppletFocusHandlingMode_NoSuspend : AppletFocusHandlingMode_SuspendHomeSleep;
    Result result = appletSetFocusHandlingMode(mode);
    if (R_FAILED(result)) LOG_WARN("appletSetFocusHandlingMode failed: 0x%X", (unsigned int)result);
}

bool platform_is_in_focus(void) {
    return appletGetFocusState() == AppletFocusState_InFocus;
}

void platform_set_keep_awake(bool is_awake) {
    // Auto sleep only applies to an application; the media playback state also keeps an applet awake and the screen undimmed
    Result result = appletSetAutoSleepDisabled(is_awake);
    if (R_FAILED(result)) LOG_WARN("appletSetAutoSleepDisabled failed: 0x%X", (unsigned int)result);

    result = appletSetMediaPlaybackState(is_awake);
    if (R_FAILED(result)) LOG_WARN("appletSetMediaPlaybackState failed: 0x%X", (unsigned int)result);
}
