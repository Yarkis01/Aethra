#include "features/transfers/ftp_page.h"

#include <stdio.h>
#include <string.h>

#include <SDL.h>

#include "features/transfers/install_texts.h"
#include "features/transfers/transfer_speed.h"
#include "platform/network.h"
#include "platform/platform.h"
#include "shared/format.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "ui/components/header.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

// Layout of the page, as in the design: a breadcrumb, the server card on the left, the activity on the right
#define PAGE_TOP (HEADER_HEIGHT + 12)
#define BREADCRUMB_FONT_SIZE 16
#define BREADCRUMB_GAP 10
#define BREADCRUMB_CHEVRON_SIZE 16
#define SECTION_TOP (PAGE_TOP + 36)
#define SECTION_GAP 16
#define CARD_PADDING 24
#define CARD_GAP 16

#define SERVER_CARD_WIDTH 400
#define SERVER_TEXT_WIDTH (SERVER_CARD_WIDTH - CARD_PADDING * 2)
#define ICON_TILE_SIZE 64
#define ICON_SIZE 34
#define TITLE_FONT_SIZE 28
#define TITLE_DOT_SIZE 10
#define TITLE_DOT_GAP 12
#define TITLE_GAP 8
#define HINT_FONT_SIZE 16
#define ADDRESS_FONT_SIZE 22
#define ADDRESS_PADDING_X 16
#define ADDRESS_PADDING_Y 14
#define FACT_FONT_SIZE 15
#define FACT_PADDING 9

#define ACTIVITY_CARD_X (LAYOUT_SCREEN_MARGIN + SERVER_CARD_WIDTH + LAYOUT_PANEL_GAP)
#define ACTIVITY_CARD_WIDTH (LAYOUT_CONTENT_WIDTH - SERVER_CARD_WIDTH - LAYOUT_PANEL_GAP)
#define ACTIVITY_TITLE_FONT_SIZE 19
#define CLIENTS_FONT_SIZE 15
#define ACTIVITY_HEADER_GAP 14
#define EMPTY_FONT_SIZE 16
#define EMPTY_LINE_GAP 6

#define ROW_HEIGHT 60
#define ROW_WITH_BAR_HEIGHT 71
#define ROW_GAP 4
#define ROW_PADDING_X 14
#define ROW_ICON_SIZE 36
#define ROW_ARROW_SIZE 18
#define ROW_ICON_GAP 14
#define ROW_NAME_FONT_SIZE 16
#define ROW_STATE_FONT_SIZE 15
#define ROW_STATE_GAP 12
#define ROW_DETAIL_FONT_SIZE 14
#define ROW_LINE_GAP 5
#define ROW_BAR_HEIGHT 6
#define PILL_FONT_SIZE 13
#define PILL_PADDING_X 8
#define PILL_HEIGHT 22
#define PILL_GAP 10
#define ROW_TEXT_WIDTH (ACTIVITY_CARD_WIDTH - CARD_PADDING * 2 - ROW_PADDING_X * 2 - ROW_ICON_SIZE - ROW_ICON_GAP)

#define INFO_FONT_SIZE 15
#define INFO_ICON_SIZE 18
#define INFO_ICON_GAP 10
#define PAGE_BOTTOM_GAP 16

#define DIALOG_WIDTH 520

/** How often the status of the server is read, in seconds. */
#define POLL_INTERVAL 0.25f
/** How often the texts are rendered again when nothing changed, for the "ago" times. */
#define RENDER_INTERVAL 1.0f

#define JUST_NOW_SECONDS 5
#define SECONDS_PER_MINUTE 60
#define SECONDS_PER_HOUR 3600

/** Name of the microSD shown before the folders, as homebrew paths are written. */
#define SD_PREFIX "sdmc:"
#define TEXT_LENGTH 256

/**
 * @brief Lines of the server card.
 */
typedef enum {
    FACT_USER,
    FACT_ACCESS,
    FACT_NETWORK,
    FACT_TRAFFIC
} FactLine;

/**
 * @brief Renders a label and its value.
 * @param fact Line to render.
 * @param skin Skin providing the fonts.
 * @param label Label.
 * @param value Value.
 */
static void set_fact(FtpPageFact *fact, Skin *skin, const char *label, const char *value) {
    text_texture_set(&fact->label, skin->renderer, skin_get_font(skin, FACT_FONT_SIZE, false), label, 0);
    text_texture_set(&fact->value, skin->renderer, skin_get_font(skin, FACT_FONT_SIZE, true), value, 0);
}

