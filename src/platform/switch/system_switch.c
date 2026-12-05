#include "platform/platform.h"

#include <stdio.h>
#include <string.h>

#include <switch.h>

#include "shared/logger.h"

/** Hekate keeps a copy of itself here, updated each time it boots. */
#define HEKATE_PAYLOAD_PATH "sdmc:/bootloader/update.bin"

/** Largest payload that fits in the memory where the console starts it. */
#define PAYLOAD_MAX_SIZE 0x24000

/** Marker that Hekate puts before its version, followed by the major, minor and hotfix digits. */
#define HEKATE_VERSION_MAGIC "ICTC"
#define HEKATE_VERSION_SEARCH_SIZE 0x400

// Configuration items that Atmosphère adds to the spl service
#define AMS_CONFIG_API_VERSION ((SplConfigItem)65000)
#define AMS_CONFIG_EMUMMC_TYPE ((SplConfigItem)65007)

/** Program of the system menu, whose romfs holds the sound effects of the console. */
#define QLAUNCH_PROGRAM_ID 0x0100000000001000ULL
#define QLAUNCH_MOUNT_NAME "qlaunch"

/** Command of the "bpc:ams" service of Atmosphère that sets the payload started on the next reboot. */
#define AMS_BPC_SET_REBOOT_PAYLOAD 65001

#define FAN_DEVICE_CODE 0x3D000001u

// Hardware types reported by spl
#define HARDWARE_ICOSA 0
#define HARDWARE_COPPER 1
#define HARDWARE_HOAG 2
#define HARDWARE_IOWA 3
#define HARDWARE_CALCIO 4
#define HARDWARE_AULA 5

static u8 s_payload[PAYLOAD_MAX_SIZE] __attribute__((aligned(0x1000)));

// Idle time of each core at the previous reading, to measure the load in between
static u64 s_previous_idle_ticks[SYSTEM_CPU_CORE_COUNT];
static u64 s_previous_system_tick = 0;

/**
 * @brief Converts the hardware type reported by spl into a model.
 * @param hardware_type Hardware type.
 * @return The model.
 */
static ConsoleModel get_model(u64 hardware_type) {
    switch (hardware_type) {
    case HARDWARE_ICOSA:
    case HARDWARE_COPPER:
        return CONSOLE_MODEL_SWITCH;
    case HARDWARE_IOWA:
    case HARDWARE_CALCIO:
        return CONSOLE_MODEL_SWITCH_MARIKO;
    case HARDWARE_HOAG:
        return CONSOLE_MODEL_SWITCH_LITE;
    case HARDWARE_AULA:
        return CONSOLE_MODEL_SWITCH_OLED;
    default:
        return CONSOLE_MODEL_UNKNOWN;
    }
}

bool platform_is_mariko(void) {
    u64 hardware_type = HARDWARE_ICOSA;
    if (R_FAILED(splInitialize())) return true;

    Result result = splGetConfig(SplConfigItem_HardwareType, &hardware_type);
    splExit();
    return R_FAILED(result) || (hardware_type != HARDWARE_ICOSA && hardware_type != HARDWARE_COPPER);
}

/**
 * @brief Reads the model, the version of Atmosphère and whether it runs from an emuMMC.
 * @param info Information to fill.
 */
static void read_spl_info(SystemInfo *info) {
    if (R_FAILED(splInitialize())) return;

    u64 value = 0;
    if (R_SUCCEEDED(splGetConfig(SplConfigItem_HardwareType, &value))) info->model = get_model(value);

    if (R_SUCCEEDED(splGetConfig(AMS_CONFIG_API_VERSION, &value))) {
        snprintf(
            info->atmosphere,
            sizeof(info->atmosphere),
            "%u.%u.%u",
            (unsigned)((value >> 56) & 0xFF),
            (unsigned)((value >> 48) & 0xFF),
            (unsigned)((value >> 40) & 0xFF)
        );
    }

    if (R_SUCCEEDED(splGetConfig(AMS_CONFIG_EMUMMC_TYPE, &value))) info->is_emummc = value != 0;

    splExit();
}

/**
 * @brief Reads the firmware version, the serial number and the DNS MITM setting of Atmosphère.
 * @param info Information to fill.
 */
