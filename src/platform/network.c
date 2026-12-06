#include "platform/network.h"

#include <errno.h>
#include <string.h>

// The Switch and Linux share the BSD sockets; Windows has the same calls under other names
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef int SocketLength;
#define close_socket closesocket
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
typedef socklen_t SocketLength;
#define close_socket close
#endif

#ifdef __SWITCH__
#include <switch.h>
#endif

#include "shared/logger.h"

/** Connections waiting to be accepted on a listening socket. */
#define LISTEN_BACKLOG 8

// A connection closed by the other end must not stop the process with SIGPIPE on Linux
#ifdef MSG_NOSIGNAL
#define SEND_FLAGS MSG_NOSIGNAL
#else
#define SEND_FLAGS 0
#endif

#ifdef __SWITCH__
// TCP buffers sized for transfers of large files over Wi-Fi, where a small window leaves the PC waiting.
// The system reserves (maximum sizes) x efficiency: about 16 MB here.
#define TCP_BUFFER_SIZE 0x40000
#define TCP_BUFFER_MAX_SIZE 0x200000
#define UDP_TX_BUFFER_SIZE 0x2400
#define UDP_RX_BUFFER_SIZE 0xA500
#define SOCKET_BUFFER_EFFICIENCY 4
#define BSD_SESSION_COUNT 3

static const SocketInitConfig SOCKET_CONFIG = {
    .tcp_tx_buf_size = TCP_BUFFER_SIZE,
    .tcp_rx_buf_size = TCP_BUFFER_SIZE,
    .tcp_tx_buf_max_size = TCP_BUFFER_MAX_SIZE,
    .tcp_rx_buf_max_size = TCP_BUFFER_MAX_SIZE,
    .udp_tx_buf_size = UDP_TX_BUFFER_SIZE,
    .udp_rx_buf_size = UDP_RX_BUFFER_SIZE,
    .sb_efficiency = SOCKET_BUFFER_EFFICIENCY,
    .num_bsd_sessions = BSD_SESSION_COUNT,
    .bsd_service_type = BsdServiceType_User,
};
#endif

/**
 * @brief Converts the socket of the platform to the type its calls take.
 * @param value Socket.
 * @return The same socket.
 */
#ifdef _WIN32
static SOCKET to_native(PlatformSocket value) {
    return (SOCKET)value;
}
#else
static int to_native(PlatformSocket value) {
    return (int)value;
}
#endif

/**
 * @brief Gets the code of the last error of the sockets, for the log.
 * @return errno, or the code of Winsock on Windows.
 */
static int get_last_error(void) {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

/**
 * @brief Sets the size of the send and receive buffers of a socket. Done before the connection is made,
 * so that the window is announced at that size from the start.
 * @param value Socket.
 * @param buffer_size Size in bytes, 0 to keep the default one.
 */
static void set_buffer_size(PlatformSocket value, int buffer_size) {
    if (buffer_size <= 0) return;

    setsockopt(to_native(value), SOL_SOCKET, SO_RCVBUF, (const char *)&buffer_size, sizeof(buffer_size));
    setsockopt(to_native(value), SOL_SOCKET, SO_SNDBUF, (const char *)&buffer_size, sizeof(buffer_size));
}

/**
 * @brief Checks whether a native socket was opened.
 * @param value Value returned by socket() or accept().
 * @return true for a valid socket.
 */
#ifdef _WIN32
static bool is_valid(SOCKET value) {
    return value != INVALID_SOCKET;
}
#else
static bool is_valid(int value) {
    return value >= 0;
}
#endif

bool platform_network_init(void) {
#ifdef _WIN32
    WSADATA data;
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        LOG_ERROR("WSAStartup failed");
        return false;
    }
#elif defined(__SWITCH__)
    Result result = socketInitialize(&SOCKET_CONFIG);
    if (R_FAILED(result)) {
        LOG_ERROR("socketInitialize failed: 0x%x", result);
        return false;
    }
#endif
    return true;
}

