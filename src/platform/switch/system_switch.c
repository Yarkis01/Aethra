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

// Boot configuration that Hekate reads from its own payload when it starts, followed by its version marker
#define HEKATE_BOOT_CONFIG_OFFSET 0x94
#define HEKATE_BOOT_CONFIG_SIZE 0x84
#define HEKATE_MAGIC_OFFSET (HEKATE_BOOT_CONFIG_OFFSET + HEKATE_BOOT_CONFIG_SIZE)

// Bytes of the boot configuration, and the values that open the microSD as a USB drive
#define HEKATE_BOOT_FLAGS 0
#define HEKATE_AUTOBOOT_INDEX 1
#define HEKATE_AUTOBOOT_LIST 2
#define HEKATE_EXTRA_FLAGS 3
#define HEKATE_UMS_TARGET 4
/** Uses the autoboot entry given here instead of the one of hekate_ipl.ini; entry 0 starts none. */
#define HEKATE_FORCE_AUTOBOOT 0x01
#define HEKATE_EXTRA_UMS 0x20
#define HEKATE_UMS_SD_CARD 0

// Mariko: Hekate reads a reboot reason from two alarm registers of the RTC, marked by a magic value
#define RTC_UPDATE_REGISTER 0x04
#define RTC_WRITE_UPDATE 0x01
#define RTC_READ_UPDATE 0x10
#define RTC_ALARM_FIRST_REGISTER 0x0E
#define RTC_ALARM_LAST_REGISTER 0x1B
#define RTC_ALARM_ENABLE 0x80
#define RTC_ALARM1_WEEKDAY_REGISTER 0x11
#define RTC_ALARM1_YEAR_REGISTER 0x13
#define RTC_ALARM2_WEEKDAY_REGISTER 0x18
#define RTC_ALARM2_YEAR_REGISTER 0x1A
#define RTC_REBOOT_REASON_MAGIC 0x77
/** Time the RTC takes to copy its registers, in nanoseconds. */
#define RTC_UPDATE_DELAY 16000000ULL

// Reboot reasons of Hekate: bits 0 to 3 give the reason, bits 4 to 7 the entry, bit 8 its list, bits 9 to 11 the USB drive
#define REBOOT_REASON_NONE 0
#define REBOOT_REASON_ENTRY 1
#define REBOOT_REASON_UMS 3
#define REBOOT_REASON_INDEX_SHIFT 4
#define REBOOT_REASON_LIST_SHIFT 8
#define REBOOT_REASON_MAX_INDEX 15

// Configuration items that Atmosphère adds to the spl service
#define AMS_CONFIG_API_VERSION ((SplConfigItem)65000)
#define AMS_CONFIG_EMUMMC_TYPE ((SplConfigItem)65007)

/** Size of each part of a concatenation file, the one the file system of the Switch gives them. */
#define CONCATENATION_PART_SIZE 0xFFFF0000ull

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

uint64_t platform_get_file_part_size(void) {
    return CONCATENATION_PART_SIZE;
}