static void read_set_info(SystemInfo *info) {
    if (R_FAILED(setsysInitialize())) return;

    SetSysFirmwareVersion firmware;
    if (R_SUCCEEDED(setsysGetFirmwareVersion(&firmware)))
        snprintf(info->firmware, sizeof(info->firmware), "%s", firmware.display_version);

    SetSysSerialNumber serial;
    if (R_SUCCEEDED(setsysGetSerialNumber(&serial))) snprintf(info->serial, sizeof(info->serial), "%s", serial.number);

    u8 dns_mitm = 0;
    u64 size = 0;
    if (R_SUCCEEDED(setsysGetSettingsItemValue("atmosphere", "enable_dns_mitm", &dns_mitm, sizeof(dns_mitm), &size)))
        info->dns_mitm = dns_mitm != 0;

    setsysExit();
}

/**
 * @brief Reads the version of Hekate from the copy it keeps on the microSD.
 * @param info Information to fill.
 */
static void read_hekate_version(SystemInfo *info) {
    FILE *file = fopen(HEKATE_PAYLOAD_PATH, "rb");
    if (file == NULL) return;

    u8 header[HEKATE_VERSION_SEARCH_SIZE];
    size_t length = fread(header, 1, sizeof(header), file);
    fclose(file);

    size_t magic_length = strlen(HEKATE_VERSION_MAGIC);
    for (size_t offset = 0; offset + magic_length + 3 <= length; offset++) {
        if (memcmp(header + offset, HEKATE_VERSION_MAGIC, magic_length) != 0) continue;

        const u8 *digits = header + offset + magic_length;
        snprintf(info->hekate, sizeof(info->hekate), "%c.%c.%c", digits[0], digits[1], digits[2]);
        return;
    }
}

/**
 * @brief Reads the size and free space of the microSD and of the console memory.
 * @param info Information to fill.
 */
static void read_storage(SystemInfo *info) {
    if (R_FAILED(nsInitialize())) return;

    s64 size = 0;
    if (R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_SdCard, &size))) info->sd_total = (uint64_t)size;
    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_SdCard, &size))) info->sd_free = (uint64_t)size;
    if (R_SUCCEEDED(nsGetTotalSpaceSize(NcmStorageId_BuiltInUser, &size))) info->nand_total = (uint64_t)size;
    if (R_SUCCEEDED(nsGetFreeSpaceSize(NcmStorageId_BuiltInUser, &size))) info->nand_free = (uint64_t)size;

    nsExit();
}

/**
 * @brief Reads the connection, the network name and the IP address.
 * @param info Information to fill.
 */
static void read_network(SystemInfo *info) {
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) return;

    NifmInternetConnectionType type;
    u32 strength = 0;
    NifmInternetConnectionStatus status;
    if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status))) {
        info->is_internet_connected = status == NifmInternetConnectionStatus_Connected;
        info->wifi_bars = (int)strength;
    }

    NifmNetworkProfileData profile;
    if (R_SUCCEEDED(nifmGetCurrentNetworkProfile(&profile))) {
        int length = profile.wireless_setting_data.ssid_len;
        snprintf(info->network_name, sizeof(info->network_name), "%.*s", length, profile.wireless_setting_data.ssid);
    }

    // The address is stored with its first byte in the lowest bits
    u32 address = 0;
    if (R_SUCCEEDED(nifmGetCurrentIpAddress(&address)) && address != 0) {
        snprintf(
            info->ip_address,
            sizeof(info->ip_address),
            "%u.%u.%u.%u",
            address & 0xFF,
            (address >> 8) & 0xFF,
            (address >> 16) & 0xFF,
            (address >> 24) & 0xFF
        );
    }

    nifmExit();
}

/**
 * @brief Reads the clock of a part of the chip.
 * @param module Part to read.
 * @return The clock in MHz, SYSTEM_VALUE_UNKNOWN if it cannot be read.
 */
static int read_clock_mhz(PcvModuleId module) {
    ClkrstSession session;
    if (R_FAILED(clkrstOpenSession(&session, module, 3))) return SYSTEM_VALUE_UNKNOWN;

    u32 hertz = 0;
    Result result = clkrstGetClockRate(&session, &hertz);
    clkrstCloseSession(&session);
    return R_SUCCEEDED(result) ? (int)(hertz / 1000000) : SYSTEM_VALUE_UNKNOWN;
}

/**
 * @brief Reads a temperature sensor.
 * @param device_code Sensor to read.
 * @return The temperature in degrees Celsius, SYSTEM_VALUE_UNKNOWN if it cannot be read.
 */
