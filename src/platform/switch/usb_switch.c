#include "platform/usb.h"

#include <stdlib.h>
#include <string.h>

#include <switch.h>

#include "shared/logger.h"

// Ids the PC sees: the vendor is Nintendo, the product a free id of its range
#define VENDOR_ID 0x057E
#define PRODUCT_ID 0x201D
#define DEVICE_VERSION 0x0100
#define LANGUAGE_ENGLISH_US 0x0409
#define MANUFACTURER_NAME "Nintendo"
#define PRODUCT_NAME "Nintendo Switch"
/** Not the serial number of the console, which must not leave it. */
#define SERIAL_NAME "Aethra"

// MTP devices declare the still image class, as PTP cameras do; the PC then asks which protocol they speak
#define INTERFACE_SUBCLASS_STILL_IMAGE 1
#define INTERFACE_PROTOCOL_PTP 1
#define ENDPOINT_COUNT 3

#define BULK_PACKET_FULL_SPEED 64
#define BULK_PACKET_HIGH_SPEED 512
#define BULK_PACKET_SUPER_SPEED 1024
/** An event container: 12 bytes of header and up to 3 parameters, rounded up. */
#define INTERRUPT_PACKET 0x1C
/** Every 4 ms: in frames of 1 ms at full speed, in powers of two of 125 µs above. */
#define INTERRUPT_INTERVAL_FULL_SPEED 4
#define INTERRUPT_INTERVAL_HIGH_SPEED 6
#define SUPER_SPEED_MAX_BURST 0x0F

#define USB_VERSION_FULL_SPEED 0x0110
#define USB_VERSION_HIGH_SPEED 0x0200
#define USB_VERSION_SUPER_SPEED 0x0300
#define CONTROL_PACKET 0x40
/** A power of two at super speed: 2^9 = 512 bytes. */
#define CONTROL_PACKET_SUPER_SPEED 0x09

/** The USB port reads and writes memory pages. */
#define BUFFER_ALIGNMENT 0x1000

// Requests of the still image class the PC sends on the control endpoint, beside the bulk transfers
#define REQUEST_CANCEL 0x64
#define REQUEST_DEVICE_RESET 0x66
#define REQUEST_GET_DEVICE_STATUS 0x67
#define STATUS_OK 0x2001
#define STATUS_DEVICE_BUSY 0x2019
/** Length of the status sent back: its length and its code, 2 bytes each. */
#define DEVICE_STATUS_LENGTH 4
#define CONTROL_BUFFER_SIZE 0x1000
#define CONTROL_TIMEOUT_NS (1000 * NANOSECONDS_PER_MILLISECOND)
/** A transfer that failed because the PC cancelled it. */
#define TRANSFER_CANCELLED -2
/** A transfer left because the PC is gone or the wait was interrupted. */
#define TRANSFER_ABORTED -3
/** Steps of the waits, between which the cable and the interruption are looked at. */
#define WAIT_STEP_NS (100 * NANOSECONDS_PER_MILLISECOND)
#define NANOSECONDS_PER_MILLISECOND 1000000ULL
/** Longest wait for a cancelled transfer to give its result. */
#define CANCEL_TIMEOUT_NS (100 * NANOSECONDS_PER_MILLISECOND)

/**
 * @brief Binary object store the PC reads at super speed: it tells which speeds the device supports.
 */
static const uint8_t BINARY_OBJECT_STORE[] = {
    // Header: total size 0x16, two capabilities
    0x05, USB_DT_BOS, 0x16, 0x00, 0x02,
    // USB 2.0 extension, with link power management
    0x07, USB_DT_DEVICE_CAPABILITY, 0x02, 0x02, 0x00, 0x00, 0x00,
    // Super speed: full, high and super speeds, fully working from full speed, no exit latencies
    0x0A, USB_DT_DEVICE_CAPABILITY, 0x03, 0x00, 0x0E, 0x00, 0x01, 0x00, 0x00, 0x00,
};