bool platform_set_concatenation_file(const char *path) {
    Result result = fsdevSetConcatenationFileAttribute(path);
    if (R_FAILED(result)) LOG_ERROR("fsdevSetConcatenationFileAttribute failed: 0x%x", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Reads the size and free space of a storage where games are installed.
 * @param storage Storage.
 * @param total Receives the size, in bytes.
 * @param free_space Receives the free space, in bytes.
 * @return false when they cannot be read.
 */
static bool read_storage_space(NcmStorageId storage, uint64_t *total, uint64_t *free_space) {
    *total = 0;
    *free_space = 0;
    if (R_FAILED(nsInitialize())) return false;

    s64 total_size = 0;
    s64 free_size = 0;
    bool is_read = R_SUCCEEDED(nsGetTotalSpaceSize(storage, &total_size)) && R_SUCCEEDED(nsGetFreeSpaceSize(storage, &free_size));
    nsExit();

    if (is_read) {
        *total = (uint64_t)total_size;
        *free_space = (uint64_t)free_size;
    }

    return is_read;
}

bool platform_read_sd_space(uint64_t *total, uint64_t *free_space) {
    return read_storage_space(NcmStorageId_SdCard, total, free_space);
}

bool platform_read_console_space(uint64_t *total, uint64_t *free_space) {
    return read_storage_space(NcmStorageId_BuiltInUser, total, free_space);
}

bool platform_open_wifi_settings(void) {
    // The library applet of the system that searches the networks and connects to one
    LibAppletArgs args;
    libappletArgsCreate(&args, 0);
    Result result = libappletLaunch(AppletId_LibraryAppletNetConnect, &args, NULL, 0, NULL, 0, NULL);
    if (R_FAILED(result)) LOG_ERROR("Network: cannot open the Wi-Fi settings (0x%X)", result);
    return R_SUCCEEDED(result);
}

void platform_read_network(SystemInfo *info) {
    info->is_internet_connected = false;
    info->wifi_bars = 0;
    info->network_name[0] = '\0';
    info->ip_address[0] = '\0';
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
 * @brief Reads the Hekate payload from the microSD.
 * @return true if the payload was read.
 */
static bool load_hekate_payload(void) {
    FILE *file = fopen(HEKATE_PAYLOAD_PATH, "rb");
    if (file == NULL) return false;

    memset(s_payload, 0, sizeof(s_payload));
    size_t length = fread(s_payload, 1, sizeof(s_payload), file);
    fclose(file);
    return length > 0;
}

/**
 * @brief Gives the loaded payload to Atmosphère, which starts it on the next reboot.
 * @return true if Atmosphère accepted the payload.
 */
static bool send_reboot_payload(void) {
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

/**
 * @brief Restarts the console at once, which then starts the payload given to Atmosphère (Erista).
 * @return false if the request failed.
 */
static bool reboot_system(void) {
    if (R_FAILED(bpcInitialize())) return false;

    Result result = bpcRebootSystem();
    bpcExit();
    return R_SUCCEEDED(result);
}

bool platform_reboot_to_hekate(void) {
    // Mariko consoles cannot start a payload: their modchip brings Hekate up on a plain reboot
    if (platform_is_mariko()) return platform_reboot();
    if (!load_hekate_payload() || !send_reboot_payload()) return false;

    return reboot_system();
}

/**
 * @brief Writes a boot configuration into the loaded payload, read by Hekate when it starts.
 * @param index Boot entry to start, 0 for none.
 * @param is_in_ini_folder true when the entry is numbered in the list of the ini folder.
 * @param extra_flags HEKATE_EXTRA_UMS to open the microSD as a USB drive, 0 otherwise.
 * @return false when the payload is not Hekate.
 */
static bool set_payload_boot_config(int index, bool is_in_ini_folder, u8 extra_flags) {
    if (memcmp(s_payload + HEKATE_MAGIC_OFFSET, HEKATE_VERSION_MAGIC, strlen(HEKATE_VERSION_MAGIC)) != 0) {
        LOG_ERROR("The payload %s is not Hekate", HEKATE_PAYLOAD_PATH);
        return false;
    }

    u8 *config = s_payload + HEKATE_BOOT_CONFIG_OFFSET;
    memset(config, 0, HEKATE_BOOT_CONFIG_SIZE);
    config[HEKATE_BOOT_FLAGS] = HEKATE_FORCE_AUTOBOOT;
    config[HEKATE_AUTOBOOT_INDEX] = (u8)index;
    config[HEKATE_AUTOBOOT_LIST] = is_in_ini_folder ? 1 : 0;
    config[HEKATE_EXTRA_FLAGS] = extra_flags;
    config[HEKATE_UMS_TARGET] = HEKATE_UMS_SD_CARD;
    return true;
}

/**
 * @brief Restarts an Erista into Hekate with a boot configuration.
 * @param index Boot entry to start, 0 for none.
 * @param is_in_ini_folder true when the entry is numbered in the list of the ini folder.
 * @param extra_flags HEKATE_EXTRA_UMS to open the microSD as a USB drive, 0 otherwise.
 * @return false if the request failed.
 */
static bool reboot_erista_with_config(int index, bool is_in_ini_folder, u8 extra_flags) {
    if (!load_hekate_payload() || !set_payload_boot_config(index, is_in_ini_folder, extra_flags) || !send_reboot_payload())
        return false;

    return reboot_system();
}

/**
 * @brief Writes a register of the RTC.
 * @param session Session opened on the RTC.
 * @param address Address of the register.
 * @param value Value to write.
 * @return true on success.
 */
static bool write_rtc_register(I2cSession *session, u8 address, u8 value) {
    u8 command[2] = { address, value };
    return R_SUCCEEDED(i2csessionSendAuto(session, command, sizeof(command), I2cTransactionOption_All));
}

/**
 * @brief Reads a register of the RTC.
 * @param session Session opened on the RTC.
 * @param address Address of the register.
 * @param value Receives the value.
 * @return true on success.
 */
static bool read_rtc_register(I2cSession *session, u8 address, u8 *value) {
    if (R_FAILED(i2csessionSendAuto(session, &address, sizeof(address), I2cTransactionOption_All))) return false;

    return R_SUCCEEDED(i2csessionReceiveAuto(session, value, sizeof(*value), I2cTransactionOption_All));
}

/**
 * @brief Asks the RTC to copy its registers, so that they can be read or are kept.
 * @param session Session opened on the RTC.
 * @param update RTC_READ_UPDATE or RTC_WRITE_UPDATE.
 * @return true on success.
 */
static bool update_rtc(I2cSession *session, u8 update) {
    bool is_done = write_rtc_register(session, RTC_UPDATE_REGISTER, update);
    svcSleepThread(RTC_UPDATE_DELAY);
    return is_done;
}

/**
 * @brief Turns the alarms of the RTC off: their registers hold the reboot reason, which must not wake the console.
 * @param session Session opened on the RTC.
 * @return true on success.
 */
static bool stop_rtc_alarms(I2cSession *session) {
    if (!update_rtc(session, RTC_READ_UPDATE)) return false;

    for (u8 address = RTC_ALARM_FIRST_REGISTER; address <= RTC_ALARM_LAST_REGISTER; address++) {
        u8 value = 0;
        if (!read_rtc_register(session, address, &value)) return false;
        if (!write_rtc_register(session, address, value & ~RTC_ALARM_ENABLE)) return false;
    }

    return update_rtc(session, RTC_WRITE_UPDATE);
}

/**
 * @brief Writes the reboot reason that Hekate reads on a Mariko, then reads it back.
 * @param session Session opened on the RTC.
 * @param reason Reboot reason, 12 bits split into two registers of 6 bits.
 * @return true once the reason is kept by the RTC.
 */
static bool write_reboot_reason(I2cSession *session, u16 reason) {
    u8 low = reason & 0x3F;
    u8 high = (reason >> 6) & 0x3F;
    bool is_written = stop_rtc_alarms(session)
        && write_rtc_register(session, RTC_ALARM1_YEAR_REGISTER, low)
        && write_rtc_register(session, RTC_ALARM2_YEAR_REGISTER, high)
        && write_rtc_register(session, RTC_ALARM1_WEEKDAY_REGISTER, RTC_REBOOT_REASON_MAGIC)
        && write_rtc_register(session, RTC_ALARM2_WEEKDAY_REGISTER, RTC_REBOOT_REASON_MAGIC)
        && update_rtc(session, RTC_WRITE_UPDATE);
    if (!is_written) return false;

    u8 values[4] = { 0 };
    bool is_read = update_rtc(session, RTC_READ_UPDATE)
        && read_rtc_register(session, RTC_ALARM1_YEAR_REGISTER, &values[0])
        && read_rtc_register(session, RTC_ALARM2_YEAR_REGISTER, &values[1])
        && read_rtc_register(session, RTC_ALARM1_WEEKDAY_REGISTER, &values[2])
        && read_rtc_register(session, RTC_ALARM2_WEEKDAY_REGISTER, &values[3]);
    return is_read
        && values[0] == low
        && values[1] == high
        && values[2] == RTC_REBOOT_REASON_MAGIC
        && values[3] == RTC_REBOOT_REASON_MAGIC;
}

/**
 * @brief Removes the reboot reason, so that a later reboot opens Hekate as usual.
 * @param session Session opened on the RTC.
 */
static void clear_reboot_reason(I2cSession *session) {
    write_rtc_register(session, RTC_ALARM1_WEEKDAY_REGISTER, 0);
    write_rtc_register(session, RTC_ALARM2_WEEKDAY_REGISTER, 0);
    update_rtc(session, RTC_WRITE_UPDATE);
}

/**
 * @brief Writes or removes the reboot reason that Hekate reads on a Mariko.
 * @param reason Reboot reason to write, REBOOT_REASON_NONE to remove any reason.
 * @return true once the RTC holds what was asked.
 */
static bool set_mariko_reboot_reason(u16 reason) {
    if (R_FAILED(i2cInitialize())) return false;

    I2cSession session;
    if (R_FAILED(i2cOpenSession(&session, I2cDevice_Max77620Rtc))) {
        i2cExit();
        return false;
    }

    bool is_set = reason != REBOOT_REASON_NONE;
    bool is_done = !is_set || write_reboot_reason(&session, reason);
    // A reason left half written, or not followed by a reboot, would act at the next reboot of the console
    if (!is_done || !is_set) clear_reboot_reason(&session);

    i2csessionClose(&session);
    i2cExit();
    return is_done;
}

/**
 * @brief Restarts a Mariko into Hekate with a reboot reason kept by the RTC.
 * @param reason Reboot reason Hekate acts on when it starts.
 * @return false if the request failed.
 */
static bool reboot_mariko_with_reason(u16 reason) {
    if (!set_mariko_reboot_reason(reason)) {
        LOG_ERROR("The RTC did not keep the reboot reason");
        return false;
    }

    // The system shuts down cleanly, like the reboot of the HOME menu: the microSD is closed before the modchip starts Hekate
    if (platform_reboot()) return true;

    set_mariko_reboot_reason(REBOOT_REASON_NONE);
    return false;
}

bool platform_reboot_to_ums(void) {
    if (platform_is_mariko()) return reboot_mariko_with_reason(REBOOT_REASON_UMS);

    return reboot_erista_with_config(0, false, HEKATE_EXTRA_UMS);
}

bool platform_reboot_to_hekate_entry(int index, bool is_in_ini_folder) {
    if (!platform_is_mariko()) return reboot_erista_with_config(index, is_in_ini_folder, 0);

    // The reboot reason keeps the entry on 4 bits
    if (index < 1 || index > REBOOT_REASON_MAX_INDEX) return false;

    u16 list = is_in_ini_folder ? 1 : 0;
    u16 reason = REBOOT_REASON_ENTRY | (u16)(index << REBOOT_REASON_INDEX_SHIFT) | (u16)(list << REBOOT_REASON_LIST_SHIFT);
    return reboot_mariko_with_reason(reason);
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