static int read_temperature(u32 device_code) {
    TsSession session;
    if (R_FAILED(tsOpenSession(&session, device_code))) return SYSTEM_VALUE_UNKNOWN;

    float celsius = 0.0f;
    Result result = tsSessionGetTemperature(&session, &celsius);
    tsSessionClose(&session);
    return R_SUCCEEDED(result) ? (int)(celsius + 0.5f) : SYSTEM_VALUE_UNKNOWN;
}

/**
 * @brief Measures the load of each core since the previous reading, from the time it spent idle.
 * @param info Readings to fill.
 */
static void read_cpu_loads(PerformanceInfo *info) {
    u64 system_tick = armGetSystemTick();
    u64 elapsed = system_tick - s_previous_system_tick;

    for (int core = 0; core < SYSTEM_CPU_CORE_COUNT; core++) {
        u64 idle_ticks = 0;
        info->cpu_core_load[core] = SYSTEM_VALUE_UNKNOWN;
        if (R_FAILED(svcGetInfo(&idle_ticks, InfoType_IdleTickCount, INVALID_HANDLE, core))) continue;

        if (s_previous_system_tick != 0 && elapsed > 0) {
            u64 idle = idle_ticks - s_previous_idle_ticks[core];
            int load = 100 - (int)(idle * 100 / elapsed);
            info->cpu_core_load[core] = load < 0 ? 0 : load > 100 ? 100 : load;
        }

        s_previous_idle_ticks[core] = idle_ticks;
    }

    s_previous_system_tick = system_tick;
}

/**
 * @brief Adds up the memory used by every memory pool of the system.
 * @param info Readings to fill.
 */
static void read_memory(PerformanceInfo *info) {
    info->ram_total = 0;
    info->ram_used = 0;

    for (u64 pool = PhysicalMemorySystemInfo_Application; pool <= PhysicalMemorySystemInfo_SystemUnsafe; pool++) {
        u64 total = 0;
        u64 used = 0;
        if (R_SUCCEEDED(svcGetSystemInfo(&total, SystemInfoType_TotalPhysicalMemorySize, INVALID_HANDLE, pool)))
            info->ram_total += total;
        if (R_SUCCEEDED(svcGetSystemInfo(&used, SystemInfoType_UsedPhysicalMemorySize, INVALID_HANDLE, pool)))
            info->ram_used += used;
    }
}

/**
 * @brief Reads the temperature of the battery.
 * @return The temperature in degrees Celsius, SYSTEM_VALUE_UNKNOWN if it cannot be read.
 */
static int read_battery_temperature(void) {
    if (R_FAILED(psmInitialize())) return SYSTEM_VALUE_UNKNOWN;

    PsmBatteryChargeInfoFields fields;
    Result result = psmGetBatteryChargeInfoFields(&fields);
    psmExit();

    // Reported in thousandths of a degree
    return R_SUCCEEDED(result) ? (int)(fields.temperature_celcius / 1000) : SYSTEM_VALUE_UNKNOWN;
}

/**
 * @brief Reads the speed of the fan. The Switch Lite has none.
 * @return The speed in percent, SYSTEM_VALUE_UNKNOWN if it cannot be read.
 */
static int read_fan_percent(void) {
    if (R_FAILED(fanInitialize())) return SYSTEM_VALUE_UNKNOWN;

    FanController controller;
    float level = -1.0f;
    if (R_SUCCEEDED(fanOpenController(&controller, FAN_DEVICE_CODE))) {
        if (R_FAILED(fanControllerGetRotationSpeedLevel(&controller, &level))) level = -1.0f;
        fanControllerClose(&controller);
    }

    fanExit();
    return level >= 0.0f ? (int)(level * 100.0f + 0.5f) : SYSTEM_VALUE_UNKNOWN;
}

void platform_read_system_info(SystemInfo *info) {
    memset(info, 0, sizeof(*info));
    info->dns_mitm = SYSTEM_VALUE_UNKNOWN;

    read_spl_info(info);
    read_set_info(info);
    read_hekate_version(info);
    read_storage(info);
    read_network(info);
}