/**
 * @brief State of the device, used by the MTP thread only once open.
 */
typedef struct {
    bool is_open;
    UsbDsInterface *interface;
    UsbDsEndpoint *bulk_in;
    UsbDsEndpoint *bulk_out;
    UsbDsEndpoint *interrupt_in;
    /** A read left waiting by a timeout, finished by the next call. */
    bool is_read_pending;
    u32 read_urb;
    /** Buffer of the pending read. */
    void *read_buffer;
    /** Whether the bulk endpoint ends its transfers with an empty packet when they fill their last one. */
    bool is_zero_length_termination;
    /** Data of the control requests, of CONTROL_BUFFER_SIZE bytes. */
    uint8_t *control_buffer;
    /** The PC cancelled the transfer in progress, which the session has not dropped yet. */
    bool is_cancelled;
} UsbDevice;

static UsbDevice s_usb;

/** Set from another thread to end the waits, before closing. */
static volatile bool s_is_interrupted;

/**
 * @brief Adds the strings the PC shows for the device.
 * @param descriptor Device descriptor receiving the indexes of the strings.
 * @return false when the system refused them.
 */
static bool add_strings(struct usb_device_descriptor *descriptor) {
    static const u16 LANGUAGES[] = { LANGUAGE_ENGLISH_US };
    u8 index = 0;
    Result result = usbDsAddUsbLanguageStringDescriptor(&index, LANGUAGES, 1);
    if (R_SUCCEEDED(result)) result = usbDsAddUsbStringDescriptor(&descriptor->iManufacturer, MANUFACTURER_NAME);
    if (R_SUCCEEDED(result)) result = usbDsAddUsbStringDescriptor(&descriptor->iProduct, PRODUCT_NAME);
    if (R_SUCCEEDED(result)) result = usbDsAddUsbStringDescriptor(&descriptor->iSerialNumber, SERIAL_NAME);
    if (R_FAILED(result)) LOG_ERROR("USB: cannot add the strings (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Sets the device descriptor of each speed and the binary object store.
 * @return false when the system refused them.
 */
static bool set_device_descriptors(void) {
    struct usb_device_descriptor descriptor = {
        .bLength = USB_DT_DEVICE_SIZE,
        .bDescriptorType = USB_DT_DEVICE,
        .bcdUSB = USB_VERSION_FULL_SPEED,
        .bDeviceClass = USB_CLASS_PER_INTERFACE,
        .bMaxPacketSize0 = CONTROL_PACKET,
        .idVendor = VENDOR_ID,
        .idProduct = PRODUCT_ID,
        .bcdDevice = DEVICE_VERSION,
        .bNumConfigurations = 1,
    };
    if (!add_strings(&descriptor)) return false;

    Result result = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Full, &descriptor);
    descriptor.bcdUSB = USB_VERSION_HIGH_SPEED;
    if (R_SUCCEEDED(result)) result = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_High, &descriptor);
    descriptor.bcdUSB = USB_VERSION_SUPER_SPEED;
    descriptor.bMaxPacketSize0 = CONTROL_PACKET_SUPER_SPEED;
    if (R_SUCCEEDED(result)) result = usbDsSetUsbDeviceDescriptor(UsbDeviceSpeed_Super, &descriptor);
    if (R_SUCCEEDED(result)) result = usbDsSetBinaryObjectStore(BINARY_OBJECT_STORE, sizeof(BINARY_OBJECT_STORE));
    if (R_FAILED(result)) LOG_ERROR("USB: cannot set the device descriptors (0x%X)", result);
    return R_SUCCEEDED(result);
}

/**
 * @brief Appends an endpoint to the configuration of one speed, with its companion at super speed.
 * @param speed Speed.
 * @param endpoint Endpoint descriptor.
 * @param bytes_per_interval Bytes the endpoint moves per interval at super speed; 0 for a bulk endpoint.
 * @return false when the system refused it.
 */
