#ifndef AETHRA_PLATFORM_USB_H
#define AETHRA_PLATFORM_USB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** Largest buffer read or written at once, and the size of the buffers of platform_usb_alloc(). */
#define PLATFORM_USB_BUFFER_SIZE 0x100000

/**
 * @brief Presents the console to the PC as an MTP device: one interface with a bulk endpoint each way and an
 * interrupt endpoint for the events.
 * @return false when the USB port cannot be used, always on desktop.
 */
bool platform_usb_open(void);

/**
 * @brief Removes the device from the PC. Transfers still waiting are cancelled. Safe when not open.
 */
void platform_usb_close(void);

/**
 * @brief Tells whether a PC has configured the device, so that it can read and write.
 * @return false while the cable is out or the PC has not finished setting the device up.
 */
bool platform_usb_is_configured(void);

/**
 * @brief Allocates a buffer the USB port can read into and write from.
 * @return A buffer of PLATFORM_USB_BUFFER_SIZE bytes, NULL when the memory is short. Released with platform_usb_free().
 */
void *platform_usb_alloc(void);

/**
 * @brief Releases a buffer of platform_usb_alloc(). Safe on NULL.
 * @param buffer Buffer.
 */
void platform_usb_free(void *buffer);

/**
 * @brief Reads what the PC sends, up to the end of its transfer or the end of the buffer.
 *
 * When the wait times out, the read stays pending: the next call with the same buffer goes on waiting for it,
 * a call with another buffer drops it.
 *
 * @param buffer Buffer of platform_usb_alloc().
 * @param size Bytes the buffer can take, at most PLATFORM_USB_BUFFER_SIZE.
 * @param timeout_ms Longest wait, in milliseconds.
 * @return Number of bytes read, 0 when nothing came in time, -1 on error or once the PC is gone.
 */
int64_t platform_usb_read(void *buffer, size_t size, int timeout_ms);

/**
 * @brief Sends bytes to the PC. A transfer may be sent in several calls: the PC sees its end with the last one.
 * @param buffer Buffer of platform_usb_alloc().
 * @param size Number of bytes, at most PLATFORM_USB_BUFFER_SIZE.
 * @param is_transfer_end true for the last bytes of the transfer.
 * @param timeout_ms Longest wait for the PC to take them, in milliseconds.
 * @return false when they were not all taken: the PC is gone or stopped reading.
 */
bool platform_usb_write(const void *buffer, size_t size, bool is_transfer_end, int timeout_ms);

#endif