void platform_network_exit(void) {
#ifdef _WIN32
    WSACleanup();
#elif defined(__SWITCH__)
    socketExit();
#endif
}

PlatformSocket platform_socket_listen(uint16_t port, int buffer_size) {
    PlatformSocket listener = (PlatformSocket)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!is_valid(to_native(listener))) return PLATFORM_SOCKET_INVALID;

    // The connections accepted take the buffers of the listener
    set_buffer_size(listener, buffer_size);

    // Lets the server start again on the same port right after it stopped; Windows would let two servers share it
#ifndef _WIN32
    int is_reused = 1;
    setsockopt(to_native(listener), SOL_SOCKET, SO_REUSEADDR, (const char *)&is_reused, sizeof(is_reused));
#endif

    struct sockaddr_in address;
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port);
    if (bind(to_native(listener), (struct sockaddr *)&address, sizeof(address)) != 0
        || listen(to_native(listener), LISTEN_BACKLOG) != 0) {
        LOG_WARN("Cannot listen on port %u: error %d", (unsigned int)port, get_last_error());
        platform_socket_close(listener);
        return PLATFORM_SOCKET_INVALID;
    }

    return listener;
}

PlatformSocket platform_socket_accept(PlatformSocket listener, uint32_t *peer_address) {
    struct sockaddr_in address;
    SocketLength length = sizeof(address);
    PlatformSocket connection = (PlatformSocket)accept(to_native(listener), (struct sockaddr *)&address, &length);
    if (!is_valid(to_native(connection))) return PLATFORM_SOCKET_INVALID;

    if (peer_address != NULL) *peer_address = ntohl(address.sin_addr.s_addr);
    return connection;
}

PlatformSocket platform_socket_connect(uint32_t address, uint16_t port, int buffer_size) {
    PlatformSocket connection = (PlatformSocket)socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (!is_valid(to_native(connection))) return PLATFORM_SOCKET_INVALID;

    set_buffer_size(connection, buffer_size);

    struct sockaddr_in target;
    memset(&target, 0, sizeof(target));
    target.sin_family = AF_INET;
    target.sin_addr.s_addr = htonl(address);
    target.sin_port = htons(port);
    if (connect(to_native(connection), (struct sockaddr *)&target, sizeof(target)) != 0) {
        platform_socket_close(connection);
        return PLATFORM_SOCKET_INVALID;
    }

    return connection;
}

void platform_socket_close(PlatformSocket socket) {
    if (socket == PLATFORM_SOCKET_INVALID) return;

    close_socket(to_native(socket));
}

PlatformSocketWait platform_socket_wait(PlatformSocket socket, bool is_write, int timeout_ms) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(to_native(socket), &set);
    struct timeval timeout = { timeout_ms / 1000, (timeout_ms % 1000) * 1000 };

    // The first argument is ignored on Windows
    int count = select((int)to_native(socket) + 1, is_write ? NULL : &set, is_write ? &set : NULL, NULL, &timeout);
    if (count < 0) return PLATFORM_SOCKET_ERROR;

    return count == 0 ? PLATFORM_SOCKET_TIMEOUT : PLATFORM_SOCKET_READY;
}

int platform_socket_receive(PlatformSocket socket, void *buffer, size_t length) {
    int received = (int)recv(to_native(socket), buffer, (int)length, 0);
    return received < 0 ? -1 : received;
}

int platform_socket_send(PlatformSocket socket, const void *buffer, size_t length) {
    int sent = (int)send(to_native(socket), buffer, (int)length, SEND_FLAGS);
    return sent < 0 ? -1 : sent;
}

bool platform_socket_get_local_address(PlatformSocket socket, uint32_t *address, uint16_t *port) {
    struct sockaddr_in local;
    SocketLength length = sizeof(local);
    if (getsockname(to_native(socket), (struct sockaddr *)&local, &length) != 0) return false;

    if (address != NULL) *address = ntohl(local.sin_addr.s_addr);
    if (port != NULL) *port = ntohs(local.sin_port);
    return true;
}
