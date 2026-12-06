#include "platform/platform.h"

#include "platform/desktop/input_script.h"
#include "shared/logger.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

// Simulator only: we rely on the Windows system font instead of shipping one
#define DESKTOP_FONT_PATH "C:/Windows/Fonts/segoeui.ttf"
#define DESKTOP_BOLD_FONT_PATH "C:/Windows/Fonts/segoeuib.ttf"

#define WINDOW_TITLE "Aethra (simulator)"
#define STICK_DEAD_ZONE 16000
#define STICK_MAX 32767.0f

// Mirrors the layout of the Switch SD card next to the executable
#define SD_ROOT_SUBDIRECTORY "sdmc"
#define CONFIG_SUBDIRECTORY "/config/Aethra"
#define CONFIG_PATH_LENGTH 512

#define SIMULATED_BATTERY_PERCENT 82

static SDL_GameController *s_controller = NULL;
static char s_sd_root[CONFIG_PATH_LENGTH] = "";
static char s_config_directory[CONFIG_PATH_LENGTH] = "";

/**
 * @brief Adds a pointer event to the input of the frame, if there is room left.
 * @param input Input state of the frame.
 * @param type Kind of event.
 * @param x Horizontal position, in logical coordinates.
 * @param y Vertical position, in logical coordinates.
 */
static void push_pointer_event(PlatformInput *input, PointerEventType type, float x, float y) {
    if (input->pointer_event_count >= PLATFORM_MAX_POINTER_EVENTS) return;

    input->pointer_events[input->pointer_event_count] = (PointerEvent){ type, x, y };
    input->pointer_event_count++;
}

/**
 * @brief Opens the first available game controller, if none is open yet.
 */
static void open_first_controller(void) {
    if (s_controller != NULL) return;

    for (int index = 0; index < SDL_NumJoysticks(); index++) {
        if (!SDL_IsGameController(index)) continue;

        s_controller = SDL_GameControllerOpen(index);
        return;
    }
}

/**
 * @brief Handles one SDL event.
 * @param event Event to handle.
 * @param input Input state of the frame.
 */
static void handle_event(const SDL_Event *event, PlatformInput *input) {
    switch (event->type) {
    case SDL_QUIT:
        input->is_quit_requested = true;
        break;

    case SDL_CONTROLLERDEVICEADDED:
        open_first_controller();
        break;

    case SDL_CONTROLLERDEVICEREMOVED:
        if (s_controller != NULL
            && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(s_controller)) == event->cdevice.which) {
            SDL_GameControllerClose(s_controller);
            s_controller = NULL;
            open_first_controller();
        }
        break;

    case SDL_MOUSEBUTTONDOWN:
        if (event->button.button == SDL_BUTTON_LEFT)
            push_pointer_event(input, POINTER_DOWN, (float)event->button.x, (float)event->button.y);
        break;

    case SDL_MOUSEMOTION:
        if (event->motion.state & SDL_BUTTON_LMASK)
            push_pointer_event(input, POINTER_MOVE, (float)event->motion.x, (float)event->motion.y);
        break;

    case SDL_MOUSEBUTTONUP:
        if (event->button.button == SDL_BUTTON_LEFT)
            push_pointer_event(input, POINTER_UP, (float)event->button.x, (float)event->button.y);
        break;

    default:
        break;
    }
}

/**
 * @brief Checks whether the key producing a character is held, whatever the keyboard layout.
 * @param keys Keyboard state from SDL_GetKeyboardState().
 * @param character Key code of the character.
 * @return true if the key is held.
 */
static bool is_character_held(const Uint8 *keys, SDL_Keycode character) {
    SDL_Scancode scancode = SDL_GetScancodeFromKey(character);
    return scancode != SDL_SCANCODE_UNKNOWN && keys[scancode];
}

/**
 * @brief Reads the actions held on the keyboard.
 * @return Bit mask of the held actions.
 */
