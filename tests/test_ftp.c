#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#else
#include <unistd.h>
#endif

#include <SDL.h>

#include "features/transfers/ftp_path.h"
#include "features/transfers/ftp_server.h"
#include "platform/network.h"
#include "test.h"

/** Folder shown to the clients as "/", inside the folder the tests run in. */
#define ROOT "test_ftp_root"
#define PORT 21721
#define LOOPBACK 0x7F000001u
#define REPLY_LENGTH 2048
#define WAIT_MS 5000

#define HELLO_TEXT "Hello from the microSD"
/** Name of the install folder of the tests. */
#define INSTALL_FOLDER "Install"
/** Part size of the test of large files: the text sent is cut after it. */
#define PART_SIZE 10
#define UPLOAD_TEXT "Sent by the PC"

/**
 * @brief Stands in for the platform: the simulated installs write in the root of the tests.
 * @return The root of the tests.
 */
const char *platform_get_sd_root(void) {
    return ROOT;
}

/**
 * @brief Stands in for the platform: the tests write no file large enough to need parts.
 * @param path Path of the folder.
 * @return false.
 */
bool platform_set_concatenation_file(const char *path) {
    (void)path;
    return false;
}

/**
 * @brief Checks a resolved path.
 * @param current Current folder.
 * @param argument Path sent by the client.
 * @param expected Expected result.
 */
static void check_resolve(const char *current, const char *argument, const char *expected) {
    char out[128];
    CHECK(ftp_path_resolve(current, argument, out, sizeof(out)));
    CHECK_STR_EQ(out, expected);
}

/**
 * @brief Checks the resolution of the paths sent by clients.
 */
static void test_resolve(void) {
    check_resolve("/", "", "/");
    check_resolve("/", "switch", "/switch");
    check_resolve("/switch", "", "/switch");
    check_resolve("/switch", "aethra/", "/switch/aethra");
    check_resolve("/switch", "/atmosphere//config", "/atmosphere/config");
    check_resolve("/switch/aethra", "..", "/switch");
    check_resolve("/switch", "./a/./b/../c", "/switch/a/c");
    check_resolve("/", "../../..", "/");
    check_resolve("/switch", "../../../etc", "/etc");
    check_resolve("/", "..name", "/..name");

    char small[8];
    CHECK(!ftp_path_resolve("/", "much/too/long", small, sizeof(small)));
}

/**
 * @brief Checks the name and parent of resolved paths.
 */
static void test_name_and_parent(void) {
    CHECK_STR_EQ(ftp_path_get_name("/switch/aethra.nro"), "aethra.nro");
    CHECK_STR_EQ(ftp_path_get_name("/"), "/");

    char parent[128];
    ftp_path_get_parent("/switch/aethra.nro", parent, sizeof(parent));
    CHECK_STR_EQ(parent, "/switch");
    ftp_path_get_parent("/hbmenu.nro", parent, sizeof(parent));
    CHECK_STR_EQ(parent, "/");
    ftp_path_get_parent("/", parent, sizeof(parent));
    CHECK_STR_EQ(parent, "/");
}

/**
 * @brief Writes a file.
 * @param path Path of the file.
 * @param content Content of the file.
 */
static void write_file(const char *path, const char *content) {
    FILE *file = fopen(path, "wb");
    if (file == NULL) {
        test_report_failure(__FILE__, __LINE__, "cannot write a test file");
        return;
    }

    fputs(content, file);
    fclose(file);
}

/**
 * @brief Reads a whole small file.
 * @param path Path of the file.
 * @param out Buffer receiving the content.
 * @param length Size of the buffer.
 */
static void read_file(const char *path, char *out, size_t length) {
    out[0] = '\0';
    FILE *file = fopen(path, "rb");
    if (file == NULL) return;

    size_t count = fread(out, 1, length - 1, file);
    out[count] = '\0';
    fclose(file);
}

/**
 * @brief Creates the root with a file, removing what a previous run left.
 */
