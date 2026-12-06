#include "platform/usb.h"

#include <stdlib.h>

// The PC cannot act as a USB device: MTP is only offered on the console

bool platform_usb_open(void) {
    return false;
}

void platform_usb_close(void) {
}

void platform_usb_interrupt(void) {
}

bool platform_usb_is_configured(void) {
    return false;
}

bool platform_usb_is_cancelled(void) {
    return false;
}

void platform_usb_end_cancel(void) {
}

void *platform_usb_alloc(void) {
    return malloc(PLATFORM_USB_BUFFER_SIZE);
}

void platform_usb_free(void *buffer) {
    free(buffer);
}

int64_t platform_usb_read(void *buffer, size_t size, int timeout_ms) {
    (void)buffer;
    (void)size;
    (void)timeout_ms;
    return -1;
}

bool platform_usb_write(const void *buffer, size_t size, bool is_transfer_end, int timeout_ms) {
    (void)buffer;
    (void)size;
    (void)is_transfer_end;
    (void)timeout_ms;
    return false;
}