static uint32_t read_keyboard_actions(void) {
    const Uint8 *keys = SDL_GetKeyboardState(NULL);
    uint32_t held = 0;

    if (keys[SDL_SCANCODE_UP]) held |= 1u << ACTION_UP;
    if (keys[SDL_SCANCODE_DOWN]) held |= 1u << ACTION_DOWN;
    if (keys[SDL_SCANCODE_LEFT]) held |= 1u << ACTION_LEFT;
    if (keys[SDL_SCANCODE_RIGHT]) held |= 1u << ACTION_RIGHT;
    if (keys[SDL_SCANCODE_RETURN] || keys[SDL_SCANCODE_KP_ENTER] || keys[SDL_SCANCODE_SPACE])
        held |= 1u << ACTION_CONFIRM;
    if (keys[SDL_SCANCODE_BACKSPACE] || keys[SDL_SCANCODE_ESCAPE]) held |= 1u << ACTION_BACK;
    // Characters follow the keyboard layout, so that X is the key labelled X on AZERTY as well as QWERTY
    if (is_character_held(keys, SDLK_x)) held |= 1u << ACTION_MENU;
    if (is_character_held(keys, SDLK_y)) held |= 1u << ACTION_QUICK;
    if (keys[SDL_SCANCODE_PAGEUP] || is_character_held(keys, SDLK_q)) held |= 1u << ACTION_PREVIOUS_TAB;
    if (keys[SDL_SCANCODE_PAGEDOWN] || is_character_held(keys, SDLK_e)) held |= 1u << ACTION_NEXT_TAB;
    if (keys[SDL_SCANCODE_KP_MINUS] || is_character_held(keys, SDLK_MINUS)) held |= 1u << ACTION_SCREEN_OFF;
    if (keys[SDL_SCANCODE_KP_PLUS] || is_character_held(keys, SDLK_PLUS) || is_character_held(keys, SDLK_EQUALS))
        held |= 1u << ACTION_QUIT;

    return held;
}

/**
 * @brief Reads the actions held on the game controller.
 * @return Bit mask of the held actions, 0 if no controller is connected.
 */
static uint32_t read_controller_actions(void) {
    if (s_controller == NULL) return 0;

    uint32_t held = 0;
    Sint16 stick_x = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_LEFTX);
    Sint16 stick_y = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_LEFTY);

    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_DPAD_UP) || stick_y < -STICK_DEAD_ZONE)
        held |= 1u << ACTION_UP;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || stick_y > STICK_DEAD_ZONE)
        held |= 1u << ACTION_DOWN;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || stick_x < -STICK_DEAD_ZONE)
        held |= 1u << ACTION_LEFT;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || stick_x > STICK_DEAD_ZONE)
        held |= 1u << ACTION_RIGHT;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_A)) held |= 1u << ACTION_CONFIRM;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_B)) held |= 1u << ACTION_BACK;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_X)) held |= 1u << ACTION_MENU;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_Y)) held |= 1u << ACTION_QUICK;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_LEFTSHOULDER)) held |= 1u << ACTION_PREVIOUS_TAB;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)) held |= 1u << ACTION_NEXT_TAB;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_BACK)) held |= 1u << ACTION_SCREEN_OFF;
    if (SDL_GameControllerGetButton(s_controller, SDL_CONTROLLER_BUTTON_START)) held |= 1u << ACTION_QUIT;

    return held;
}

// Controller button of each ControllerButton
static const SDL_GameControllerButton GAME_CONTROLLER_BUTTONS[CONTROLLER_BUTTON_COUNT] = {
    [CONTROLLER_BUTTON_A] = SDL_CONTROLLER_BUTTON_A,
    [CONTROLLER_BUTTON_B] = SDL_CONTROLLER_BUTTON_B,
    [CONTROLLER_BUTTON_X] = SDL_CONTROLLER_BUTTON_X,
    [CONTROLLER_BUTTON_Y] = SDL_CONTROLLER_BUTTON_Y,
    [CONTROLLER_BUTTON_UP] = SDL_CONTROLLER_BUTTON_DPAD_UP,
    [CONTROLLER_BUTTON_DOWN] = SDL_CONTROLLER_BUTTON_DPAD_DOWN,
    [CONTROLLER_BUTTON_LEFT] = SDL_CONTROLLER_BUTTON_DPAD_LEFT,
    [CONTROLLER_BUTTON_RIGHT] = SDL_CONTROLLER_BUTTON_DPAD_RIGHT,
    [CONTROLLER_BUTTON_LEFT_STICK] = SDL_CONTROLLER_BUTTON_LEFTSTICK,
    [CONTROLLER_BUTTON_RIGHT_STICK] = SDL_CONTROLLER_BUTTON_RIGHTSTICK,
    [CONTROLLER_BUTTON_L] = SDL_CONTROLLER_BUTTON_LEFTSHOULDER,
    [CONTROLLER_BUTTON_R] = SDL_CONTROLLER_BUTTON_RIGHTSHOULDER,
    // The triggers are axes, read apart
    [CONTROLLER_BUTTON_ZL] = SDL_CONTROLLER_BUTTON_INVALID,
    [CONTROLLER_BUTTON_ZR] = SDL_CONTROLLER_BUTTON_INVALID,
    [CONTROLLER_BUTTON_MINUS] = SDL_CONTROLLER_BUTTON_BACK,
    [CONTROLLER_BUTTON_PLUS] = SDL_CONTROLLER_BUTTON_START,
};

