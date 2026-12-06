#include "features/system/system_tab.h"

#include <stdio.h>

#include "platform/platform.h"
#include "shared/format.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

#define SECTION_HEIGHT 448
#define SIDE_COLUMN_WIDTH 352
#define PERFORMANCE_WIDTH (LAYOUT_CONTENT_WIDTH - SIDE_COLUMN_WIDTH * 2 - LAYOUT_PANEL_GAP * 2)

#define PANEL_PADDING_X 24
#define PANEL_PADDING_Y 22
#define TITLE_FONT_SIZE 19
#define TITLE_HEIGHT 24

#define MODEL_GAP 14
#define MODEL_FONT_SIZE 30
#define BADGE_FONT_SIZE 14
#define BADGE_PADDING_X 12
#define BADGE_PADDING_Y 5
#define DRAWING_HEIGHT 118
#define CONSOLE_LINE_FONT_SIZE 15
#define CONSOLE_LINE_PADDING 7

#define STORAGE_GAP 14
#define STORAGE_ROW_GAP 10
#define STORAGE_ICON_HEIGHT 50
#define STORAGE_ICON_GAP 16
#define STORAGE_FREE_FONT_SIZE 20
#define STORAGE_DETAIL_FONT_SIZE 15
#define STORAGE_LINE_GAP 3
#define STORAGE_PANEL_HEIGHT (PANEL_PADDING_Y * 2 + TITLE_HEIGHT + STORAGE_GAP + STORAGE_ICON_HEIGHT * 2 + STORAGE_ROW_GAP)

#define NETWORK_LINE_FONT_SIZE 17
#define NETWORK_LINE_PADDING 10
#define WIFI_BAR_COUNT 4
#define WIFI_BAR_WIDTH 4
#define WIFI_BAR_GAP 3
#define WIFI_BAR_STEP 4
#define WIFI_BAR_MIN_HEIGHT 5

#define PERFORMANCE_PADDING 24
#define NOTE_FONT_SIZE 14
#define GAUGE_LABEL_FONT_SIZE 16
#define GAUGE_VALUE_FONT_SIZE 22
#define GAUGE_UNIT_FONT_SIZE 15
/** Space between the unit of a gauge and its percentage column. */
#define GAUGE_PERCENT_GAP 14
#define GAUGE_BAR_GAP 8
#define GAUGE_BAR_HEIGHT 6
/** Stripes of a bar whose value cannot be read: one every HATCH_PERIOD pixels, HATCH_WIDTH wide. */
#define HATCH_PERIOD 7
#define HATCH_WIDTH 3
#define HATCH_ALPHA 0x60
#define CORE_BAR_GAP 4
#define GAUGE_COUNT 3
#define SENSOR_PADDING_TOP 16
#define SENSOR_GAP 12
#define SENSOR_LABEL_FONT_SIZE 14
#define SENSOR_VALUE_FONT_SIZE 20
#define SENSOR_LINE_GAP 4

#define INFO_REFRESH_INTERVAL 10.0f
#define PERFORMANCE_REFRESH_INTERVAL 1.0f

#define DIALOG_WIDTH 480
#define BOOTLOADER_FOLDER "bootloader"
#define BOOTLOADER_PATH_LENGTH 512
#define TEXT_LENGTH 64
#define UNKNOWN_TEXT "—"

// Size of the console drawing in its own units, scaled to DRAWING_HEIGHT
#define DRAWING_VIEW_HEIGHT 118.0f
#define DRAWING_KNOB_RADIUS 7.0f
#define DRAWING_BUTTON_RADIUS 5.5f
/** Farthest the knob of a stick moves from the center of its well. */
#define DRAWING_KNOB_TRAVEL 4.0f
/** Deflection from which a stick lights up. */
#define DRAWING_STICK_THRESHOLD 0.25f
#define DRAWING_SMALL_BUTTON_RADIUS 3.0f

/**
 * @brief Point of the console drawing, in its own units.
 */
typedef struct {
    float x;
    float y;
} DrawingPoint;

/** Round buttons of the drawing: A, B, X, Y and the four directions, in the order of ControllerButton. */
#define ROUND_BUTTON_COUNT 8

static const DrawingPoint BUTTON_POSITIONS[ROUND_BUTTON_COUNT] = {
    { 283, 34 }, { 273, 44 }, { 273, 24 }, { 263, 34 },
    { 31, 64 }, { 31, 84 }, { 21, 74 }, { 41, 74 },
};

static const DrawingPoint LEFT_KNOB_POSITION = { 31, 34 };
static const DrawingPoint RIGHT_KNOB_POSITION = { 273, 80 };
static const DrawingPoint MINUS_POSITION = { 50, 14 };
static const DrawingPoint PLUS_POSITION = { 254, 14 };

static const char *const MODEL_NAMES[] = {
    [CONSOLE_MODEL_UNKNOWN] = "Switch",
    [CONSOLE_MODEL_SWITCH] = "Switch",
    [CONSOLE_MODEL_SWITCH_MARIKO] = "Switch",
    [CONSOLE_MODEL_SWITCH_LITE] = "Switch Lite",
    [CONSOLE_MODEL_SWITCH_OLED] = "Switch OLED",
};

/**
 * @brief Choices of the power menu.
 */
typedef enum {
    POWER_CHOICE_OFF,
    POWER_CHOICE_RESTART,
    POWER_CHOICE_HEKATE,
    POWER_CHOICE_COUNT
} PowerChoice;

/** First choice of the Hekate list: its menu; the boot entries follow. */
#define HEKATE_CHOICE_MENU 0

_Static_assert(HEKATE_MAX_BOOT_ENTRIES + 1 <= DIALOG_MAX_ITEMS, "The Hekate list must hold its menu and every entry");

/**
 * @brief Gets the rectangle of the console panel, on the left.
 * @return The rectangle.
 */
static SDL_FRect get_console_panel(void) {
    return (SDL_FRect){ LAYOUT_SCREEN_MARGIN, LAYOUT_CONTENT_TOP, SIDE_COLUMN_WIDTH, SECTION_HEIGHT };
}

/**
 * @brief Gets the rectangle of the storage panel, at the top of the middle column.
 * @return The rectangle.
 */
static SDL_FRect get_storage_panel(void) {
    float x = LAYOUT_SCREEN_MARGIN + SIDE_COLUMN_WIDTH + LAYOUT_PANEL_GAP;
    return (SDL_FRect){ x, LAYOUT_CONTENT_TOP, SIDE_COLUMN_WIDTH, STORAGE_PANEL_HEIGHT };
}

/**
 * @brief Gets the rectangle of the network panel, below the storage panel.
 * @return The rectangle.
 */
