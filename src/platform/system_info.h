#ifndef AETHRA_PLATFORM_SYSTEM_INFO_H
#define AETHRA_PLATFORM_SYSTEM_INFO_H

#include <stdbool.h>
#include <stdint.h>

/** Length of the short texts of the system information, terminator included. */
#define SYSTEM_INFO_TEXT_LENGTH 40

/** Number of CPU cores of the console. */
#define SYSTEM_CPU_CORE_COUNT 4

/** Value of a reading that the console cannot give. */
#define SYSTEM_VALUE_UNKNOWN (-1)

/**
 * @brief Hardware revision of the console.
 */
typedef enum {
    CONSOLE_MODEL_UNKNOWN,
    /** First model, launched in 2017. */
    CONSOLE_MODEL_SWITCH,
    /** Revised model with the Mariko chip, launched in 2019. */
    CONSOLE_MODEL_SWITCH_MARIKO,
    CONSOLE_MODEL_SWITCH_LITE,
    CONSOLE_MODEL_SWITCH_OLED
} ConsoleModel;

/**
 * @brief Information about the console that rarely changes, read when the system tab is shown.
 */
typedef struct {
    ConsoleModel model;
    /** true when Atmosphère runs from an emuMMC, false on the sysMMC. */
    bool is_emummc;
    /** Versions and serial number, empty when they cannot be read. */
    char firmware[SYSTEM_INFO_TEXT_LENGTH];
    char atmosphere[SYSTEM_INFO_TEXT_LENGTH];
    char hekate[SYSTEM_INFO_TEXT_LENGTH];
    char serial[SYSTEM_INFO_TEXT_LENGTH];

    uint64_t sd_total;
    uint64_t sd_free;
    uint64_t nand_total;
    uint64_t nand_free;

    bool is_internet_connected;
    /** Strength of the Wi-Fi signal, from 0 to 3. */
    int wifi_bars;
    char network_name[SYSTEM_INFO_TEXT_LENGTH];
    char ip_address[SYSTEM_INFO_TEXT_LENGTH];
    /** 1 enabled, 0 disabled, SYSTEM_VALUE_UNKNOWN when the setting cannot be read. */
    int dns_mitm;
} SystemInfo;

/**
 * @brief Readings that change all the time, refreshed every second.
 * Each value is SYSTEM_VALUE_UNKNOWN when the console cannot give it.
 */
typedef struct {
    int cpu_mhz;
    /** Load of each core, in percent. */
    int cpu_core_load[SYSTEM_CPU_CORE_COUNT];
    int gpu_mhz;
    uint64_t ram_used;
    uint64_t ram_total;
    int chip_celsius;
    int board_celsius;
    int battery_celsius;
    int fan_percent;
} PerformanceInfo;

#endif