// Button lit on the drawing by each action triggered from the keyboard or a script
static const ControllerButton ACTION_CONTROLLER_BUTTONS[ACTION_COUNT] = {
    [ACTION_UP] = CONTROLLER_BUTTON_UP,
    [ACTION_DOWN] = CONTROLLER_BUTTON_DOWN,
    [ACTION_LEFT] = CONTROLLER_BUTTON_LEFT,
    [ACTION_RIGHT] = CONTROLLER_BUTTON_RIGHT,
    [ACTION_CONFIRM] = CONTROLLER_BUTTON_A,
    [ACTION_BACK] = CONTROLLER_BUTTON_B,
    [ACTION_MENU] = CONTROLLER_BUTTON_X,
    [ACTION_QUICK] = CONTROLLER_BUTTON_Y,
    [ACTION_PREVIOUS_TAB] = CONTROLLER_BUTTON_L,
    [ACTION_NEXT_TAB] = CONTROLLER_BUTTON_R,
    [ACTION_SCREEN_OFF] = CONTROLLER_BUTTON_MINUS,
    [ACTION_QUIT] = CONTROLLER_BUTTON_PLUS,
};

/**
 * @brief Reads the buttons and sticks of the game controller.
 * @param controller State to fill; left empty when no controller is connected.
 */
static void read_game_controller_state(ControllerState *controller) {
    *controller = (ControllerState){ 0 };
    if (s_controller == NULL) return;

    for (int button = 0; button < CONTROLLER_BUTTON_COUNT; button++) {
        SDL_GameControllerButton controller_button = GAME_CONTROLLER_BUTTONS[button];
        if (controller_button == SDL_CONTROLLER_BUTTON_INVALID) continue;

        if (SDL_GameControllerGetButton(s_controller, controller_button)) controller->held_buttons |= 1u << button;
    }

    if (SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_TRIGGERLEFT) > STICK_DEAD_ZONE)
        controller->held_buttons |= 1u << CONTROLLER_BUTTON_ZL;
    if (SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > STICK_DEAD_ZONE)
        controller->held_buttons |= 1u << CONTROLLER_BUTTON_ZR;

    controller->left_x = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_LEFTX) / STICK_MAX;
    controller->left_y = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_LEFTY) / STICK_MAX;
    controller->right_x = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_RIGHTX) / STICK_MAX;
    controller->right_y = SDL_GameControllerGetAxis(s_controller, SDL_CONTROLLER_AXIS_RIGHTY) / STICK_MAX;
}

/**
 * @brief Lights the buttons matching actions, so that the keyboard and the scripts show on the drawing too.
 * @param controller State to complete.
 * @param actions Bit mask of the actions.
 */
static void add_actions_to_controller(ControllerState *controller, uint32_t actions) {
    for (int action = 0; action < ACTION_COUNT; action++) {
        if (actions & (1u << action)) controller->held_buttons |= 1u << ACTION_CONTROLLER_BUTTONS[action];
    }
}