static SDL_FRect get_network_panel(void) {
    SDL_FRect storage = get_storage_panel();
    float top = storage.y + storage.h + LAYOUT_PANEL_GAP;
    return (SDL_FRect){ storage.x, top, SIDE_COLUMN_WIDTH, LAYOUT_CONTENT_TOP + SECTION_HEIGHT - top };
}

/**
 * @brief Gets the rectangle of the performance panel, on the right.
 * @return The rectangle.
 */
static SDL_FRect get_performance_panel(void) {
    float x = LAYOUT_SCREEN_MARGIN + (SIDE_COLUMN_WIDTH + LAYOUT_PANEL_GAP) * 2;
    return (SDL_FRect){ x, LAYOUT_CONTENT_TOP, PERFORMANCE_WIDTH, SECTION_HEIGHT };
}

/**
 * @brief Writes a reading followed by its unit, or a dash when it is unknown.
 * @param buffer Buffer receiving the text.
 * @param length Size of the buffer.
 * @param value Reading.
 * @param unit Unit written after the value, with a non-breaking space.
 */
static void format_reading(char *buffer, size_t length, int value, const char *unit) {
    if (value == SYSTEM_VALUE_UNKNOWN) snprintf(buffer, length, UNKNOWN_TEXT);
    else snprintf(buffer, length, "%d %s", value, unit);
}

/**
 * @brief Writes a percentage in the format of the language, or a dash when it is unknown.
 * @param buffer Buffer receiving the text.
 * @param length Size of the buffer.
 * @param value Percentage.
 */
static void format_percent(char *buffer, size_t length, int value) {
    if (value == SYSTEM_VALUE_UNKNOWN) snprintf(buffer, length, UNKNOWN_TEXT);
    else snprintf(buffer, length, i18n_get(STR_PERCENT_FORMAT), value);
}

/**
 * @brief Gets the average load of the cores that could be read.
 * @param performance Readings.
 * @return The load in percent, SYSTEM_VALUE_UNKNOWN when no core could be read.
 */
static int get_average_load(const PerformanceInfo *performance) {
    int total = 0;
    int count = 0;
    for (int core = 0; core < SYSTEM_CPU_CORE_COUNT; core++) {
        if (performance->cpu_core_load[core] == SYSTEM_VALUE_UNKNOWN) continue;

        total += performance->cpu_core_load[core];
        count++;
    }

    return count > 0 ? total / count : SYSTEM_VALUE_UNKNOWN;
}

/**
 * @brief Renders a label and its value.
 * @param line Line to render.
 * @param skin Skin providing the fonts.
 * @param font_size Size of both texts.
 * @param label Label.
 * @param value Value, a dash when empty.
 */
static void set_line(SystemLine *line, Skin *skin, int font_size, const char *label, const char *value) {
    text_texture_set(&line->label, skin->renderer, skin_get_font(skin, font_size, false), label, 0);
    text_texture_set(&line->value, skin->renderer, skin_get_font(skin, font_size, true), value[0] != '\0' ? value : UNKNOWN_TEXT, 0);
}

/**
 * @brief Renders the texts that come from the system information.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_info_texts(SystemTab *tab, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    const SystemInfo *info = &tab->info;
    char buffer[TEXT_LENGTH];

    text_texture_set(&tab->model, renderer, skin_get_font(skin, MODEL_FONT_SIZE, true), MODEL_NAMES[info->model], 0);
    text_texture_set(&tab->mmc_badge, renderer, skin_get_font(skin, BADGE_FONT_SIZE, true), info->is_emummc ? "emuMMC" : "sysMMC", 0);

    set_line(&tab->console_lines[0], skin, CONSOLE_LINE_FONT_SIZE, i18n_get(STR_SYSTEM_FIRMWARE), info->firmware);
    set_line(&tab->console_lines[1], skin, CONSOLE_LINE_FONT_SIZE, i18n_get(STR_SYSTEM_ATMOSPHERE), info->atmosphere);
    set_line(&tab->console_lines[2], skin, CONSOLE_LINE_FONT_SIZE, i18n_get(STR_SYSTEM_HEKATE), info->hekate);
    set_line(&tab->console_lines[3], skin, CONSOLE_LINE_FONT_SIZE, i18n_get(STR_SYSTEM_SERIAL), info->serial);

    const uint64_t totals[SYSTEM_STORAGE_COUNT] = { info->sd_total, info->nand_total };
    const uint64_t frees[SYSTEM_STORAGE_COUNT] = { info->sd_free, info->nand_free };
    const StringId names[SYSTEM_STORAGE_COUNT] = { STR_STORAGE_SD, STR_STORAGE_NAND };
    for (int index = 0; index < SYSTEM_STORAGE_COUNT; index++) {
        SystemStorageTexts *texts = &tab->storages[index];
        TTF_Font *detail_font = skin_get_font(skin, STORAGE_DETAIL_FONT_SIZE, false);
        char size[TEXT_LENGTH];

        format_size(size, sizeof(size), frees[index]);
        snprintf(buffer, sizeof(buffer), i18n_get(STR_STORAGE_FREE_FORMAT), size);
        text_texture_set(&texts->free_space, renderer, skin_get_font(skin, STORAGE_FREE_FONT_SIZE, true), totals[index] > 0 ? buffer : UNKNOWN_TEXT, 0);

        int used_percent = totals[index] > 0 ? (int)((totals[index] - frees[index]) * 100 / totals[index]) : SYSTEM_VALUE_UNKNOWN;
        format_percent(buffer, sizeof(buffer), used_percent);
        text_texture_set(&texts->percent, renderer, detail_font, buffer, 0);
        text_texture_set(&texts->name, renderer, detail_font, i18n_get(names[index]), 0);

        format_size_ratio(buffer, sizeof(buffer), totals[index] - frees[index], totals[index]);
        text_texture_set(&texts->usage, renderer, detail_font, totals[index] > 0 ? buffer : "", 0);
    }

    StringId connection = info->is_internet_connected ? STR_NETWORK_CONNECTED : STR_NETWORK_DISCONNECTED;
    StringId dns_mitm = info->dns_mitm == SYSTEM_VALUE_UNKNOWN ? STR_UNKNOWN : info->dns_mitm ? STR_ENABLED : STR_DISABLED;
    set_line(&tab->network_lines[0], skin, NETWORK_LINE_FONT_SIZE, i18n_get(STR_NETWORK_INTERNET), i18n_get(connection));
    set_line(&tab->network_lines[1], skin, NETWORK_LINE_FONT_SIZE, i18n_get(STR_NETWORK_DNS_MITM), i18n_get(dns_mitm));
    set_line(&tab->network_lines[2], skin, NETWORK_LINE_FONT_SIZE, i18n_get(STR_HEADER_WIFI), info->network_name[0] != '\0' ? info->network_name : i18n_get(STR_NONE));
    set_line(&tab->network_lines[3], skin, NETWORK_LINE_FONT_SIZE, i18n_get(STR_NETWORK_IP), info->ip_address);
}

/**
 * @brief Renders the texts of a gauge.
 * @param gauge Gauge to render.
 * @param skin Skin providing the fonts.
 * @param label Name of the gauge.
 * @param value Main value.
 * @param unit Unit or detail after the value.
 * @param percent Percentage, empty to hide it.
 */