static void prepare_root(void) {
    remove(ROOT "/hello.txt");
    remove(ROOT "/upload.bin");
    remove(ROOT "/renamed.bin");
    remove(ROOT "/big.bin/00");
    remove(ROOT "/folder");
#ifdef _WIN32
    _rmdir(ROOT "/folder");
    _rmdir(ROOT "/big.bin");
    _mkdir(ROOT);
#else
    rmdir(ROOT "/folder");
    rmdir(ROOT "/big.bin");
    mkdir(ROOT, 0777);
#endif
    write_file(ROOT "/hello.txt", HELLO_TEXT);
}

/**
 * @brief Reads one reply of the server, the last line of a multiline one.
 * @param control Control connection.
 * @param out Buffer of REPLY_LENGTH bytes receiving the reply.
 * @return The code of the reply, 0 when the connection failed.
 */
static int read_reply(PlatformSocket control, char *out) {
    size_t used = 0;
    while (used < REPLY_LENGTH - 1) {
        if (platform_socket_wait(control, false, WAIT_MS) != PLATFORM_SOCKET_READY) return 0;

        // One byte at a time, so that a reply never eats the next one
        int received = platform_socket_receive(control, out + used, 1);
        if (received <= 0) return 0;

        used++;
        out[used] = '\0';
        if (out[used - 1] != '\n') continue;

        // The reply ends on a line starting with the code and a space
        char *line_start = out + used - 1;
        while (line_start > out && line_start[-1] != '\n') line_start--;
        if (strlen(line_start) >= 4 && line_start[3] == ' ') return atoi(line_start);
    }

    return 0;
}

/**
 * @brief Sends a command and reads its reply.
 * @param control Control connection.
 * @param command Command, without CRLF.
 * @param out Buffer of REPLY_LENGTH bytes receiving the reply.
 * @return The code of the reply.
 */
static int send_command(PlatformSocket control, const char *command, char *out) {
    char line[512];
    int length = snprintf(line, sizeof(line), "%s\r\n", command);
    platform_socket_send(control, line, (size_t)length);
    return read_reply(control, out);
}

/**
 * @brief Asks for a passive transfer and connects to it.
 * @param control Control connection.
 * @return The data connection.
 */
static PlatformSocket open_passive(PlatformSocket control) {
    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(send_command(control, "PASV", reply), 227);

    unsigned int parts[6] = { 0 };
    const char *open = strchr(reply, '(');
    if (open == NULL) return PLATFORM_SOCKET_INVALID;

    sscanf(open, "(%u,%u,%u,%u,%u,%u)", &parts[0], &parts[1], &parts[2], &parts[3], &parts[4], &parts[5]);
    return platform_socket_connect(LOOPBACK, (uint16_t)((parts[4] << 8) | parts[5]), 0);
}

/**
 * @brief Reads a data connection until the server closes it.
 * @param data Data connection.
 * @param out Buffer receiving the bytes.
 * @param length Size of the buffer.
 */
static void read_all(PlatformSocket data, char *out, size_t length) {
    size_t used = 0;
    while (used < length - 1 && platform_socket_wait(data, false, WAIT_MS) == PLATFORM_SOCKET_READY) {
        int received = platform_socket_receive(data, out + used, length - 1 - used);
        if (received <= 0) break;

        used += (size_t)received;
    }

    out[used] = '\0';
}

/**
 * @brief Connects to the server and reads its welcome.
 * @return The control connection.
 */
static PlatformSocket connect_client(void) {
    PlatformSocket control = platform_socket_connect(LOOPBACK, PORT, 0);
    CHECK(control != PLATFORM_SOCKET_INVALID);

    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(read_reply(control, reply), 220);
    return control;
}

/**
 * @brief Starts a server on the test root.
 * @param user User name, empty for an anonymous access.
 * @param password Password.
 * @param is_read_only true to refuse changes.
 * @return The server.
 */
static FtpServer *start_server(const char *user, const char *password, bool is_read_only) {
    FtpConfig config = { .port = PORT, .is_read_only = is_read_only };
    snprintf(config.user, sizeof(config.user), "%s", user);
    snprintf(config.password, sizeof(config.password), "%s", password);
    snprintf(config.root, sizeof(config.root), "%s", ROOT);
    return ftp_server_start(&config);
}