bool platform_init(PlatformContext *context) {
    context->window = NULL;
    context->renderer = NULL;

    // Linear filtering keeps scaled rounded corners smooth
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        LOG_ERROR("SDL_Init failed: %s", SDL_GetError());
        return false;
    }

    if (TTF_Init() != 0) {
        LOG_ERROR("TTF_Init failed: %s", TTF_GetError());
        platform_shutdown(context);
        return false;
    }

    context->window = SDL_CreateWindow(
        WINDOW_TITLE,
        SDL_WINDOWPOS_CENTERED,
        SDL_WINDOWPOS_CENTERED,
        SCREEN_WIDTH,
        SCREEN_HEIGHT,
        SDL_WINDOW_RESIZABLE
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
    open_first_controller();
    input_script_init();

    return true;
}

void platform_shutdown(PlatformContext *context) {
    if (s_controller != NULL) {
        SDL_GameControllerClose(s_controller);
        s_controller = NULL;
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
}

bool platform_is_running(void) {
    return true;
}

void platform_poll_input(PlatformInput *input) {
    input->is_quit_requested = false;
    input->pointer_event_count = 0;

    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        handle_event(&event, input);
    }

    uint32_t controller_actions = read_controller_actions();
    input->held_actions = read_keyboard_actions() | controller_actions;
    input_script_poll(input);

    read_game_controller_state(&input->controller);
    add_actions_to_controller(&input->controller, input->held_actions & ~controller_actions);
}

void platform_present(PlatformContext *context) {
    input_script_capture(context->renderer);
    SDL_RenderPresent(context->renderer);
}

TTF_Font *platform_open_font(int point_size, bool is_bold) {
    const char *path = is_bold ? DESKTOP_BOLD_FONT_PATH : DESKTOP_FONT_PATH;
    TTF_Font *font = TTF_OpenFont(path, point_size);
    if (font == NULL) LOG_ERROR("Cannot open font %s: %s", path, TTF_GetError());

    return font;
}

const char *platform_get_sd_root(void) {
    if (s_sd_root[0] != '\0') return s_sd_root;

    // SDL_GetBasePath ends with a separator; fall back to the working directory if it fails
    char *base_path = SDL_GetBasePath();
    snprintf(s_sd_root, sizeof(s_sd_root), "%s%s", base_path != NULL ? base_path : "./", SD_ROOT_SUBDIRECTORY);
    SDL_free(base_path);

    for (char *character = s_sd_root; *character != '\0'; character++) {
        if (*character == '\\') *character = '/';
    }

    return s_sd_root;
}

const char *platform_get_config_directory(void) {
    if (s_config_directory[0] == '\0')
        snprintf(s_config_directory, sizeof(s_config_directory), "%s%s", platform_get_sd_root(), CONFIG_SUBDIRECTORY);

    return s_config_directory;
}

Language platform_get_system_language(void) {
    SDL_Locale *locales = SDL_GetPreferredLocales();
    if (locales == NULL) return LANGUAGE_EN;

    // Only the first preferred locale matters
    Language language = LANGUAGE_EN;
    if (locales[0].language != NULL && strcmp(locales[0].language, "fr") == 0) language = LANGUAGE_FR;

    SDL_free(locales);
    return language;
}

void platform_get_status(PlatformStatus *status) {
    status->is_application_mode = false;
    status->is_internet_connected = true;

    // The simulator shows the battery of the computer when it has one
    int percent = -1;
    SDL_PowerState state = SDL_GetPowerInfo(NULL, &percent);
    status->battery_percent = percent >= 0 ? percent : SIMULATED_BATTERY_PERCENT;
    status->is_charging = state == SDL_POWERSTATE_CHARGING || state == SDL_POWERSTATE_CHARGED;

    time_t now = time(NULL);
    struct tm *local = localtime(&now);
    status->hour = local != NULL ? local->tm_hour : 0;
    status->minute = local != NULL ? local->tm_min : 0;
}

void platform_set_backlight(bool is_on) {
    LOG_INFO("Simulated backlight %s", is_on ? "on" : "off");
}

void platform_set_background_running(bool is_running) {
    (void)is_running;
}

bool platform_is_in_focus(void) {
    return true;
}

void platform_set_keep_awake(bool is_awake) {
    LOG_INFO("Simulated keep awake %s", is_awake ? "on" : "off");
}