static void set_gauge(SystemGaugeTexts *gauge, Skin *skin, StringId label, const char *value, const char *unit, const char *percent) {
    SDL_Renderer *renderer = skin->renderer;
    text_texture_set(&gauge->label, renderer, skin_get_font(skin, GAUGE_LABEL_FONT_SIZE, false), i18n_get(label), 0);
    text_texture_set(&gauge->value, renderer, skin_get_font(skin, GAUGE_VALUE_FONT_SIZE, true), value, 0);
    text_texture_set(&gauge->unit, renderer, skin_get_font(skin, GAUGE_UNIT_FONT_SIZE, false), unit, 0);
    text_texture_set(&gauge->percent, renderer, skin_get_font(skin, GAUGE_VALUE_FONT_SIZE, true), percent, 0);
}

/**
 * @brief Renders the texts that come from the performance readings.
 * @param tab Tab.
 * @param skin Skin providing the fonts.
 */
static void render_performance_texts(SystemTab *tab, Skin *skin) {
    const PerformanceInfo *performance = &tab->performance;
    char value[TEXT_LENGTH];
    char unit[TEXT_LENGTH];
    char percent[TEXT_LENGTH];

    bool has_cpu = performance->cpu_mhz != SYSTEM_VALUE_UNKNOWN;
    snprintf(value, sizeof(value), has_cpu ? "%d" : UNKNOWN_TEXT, performance->cpu_mhz);
    format_percent(percent, sizeof(percent), get_average_load(performance));
    set_gauge(&tab->cpu, skin, STR_PERFORMANCE_CPU, value, has_cpu ? "MHz" : "", percent);

    // The console does not report the load of the GPU, only its clock
    bool has_gpu = performance->gpu_mhz != SYSTEM_VALUE_UNKNOWN;
    snprintf(value, sizeof(value), has_gpu ? "%d" : UNKNOWN_TEXT, performance->gpu_mhz);
    set_gauge(&tab->gpu, skin, STR_PERFORMANCE_GPU, value, has_gpu ? "MHz" : "", "");

    bool has_ram = performance->ram_total > 0;
    // Shorter than the unit buffer, so that "/ " always fits in front of it
    char total[TEXT_LENGTH / 2];
    format_decimal(value, sizeof(value), performance->ram_used / (1024.0 * 1024.0 * 1024.0));
    format_size(total, sizeof(total), performance->ram_total);
    snprintf(unit, sizeof(unit), "/ %s", total);
    format_percent(percent, sizeof(percent), has_ram ? (int)(performance->ram_used * 100 / performance->ram_total) : SYSTEM_VALUE_UNKNOWN);
    set_gauge(&tab->ram, skin, STR_PERFORMANCE_RAM, has_ram ? value : UNKNOWN_TEXT, has_ram ? unit : "", percent);

    // The widest percentage sets the column, so that values never run into it whatever the font
    int widest = 0;
    format_percent(percent, sizeof(percent), 100);
    TTF_SizeUTF8(skin_get_font(skin, GAUGE_VALUE_FONT_SIZE, true), percent, &widest, NULL);
    tab->percent_column_width = widest + GAUGE_PERCENT_GAP;

    const StringId labels[SYSTEM_SENSOR_COUNT] = { STR_PERFORMANCE_CHIP, STR_PERFORMANCE_BOARD, STR_PERFORMANCE_BATTERY, STR_PERFORMANCE_FAN };
    char readings[SYSTEM_SENSOR_COUNT][TEXT_LENGTH];
    format_reading(readings[0], TEXT_LENGTH, performance->chip_celsius, "°C");
    format_reading(readings[1], TEXT_LENGTH, performance->board_celsius, "°C");
    format_reading(readings[2], TEXT_LENGTH, performance->battery_celsius, "°C");
    format_percent(readings[3], TEXT_LENGTH, performance->fan_percent);
    for (int index = 0; index < SYSTEM_SENSOR_COUNT; index++) {
        SystemLine *sensor = &tab->sensors[index];
        text_texture_set(&sensor->label, skin->renderer, skin_get_font(skin, SENSOR_LABEL_FONT_SIZE, false), i18n_get(labels[index]), 0);
        text_texture_set(&sensor->value, skin->renderer, skin_get_font(skin, SENSOR_VALUE_FONT_SIZE, true), readings[index], 0);
    }
}

/**
 * @brief Opens the power menu.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param focused_choice Choice focused first.
 */
static void open_power_dialog(SystemTab *tab, TabContext *context, PowerChoice focused_choice) {
    tab->is_hekate_available = platform_is_hekate_available();

    DialogContent content = {
        .title = STR_POWER_TITLE,
        .message = DIALOG_NO_TEXT,
        .item_count = POWER_CHOICE_COUNT,
        .confirm_label = STR_DIALOG_CONFIRM,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };
    content.items[POWER_CHOICE_OFF] = (DialogItem){
        .icon = ICON_POWER_OFF,
        .title = STR_POWER_OFF,
        .subtitle = STR_POWER_OFF_HINT,
        .is_enabled = true,
    };
    // On Mariko the modchip starts Hekate on any reboot, so restarting straight into Atmosphère is impossible
    bool is_mariko = platform_is_mariko();
    content.items[POWER_CHOICE_RESTART] = (DialogItem){
        .icon = ICON_RESTART,
        .title = STR_POWER_RESTART,
        .subtitle = STR_POWER_RESTART_HINT,
        .is_enabled = !is_mariko,
    };
    content.items[POWER_CHOICE_HEKATE] = (DialogItem){
        .icon = ICON_REBOOT_HEKATE,
        .title = STR_POWER_HEKATE,
        .subtitle = tab->is_hekate_available ? STR_POWER_HEKATE_HINT : STR_POWER_HEKATE_MISSING,
        .is_enabled = tab->is_hekate_available,
    };

    dialog_open(&tab->power_dialog, context->skin, &content, focused_choice);
}

