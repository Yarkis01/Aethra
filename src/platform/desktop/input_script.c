#include "platform/desktop/input_script.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared/logger.h"

#define SCRIPT_MAX_LENGTH 4096
#define STEP_MAX_LENGTH 512

/** Frames a button stays held, then released, so that each step is a new press. */
#define PRESS_FRAMES 2
#define RELEASE_FRAMES 8

/** Frames left to the first screen to settle before the script starts. */
#define START_DELAY_FRAMES 30

/**
 * @brief Button name used in scripts.
 */
typedef struct {
    const char *name;
    Action action;
} ScriptButton;

static const ScriptButton BUTTONS[] = {
    { "up", ACTION_UP },
    { "down", ACTION_DOWN },
    { "left", ACTION_LEFT },
    { "right", ACTION_RIGHT },
    { "a", ACTION_CONFIRM },
    { "b", ACTION_BACK },
    { "x", ACTION_MENU },
    { "y", ACTION_QUICK },
    { "l", ACTION_PREVIOUS_TAB },
    { "r", ACTION_NEXT_TAB },
    { "minus", ACTION_SCREEN_OFF },
    { "plus", ACTION_QUIT },
};

#define BUTTON_COUNT ((int)(sizeof(BUTTONS) / sizeof(BUTTONS[0])))

static char s_script[SCRIPT_MAX_LENGTH] = "";
/** Position of the next step in the script. */
static size_t s_cursor = 0;
static char s_step[STEP_MAX_LENGTH] = "";
/** Frames already spent on the current step. */
static int s_step_frame = 0;
static int s_wait_frames = START_DELAY_FRAMES;
static char s_pending_shot[STEP_MAX_LENGTH] = "";

/**
 * @brief Reads the next step of the script into s_step.
 * @return false when the script is over.
 */
static bool read_next_step(void) {
    while (s_script[s_cursor] == ' ') s_cursor++;
    if (s_script[s_cursor] == '\0') return false;

    size_t length = strcspn(s_script + s_cursor, " ");
    if (length >= sizeof(s_step)) length = sizeof(s_step) - 1;

    memcpy(s_step, s_script + s_cursor, length);
    s_step[length] = '\0';
    s_cursor += length;
    s_step_frame = 0;
    return true;
}

/**
 * @brief Finds the action of a button name.
 * @param name Name used in the script.
 * @return The action, ACTION_COUNT for an unknown name.
 */
static Action find_button(const char *name) {
    for (int index = 0; index < BUTTON_COUNT; index++) {
        if (strcmp(BUTTONS[index].name, name) == 0) return BUTTONS[index].action;
    }

    return ACTION_COUNT;
}

/**
 * @brief Adds a pointer event to the frame.
 * @param input Input state of the frame.
 * @param type Kind of event.
 * @param x Horizontal position.
 * @param y Vertical position.
 */
static void push_pointer(PlatformInput *input, PointerEventType type, float x, float y) {
    if (input->pointer_event_count >= PLATFORM_MAX_POINTER_EVENTS) return;

    input->pointer_events[input->pointer_event_count] = (PointerEvent){ type, x, y };
    input->pointer_event_count++;
}

/**
 * @brief Runs one frame of the current step.
 * @param input Input state of the frame.
 * @return true when the step is over.
 */
static bool run_step(PlatformInput *input) {
    int frame = s_step_frame++;

    if (strcmp(s_step, "quit") == 0) {
        input->is_quit_requested = true;
        return true;
    }

    if (strncmp(s_step, "wait:", 5) == 0) return frame >= atoi(s_step + 5);

    if (strncmp(s_step, "shot:", 5) == 0) {
        snprintf(s_pending_shot, sizeof(s_pending_shot), "%s", s_step + 5);
        return true;
    }

    float x = 0.0f;
    float y = 0.0f;
    if (sscanf(s_step, "tap:%f,%f", &x, &y) == 2) {
        if (frame == 0) push_pointer(input, POINTER_DOWN, x, y);
        if (frame == 1) push_pointer(input, POINTER_UP, x, y);
        return frame >= RELEASE_FRAMES;
    }

    Action action = find_button(s_step);
    if (action == ACTION_COUNT) {
        LOG_WARN("Unknown script step: %s", s_step);
        return true;
    }

    if (frame < PRESS_FRAMES) input->held_actions |= 1u << action;
    return frame >= PRESS_FRAMES + RELEASE_FRAMES;
}

void input_script_init(void) {
    const char *script = getenv("AETHRA_SCRIPT");
    if (script == NULL) return;

    snprintf(s_script, sizeof(s_script), "%s", script);
}

void input_script_poll(PlatformInput *input) {
    if (s_script[0] == '\0') return;

    if (s_wait_frames > 0) {
        s_wait_frames--;
        return;
    }

    if (s_step[0] == '\0' && !read_next_step()) {
        s_script[0] = '\0';
        return;
    }

    if (run_step(input)) s_step[0] = '\0';
}

void input_script_capture(SDL_Renderer *renderer) {
    if (s_pending_shot[0] == '\0') return;

    int width = 0;
    int height = 0;
    SDL_GetRendererOutputSize(renderer, &width, &height);
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, width, height, 32, SDL_PIXELFORMAT_ARGB8888);
    if (surface != NULL) {
        if (SDL_RenderReadPixels(renderer, NULL, SDL_PIXELFORMAT_ARGB8888, surface->pixels, surface->pitch) == 0)
            SDL_SaveBMP(surface, s_pending_shot);
        SDL_FreeSurface(surface);
    }

    s_pending_shot[0] = '\0';
}