/**
 * @brief Writes the folder of a transfer: on the microSD the way homebrew paths are written, such as sdmc:/switch/;
 * elsewhere as the client sees it, such as Album/Game/.
 * @param folder Folder as the client sees it, such as /microSD/switch.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_folder(const char *folder, char *out, size_t length) {
    size_t sd_length = strlen("/" FTP_SD_FOLDER);
    bool is_sd = strncmp(folder, "/" FTP_SD_FOLDER, sd_length) == 0 && (folder[sd_length] == '\0' || folder[sd_length] == '/');
    if (is_sd) snprintf(out, length, SD_PREFIX "%s/", folder + sd_length);
    else snprintf(out, length, "%s/", folder[0] == '/' ? folder + 1 : folder);
}

/**
 * @brief Writes how long ago a transfer ended.
 * @param end_ticks Time it ended, in SDL ticks.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_ago(uint32_t end_ticks, char *out, size_t length) {
    int seconds = (int)((SDL_GetTicks() - end_ticks) / 1000);
    if (seconds < JUST_NOW_SECONDS) snprintf(out, length, "%s", i18n_get(STR_FTP_JUST_NOW));
    else if (seconds < SECONDS_PER_MINUTE) snprintf(out, length, i18n_get(STR_FTP_SECONDS_AGO_FORMAT), seconds);
    else if (seconds < SECONDS_PER_HOUR) snprintf(out, length, i18n_get(STR_FTP_MINUTES_AGO_FORMAT), seconds / SECONDS_PER_MINUTE);
    else snprintf(out, length, i18n_get(STR_FTP_HOURS_AGO_FORMAT), seconds / SECONDS_PER_HOUR);
}

/**
 * @brief Gets the progress shown by the bar of a transfer running: the contents installed, or the bytes sent.
 * @param activity Transfer.
 * @param progress Receives the progress, from 0 to 1.
 * @return false when the transfer shows no bar: it ended, or its size is unknown.
 */
static bool get_bar_progress(const FtpActivity *activity, float *progress) {
    if (activity->state != FTP_TRANSFER_RUNNING) return false;

    uint64_t done = activity->is_install ? activity->install_done : activity->transferred;
    uint64_t total = activity->is_install ? activity->install_total : activity->size;
    if (total == 0) return false;

    *progress = done >= total ? 1.0f : (float)done / (float)total;
    return true;
}