/**
 * @brief Checks a whole session: browsing, sending, receiving and changing files.
 */
static void test_session(void) {
    prepare_root();
    FtpServer *server = start_server("", "", false);
    CHECK(server != NULL);
    if (server == NULL) return;

    PlatformSocket control = connect_client();
    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(send_command(control, "USER anonymous", reply), 230);
    CHECK_INT_EQ(send_command(control, "PWD", reply), 257);
    CHECK(strstr(reply, "\"/\"") != NULL);
    CHECK_INT_EQ(send_command(control, "CWD ..", reply), 250);
    CHECK_INT_EQ(send_command(control, "CWD missing", reply), 550);
    CHECK_INT_EQ(send_command(control, "TYPE I", reply), 200);
    CHECK_INT_EQ(send_command(control, "SIZE hello.txt", reply), 213);
    CHECK(strstr(reply, "213 22") != NULL);

    // The PC sends a file
    PlatformSocket data = open_passive(control);
    platform_socket_send(control, "STOR upload.bin\r\n", 17);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    platform_socket_send(data, UPLOAD_TEXT, strlen(UPLOAD_TEXT));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 226);
    char content[256];
    read_file(ROOT "/upload.bin", content, sizeof(content));
    CHECK_STR_EQ(content, UPLOAD_TEXT);

    // The PC lists the root
    data = open_passive(control);
    platform_socket_send(control, "LIST -la\r\n", 10);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    char listing[4096];
    read_all(data, listing, sizeof(listing));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 226);
    CHECK(strstr(listing, "hello.txt") != NULL);
    CHECK(strstr(listing, "upload.bin") != NULL);

    // The PC reads a file
    data = open_passive(control);
    platform_socket_send(control, "RETR hello.txt\r\n", 16);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    read_all(data, content, sizeof(content));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 226);
    CHECK_STR_EQ(content, HELLO_TEXT);

    CHECK_INT_EQ(send_command(control, "MKD folder", reply), 257);
    CHECK_INT_EQ(send_command(control, "RNFR upload.bin", reply), 350);
    CHECK_INT_EQ(send_command(control, "RNTO folder/../renamed.bin", reply), 250);
    CHECK_INT_EQ(send_command(control, "DELE renamed.bin", reply), 250);
    CHECK_INT_EQ(send_command(control, "RMD folder", reply), 250);
    CHECK_INT_EQ(send_command(control, "XYZW", reply), 502);
    CHECK_INT_EQ(send_command(control, "QUIT", reply), 221);
    platform_socket_close(control);

    FtpStatus status;
    ftp_server_get_status(server, &status);
    CHECK_INT_EQ(status.received, strlen(UPLOAD_TEXT));
    CHECK_INT_EQ(status.sent, strlen(HELLO_TEXT));
    CHECK_INT_EQ(status.activity_count, 2);
    CHECK_STR_EQ(status.activities[0].name, "hello.txt");
    CHECK_INT_EQ(status.activities[0].direction, FTP_DIRECTION_SENT);
    CHECK_INT_EQ(status.activities[1].state, FTP_TRANSFER_DONE);
    CHECK_STR_EQ(status.last_client, "127.0.0.1");
    ftp_server_stop(server);
}

/**
 * @brief Checks the user name and password, and the read only access.
 */
static void test_login_and_read_only(void) {
    prepare_root();
    FtpServer *server = start_server("switch", "secret", true);
    CHECK(server != NULL);
    if (server == NULL) return;

    PlatformSocket control = connect_client();
    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(send_command(control, "PWD", reply), 530);
    CHECK_INT_EQ(send_command(control, "USER switch", reply), 331);
    CHECK_INT_EQ(send_command(control, "PASS wrong", reply), 530);
    CHECK_INT_EQ(send_command(control, "USER switch", reply), 331);
    CHECK_INT_EQ(send_command(control, "PASS secret", reply), 230);
    CHECK_INT_EQ(send_command(control, "DELE hello.txt", reply), 550);
    CHECK_INT_EQ(send_command(control, "MKD folder", reply), 550);
    platform_socket_close(control);

    struct stat info;
    CHECK(stat(ROOT "/hello.txt", &info) == 0);
    ftp_server_stop(server);
}