static bool append_endpoint(UsbDeviceSpeed speed, const struct usb_endpoint_descriptor *endpoint, u16 bytes_per_interval) {
    Result result = usbDsInterface_AppendConfigurationData(s_usb.interface, speed, endpoint, USB_DT_ENDPOINT_SIZE);
    if (R_FAILED(result) || speed != UsbDeviceSpeed_Super) return R_SUCCEEDED(result);

    struct usb_ss_endpoint_companion_descriptor companion = {
        .bLength = USB_DT_SS_ENDPOINT_COMPANION_SIZE,
        .bDescriptorType = USB_DT_SS_ENDPOINT_COMPANION,
        .bMaxBurst = bytes_per_interval == 0 ? SUPER_SPEED_MAX_BURST : 0,
        .wBytesPerInterval = bytes_per_interval,
    };
    return R_SUCCEEDED(usbDsInterface_AppendConfigurationData(s_usb.interface, speed, &companion, sizeof(companion)));
}

/**
 * @brief Appends the interface and its endpoints to the configuration of one speed.
 * @param speed Speed.
 * @param bulk_packet Largest packet of the bulk endpoints at that speed.
 * @param interrupt_interval Polling interval of the interrupt endpoint at that speed.
 * @return false when the system refused them.
 */
static bool append_configuration(UsbDeviceSpeed speed, u16 bulk_packet, u8 interrupt_interval) {
    u8 number = s_usb.interface->interface_index;
    struct usb_interface_descriptor interface = {
        .bLength = USB_DT_INTERFACE_SIZE,
        .bDescriptorType = USB_DT_INTERFACE,
        .bInterfaceNumber = number,
        .bNumEndpoints = ENDPOINT_COUNT,
        .bInterfaceClass = USB_CLASS_IMAGE,
        .bInterfaceSubClass = INTERFACE_SUBCLASS_STILL_IMAGE,
        .bInterfaceProtocol = INTERFACE_PROTOCOL_PTP,
    };
    struct usb_endpoint_descriptor bulk_in = {
        .bLength = USB_DT_ENDPOINT_SIZE,
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = USB_ENDPOINT_IN | (number + 1),
        .bmAttributes = USB_TRANSFER_TYPE_BULK,
        .wMaxPacketSize = bulk_packet,
    };
    struct usb_endpoint_descriptor bulk_out = bulk_in;
    bulk_out.bEndpointAddress = USB_ENDPOINT_OUT | (number + 1);
    struct usb_endpoint_descriptor interrupt_in = {
        .bLength = USB_DT_ENDPOINT_SIZE,
        .bDescriptorType = USB_DT_ENDPOINT,
        .bEndpointAddress = USB_ENDPOINT_IN | (number + 2),
        .bmAttributes = USB_TRANSFER_TYPE_INTERRUPT,
        .wMaxPacketSize = INTERRUPT_PACKET,
        .bInterval = interrupt_interval,
    };

    return R_SUCCEEDED(usbDsInterface_AppendConfigurationData(s_usb.interface, speed, &interface, USB_DT_INTERFACE_SIZE))
        && append_endpoint(speed, &bulk_in, 0)
        && append_endpoint(speed, &bulk_out, 0)
        && append_endpoint(speed, &interrupt_in, INTERRUPT_PACKET);
}

/**
 * @brief Registers the interface and its endpoints, then turns the device on.
 * @return false when the system refused them.
 */