/**
 * @brief Writes the state of a transfer: its progress, how long ago it ended, or that it was cut.
 * @param activity Transfer.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_state(const FtpActivity *activity, char *out, size_t length) {
    if (activity->is_install && activity->state != FTP_TRANSFER_RUNNING) {
        bool is_installed = activity->state == FTP_TRANSFER_DONE;
        snprintf(out, length, "%s", i18n_get(is_installed ? STR_FTP_INSTALLED : STR_FTP_INSTALL_FAILED));
        return;
    }

    if (activity->state == FTP_TRANSFER_FAILED) {
        snprintf(out, length, "%s", i18n_get(STR_FTP_CUT));
        return;
    }

    if (activity->state == FTP_TRANSFER_DONE) {
        format_ago(activity->end_ticks, out, length);
        return;
    }

    // A file received has no known size: the client does not tell it
    float progress = 0.0f;
    if (!get_bar_progress(activity, &progress)) {
        snprintf(out, length, "%s", i18n_get(STR_FTP_IN_PROGRESS));
        return;
    }

    snprintf(out, length, i18n_get(STR_PERCENT_FORMAT), (int)(progress * 100.0f));
}

/**
 * @brief Writes the detail of an installation: how much is installed, where, or why it failed.
 * @param activity Transfer of the installation.
 * @param speed Its speed, in bytes per second.
 * @param storage Where the game goes.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_install_detail(const FtpActivity *activity, double speed, InstallStorage storage, char *out, size_t length) {
    if (activity->state == FTP_TRANSFER_FAILED) {
        snprintf(out, length, "%s", i18n_get(install_get_error_text(activity->install_error)));
        return;
    }

    char amount[64];
    bool is_done = activity->state == FTP_TRANSFER_DONE;
    if (is_done || activity->install_total == 0) format_size(amount, sizeof(amount), is_done ? activity->install_total : activity->transferred);
    else format_size_ratio(amount, sizeof(amount), activity->install_done, activity->install_total);

    char shown[96];
    transfer_speed_format(amount, is_done ? 0.0 : speed, shown, sizeof(shown));
    StringId installed = storage == INSTALL_STORAGE_NAND ? STR_FTP_INSTALLED_CONSOLE_FORMAT : STR_FTP_INSTALLED_SD_FORMAT;
    snprintf(out, length, i18n_get(is_done ? installed : STR_FTP_INSTALLING_FORMAT), shown);
}

/**
 * @brief Writes the detail of a transfer: where the file goes and how much of it went. A transfer running adds its
 * speed: a file received shows no bar, as its size is unknown, so the speed tells that it moves.
 * @param activity Transfer.
 * @param speed Its speed, in bytes per second.
 * @param storage Where the games sent to the install folder go.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_detail(const FtpActivity *activity, double speed, InstallStorage storage, char *out, size_t length) {
    if (activity->is_install) {
        format_install_detail(activity, speed, storage, out, length);
        return;
    }

    char folder[FTP_PATH_LENGTH + 8];
    format_folder(activity->folder, folder, sizeof(folder));

    char amount[64];
    bool is_done = activity->state == FTP_TRANSFER_DONE;
    bool is_received = activity->direction == FTP_DIRECTION_RECEIVED;
    if (!is_done && !is_received && activity->size > 0) format_size_ratio(amount, sizeof(amount), activity->transferred, activity->size);
    else format_size(amount, sizeof(amount), activity->transferred);

    char shown[96];
    bool is_running = activity->state == FTP_TRANSFER_RUNNING;
    transfer_speed_format(amount, is_running ? speed : 0.0, shown, sizeof(shown));

    StringId format = is_received ? STR_FTP_RECEIVING_FORMAT : STR_FTP_SENDING_FORMAT;
    if (is_done) format = is_received ? STR_FTP_RECEIVED_FORMAT : STR_FTP_SENT_FORMAT;
    snprintf(out, length, i18n_get(format), folder, shown);
}

/**
 * @brief Renders the texts that follow the server: the clients, the bytes copied and the activity.
 * @param page Open page.
 * @param skin Skin providing the fonts.
 */
static void render_status_texts(FtpPage *page, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    const FtpStatus *status = &page->status;
    char text[TEXT_LENGTH];

    if (status->client_count > 0) snprintf(text, sizeof(text), i18n_get(STR_FTP_CLIENT_FORMAT), status->last_client);
    else snprintf(text, sizeof(text), "%s", i18n_get(STR_FTP_NO_CLIENT));
    text_texture_set(&page->clients, renderer, skin_get_font(skin, CLIENTS_FONT_SIZE, false), text, 0);

    char received[32];
    char sent[32];
    format_size(received, sizeof(received), status->received);
    format_size(sent, sizeof(sent), status->sent);
    snprintf(text, sizeof(text), i18n_get(STR_FTP_TRAFFIC_FORMAT), received, sent);
    set_fact(&page->facts[FACT_TRAFFIC], skin, i18n_get(STR_FTP_TRAFFIC), text);

    for (int index = 0; index < status->activity_count; index++) {
        const FtpActivity *activity = &status->activities[index];
        FtpPageRow *row = &page->rows[index];
        bool is_running = activity->state == FTP_TRANSFER_RUNNING;

        format_state(activity, text, sizeof(text));
        text_texture_set(&row->state, renderer, skin_get_font(skin, ROW_STATE_FONT_SIZE, is_running), text, 0);

        install_format_kinds(activity->install_kinds, activity->install_version, text, sizeof(text));
        text_texture_destroy(&row->pill);
        if (text[0] != '\0') text_texture_set(&row->pill, renderer, skin_get_font(skin, PILL_FONT_SIZE, true), text, 0);

        // The name leaves room for the pill and the state, on the same line
        int pill_width = row->pill.texture != NULL ? (int)row->pill.width + PILL_PADDING_X * 2 + PILL_GAP : 0;
        int name_width = ROW_TEXT_WIDTH - (int)row->state.width - ROW_STATE_GAP - pill_width;
        // An installation shows the name of its title once it is known
        const char *name = activity->title[0] != '\0' ? activity->title : activity->name;
        text_texture_set_fitted(&row->name, renderer, skin_get_font(skin, ROW_NAME_FONT_SIZE, true), name, name_width);

        format_detail(activity, page->speeds[index], page->install_storage, text, sizeof(text));
        text_texture_set_fitted(&row->detail, renderer, skin_get_font(skin, ROW_DETAIL_FONT_SIZE, false), text, ROW_TEXT_WIDTH);
    }

    page->shown_revision = status->revision;
    page->render_time = 0.0f;
}