/**
 * @brief Opens the list of Hekate: its menu, then its boot entries.
 * @param tab Tab, with the entries read.
 * @param context Shared resources and settings.
 */
static void open_hekate_dialog(SystemTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_POWER_HEKATE,
        .message = DIALOG_NO_TEXT,
        .item_count = 1 + tab->hekate_entries.count,
        .confirm_label = STR_HINT_RESTART,
        .cancel_label = STR_HINT_BACK,
        .width = DIALOG_WIDTH,
    };
    content.items[HEKATE_CHOICE_MENU] = (DialogItem){
        .icon = ICON_REBOOT_HEKATE,
        .title = STR_HEKATE_MENU,
        .subtitle = STR_HEKATE_MENU_HINT,
        .is_enabled = true,
    };

    // A Mariko keeps the number of the entry on 4 bits, so the entries past it cannot be started
    bool is_mariko = platform_is_mariko();
    for (int index = 0; index < tab->hekate_entries.count; index++) {
        const HekateBootEntry *entry = &tab->hekate_entries.entries[index];
        bool is_reachable = !is_mariko || entry->index <= HEKATE_MARIKO_MAX_INDEX;
        bool is_first_of_list = index == 0 || entry->is_in_ini_folder != tab->hekate_entries.entries[index - 1].is_in_ini_folder;
        DialogItem *item = &content.items[HEKATE_CHOICE_MENU + 1 + index];
        *item = (DialogItem){
            .icon = ICON_PLAY,
            .title = DIALOG_NO_TEXT,
            .subtitle = DIALOG_NO_TEXT,
            .is_enabled = is_reachable,
            .is_group_start = is_first_of_list,
        };
        snprintf(item->custom_title, sizeof(item->custom_title), "%s", entry->name);
        const char *subtitle = is_reachable ? entry->file : i18n_get(STR_HEKATE_ENTRY_UNREACHABLE);
        snprintf(item->custom_subtitle, sizeof(item->custom_subtitle), "%s", subtitle);
    }

    dialog_open(&tab->hekate_dialog, context->skin, &content, HEKATE_CHOICE_MENU);
}

/**
 * @brief Restarts into the menu of Hekate, or straight into the chosen boot entry.
 * @param tab Tab.
 * @param result What the user did with the list.
 * @param context Shared resources and settings.
 * @return What the application must do next.
 */
static TabRequest handle_hekate_result(SystemTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    int choice = dialog_get_focused(&tab->hekate_dialog);
    dialog_close(&tab->hekate_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) {
        // B goes back to the power menu the list was opened from
        open_power_dialog(tab, context, POWER_CHOICE_HEKATE);
        return TAB_REQUEST_NONE;
    }

    bool is_done = false;
    if (choice == HEKATE_CHOICE_MENU) {
        LOG_INFO("Power: restart to Hekate");
        is_done = platform_reboot_to_hekate();
    } else {
        const HekateBootEntry *entry = &tab->hekate_entries.entries[choice - HEKATE_CHOICE_MENU - 1];
        LOG_INFO("Power: restart to the Hekate entry %s (%d of %s)", entry->name, entry->index, entry->file);
        is_done = platform_reboot_to_hekate_entry(entry->index, entry->is_in_ini_folder);
    }

    if (!is_done) {
        LOG_ERROR("Power: restart to Hekate failed");
        sound_play(SOUND_EFFECT_ERROR);
    }

    return is_done ? TAB_REQUEST_QUIT : TAB_REQUEST_NONE;
}

/**
 * @brief Runs the chosen power action. On success the system closes Aethra, so the application quits.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did with the power menu.
 * @return What the application must do next.
 */