/**
 * @brief Checks that a file reaching the size of a part becomes a folder holding that part as "00". The desktop
 * cannot mark the folder as one file, so the transfer then stops: on the Switch, the system writes the next parts.
 */
static void test_part_size(void) {
    prepare_root();
    FtpConfig config = { .port = PORT, .file_part_size = PART_SIZE };
    snprintf(config.root, sizeof(config.root), "%s", ROOT);
    FtpServer *server = ftp_server_start(&config);
    CHECK(server != NULL);
    if (server == NULL) return;

    PlatformSocket control = connect_client();
    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(send_command(control, "USER anonymous", reply), 230);
    PlatformSocket data = open_passive(control);
    platform_socket_send(control, "STOR big.bin\r\n", 14);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    platform_socket_send(data, UPLOAD_TEXT, strlen(UPLOAD_TEXT));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 426);
    platform_socket_close(control);

    char content[256];
    read_file(ROOT "/big.bin/00", content, sizeof(content));
    CHECK_STR_EQ(content, "Sent by th");
    ftp_server_stop(server);
}

/**
 * @brief Checks the install folder: shown at the root, it takes only NSP and XCI files, installs them instead of
 * writing them, and refuses to resume.
 */
static void test_install_folder(void) {
    prepare_root();
    FtpConfig config = { .port = PORT, .install_storage = INSTALL_STORAGE_SD_CARD };
    snprintf(config.root, sizeof(config.root), "%s", ROOT);
    snprintf(config.install_folder, sizeof(config.install_folder), "%s", INSTALL_FOLDER);
    FtpServer *server = ftp_server_start(&config);
    CHECK(server != NULL);
    if (server == NULL) return;

    PlatformSocket control = connect_client();
    char reply[REPLY_LENGTH];
    CHECK_INT_EQ(send_command(control, "USER anonymous", reply), 230);

    PlatformSocket data = open_passive(control);
    platform_socket_send(control, "LIST\r\n", 6);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    char listing[4096];
    read_all(data, listing, sizeof(listing));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 226);
    CHECK(strstr(listing, INSTALL_FOLDER) != NULL);

    CHECK_INT_EQ(send_command(control, "CWD " INSTALL_FOLDER, reply), 250);
    CHECK_INT_EQ(send_command(control, "STOR notes.txt", reply), 553);
    CHECK_INT_EQ(send_command(control, "REST 10", reply), 350);
    CHECK_INT_EQ(send_command(control, "STOR game.nsp", reply), 550);

    // Bytes that are no NSP: the installation fails, and nothing is written in the folder
    data = open_passive(control);
    platform_socket_send(control, "STOR game.nsp\r\n", 15);
    CHECK_INT_EQ(read_reply(control, reply), 150);
    platform_socket_send(data, UPLOAD_TEXT, strlen(UPLOAD_TEXT));
    platform_socket_close(data);
    CHECK_INT_EQ(read_reply(control, reply), 451);
    platform_socket_close(control);

    FtpStatus status;
    ftp_server_get_status(server, &status);
    CHECK_INT_EQ(status.activity_count, 1);
    CHECK(status.activities[0].is_install);
    CHECK_INT_EQ(status.activities[0].state, FTP_TRANSFER_FAILED);
    CHECK_INT_EQ(status.activities[0].install_error, INSTALL_ERROR_PACKAGE);
    ftp_server_stop(server);
}

int main(void) {
    test_resolve();
    test_name_and_parent();

    CHECK(platform_network_init());
    test_session();
    test_login_and_read_only();
    test_part_size();
    test_install_folder();
    platform_network_exit();
    return TEST_RESULT();
}