/**
 * @brief Finds the name of a file being copied.
 * @param status Status of the server.
 * @return The name, NULL when no file is being copied.
 */
static const char *find_running_name(const FtpStatus *status) {
    for (int index = 0; index < status->activity_count; index++) {
        if (status->activities[index].state == FTP_TRANSFER_RUNNING) return status->activities[index].name;
    }

    return NULL;
}

/**
 * @brief Asks before stopping the server while a file is being copied.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param name Name of the file being copied.
 */
static void open_stop_dialog(FtpPage *page, TabContext *context, const char *name) {
    DialogContent content = {
        .title = STR_FTP_STOP_TITLE,
        .message = STR_FTP_STOP_MESSAGE,
        .confirm_label = STR_HINT_STOP,
        .cancel_label = STR_HINT_CONTINUE,
        .width = DIALOG_WIDTH,
    };
    snprintf(content.subtitle, sizeof(content.subtitle), "%s", name);
    dialog_open(&page->stop_dialog, context->skin, &content, 0);
}

/**
 * @brief Stops the server when the user confirmed.
 * @param page Open page.
 * @param result What the user did with the confirmation.
 */
static void handle_stop_result(FtpPage *page, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    dialog_close(&page->stop_dialog);
    if (result == DIALOG_RESULT_CONFIRMED) ftp_page_close(page);
}

bool ftp_page_open(FtpPage *page, TabContext *context, const SystemInfo *network) {
    *page = (FtpPage){ 0 };
    const Settings *settings = context->settings;
    FtpConfig config = { .port = (uint16_t)settings->ftp_port, .is_read_only = settings->is_ftp_read_only };
    snprintf(config.user, sizeof(config.user), "%s", settings->ftp_user);
    snprintf(config.password, sizeof(config.password), "%s", settings->ftp_password);
    snprintf(config.root, sizeof(config.root), "%s", platform_get_sd_root());
    config.file_part_size = platform_get_file_part_size();
    // The NSP, NSZ, XCI and XCZ sent to the install folder go where MTP installs them too
    config.is_install_shown = true;
    config.install_storage = settings->install_target == SETTINGS_INSTALL_CONSOLE ? INSTALL_STORAGE_NAND : INSTALL_STORAGE_SD_CARD;
    config.is_album_shown = true;

    if (!platform_network_init()) return false;

    page->server = ftp_server_start(&config);
    if (page->server == NULL) {
        platform_network_exit();
        return false;
    }

    // The signal explains much of the speed over Wi-Fi
    LOG_INFO("FTP: Wi-Fi signal %d of 3", network->wifi_bars);

    // A transfer must not stop because the console fell asleep, nor because the HOME menu is shown
    platform_set_keep_awake(true);
    platform_set_background_running(true);
    page->is_open = true;
    // On the standard port the client needs no port at all
    if (settings->ftp_port == FTP_STANDARD_PORT) snprintf(page->address, sizeof(page->address), "ftp://%s", network->ip_address);
    else snprintf(page->address, sizeof(page->address), "ftp://%s:%d", network->ip_address, settings->ftp_port);
    snprintf(page->network_name, sizeof(page->network_name), "%s", network->network_name);
    snprintf(page->user, sizeof(page->user), "%s", settings->ftp_user);
    page->is_read_only = settings->is_ftp_read_only;
    page->install_storage = config.install_storage;
    ftp_server_get_status(page->server, &page->status);
    ftp_page_refresh_texts(page, context);
    return true;
}