static bool set_up_interface(void) {
    Result result = usbDsRegisterInterface(&s_usb.interface);
    if (R_FAILED(result)) {
        LOG_ERROR("USB: cannot register the interface (0x%X)", result);
        return false;
    }

    bool is_configured = append_configuration(UsbDeviceSpeed_Full, BULK_PACKET_FULL_SPEED, INTERRUPT_INTERVAL_FULL_SPEED)
        && append_configuration(UsbDeviceSpeed_High, BULK_PACKET_HIGH_SPEED, INTERRUPT_INTERVAL_HIGH_SPEED)
        && append_configuration(UsbDeviceSpeed_Super, BULK_PACKET_SUPER_SPEED, INTERRUPT_INTERVAL_HIGH_SPEED);
    if (!is_configured) {
        LOG_ERROR("USB: cannot describe the interface");
        return false;
    }

    u8 number = s_usb.interface->interface_index;
    result = usbDsInterface_RegisterEndpoint(s_usb.interface, &s_usb.bulk_in, USB_ENDPOINT_IN | (number + 1));
    if (R_SUCCEEDED(result)) result = usbDsInterface_RegisterEndpoint(s_usb.interface, &s_usb.bulk_out, USB_ENDPOINT_OUT | (number + 1));
    if (R_SUCCEEDED(result)) result = usbDsInterface_RegisterEndpoint(s_usb.interface, &s_usb.interrupt_in, USB_ENDPOINT_IN | (number + 2));
    if (R_SUCCEEDED(result)) result = usbDsEndpoint_SetZlt(s_usb.bulk_in, true);
    if (R_SUCCEEDED(result)) result = usbDsInterface_EnableInterface(s_usb.interface);
    if (R_SUCCEEDED(result)) result = usbDsEnable();
    if (R_FAILED(result)) LOG_ERROR("USB: cannot turn the interface on (0x%X)", result);

    s_usb.is_zero_length_termination = true;
    return R_SUCCEEDED(result);
}

/**
 * @brief Waits for a control transfer posted on the interface.
 * @param is_in true for a transfer to the PC.
 * @param urb Id of the transfer.
 * @return false when it failed or timed out.
 */
static bool wait_control(bool is_in, u32 urb) {
    Event *event = is_in ? &s_usb.interface->CtrlInCompletionEvent : &s_usb.interface->CtrlOutCompletionEvent;
    if (R_FAILED(eventWait(event, CONTROL_TIMEOUT_NS))) return false;

    eventClear(event);
    UsbDsReportData report;
    u32 requested = 0;
    u32 transferred = 0;
    Result result = is_in ? usbDsInterface_GetCtrlInReportData(s_usb.interface, &report) : usbDsInterface_GetCtrlOutReportData(s_usb.interface, &report);
    return R_SUCCEEDED(result) && R_SUCCEEDED(usbDsParseReportData(&report, urb, &requested, &transferred));
}

/**
 * @brief Runs one stage of a control transfer: data, or the empty status that ends it.
 * @param is_in true to send to the PC, false to receive from it.
 * @param size Bytes of the control buffer, 0 for a status.
 * @return false when it failed.
 */
static bool run_control_stage(bool is_in, size_t size) {
    u32 urb = 0;
    armDCacheFlush(s_usb.control_buffer, CONTROL_BUFFER_SIZE);
    Result result = is_in
        ? usbDsInterface_CtrlInPostBufferAsync(s_usb.interface, s_usb.control_buffer, size, &urb)
        : usbDsInterface_CtrlOutPostBufferAsync(s_usb.interface, s_usb.control_buffer, size, &urb);
    bool is_done = R_SUCCEEDED(result) && wait_control(is_in, urb);
    armDCacheFlush(s_usb.control_buffer, CONTROL_BUFFER_SIZE);
    return is_done;
}

/**
 * @brief Answers a request of the PC on the control endpoint: a cancel or a reset drops the transfer in progress,
 * and the status tells the PC when the device is ready again.
 */
