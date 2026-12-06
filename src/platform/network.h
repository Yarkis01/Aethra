#ifndef AETHRA_PLATFORM_NETWORK_H
#define AETHRA_PLATFORM_NETWORK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * @brief TCP socket of the platform: a file descriptor on the Switch and on Linux, a SOCKET on Windows.
 */
typedef intptr_t PlatformSocket;

/** Value of a socket that could not be opened. */
#define PLATFORM_SOCKET_INVALID ((PlatformSocket)-1)

/**
 * @brief What platform_socket_wait() saw.
 */
typedef enum {
    PLATFORM_SOCKET_READY,
    PLATFORM_SOCKET_TIMEOUT,
    PLATFORM_SOCKET_ERROR
} PlatformSocketWait;

/**
 * @brief Starts the network stack of the platform. Each call must be followed by platform_network_exit().
 * @return false when the sockets cannot be used.
 */
bool platform_network_init(void);

/**
 * @brief Stops the network stack started by platform_network_init().
 */
void platform_network_exit(void);

/**
 * @brief Opens a socket listening for TCP connections on every address of the console.
 * @param port Port to listen on, 0 to let the system pick a free one.
 * @param buffer_size Size of the send and receive buffers of the connections it accepts, 0 for the default one.
 * @return The socket, PLATFORM_SOCKET_INVALID when the port cannot be used.
 */
PlatformSocket platform_socket_listen(uint16_t port, int buffer_size);

/**
 * @brief Accepts a connection waiting on a listening socket. Blocks when none is waiting.
 * @param listener Listening socket.
 * @param peer_address Receives the IPv4 address of the other end, in host order; may be NULL.
 * @return The socket of the connection, PLATFORM_SOCKET_INVALID on failure.
 */
PlatformSocket platform_socket_accept(PlatformSocket listener, uint32_t *peer_address);

/**
 * @brief Opens a TCP connection. Blocks until it is made or refused.
 * @param address IPv4 address, in host order.
 * @param port Port.
 * @param buffer_size Size of the send and receive buffers, 0 for the default one.
 * @return The socket of the connection, PLATFORM_SOCKET_INVALID on failure.
 */
PlatformSocket platform_socket_connect(uint32_t address, uint16_t port, int buffer_size);

/**
 * @brief Closes a socket. Safe on PLATFORM_SOCKET_INVALID.
 * @param socket Socket to close.
 */
void platform_socket_close(PlatformSocket socket);

/**
 * @brief Waits until a socket can be read (or accepts a connection) or written.
 * @param socket Socket.
 * @param is_write true to wait until it can be written, false until it can be read.
 * @param timeout_ms Longest wait, in milliseconds.
 * @return What happened first.
 */
PlatformSocketWait platform_socket_wait(PlatformSocket socket, bool is_write, int timeout_ms);

/**
 * @brief Reads what the socket received. Blocks until something comes.
 * @param socket Socket.
 * @param buffer Buffer receiving the bytes.
 * @param length Size of the buffer.
 * @return Number of bytes read, 0 once the other end closed the connection, -1 on error.
 */
int platform_socket_receive(PlatformSocket socket, void *buffer, size_t length);

/**
 * @brief Sends bytes. Blocks while the system has no room left for them.
 * @param socket Socket.
 * @param buffer Bytes to send.
 * @param length Number of bytes.
 * @return Number of bytes sent, maybe less than asked, -1 on error.
 */
int platform_socket_send(PlatformSocket socket, const void *buffer, size_t length);

/**
 * @brief Gets the address and port of the console on a connection, the one the other end reached.
 * @param socket Socket.
 * @param address Receives the IPv4 address, in host order; may be NULL.
 * @param port Receives the port; may be NULL.
 * @return false when they cannot be read.
 */
bool platform_socket_get_local_address(PlatformSocket socket, uint32_t *address, uint16_t *port);

#endif
