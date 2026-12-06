#include "platform/platform.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "shared/logger.h"

#define GIGABYTE (1024ull * 1024ull * 1024ull)

// Values of the design canvas, so that the simulator looks like the mockups
#define SIMULATED_CPU_MHZ 1785
#define SIMULATED_GPU_MHZ 768

void platform_read_system_info(SystemInfo *info) {
    memset(info, 0, sizeof(*info));
    info->model = CONSOLE_MODEL_SWITCH_OLED;
    info->is_emummc = true;
    snprintf(info->firmware, sizeof(info->firmware), "19.0.1");
    snprintf(info->atmosphere, sizeof(info->atmosphere), "1.8.0");
    snprintf(info->hekate, sizeof(info->hekate), "6.2.2");
    snprintf(info->serial, sizeof(info->serial), "XTW70012345678");

    info->sd_total = 512 * GIGABYTE;
    info->sd_free = 100 * GIGABYTE;
    info->nand_total = 57 * GIGABYTE;
    info->nand_free = 39 * GIGABYTE;

    platform_read_network(info);
    info->dns_mitm = 1;
}

uint64_t platform_get_file_part_size(void) {
    return 0;
}

bool platform_set_concatenation_file(const char *path) {
    LOG_WARN("Concatenation files only exist on the Switch: %s", path);
    return false;
}

bool platform_read_sd_space(uint64_t *total, uint64_t *free_space) {
    *total = 512 * GIGABYTE;
    *free_space = 100 * GIGABYTE;
    return true;
}

bool platform_read_console_space(uint64_t *total, uint64_t *free_space) {
    *total = 57 * GIGABYTE;
    *free_space = 39 * GIGABYTE;
    return true;
}

bool platform_open_wifi_settings(void) {
    return false;
}

void platform_read_network(SystemInfo *info) {
    bool is_connected = getenv("AETHRA_NO_WIFI") == NULL;
    info->is_internet_connected = is_connected;
    info->wifi_bars = is_connected ? 3 : 0;
    snprintf(info->network_name, sizeof(info->network_name), "%s", is_connected ? "Maison-5G" : "");
    snprintf(info->ip_address, sizeof(info->ip_address), "%s", is_connected ? "192.168.1.42" : "");
}

void platform_read_performance(PerformanceInfo *info) {
    // Loads drift slowly so that the refresh can be seen
    float time = SDL_GetTicks() / 1000.0f;
    static const int BASE_LOADS[SYSTEM_CPU_CORE_COUNT] = { 31, 18, 12, 31 };
    for (int core = 0; core < SYSTEM_CPU_CORE_COUNT; core++) {
        info->cpu_core_load[core] = BASE_LOADS[core] + (int)(6.0f * sinf(time + core));
    }

    info->cpu_mhz = SIMULATED_CPU_MHZ;
    info->gpu_mhz = SIMULATED_GPU_MHZ;
    info->ram_used = 2150ull * 1024ull * 1024ull;
    info->ram_total = 3277ull * 1024ull * 1024ull;
    info->chip_celsius = 48;
    info->board_celsius = 41;
    info->battery_celsius = 32;
    info->fan_percent = 32;
}

bool platform_is_mariko(void) {
    // Set AETHRA_MARIKO to see the menus of a Mariko console in the simulator
    return getenv("AETHRA_MARIKO") != NULL;
}

bool platform_is_hekate_available(void) {
    // Set AETHRA_NO_HEKATE to see the screens of a console without Hekate in the simulator
    return getenv("AETHRA_NO_HEKATE") == NULL;
}

bool platform_power_off(void) {
    LOG_INFO("Simulated power off");
    return true;
}

bool platform_reboot(void) {
    LOG_INFO("Simulated reboot");
    return true;
}

bool platform_reboot_to_hekate(void) {
    LOG_INFO("Simulated reboot to Hekate");
    return true;
}

bool platform_reboot_to_ums(void) {
    LOG_INFO("Simulated reboot to Hekate UMS");
    return true;
}

bool platform_reboot_to_hekate_entry(int index, bool is_in_ini_folder) {
    LOG_INFO("Simulated reboot to Hekate entry %d of %s", index, is_in_ini_folder ? "the ini folder" : "hekate_ipl.ini");
    return true;
}

bool platform_launch_homebrew(const char *path) {
    LOG_INFO("Simulated launch of %s", path);
    return true;
}

bool platform_install_forwarder(const ForwarderRequest *request) {
    LOG_INFO(
        "Simulated forwarder install of %s: name \"%s\", arguments \"%s\", user %s, icon of %u bytes",
        request->nro_path,
        request->name != NULL ? request->name : "",
        request->arguments != NULL ? request->arguments : "",
        request->is_user_selected_at_launch ? "chosen" : "not chosen",
        (unsigned)request->icon_size
    );
    return request->icon != NULL && request->nacp != NULL;
}

bool platform_show_keyboard(const char *guide, const char *initial, char *out, size_t length) {
    // The simulator has no keyboard applet: a scripted run types the text given here
    const char *text = getenv("AETHRA_KEYBOARD_TEXT");
    LOG_INFO("Simulated keyboard \"%s\" from \"%s\"", guide, initial);
    if (text == NULL) return false;

    snprintf(out, length, "%s", text);
    return true;
}

bool platform_open_system_sounds(char *path, size_t length) {
    // The simulator has no system menu; a copy of its archive can be given for testing
    const char *archive = getenv("AETHRA_SOUND_ARCHIVE");
    if (archive == NULL) return false;

    snprintf(path, length, "%s", archive);
    return true;
}

void platform_close_system_sounds(void) {
}