static void handle_setup(void) {
    struct usb_control_setup setup;
    if (R_FAILED(usbDsInterface_GetSetupPacket(s_usb.interface, &setup, sizeof(setup)))) return;

    bool is_cancel = setup.bRequest == REQUEST_CANCEL || setup.bRequest == REQUEST_DEVICE_RESET;
    size_t data_size = setup.wLength < CONTROL_BUFFER_SIZE ? setup.wLength : CONTROL_BUFFER_SIZE;
    if (is_cancel) {
        // The data of a cancel, its code and the transaction, only needs to be read: one transfer runs at a time
        if (data_size > 0) run_control_stage(false, data_size);
        run_control_stage(true, 0);
        s_usb.is_cancelled = true;
        return;
    }

    if (setup.bRequest == REQUEST_GET_DEVICE_STATUS) {
        uint16_t code = s_usb.is_cancelled ? STATUS_DEVICE_BUSY : STATUS_OK;
        uint16_t status[] = { DEVICE_STATUS_LENGTH, code };
        memcpy(s_usb.control_buffer, status, sizeof(status));
        if (run_control_stage(true, DEVICE_STATUS_LENGTH)) run_control_stage(false, 0);
        return;
    }

    usbDsInterface_StallCtrl(s_usb.interface);
}

/**
 * @brief Waits for a transfer posted on an endpoint, answering the control requests that come meanwhile.
 * @param endpoint Endpoint.
 * @param urb Id of the transfer.
 * @param timeout_ns Longest wait, in nanoseconds.
 * @param transferred Receives the bytes moved.
 * @return 1 once done, 0 when the wait timed out, -1 when the transfer failed, TRANSFER_CANCELLED when the PC
 * cancelled it, TRANSFER_ABORTED when the PC is gone or the wait was interrupted.
 */
static int wait_transfer(UsbDsEndpoint *endpoint, u32 urb, int timeout_ms, u32 *transferred) {
    u64 start = armGetSystemTick();
    for (;;) {
        // Waits by steps: the cable may come out and the server stop while the PC holds the transfer
        u64 elapsed = armTicksToNs(armGetSystemTick() - start);
        bool has_timeout = timeout_ms != PLATFORM_USB_NO_TIMEOUT;
        u64 timeout_ns = (u64)timeout_ms * NANOSECONDS_PER_MILLISECOND;
        if (has_timeout && elapsed >= timeout_ns) return 0;
        if (s_is_interrupted || !platform_usb_is_configured()) return TRANSFER_ABORTED;

        u64 step = has_timeout && timeout_ns - elapsed < WAIT_STEP_NS ? timeout_ns - elapsed : WAIT_STEP_NS;
        s32 index = -1;
        Result result = waitMulti(&index, step, waiterForEvent(&endpoint->CompletionEvent), waiterForEvent(&s_usb.interface->SetupEvent));
        if (result == KERNELRESULT(TimedOut)) continue;
        if (R_FAILED(result)) return -1;

        if (index == 1) {
            eventClear(&s_usb.interface->SetupEvent);
            handle_setup();
            if (s_usb.is_cancelled) return TRANSFER_CANCELLED;
            continue;
        }

        eventClear(&endpoint->CompletionEvent);
        UsbDsReportData report;
        u32 requested = 0;
        if (R_FAILED(usbDsEndpoint_GetReportData(endpoint, &report))) return -1;
        if (R_FAILED(usbDsParseReportData(&report, urb, &requested, transferred))) return -1;
        return 1;
    }
}

/**
 * @brief Cancels what is posted on an endpoint and waits for it to stop.
 * @param endpoint Endpoint.
 */
static void cancel_transfer(UsbDsEndpoint *endpoint) {
    usbDsEndpoint_Cancel(endpoint);
    eventWait(&endpoint->CompletionEvent, CANCEL_TIMEOUT_NS);
    eventClear(&endpoint->CompletionEvent);
}