void platform_read_performance(PerformanceInfo *info) {
    read_cpu_loads(info);
    read_memory(info);

    if (R_SUCCEEDED(clkrstInitialize())) {
        info->cpu_mhz = read_clock_mhz(PcvModuleId_CpuBus);
        info->gpu_mhz = read_clock_mhz(PcvModuleId_GPU);
        clkrstExit();
    } else {
        info->cpu_mhz = SYSTEM_VALUE_UNKNOWN;
        info->gpu_mhz = SYSTEM_VALUE_UNKNOWN;
    }

    // The external sensor sits on the chip, the internal one on the board
    if (R_SUCCEEDED(tsInitialize())) {
        info->chip_celsius = read_temperature(TsDeviceCode_LocationExternal);
        info->board_celsius = read_temperature(TsDeviceCode_LocationInternal);
        tsExit();
    } else {
        info->chip_celsius = SYSTEM_VALUE_UNKNOWN;
        info->board_celsius = SYSTEM_VALUE_UNKNOWN;
    }

    info->battery_celsius = read_battery_temperature();
    info->fan_percent = read_fan_percent();
}

bool platform_is_hekate_available(void) {
    // A Mariko console starts Hekate through its modchip on any reboot
    if (platform_is_mariko()) return true;

    FILE *file = fopen(HEKATE_PAYLOAD_PATH, "rb");
    if (file == NULL) return false;

    fclose(file);
    return true;
}

bool platform_power_off(void) {
    if (R_FAILED(spsmInitialize())) return false;

    Result result = spsmShutdown(false);
    spsmExit();
    return R_SUCCEEDED(result);
}

bool platform_reboot(void) {
    if (R_FAILED(spsmInitialize())) return false;

    Result result = spsmShutdown(true);
    spsmExit();
    return R_SUCCEEDED(result);
}

/**
 * @brief Gives the Hekate payload to Atmosphère, which starts it on the next reboot.
 * @return true if Atmosphère accepted the payload.
 */
static bool set_reboot_payload(void) {
    FILE *file = fopen(HEKATE_PAYLOAD_PATH, "rb");
    if (file == NULL) return false;

    memset(s_payload, 0, sizeof(s_payload));
    size_t length = fread(s_payload, 1, sizeof(s_payload), file);
    fclose(file);
    if (length == 0) return false;

    Service service;
    if (R_FAILED(smGetService(&service, "bpc:ams"))) return false;

    Result result = serviceDispatch(
        &service,
        AMS_BPC_SET_REBOOT_PAYLOAD,
        .buffer_attrs = { SfBufferAttr_In | SfBufferAttr_HipcMapAlias },
        .buffers = { { s_payload, sizeof(s_payload) } },
    );
    serviceClose(&service);
    return R_SUCCEEDED(result);
}

bool platform_show_keyboard(const char *guide, const char *initial, char *out, size_t length) {
    SwkbdConfig keyboard;
    Result result = swkbdCreate(&keyboard, 0);
    if (R_FAILED(result)) {
        LOG_ERROR("The keyboard cannot open (0x%X)", result);
        return false;
    }

    swkbdConfigMakePresetDefault(&keyboard);
    swkbdConfigSetGuideText(&keyboard, guide);
    swkbdConfigSetInitialText(&keyboard, initial);
    swkbdConfigSetStringLenMax(&keyboard, (u32)(length - 1));

    // A cancelled keyboard returns a result too: only a success is a confirmed text
    result = swkbdShow(&keyboard, out, length);
    swkbdClose(&keyboard);
    return R_SUCCEEDED(result);
}

bool platform_launch_homebrew(const char *path) {
    // The loader reads the arguments as a command line whose first word is the path itself
    char arguments[FS_MAX_PATH + 2];
    snprintf(arguments, sizeof(arguments), "\"%s\"", path);
    return envHasNextLoad() && R_SUCCEEDED(envSetNextLoad(path, arguments));
}

bool platform_reboot_to_hekate(void) {
    // Mariko consoles cannot start a payload: their modchip brings Hekate up on a plain reboot
    if (!platform_is_mariko() && !set_reboot_payload()) return false;

    if (R_FAILED(bpcInitialize())) return false;

    Result result = bpcRebootSystem();
    bpcExit();
    return R_SUCCEEDED(result);
}

bool platform_open_system_sounds(char *path, size_t length) {
    // The romfs of the system menu holds its sound archive
    if (R_FAILED(romfsMountDataStorageFromProgram(QLAUNCH_PROGRAM_ID, QLAUNCH_MOUNT_NAME))) return false;

    snprintf(path, length, "%s:/sound/qlaunch.bfsar", QLAUNCH_MOUNT_NAME);
    return true;
}

void platform_close_system_sounds(void) {
    romfsUnmount(QLAUNCH_MOUNT_NAME);
}