static TabRequest handle_power_result(SystemTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    PowerChoice choice = (PowerChoice)dialog_get_focused(&tab->power_dialog);
    dialog_close(&tab->power_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return TAB_REQUEST_NONE;

    // With boot entries to offer, Hekate opens a list of its own; without, the console restarts to its menu
    if (choice == POWER_CHOICE_HEKATE) {
        char bootloader_folder[BOOTLOADER_PATH_LENGTH];
        snprintf(bootloader_folder, sizeof(bootloader_folder), "%s/%s", platform_get_sd_root(), BOOTLOADER_FOLDER);
        hekate_boot_entries_read(&tab->hekate_entries, bootloader_folder);
        if (tab->hekate_entries.count > 0) {
            open_hekate_dialog(tab, context);
            return TAB_REQUEST_NONE;
        }
    }

    static const char *const CHOICE_NAMES[POWER_CHOICE_COUNT] = {
        [POWER_CHOICE_OFF] = "power off",
        [POWER_CHOICE_RESTART] = "restart",
        [POWER_CHOICE_HEKATE] = "restart to Hekate",
    };
    LOG_INFO("Power: %s", CHOICE_NAMES[choice]);

    bool is_done = false;
    if (choice == POWER_CHOICE_OFF) is_done = platform_power_off();
    else if (choice == POWER_CHOICE_RESTART) is_done = platform_reboot();
    else is_done = platform_reboot_to_hekate();

    if (!is_done) {
        LOG_ERROR("Power: %s failed", CHOICE_NAMES[choice]);
        sound_play(SOUND_EFFECT_ERROR);
    }

    return is_done ? TAB_REQUEST_QUIT : TAB_REQUEST_NONE;
}

/**
 * @brief Draws the title of a panel and its background.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param panel Rectangle of the panel.
 * @param title Rendered title.
 * @param padding_top Space above the title.
 */
static void draw_panel(Skin *skin, const Theme *theme, SDL_FRect panel, const TextTexture *title, float padding_top) {
    draw_rounded_rect(skin, panel, THEME_RADIUS_PANEL, theme->colors.surface);
    float title_y = panel.y + padding_top + (TITLE_HEIGHT - title->height) / 2.0f;
    draw_text(skin->renderer, title, panel.x + PANEL_PADDING_X, title_y, theme->colors.text_primary);
}

/**
 * @brief Draws lines of labels and values, the last one ending at a bottom edge, each with a separator above.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param lines Lines to draw.
 * @param count Number of lines.
 * @param left Left edge.
 * @param right Right edge.
 * @param bottom Bottom edge of the last line's text.
 * @param padding Space above and below each text.
 * @param last_value_color Color of the value of the line given by colored_index.
 * @param colored_index Index of the line whose value is colored, -1 for none.
 */
static void draw_lines(
    Skin *skin,
    const Theme *theme,
    const SystemLine *lines,
    int count,
    float left,
    float right,
    float bottom,
    float padding,
    SDL_Color last_value_color,
    int colored_index
) {
    float line_height = lines[0].label.height + padding * 2;
    float y = bottom - (line_height * count - padding);

    for (int index = 0; index < count; index++) {
        const SystemLine *line = &lines[index];
        SDL_Color value_color = index == colored_index ? last_value_color : theme->colors.text_primary;
        draw_rect(skin->renderer, (SDL_FRect){ left, y, right - left, 1 }, theme->colors.line);
        draw_text(skin->renderer, &line->label, left, y + padding, theme->colors.text_secondary);
        draw_text(skin->renderer, &line->value, right - line->value.width, y + padding, value_color);
        y += line_height;
    }
}

/**
 * @brief Tells whether a button of the controller is held.
 * @param controller State of the controller.
 * @param button Button to check.
 * @return true if the button is held.
 */
static bool is_controller_button_held(const ControllerState *controller, ControllerButton button) {
    return (controller->held_buttons & (1u << button)) != 0;
}

/**
 * @brief Draws a disc of the drawing.
 * @param skin Skin providing the shapes.
 * @param x Left edge of the drawing.
 * @param y Top edge of the drawing.
 * @param center Center of the disc, in drawing units.
 * @param radius Radius of the disc, in drawing units.
 * @param color Color of the disc.
 */
static void draw_disc(Skin *skin, float x, float y, DrawingPoint center, float radius, SDL_Color color) {
    float scale = DRAWING_HEIGHT / DRAWING_VIEW_HEIGHT;
    float size = radius * scale;
    SDL_FRect rect = { x + center.x * scale - size, y + center.y * scale - size, size * 2, size * 2 };
    draw_rounded_rect(skin, rect, (int)(size + 0.5f), color);
}

/**
 * @brief Draws the knob of a stick, moved like the stick and lit when it is pushed or clicked.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge of the drawing.
 * @param y Top edge of the drawing.
 * @param center Center of the well, in drawing units.
 * @param stick_x Horizontal position of the stick, from -1 to 1.
 * @param stick_y Vertical position of the stick, from -1 to 1.
 * @param is_clicked true when the stick is pressed down.
 */
static void draw_knob(
    Skin *skin,
    const Theme *theme,
    float x,
    float y,
    DrawingPoint center,
    float stick_x,
    float stick_y,
    bool is_clicked
) {
    bool is_moved = SDL_fabsf(stick_x) > DRAWING_STICK_THRESHOLD || SDL_fabsf(stick_y) > DRAWING_STICK_THRESHOLD;
    DrawingPoint knob = { center.x + stick_x * DRAWING_KNOB_TRAVEL, center.y + stick_y * DRAWING_KNOB_TRAVEL };
    SDL_Color color = is_clicked || is_moved ? theme->colors.accent : theme->colors.text_secondary;
    draw_disc(skin, x, y, knob, DRAWING_KNOB_RADIUS, color);
}

/**
 * @brief Draws the console as it is held: every button lights up while it is pressed, the sticks follow the thumbs.
 * @param tab Tab.
 * @param skin Skin providing the icons and shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge of the drawing.
 * @param y Top edge of the drawing.
 */
static void draw_console(const SystemTab *tab, Skin *skin, const Theme *theme, float x, float y) {
    const ControllerState *controller = &tab->controller;

    draw_icon(skin, ICON_CONSOLE_BODY, DRAWING_HEIGHT, x, y, theme->colors.surface_raised);
    draw_icon(skin, ICON_CONSOLE_WELLS, DRAWING_HEIGHT, x, y, theme->colors.background);
    draw_icon(skin, ICON_CONSOLE_OUTLINE, DRAWING_HEIGHT, x, y, theme->colors.text_secondary);

    draw_knob(skin, theme, x, y, LEFT_KNOB_POSITION, controller->left_x, controller->left_y, is_controller_button_held(controller, CONTROLLER_BUTTON_LEFT_STICK));
    draw_knob(skin, theme, x, y, RIGHT_KNOB_POSITION, controller->right_x, controller->right_y, is_controller_button_held(controller, CONTROLLER_BUTTON_RIGHT_STICK));

    SDL_Color minus_color = is_controller_button_held(controller, CONTROLLER_BUTTON_MINUS) ? theme->colors.accent : theme->colors.text_secondary;
    SDL_Color plus_color = is_controller_button_held(controller, CONTROLLER_BUTTON_PLUS) ? theme->colors.accent : theme->colors.text_secondary;
    draw_disc(skin, x, y, MINUS_POSITION, DRAWING_SMALL_BUTTON_RADIUS, minus_color);
    draw_disc(skin, x, y, PLUS_POSITION, DRAWING_SMALL_BUTTON_RADIUS, plus_color);

    for (int index = 0; index < ROUND_BUTTON_COUNT; index++) {
        if (is_controller_button_held(controller, (ControllerButton)index)) draw_disc(skin, x, y, BUTTON_POSITIONS[index], DRAWING_BUTTON_RADIUS, theme->colors.accent);
    }
}

/**
 * @brief Draws the console panel: MMC badge on the title line, model, drawing and versions.
 * @param tab Tab.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
static void draw_console_panel(const SystemTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect panel = get_console_panel();
    draw_panel(skin, theme, panel, &tab->console_title, PANEL_PADDING_Y);

    float x = panel.x + PANEL_PADDING_X;
    float right = panel.x + panel.w - PANEL_PADDING_X;

    // The badge sits at the end of the title line, so that a long model name never pushes it out of the panel
    float badge_width = tab->mmc_badge.width + BADGE_PADDING_X * 2;
    float badge_height = tab->mmc_badge.height + BADGE_PADDING_Y * 2;
    SDL_FRect badge = { right - badge_width, panel.y + PANEL_PADDING_Y + (TITLE_HEIGHT - badge_height) / 2.0f, badge_width, badge_height };
    draw_rounded_rect(skin, badge, THEME_RADIUS_INNER, theme->colors.accent_soft);
    draw_text(skin->renderer, &tab->mmc_badge, badge.x + BADGE_PADDING_X, badge.y + BADGE_PADDING_Y, theme->colors.accent);

    float model_y = panel.y + PANEL_PADDING_Y + TITLE_HEIGHT + MODEL_GAP;
    draw_text(skin->renderer, &tab->model, x, model_y, theme->colors.text_primary);

    // The drawing is centered in the room left between the model and the lines
    float bottom = panel.y + panel.h - PANEL_PADDING_Y;
    float line_height = tab->console_lines[0].label.height + CONSOLE_LINE_PADDING * 2;
    float lines_top = bottom - (line_height * SYSTEM_CONSOLE_LINE_COUNT - CONSOLE_LINE_PADDING);
    float room_top = model_y + tab->model.height;
    float drawing_width = icons_get_width(ICON_CONSOLE_BODY, DRAWING_HEIGHT);
    float drawing_x = x + (right - x - drawing_width) / 2.0f;
    float drawing_y = room_top + (lines_top - room_top - DRAWING_HEIGHT) / 2.0f;
    draw_console(tab, skin, theme, drawing_x, drawing_y);

    draw_lines(skin, theme, tab->console_lines, SYSTEM_CONSOLE_LINE_COUNT, x, right, bottom, CONSOLE_LINE_PADDING, theme->colors.text_primary, -1);
}

/**
 * @brief Draws one storage: its gauge icon and its texts.
 * @param texts Texts of the storage.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 * @param is_sd true for the microSD, false for the console memory.
 * @param used Fraction of the storage in use.
 * @param x Left edge.
 * @param y Top edge.
 * @param right Right edge.
 */
static void draw_storage(
    const SystemStorageTexts *texts,
    Skin *skin,
    const Theme *theme,
    bool is_sd,
    float used,
    float x,
    float y,
    float right
) {
    // The icon fills from the bottom: the microSD body spans 4 to 96, the chip 24 to 76, in units of 100
    float top = is_sd ? 0.04f : 0.24f;
    float bottom = is_sd ? 0.96f : 0.76f;
    float cut = bottom - used * (bottom - top);
    if (is_sd) {
        draw_icon(skin, ICON_SD_CARD, STORAGE_ICON_HEIGHT, x, y, theme->colors.surface_raised);
        draw_icon_bottom(skin, ICON_SD_CARD, STORAGE_ICON_HEIGHT, x, y, cut, theme->colors.accent);
    } else {
        // The pins fill with the body, so that the whole chip reads as one gauge
        draw_icon(skin, ICON_CHIP_PINS, STORAGE_ICON_HEIGHT, x, y, theme->colors.surface_raised);
        draw_icon(skin, ICON_CHIP_BODY, STORAGE_ICON_HEIGHT, x, y, theme->colors.surface_raised);
        draw_icon_bottom(skin, ICON_CHIP_PINS, STORAGE_ICON_HEIGHT, x, y, cut, theme->colors.accent);
        draw_icon_bottom(skin, ICON_CHIP_BODY, STORAGE_ICON_HEIGHT, x, y, cut, theme->colors.accent);
    }

    float text_x = x + icons_get_width(ICON_SD_CARD, STORAGE_ICON_HEIGHT) + STORAGE_ICON_GAP;
    float block_height = texts->free_space.height + STORAGE_LINE_GAP + texts->name.height;
    float line_y = y + (STORAGE_ICON_HEIGHT - block_height) / 2.0f;
    float detail_y = line_y + texts->free_space.height + STORAGE_LINE_GAP;
    float percent_y = line_y + texts->free_space.height - texts->percent.height;

    draw_text(skin->renderer, &texts->free_space, text_x, line_y, theme->colors.text_primary);
    draw_text(skin->renderer, &texts->percent, right - texts->percent.width, percent_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &texts->name, text_x, detail_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &texts->usage, right - texts->usage.width, detail_y, theme->colors.text_secondary);
}

/**
 * @brief Draws the storage panel.
 * @param tab Tab.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 */
static void draw_storage_panel(const SystemTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect panel = get_storage_panel();
    draw_panel(skin, theme, panel, &tab->storage_title, PANEL_PADDING_Y);

    const SystemInfo *info = &tab->info;
    float sd_used = info->sd_total > 0 ? (float)(info->sd_total - info->sd_free) / info->sd_total : 0.0f;
    float nand_used = info->nand_total > 0 ? (float)(info->nand_total - info->nand_free) / info->nand_total : 0.0f;

    float x = panel.x + PANEL_PADDING_X;
    float right = panel.x + panel.w - PANEL_PADDING_X;
    float y = panel.y + PANEL_PADDING_Y + TITLE_HEIGHT + STORAGE_GAP;
    draw_storage(&tab->storages[0], skin, theme, true, sd_used, x, y, right);
    draw_storage(&tab->storages[1], skin, theme, false, nand_used, x, y + STORAGE_ICON_HEIGHT + STORAGE_ROW_GAP, right);
}

/**
 * @brief Draws the network panel and the strength of the Wi-Fi signal.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_network_panel(const SystemTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect panel = get_network_panel();
    draw_panel(skin, theme, panel, &tab->network_title, PANEL_PADDING_Y);

    float right = panel.x + panel.w - PANEL_PADDING_X;
    int active_bars = tab->info.is_internet_connected ? tab->info.wifi_bars + 1 : 0;
    float bars_bottom = panel.y + PANEL_PADDING_Y + (TITLE_HEIGHT + WIFI_BAR_MIN_HEIGHT + WIFI_BAR_STEP * (WIFI_BAR_COUNT - 1)) / 2.0f;
    float bar_x = right - WIFI_BAR_COUNT * WIFI_BAR_WIDTH - (WIFI_BAR_COUNT - 1) * WIFI_BAR_GAP;
    for (int index = 0; index < WIFI_BAR_COUNT; index++) {
        float height = WIFI_BAR_MIN_HEIGHT + WIFI_BAR_STEP * index;
        SDL_FRect bar = { bar_x + index * (WIFI_BAR_WIDTH + WIFI_BAR_GAP), bars_bottom - height, WIFI_BAR_WIDTH, height };
        draw_rounded_rect(skin, bar, WIFI_BAR_WIDTH / 2, index < active_bars ? theme->colors.text_primary : theme->colors.surface_raised);
    }

    // DNS MITM shows in green when it is enabled, like on the canvas
    SDL_Color dns_color = tab->info.dns_mitm == 1 ? theme->colors.success : theme->colors.text_primary;
    float bottom = panel.y + panel.h - PANEL_PADDING_Y;
    draw_lines(skin, theme, tab->network_lines, SYSTEM_NETWORK_LINE_COUNT, panel.x + PANEL_PADDING_X, right, bottom, NETWORK_LINE_PADDING, dns_color, 1);
}

/**
 * @brief Draws a bar filled up to a percentage.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param rect Area of the bar.
 * @param percent Fill, in percent; nothing is filled when unknown.
 */
static void draw_bar(Skin *skin, const Theme *theme, SDL_FRect rect, int percent) {
    draw_rounded_rect(skin, rect, GAUGE_BAR_HEIGHT / 2, theme->colors.surface_raised);
    if (percent <= 0) return;

    SDL_FRect fill = rect;
    fill.w = rect.w * (percent > 100 ? 100 : percent) / 100.0f;
    draw_rounded_rect(skin, fill, GAUGE_BAR_HEIGHT / 2, theme->colors.accent);
}

/**
 * @brief Draws an empty bar crossed by diagonal stripes, for a value the console does not report.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param rect Area of the bar.
 */
static void draw_unavailable_bar(Skin *skin, const Theme *theme, SDL_FRect rect) {
    SDL_Renderer *renderer = skin->renderer;
    draw_rounded_rect(skin, rect, GAUGE_BAR_HEIGHT / 2, theme->colors.surface_raised);

    // The stripes stop before the rounded ends
    SDL_Rect clip = { (int)(rect.x + rect.h / 2.0f), (int)rect.y, (int)(rect.w - rect.h), (int)rect.h };
    SDL_RenderSetClipRect(renderer, &clip);

    SDL_Color color = theme->colors.text_secondary;
    color.a = HATCH_ALPHA;
    const int indices[6] = { 0, 1, 2, 0, 2, 3 };
    float bottom = rect.y + rect.h;
    for (float left = rect.x - rect.h; left < rect.x + rect.w; left += HATCH_PERIOD) {
        SDL_Vertex stripe[4] = {
            { { left, bottom }, color, { 0.0f, 0.0f } },
            { { left + HATCH_WIDTH, bottom }, color, { 0.0f, 0.0f } },
            { { left + HATCH_WIDTH + rect.h, rect.y }, color, { 0.0f, 0.0f } },
            { { left + rect.h, rect.y }, color, { 0.0f, 0.0f } },
        };
        SDL_RenderGeometry(renderer, NULL, stripe, 4, indices, 6);
    }

    SDL_RenderSetClipRect(renderer, NULL);
}

/**
 * @brief Draws the header line of a gauge: label on the left, value, unit and percentage on the right.
 * @param gauge Texts of the gauge.
 * @param skin Skin providing the fonts.
 * @param theme Theme providing the colors.
 * @param left Left edge.
 * @param right Right edge.
 * @param y Top edge.
 * @param percent_width Width of the percentage column, kept even when the gauge has no percentage.
 * @return Bottom edge of the line.
 */
static float draw_gauge_header(
    const SystemGaugeTexts *gauge,
    Skin *skin,
    const Theme *theme,
    float left,
    float right,
    float y,
    float percent_width
) {
    float baseline_height = gauge->value.height;
    float percent_x = right - gauge->percent.width;
    float unit_x = right - percent_width - gauge->unit.width;
    float value_x = unit_x - (gauge->unit.width > 0 ? 5.0f : 0.0f) - gauge->value.width;

    draw_text(skin->renderer, &gauge->label, left, y + baseline_height - gauge->label.height - 2, theme->colors.text_secondary);
    draw_text(skin->renderer, &gauge->value, value_x, y, theme->colors.text_primary);
    draw_text(skin->renderer, &gauge->unit, unit_x, y + baseline_height - gauge->unit.height - 2, theme->colors.text_secondary);
    draw_text(skin->renderer, &gauge->percent, percent_x, y, theme->colors.text_primary);
    return y + baseline_height;
}

/**
 * @brief Draws the performance panel: processor, graphics, memory and sensors.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_performance_panel(const SystemTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect panel = get_performance_panel();
    draw_panel(skin, theme, panel, &tab->performance_title, PERFORMANCE_PADDING);

    float left = panel.x + PERFORMANCE_PADDING;
    float right = panel.x + panel.w - PERFORMANCE_PADDING;
    float title_bottom = panel.y + PERFORMANCE_PADDING + TITLE_HEIGHT;
    draw_text(skin->renderer, &tab->performance_note, right - tab->performance_note.width, title_bottom - tab->performance_note.height - 2, theme->colors.text_secondary);

    // Sensors sit at the bottom, the three gauges share the space above them evenly
    float sensors_height = SENSOR_PADDING_TOP + tab->sensors[0].label.height + SENSOR_LINE_GAP + tab->sensors[0].value.height;
    float sensors_top = panel.y + panel.h - PERFORMANCE_PADDING - sensors_height;
    float gauge_height = tab->cpu.value.height + GAUGE_BAR_GAP + GAUGE_BAR_HEIGHT;
    float spacing = (sensors_top - title_bottom - gauge_height * GAUGE_COUNT) / (GAUGE_COUNT + 1);

    float y = title_bottom + spacing;
    float percent_width = tab->percent_column_width;
    float bar_y = draw_gauge_header(&tab->cpu, skin, theme, left, right, y, percent_width) + GAUGE_BAR_GAP;
    float core_width = (right - left - CORE_BAR_GAP * (SYSTEM_CPU_CORE_COUNT - 1)) / SYSTEM_CPU_CORE_COUNT;
    for (int core = 0; core < SYSTEM_CPU_CORE_COUNT; core++) {
        SDL_FRect bar = { left + core * (core_width + CORE_BAR_GAP), bar_y, core_width, GAUGE_BAR_HEIGHT };
        draw_bar(skin, theme, bar, tab->performance.cpu_core_load[core]);
    }

    y += gauge_height + spacing;
    bar_y = draw_gauge_header(&tab->gpu, skin, theme, left, right, y, percent_width) + GAUGE_BAR_GAP;
    draw_unavailable_bar(skin, theme, (SDL_FRect){ left, bar_y, right - left, GAUGE_BAR_HEIGHT });

    y += gauge_height + spacing;
    bar_y = draw_gauge_header(&tab->ram, skin, theme, left, right, y, percent_width) + GAUGE_BAR_GAP;
    int ram_percent = tab->performance.ram_total > 0 ? (int)(tab->performance.ram_used * 100 / tab->performance.ram_total) : 0;
    draw_bar(skin, theme, (SDL_FRect){ left, bar_y, right - left, GAUGE_BAR_HEIGHT }, ram_percent);

    draw_rect(skin->renderer, (SDL_FRect){ left, sensors_top, right - left, 1 }, theme->colors.line);
    float column_width = (right - left - SENSOR_GAP * (SYSTEM_SENSOR_COUNT - 1)) / SYSTEM_SENSOR_COUNT;
    for (int index = 0; index < SYSTEM_SENSOR_COUNT; index++) {
        const SystemLine *sensor = &tab->sensors[index];
        float x = left + index * (column_width + SENSOR_GAP);
        float label_y = sensors_top + SENSOR_PADDING_TOP;
        draw_text(skin->renderer, &sensor->label, x, label_y, theme->colors.text_secondary);
        draw_text(skin->renderer, &sensor->value, x, label_y + sensor->label.height + SENSOR_LINE_GAP, theme->colors.text_primary);
    }
}

void system_tab_init(SystemTab *tab, TabContext *context) {
    *tab = (SystemTab){ 0 };
    platform_read_system_info(&tab->info);

    // The serial number, the network name and the address stay out of the log, which may be shared
    const SystemInfo *info = &tab->info;
    LOG_INFO(
        "Console: %s%s, firmware %s, Atmosphere %s, Hekate %s, %s",
        MODEL_NAMES[info->model],
        info->model == CONSOLE_MODEL_SWITCH_MARIKO ? " (Mariko)" : "",
        info->firmware[0] != '\0' ? info->firmware : "?",
        info->atmosphere[0] != '\0' ? info->atmosphere : "?",
        info->hekate[0] != '\0' ? info->hekate : "none",
        info->is_emummc ? "emuMMC" : "sysMMC"
    );
    platform_read_performance(&tab->performance);
    tab->info_timer = INFO_REFRESH_INTERVAL;
    tab->performance_timer = PERFORMANCE_REFRESH_INTERVAL;
    system_tab_refresh_texts(tab, context);
}

/**
 * @brief Releases a label and its value.
 * @param line Line to release.
 */
static void destroy_line(SystemLine *line) {
    text_texture_destroy(&line->label);
    text_texture_destroy(&line->value);
}

/**
 * @brief Releases the texts of a gauge.
 * @param gauge Gauge to release.
 */
static void destroy_gauge(SystemGaugeTexts *gauge) {
    text_texture_destroy(&gauge->label);
    text_texture_destroy(&gauge->value);
    text_texture_destroy(&gauge->unit);
    text_texture_destroy(&gauge->percent);
}

void system_tab_destroy(SystemTab *tab) {
    dialog_close(&tab->power_dialog);
    dialog_close(&tab->hekate_dialog);
    text_texture_destroy(&tab->console_title);
    text_texture_destroy(&tab->model);
    text_texture_destroy(&tab->mmc_badge);
    for (int index = 0; index < SYSTEM_CONSOLE_LINE_COUNT; index++) destroy_line(&tab->console_lines[index]);

    text_texture_destroy(&tab->storage_title);
    for (int index = 0; index < SYSTEM_STORAGE_COUNT; index++) {
        text_texture_destroy(&tab->storages[index].free_space);
        text_texture_destroy(&tab->storages[index].percent);
        text_texture_destroy(&tab->storages[index].name);
        text_texture_destroy(&tab->storages[index].usage);
    }

    text_texture_destroy(&tab->network_title);
    for (int index = 0; index < SYSTEM_NETWORK_LINE_COUNT; index++) destroy_line(&tab->network_lines[index]);

    text_texture_destroy(&tab->performance_title);
    text_texture_destroy(&tab->performance_note);
    destroy_gauge(&tab->cpu);
    destroy_gauge(&tab->gpu);
    destroy_gauge(&tab->ram);
    for (int index = 0; index < SYSTEM_SENSOR_COUNT; index++) destroy_line(&tab->sensors[index]);
}

void system_tab_refresh_texts(SystemTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    TTF_Font *title_font = skin_get_font(skin, TITLE_FONT_SIZE, true);
    text_texture_set(&tab->console_title, skin->renderer, title_font, i18n_get(STR_SYSTEM_CONSOLE), 0);
    text_texture_set(&tab->storage_title, skin->renderer, title_font, i18n_get(STR_SYSTEM_STORAGE), 0);
    text_texture_set(&tab->network_title, skin->renderer, title_font, i18n_get(STR_SYSTEM_NETWORK), 0);
    text_texture_set(&tab->performance_title, skin->renderer, title_font, i18n_get(STR_SYSTEM_PERFORMANCE), 0);
    text_texture_set(&tab->performance_note, skin->renderer, skin_get_font(skin, NOTE_FONT_SIZE, false), i18n_get(STR_PERFORMANCE_REFRESH), 0);

    render_info_texts(tab, skin);
    render_performance_texts(tab, skin);
    dialog_refresh_texts(&tab->power_dialog, skin);
    dialog_refresh_texts(&tab->hekate_dialog, skin);
}

void system_tab_set_controller(SystemTab *tab, const ControllerState *controller) {
    tab->controller = *controller;
}

void system_tab_update(SystemTab *tab, TabContext *context, float delta_time, bool is_visible) {
    if (!is_visible) return;

    tab->performance_timer -= delta_time;
    if (tab->performance_timer <= 0.0f) {
        tab->performance_timer = PERFORMANCE_REFRESH_INTERVAL;
        platform_read_performance(&tab->performance);
        render_performance_texts(tab, context->skin);
    }

    tab->info_timer -= delta_time;
    if (tab->info_timer <= 0.0f) {
        tab->info_timer = INFO_REFRESH_INTERVAL;
        platform_read_system_info(&tab->info);
        render_info_texts(tab, context->skin);
    }
}

TabRequest system_tab_handle_actions(SystemTab *tab, TabContext *context, uint32_t actions) {
    if (tab->hekate_dialog.is_open) return handle_hekate_result(tab, context, dialog_handle_actions(&tab->hekate_dialog, actions));
    if (tab->power_dialog.is_open) return handle_power_result(tab, context, dialog_handle_actions(&tab->power_dialog, actions));

    if (actions & (1u << ACTION_MENU)) open_power_dialog(tab, context, POWER_CHOICE_OFF);
    return TAB_REQUEST_NONE;
}

TabRequest system_tab_handle_tap(SystemTab *tab, TabContext *context, float x, float y) {
    if (tab->hekate_dialog.is_open) return handle_hekate_result(tab, context, dialog_handle_tap(&tab->hekate_dialog, x, y));
    if (tab->power_dialog.is_open) return handle_power_result(tab, context, dialog_handle_tap(&tab->power_dialog, x, y));

    return TAB_REQUEST_NONE;
}

bool system_tab_is_modal(const SystemTab *tab) {
    return tab->power_dialog.is_open || tab->hekate_dialog.is_open;
}

FooterLabels system_tab_get_footer_labels(const SystemTab *tab) {
    (void)tab;
    return (FooterLabels){ FOOTER_NO_LABEL, FOOTER_NO_LABEL, STR_HINT_POWER, FOOTER_NO_LABEL };
}

void system_tab_draw(const SystemTab *tab, TabContext *context) {
    draw_console_panel(tab, context->skin, context->theme);
    draw_storage_panel(tab, context->skin, context->theme);
    draw_network_panel(tab, context->skin, context->theme);
    draw_performance_panel(tab, context->skin, context->theme);
}

void system_tab_draw_dialog(const SystemTab *tab, TabContext *context) {
    dialog_draw(&tab->power_dialog, context->skin, context->theme);
    dialog_draw(&tab->hekate_dialog, context->skin, context->theme);
}