void ftp_page_close(FtpPage *page) {
    if (!page->is_open) return;

    ftp_server_stop(page->server);
    page->server = NULL;
    platform_network_exit();
    platform_set_keep_awake(false);
    platform_set_background_running(false);
    page->is_open = false;

    dialog_close(&page->stop_dialog);
    TextTexture *texts[] = {
        &page->breadcrumb_root, &page->breadcrumb_page, &page->title, &page->hint, &page->address_text,
        &page->activity_title, &page->clients, &page->empty, &page->empty_install, &page->info,
    };
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++) text_texture_destroy(texts[index]);

    for (int index = 0; index < FTP_PAGE_FACT_COUNT; index++) {
        text_texture_destroy(&page->facts[index].label);
        text_texture_destroy(&page->facts[index].value);
    }

    for (int index = 0; index < FTP_MAX_ACTIVITIES; index++) {
        text_texture_destroy(&page->rows[index].name);
        text_texture_destroy(&page->rows[index].pill);
        text_texture_destroy(&page->rows[index].state);
        text_texture_destroy(&page->rows[index].detail);
    }
}

void ftp_page_refresh_texts(FtpPage *page, TabContext *context) {
    if (!page->is_open) return;

    Skin *skin = context->skin;
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *breadcrumb_font = skin_get_font(skin, BREADCRUMB_FONT_SIZE, false);
    text_texture_set(&page->breadcrumb_root, renderer, breadcrumb_font, i18n_get(STR_TAB_TRANSFERS), 0);
    text_texture_set(&page->breadcrumb_page, renderer, skin_get_font(skin, BREADCRUMB_FONT_SIZE, true), i18n_get(STR_TRANSFERS_FTP_TITLE), 0);
    text_texture_set(&page->title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), i18n_get(STR_FTP_RUNNING), 0);
    text_texture_set(&page->hint, renderer, skin_get_font(skin, HINT_FONT_SIZE, false), i18n_get(STR_FTP_RUNNING_HINT), SERVER_TEXT_WIDTH);
    int address_width = SERVER_TEXT_WIDTH - ADDRESS_PADDING_X * 2;
    text_texture_set_fitted(&page->address_text, renderer, skin_get_font(skin, ADDRESS_FONT_SIZE, true), page->address, address_width);
    text_texture_set(&page->activity_title, renderer, skin_get_font(skin, ACTIVITY_TITLE_FONT_SIZE, true), i18n_get(STR_FTP_ACTIVITY), 0);
    text_texture_set(&page->empty, renderer, skin_get_font(skin, EMPTY_FONT_SIZE, false), i18n_get(STR_FTP_ACTIVITY_EMPTY), 0);
    char install_text[TEXT_LENGTH];
    snprintf(install_text, sizeof(install_text), i18n_get(STR_FTP_EMPTY_INSTALL_FORMAT), FTP_INSTALL_FOLDER);
    text_texture_set(&page->empty_install, renderer, skin_get_font(skin, EMPTY_FONT_SIZE, false), install_text, 0);
    int info_width = LAYOUT_CONTENT_WIDTH - INFO_ICON_SIZE - INFO_ICON_GAP;
    text_texture_set(&page->info, renderer, skin_get_font(skin, INFO_FONT_SIZE, false), i18n_get(STR_FTP_AWAKE_INFO), info_width);

    const char *user = page->user[0] != '\0' ? page->user : i18n_get(STR_FTP_ANONYMOUS_ACCESS);
    set_fact(&page->facts[FACT_USER], skin, i18n_get(STR_TRANSFERS_USER), user);
    StringId access = page->is_read_only ? STR_FTP_OPTION_READ_ONLY : STR_FTP_READ_WRITE;
    set_fact(&page->facts[FACT_ACCESS], skin, i18n_get(STR_FTP_ACCESS), i18n_get(access));
    set_fact(&page->facts[FACT_NETWORK], skin, i18n_get(STR_SYSTEM_NETWORK), page->network_name);
    render_status_texts(page, skin);
    dialog_refresh_texts(&page->stop_dialog, skin);
}

/**
 * @brief Measures the speed of each transfer from the previous reading, found by its number: transfers move down the
 * list as new ones come.
 * @param page Open page, whose status was just read.
 * @param seconds Time since the previous reading.
 */
static void update_speeds(FtpPage *page, double seconds) {
    double speeds[FTP_MAX_ACTIVITIES] = { 0 };
    for (int index = 0; index < page->status.activity_count; index++) {
        const FtpActivity *activity = &page->status.activities[index];
        for (int previous = 0; previous < page->last_count; previous++) {
            if (page->last_ids[previous] != activity->id) continue;

            speeds[index] = page->speeds[previous];
            transfer_speed_update(&speeds[index], page->last_transferred[previous], activity->transferred, seconds);
            break;
        }
    }

    for (int index = 0; index < page->status.activity_count; index++) {
        page->speeds[index] = speeds[index];
        page->last_ids[index] = page->status.activities[index].id;
        page->last_transferred[index] = page->status.activities[index].transferred;
    }

    page->last_count = page->status.activity_count;
}