bool platform_usb_open(void) {
    if (s_usb.is_open) return true;

    // The interfaces are described this way since 5.0.0, the oldest firmware Atmosphère still runs on
    if (!hosversionAtLeast(5, 0, 0)) return false;

    Result result = usbDsInitialize();
    if (R_FAILED(result)) {
        LOG_ERROR("USB: cannot open the service (0x%X)", result);
        return false;
    }

    s_usb = (UsbDevice){ 0 };
    s_is_interrupted = false;
    s_usb.control_buffer = aligned_alloc(BUFFER_ALIGNMENT, CONTROL_BUFFER_SIZE);
    if (s_usb.control_buffer == NULL || !set_device_descriptors() || !set_up_interface()) {
        usbDsExit();
        free(s_usb.control_buffer);
        s_usb = (UsbDevice){ 0 };
        return false;
    }

    s_usb.is_open = true;
    return true;
}

void platform_usb_close(void) {
    if (!s_usb.is_open) return;

    if (s_usb.is_read_pending) cancel_transfer(s_usb.bulk_out);
    usbDsExit();
    free(s_usb.control_buffer);
    s_usb = (UsbDevice){ 0 };
}

bool platform_usb_is_configured(void) {
    UsbState state = UsbState_Detached;
    return s_usb.is_open && R_SUCCEEDED(usbDsGetState(&state)) && state == UsbState_Configured;
}

void platform_usb_interrupt(void) {
    s_is_interrupted = true;
}

bool platform_usb_is_cancelled(void) {
    return s_usb.is_cancelled;
}

void platform_usb_end_cancel(void) {
    s_usb.is_cancelled = false;
}

void *platform_usb_alloc(void) {
    return aligned_alloc(BUFFER_ALIGNMENT, PLATFORM_USB_BUFFER_SIZE);
}

void platform_usb_free(void *buffer) {
    free(buffer);
}

int64_t platform_usb_read(void *buffer, size_t size, int timeout_ms) {
    if (!s_usb.is_open || s_usb.is_cancelled) return -1;

    // A read left by an aborted transfer, in another buffer, is dropped
    if (s_usb.is_read_pending && s_usb.read_buffer != buffer) {
        cancel_transfer(s_usb.bulk_out);
        s_usb.is_read_pending = false;
    }

    if (!s_usb.is_read_pending) {
        // No line of the buffer may be written back over what the port puts there
        armDCacheFlush(buffer, size);
        if (R_FAILED(usbDsEndpoint_PostBufferAsync(s_usb.bulk_out, buffer, size, &s_usb.read_urb))) return -1;
        s_usb.is_read_pending = true;
        s_usb.read_buffer = buffer;
    }

    u32 transferred = 0;
    int state = wait_transfer(s_usb.bulk_out, s_usb.read_urb, timeout_ms, &transferred);
    if (state == 0) return 0;

    if (state == TRANSFER_CANCELLED || state == TRANSFER_ABORTED) cancel_transfer(s_usb.bulk_out);
    s_usb.is_read_pending = false;
    if (state < 0) return -1;

    armDCacheFlush(buffer, transferred);
    return transferred;
}

bool platform_usb_write(const void *buffer, size_t size, bool is_transfer_end, int timeout_ms) {
    if (!s_usb.is_open || s_usb.is_cancelled) return false;

    // Only the end of a transfer may close it with an empty packet, the PC would stop reading too soon otherwise
    if (s_usb.is_zero_length_termination != is_transfer_end) {
        if (R_FAILED(usbDsEndpoint_SetZlt(s_usb.bulk_in, is_transfer_end))) return false;
        s_usb.is_zero_length_termination = is_transfer_end;
    }

    void *bytes = (void *)buffer;
    armDCacheFlush(bytes, size);
    u32 urb = 0;
    if (R_FAILED(usbDsEndpoint_PostBufferAsync(s_usb.bulk_in, bytes, size, &urb))) return false;

    u32 transferred = 0;
    int state = wait_transfer(s_usb.bulk_in, urb, timeout_ms, &transferred);
    if (state != 1) cancel_transfer(s_usb.bulk_in);
    return state > 0 && transferred == size;
}