void ftp_page_update(FtpPage *page, TabContext *context, float delta_time) {
    if (!page->is_open) return;

    page->poll_time += delta_time;
    page->render_time += delta_time;
    if (page->poll_time < POLL_INTERVAL) return;

    double seconds = page->poll_time;
    page->poll_time = 0.0f;
    ftp_server_get_status(page->server, &page->status);
    update_speeds(page, seconds);
    if (page->status.revision != page->shown_revision || page->render_time >= RENDER_INTERVAL) render_status_texts(page, context->skin);
}

void ftp_page_handle_actions(FtpPage *page, TabContext *context, uint32_t actions) {
    if (page->stop_dialog.is_open) {
        handle_stop_result(page, dialog_handle_actions(&page->stop_dialog, actions));
        return;
    }

    if (!(actions & (1u << ACTION_BACK))) return;

    // Stopping cuts the copy in progress, so it is confirmed first
    FtpStatus status;
    ftp_server_get_status(page->server, &status);
    const char *running_name = find_running_name(&status);
    if (running_name != NULL) {
        sound_play(SOUND_EFFECT_POPUP);
        open_stop_dialog(page, context, running_name);
        return;
    }

    sound_play(SOUND_EFFECT_BACK);
    ftp_page_close(page);
}

void ftp_page_handle_tap(FtpPage *page, TabContext *context, float x, float y) {
    (void)context;
    if (page->stop_dialog.is_open) handle_stop_result(page, dialog_handle_tap(&page->stop_dialog, x, y));
}

bool ftp_page_is_modal(const FtpPage *page) {
    return page->stop_dialog.is_open;
}

FooterLabels ftp_page_get_footer_labels(void) {
    return (FooterLabels){ FOOTER_NO_LABEL, STR_HINT_STOP, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

/**
 * @brief Draws the breadcrumb: Transfers, then FTP.
 * @param page Page.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 */
static void draw_breadcrumb(const FtpPage *page, Skin *skin, const Theme *theme) {
    float x = LAYOUT_SCREEN_MARGIN;
    float center_y = PAGE_TOP + page->breadcrumb_root.height / 2.0f;
    draw_text(skin->renderer, &page->breadcrumb_root, x, center_y - page->breadcrumb_root.height / 2.0f, theme->colors.text_secondary);
    x += page->breadcrumb_root.width + BREADCRUMB_GAP;
    draw_icon(skin, ICON_CHEVRON_RIGHT, BREADCRUMB_CHEVRON_SIZE, x, center_y - BREADCRUMB_CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
    x += BREADCRUMB_CHEVRON_SIZE + BREADCRUMB_GAP;
    draw_text(skin->renderer, &page->breadcrumb_page, x, center_y - page->breadcrumb_page.height / 2.0f, theme->colors.text_primary);
}

/**
 * @brief Draws the server card: its state, the address to type, then its lines at the bottom.
 * @param page Page.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_server_card(const FtpPage *page, Skin *skin, const Theme *theme, SDL_FRect card) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    float x = card.x + CARD_PADDING;
    float y = card.y + CARD_PADDING;

    draw_rounded_rect(skin, (SDL_FRect){ x, y, ICON_TILE_SIZE, ICON_TILE_SIZE }, THEME_RADIUS_INNER, theme->colors.success_soft);
    float icon_offset = (ICON_TILE_SIZE - ICON_SIZE) / 2.0f;
    draw_icon(skin, ICON_WIFI, ICON_SIZE, x + icon_offset, y + icon_offset, theme->colors.success);
    y += ICON_TILE_SIZE + CARD_GAP;

    float title_center = y + page->title.height / 2.0f;
    SDL_FRect dot = { x, title_center - TITLE_DOT_SIZE / 2.0f, TITLE_DOT_SIZE, TITLE_DOT_SIZE };
    draw_rounded_rect(skin, dot, TITLE_DOT_SIZE / 2, theme->colors.success);
    draw_text(skin->renderer, &page->title, x + TITLE_DOT_SIZE + TITLE_DOT_GAP, y, theme->colors.text_primary);
    y += page->title.height + TITLE_GAP;
    draw_text(skin->renderer, &page->hint, x, y, theme->colors.text_secondary);
    y += page->hint.height + CARD_GAP;

    SDL_FRect address = { x, y, SERVER_TEXT_WIDTH, page->address_text.height + ADDRESS_PADDING_Y * 2 };
    draw_rounded_rect(skin, address, THEME_RADIUS_INNER, theme->colors.surface_raised);
    draw_text(skin->renderer, &page->address_text, x + ADDRESS_PADDING_X, y + ADDRESS_PADDING_Y, theme->colors.text_primary);

    // The lines end at the bottom padding, each with a separator above
    float right = card.x + card.w - CARD_PADDING;
    float line_height = page->facts[0].label.height + FACT_PADDING * 2;
    float line_y = card.y + card.h - CARD_PADDING - line_height * FTP_PAGE_FACT_COUNT;
    for (int index = 0; index < FTP_PAGE_FACT_COUNT; index++) {
        const FtpPageFact *fact = &page->facts[index];
        draw_rect(skin->renderer, (SDL_FRect){ x, line_y, right - x, 1 }, theme->colors.line);
        draw_text(skin->renderer, &fact->label, x, line_y + FACT_PADDING, theme->colors.text_secondary);
        draw_text(skin->renderer, &fact->value, right - fact->value.width, line_y + FACT_PADDING, theme->colors.text_primary);
        line_y += line_height;
    }
}

/**
 * @brief Draws one transfer of the activity.
 * @param page Page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param index Index of the transfer.
 * @param rect Row of the transfer.
 */
static void draw_row(const FtpPage *page, Skin *skin, const Theme *theme, int index, SDL_FRect rect) {
    const FtpActivity *activity = &page->status.activities[index];
    const FtpPageRow *row = &page->rows[index];
    bool is_running = activity->state == FTP_TRANSFER_RUNNING;
    float progress = 0.0f;
    bool has_bar = get_bar_progress(activity, &progress);

    // The transfer in progress stands out from the ones that ended
    if (is_running) draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.surface_raised);

    float center_y = rect.y + rect.h / 2.0f;
    float icon_x = rect.x + ROW_PADDING_X;
    SDL_FRect circle = { icon_x, center_y - ROW_ICON_SIZE / 2.0f, ROW_ICON_SIZE, ROW_ICON_SIZE };
    draw_rounded_rect(skin, circle, ROW_ICON_SIZE / 2, is_running ? theme->colors.accent_soft : theme->colors.surface_raised);
    IconId arrow = activity->direction == FTP_DIRECTION_RECEIVED ? ICON_ARROW_DOWN : ICON_ARROW_UP;
    if (activity->is_install) arrow = ICON_INSTALL;
    float arrow_offset = (ROW_ICON_SIZE - ROW_ARROW_SIZE) / 2.0f;
    draw_icon(skin, arrow, ROW_ARROW_SIZE, icon_x + arrow_offset, circle.y + arrow_offset, is_running ? theme->colors.accent : theme->colors.text_secondary);

    float x = icon_x + ROW_ICON_SIZE + ROW_ICON_GAP;
    float right = rect.x + rect.w - ROW_PADDING_X;
    float block_height = row->name.height + ROW_LINE_GAP + row->detail.height;
    if (has_bar) block_height += ROW_BAR_HEIGHT + ROW_LINE_GAP;

    float y = center_y - block_height / 2.0f;
    SDL_Color state_color = theme->colors.text_secondary;
    if (is_running) state_color = theme->colors.text_primary;
    if (activity->state == FTP_TRANSFER_FAILED) state_color = theme->colors.warning;
    if (activity->is_install && activity->state == FTP_TRANSFER_DONE) state_color = theme->colors.success;
    draw_text(skin->renderer, &row->name, x, y, theme->colors.text_primary);
    if (row->pill.texture != NULL) {
        float pill_x = x + row->name.width + PILL_GAP;
        float pill_y = y + (row->name.height - PILL_HEIGHT) / 2.0f;
        SDL_FRect pill = { pill_x, pill_y, row->pill.width + PILL_PADDING_X * 2, PILL_HEIGHT };
        draw_rounded_rect(skin, pill, PILL_HEIGHT / 2, theme->colors.accent_soft);
        draw_text(skin->renderer, &row->pill, pill_x + PILL_PADDING_X, pill_y + (PILL_HEIGHT - row->pill.height) / 2.0f, theme->colors.accent);
    }

    draw_text(skin->renderer, &row->state, right - row->state.width, y + (row->name.height - row->state.height) / 2.0f, state_color);
    y += row->name.height + ROW_LINE_GAP;

    if (has_bar) {
        SDL_FRect track = { x, y, right - x, ROW_BAR_HEIGHT };
        draw_rounded_rect(skin, track, ROW_BAR_HEIGHT / 2, theme->colors.background);
        if (progress * track.w >= ROW_BAR_HEIGHT) {
            draw_rounded_rect(skin, (SDL_FRect){ x, y, progress * track.w, ROW_BAR_HEIGHT }, ROW_BAR_HEIGHT / 2, theme->colors.accent);
        }
        y += ROW_BAR_HEIGHT + ROW_LINE_GAP;
    }

    draw_text(skin->renderer, &row->detail, x, y, theme->colors.text_secondary);
}

/**
 * @brief Draws the activity card: the clients, then the files copied, the newest first.
 * @param page Page.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_activity_card(const FtpPage *page, Skin *skin, const Theme *theme, SDL_FRect card) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    float x = card.x + CARD_PADDING;
    float right = card.x + card.w - CARD_PADDING;
    float y = card.y + CARD_PADDING;

    draw_text(skin->renderer, &page->activity_title, x, y, theme->colors.text_primary);
    float clients_y = y + (page->activity_title.height - page->clients.height) / 2.0f;
    draw_text(skin->renderer, &page->clients, right - page->clients.width, clients_y, theme->colors.text_secondary);
    y += page->activity_title.height + ACTIVITY_HEADER_GAP;

    if (page->status.activity_count == 0) {
        float block_height = page->empty.height + EMPTY_LINE_GAP + page->empty_install.height;
        float empty_y = y + (card.y + card.h - CARD_PADDING - y - block_height) / 2.0f;
        draw_text(skin->renderer, &page->empty, card.x + (card.w - page->empty.width) / 2.0f, empty_y, theme->colors.text_secondary);
        float install_y = empty_y + page->empty.height + EMPTY_LINE_GAP;
        draw_text(skin->renderer, &page->empty_install, card.x + (card.w - page->empty_install.width) / 2.0f, install_y, theme->colors.text_secondary);
        return;
    }

    float bottom = card.y + card.h - CARD_PADDING;
    for (int index = 0; index < page->status.activity_count; index++) {
        float progress = 0.0f;
        bool has_bar = get_bar_progress(&page->status.activities[index], &progress);
        float height = has_bar ? ROW_WITH_BAR_HEIGHT : ROW_HEIGHT;
        if (y + height > bottom) break;

        draw_row(page, skin, theme, index, (SDL_FRect){ x, y, right - x, height });
        y += height + ROW_GAP;
    }
}

void ftp_page_draw(const FtpPage *page, TabContext *context) {
    if (!page->is_open) return;

    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    draw_breadcrumb(page, skin, theme);

    float info_y = SCREEN_HEIGHT - FOOTER_HEIGHT - PAGE_BOTTOM_GAP - page->info.height;
    float section_height = info_y - SECTION_GAP - SECTION_TOP;
    draw_server_card(page, skin, theme, (SDL_FRect){ LAYOUT_SCREEN_MARGIN, SECTION_TOP, SERVER_CARD_WIDTH, section_height });
    draw_activity_card(page, skin, theme, (SDL_FRect){ ACTIVITY_CARD_X, SECTION_TOP, ACTIVITY_CARD_WIDTH, section_height });

    float info_icon_y = info_y + (page->info.height - INFO_ICON_SIZE) / 2.0f;
    draw_icon(skin, ICON_INFO, INFO_ICON_SIZE, LAYOUT_SCREEN_MARGIN, info_icon_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &page->info, LAYOUT_SCREEN_MARGIN + INFO_ICON_SIZE + INFO_ICON_GAP, info_y, theme->colors.text_secondary);
}

void ftp_page_draw_dialog(const FtpPage *page, TabContext *context) {
    dialog_draw(&page->stop_dialog, context->skin, context->theme);
}
