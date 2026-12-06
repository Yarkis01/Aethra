#include "features/transfers/mtp_page.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <SDL.h>

#include "features/transfers/install_texts.h"
#include "platform/platform.h"
#include "shared/format.h"
#include "shared/i18n/i18n.h"
#include "ui/components/header.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

// Layout of the page, as in the design: a breadcrumb, the state card on the left, the installations on the right
#define PAGE_TOP (HEADER_HEIGHT + 12)
#define BREADCRUMB_FONT_SIZE 16
#define BREADCRUMB_GAP 10
#define BREADCRUMB_CHEVRON_SIZE 16
#define SECTION_TOP (PAGE_TOP + 36)
#define SECTION_GAP 16
#define CARD_PADDING 24
#define CARD_GAP 16

#define STATE_CARD_WIDTH 400
#define STATE_TEXT_WIDTH (STATE_CARD_WIDTH - CARD_PADDING * 2)
#define ICON_TILE_SIZE 64
#define ICON_SIZE 34
#define TITLE_FONT_SIZE 28
#define TITLE_DOT_SIZE 10
#define TITLE_DOT_GAP 12
#define TITLE_GAP 8
#define HINT_FONT_SIZE 16
#define FACT_FONT_SIZE 15
#define FACT_PADDING 9

#define LIST_CARD_X (LAYOUT_SCREEN_MARGIN + STATE_CARD_WIDTH + LAYOUT_PANEL_GAP)
#define LIST_CARD_WIDTH (LAYOUT_CONTENT_WIDTH - STATE_CARD_WIDTH - LAYOUT_PANEL_GAP)
#define LIST_TITLE_FONT_SIZE 19
#define LIST_HEADER_GAP 14
#define EMPTY_ICON_SIZE 48
#define EMPTY_TITLE_FONT_SIZE 19
#define EMPTY_FONT_SIZE 16
#define EMPTY_TEXT_WIDTH 440
#define EMPTY_GAP 12

#define ROW_HEIGHT 68
#define ROW_WITH_BAR_HEIGHT 80
#define ROW_GAP 4
#define ROW_PADDING_X 14
#define ROW_TILE_SIZE 48
#define ROW_TILE_RADIUS 10
#define ROW_TILE_FONT_SIZE 17
#define ROW_TILE_GAP 14
#define ROW_ICON_SIZE 20
#define PILL_FONT_SIZE 13
#define PILL_PADDING_X 8
#define PILL_HEIGHT 22
#define PILL_GAP 10
#define ROW_NAME_FONT_SIZE 17
#define ROW_STATE_FONT_SIZE 15
#define ROW_STATE_GAP 12
#define ROW_CHECK_SIZE 16
#define ROW_CHECK_GAP 6
#define ROW_DETAIL_FONT_SIZE 14
#define ROW_LINE_GAP 6
#define ROW_BAR_HEIGHT 6
#define ROW_TEXT_WIDTH (LIST_CARD_WIDTH - CARD_PADDING * 2 - ROW_PADDING_X * 2 - ROW_TILE_SIZE - ROW_TILE_GAP)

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
/** Weight of the newest reading in the speed shown, which smooths the jumps between two readings. */
#define SPEED_SMOOTHING 0.4
/** Speed below which nothing is moving anymore, in bytes per second. */
#define SPEED_FLOOR 1024.0
/** Kinds of content an installation can hold, joined in its pill. */
#define KIND_SEPARATOR " + "
#define TEXT_LENGTH 256
/** Letters of the tile that stands for a game. */
#define INITIALS_LENGTH 3

/**
 * @brief Colors of the tiles that stand for the games, picked from the name so that a game keeps its color.
 */
static const SDL_Color TILE_COLORS[] = {
    { 0xB2, 0x3A, 0x3A, 0xFF },
    { 0x9A, 0x5B, 0x1E, 0xFF },
    { 0x5B, 0x3F, 0x8A, 0xFF },
    { 0x3B, 0x4A, 0x5E, 0xFF },
    { 0x2E, 0x6B, 0x4F, 0xFF },
    { 0x2B, 0x5C, 0x8A, 0xFF },
};

#define TILE_COLOR_COUNT ((int)(sizeof(TILE_COLORS) / sizeof(TILE_COLORS[0])))
static const SDL_Color TILE_TEXT_COLOR = { 0xFF, 0xFF, 0xFF, 0xFF };

/**
 * @brief Lines of the state card.
 */
typedef enum {
    FACT_DRIVES,
    FACT_RECEIVED,
    FACT_SENT
} FactLine;

/**
 * @brief Renders a label and its value.
 * @param fact Line to render.
 * @param skin Skin providing the fonts.
 * @param label Label.
 * @param value Value.
 */
static void set_fact(MtpPageFact *fact, Skin *skin, const char *label, const char *value) {
    text_texture_set(&fact->label, skin->renderer, skin_get_font(skin, FACT_FONT_SIZE, false), label, 0);
    text_texture_set(&fact->value, skin->renderer, skin_get_font(skin, FACT_FONT_SIZE, true), value, 0);
}

/**
 * @brief Writes the name shown for a transfer: the title of an installation once known, else the name of the file;
 * an installation drops the ids in brackets and the extension, such as "Balatro" for
 * "Balatro [0100CD801CE5E000][v0][Base].nsp".
 * @param activity Transfer.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_shown_name(const MtpActivity *activity, char *out, size_t length) {
    bool is_install = activity->kind == MTP_ACTIVITY_INSTALL;
    snprintf(out, length, "%s", is_install && activity->title[0] != '\0' ? activity->title : activity->name);
    if (!is_install || activity->title[0] != '\0') return;

    char *end = strchr(out, '[');
    if (end == NULL) end = strrchr(out, '.');
    if (end != NULL && end != out) *end = '\0';

    size_t used = strlen(out);
    while (used > 1 && out[used - 1] == ' ') out[--used] = '\0';
}

/**
 * @brief Writes what an installation held, such as "Update 1.1.3" or "Game + Update 1.1.3".
 * @param activity Installation.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_kinds(const MtpActivity *activity, char *out, size_t length) {
    out[0] = '\0';
    size_t used = 0;
    unsigned int kinds = activity->install_kinds;
    if (kinds & INSTALL_KIND_GAME) used += (size_t)snprintf(out + used, length - used, "%s", i18n_get(STR_MTP_KIND_GAME));

    if ((kinds & INSTALL_KIND_UPDATE) && used < length) {
        const char *separator = used > 0 ? KIND_SEPARATOR : "";
        if (activity->version[0] != '\0') {
            char update[64];
            snprintf(update, sizeof(update), i18n_get(STR_MTP_KIND_UPDATE_FORMAT), activity->version);
            used += (size_t)snprintf(out + used, length - used, "%s%s", separator, update);
        } else {
            used += (size_t)snprintf(out + used, length - used, "%s%s", separator, i18n_get(STR_MTP_KIND_UPDATE));
        }
    }

    if ((kinds & INSTALL_KIND_DLC) && used < length) snprintf(out + used, length - used, "%s%s", used > 0 ? KIND_SEPARATOR : "", i18n_get(STR_MTP_KIND_DLC));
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
 * @brief Writes the letters of the tile of a game: the first letter of its first two words, or its first two letters.
 * @param name Name shown.
 * @param out Buffer of INITIALS_LENGTH bytes.
 */
static void format_initials(const char *name, char *out) {
    int count = 0;
    bool is_word_start = true;
    for (const char *character = name; *character != '\0' && count < INITIALS_LENGTH - 1; character++) {
        unsigned char letter = (unsigned char)*character;
        bool is_letter = isalnum(letter) != 0;
        if (is_letter && is_word_start) out[count++] = (char)toupper(letter);
        is_word_start = !is_letter && letter < 0x80;
    }

    // A single word gives its second letter as well
    if (count == 1 && isalnum((unsigned char)name[1])) out[count++] = (char)toupper((unsigned char)name[1]);
    if (count == 0) out[count++] = '?';
    out[count] = '\0';
}

/**
 * @brief Picks the color of the tile of a game from its name.
 * @param name Name shown.
 * @return The color.
 */
static SDL_Color pick_tile_color(const char *name) {
    unsigned int hash = 0;
    for (const char *character = name; *character != '\0'; character++) hash = hash * 31 + (unsigned char)*character;
    return TILE_COLORS[hash % TILE_COLOR_COUNT];
}

/**
 * @brief Writes an amount followed by a speed, such as "8,1 Go, 31,5 Mo/s", or the amount alone when nothing moves.
 * @param bytes Amount, in bytes.
 * @param speed Speed, in bytes per second.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_amount_speed(uint64_t bytes, double speed, char *out, size_t length) {
    char amount[64];
    format_size(amount, sizeof(amount), bytes);
    if (speed < SPEED_FLOOR) {
        snprintf(out, length, "%s", amount);
        return;
    }

    char rate[32];
    format_size(rate, sizeof(rate), (uint64_t)speed);
    snprintf(out, length, i18n_get(STR_MTP_AMOUNT_SPEED_FORMAT), amount, rate);
}

/**
 * @brief Measures a speed from two readings, smoothed with the previous one. It falls to 0 once nothing moves.
 * @param speed Speed, updated.
 * @param previous Bytes at the previous reading.
 * @param current Bytes now.
 * @param seconds Time between the two readings.
 */
static void update_speed(double *speed, uint64_t previous, uint64_t current, double seconds) {
    double instant = current > previous && seconds > 0.0 ? (double)(current - previous) / seconds : 0.0;
    *speed = *speed < SPEED_FLOOR ? instant : *speed * (1.0 - SPEED_SMOOTHING) + instant * SPEED_SMOOTHING;
    if (instant == 0.0 && *speed < SPEED_FLOOR * 64.0) *speed = 0.0;
}

/**
 * @brief Gets the progress of a transfer running.
 * @param activity Transfer.
 * @param progress Receives the progress, from 0 to 1.
 * @return false when it shows no bar: it ended, or its size is unknown.
 */
static bool get_bar_progress(const MtpActivity *activity, float *progress) {
    if (activity->state != MTP_ACTIVITY_RUNNING || activity->size == 0) return false;

    *progress = activity->done >= activity->size ? 1.0f : (float)activity->done / (float)activity->size;
    return true;
}

/**
 * @brief Writes the state of a transfer: its progress, how it ended, or how long ago.
 * @param activity Transfer.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_state(const MtpActivity *activity, char *out, size_t length) {
    bool is_install = activity->kind == MTP_ACTIVITY_INSTALL;
    float progress = 0.0f;
    if (activity->state == MTP_ACTIVITY_RUNNING) {
        if (get_bar_progress(activity, &progress)) snprintf(out, length, i18n_get(STR_PERCENT_FORMAT), (int)(progress * 100.0f));
        else snprintf(out, length, "%s", i18n_get(STR_FTP_IN_PROGRESS));
        return;
    }

    if (activity->state == MTP_ACTIVITY_FAILED) snprintf(out, length, "%s", i18n_get(is_install ? STR_FTP_INSTALL_FAILED : STR_FTP_CUT));
    else if (is_install) snprintf(out, length, "%s", i18n_get(STR_FTP_INSTALLED));
    else format_ago(activity->end_ticks, out, length);
}

/**
 * @brief Writes the detail of a transfer: the folder and the bytes of a copy; where an installation went, how much
 * came, or why it failed. A transfer running adds its speed.
 * @param activity Transfer.
 * @param speed Speed of the transfer running, in bytes per second.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
static void format_detail(const MtpActivity *activity, double speed, char *out, size_t length) {
    bool is_running = activity->state == MTP_ACTIVITY_RUNNING;
    char amount[96];
    if (is_running && activity->size > 0) format_size_ratio(amount, sizeof(amount), activity->done, activity->size);
    else format_size(amount, sizeof(amount), activity->done);

    if (is_running && speed >= SPEED_FLOOR) {
        char rate[32];
        char ratio[96];
        format_size(rate, sizeof(rate), (uint64_t)speed);
        snprintf(ratio, sizeof(ratio), "%s", amount);
        snprintf(amount, sizeof(amount), i18n_get(STR_MTP_AMOUNT_SPEED_FORMAT), ratio, rate);
    }

    if (activity->kind != MTP_ACTIVITY_INSTALL) {
        bool is_received = activity->kind == MTP_ACTIVITY_RECEIVED;
        StringId format = is_received ? STR_FTP_RECEIVING_FORMAT : STR_FTP_SENDING_FORMAT;
        if (!is_running) format = is_received ? STR_FTP_RECEIVED_FORMAT : STR_FTP_SENT_FORMAT;
        snprintf(out, length, i18n_get(format), activity->folder, amount);
        return;
    }

    if (activity->state == MTP_ACTIVITY_FAILED) {
        snprintf(out, length, "%s", i18n_get(install_get_error_text(activity->error)));
        return;
    }

    if (is_running) {
        snprintf(out, length, "%s", amount);
        return;
    }

    StringId format = activity->storage == INSTALL_STORAGE_NAND ? STR_MTP_INSTALLED_CONSOLE_FORMAT : STR_MTP_INSTALLED_SD_FORMAT;
    snprintf(out, length, i18n_get(format), amount);
}

/**
 * @brief Renders the texts that follow the server: the connection, the bytes copied and the installations.
 * @param page Open page.
 * @param skin Skin providing the fonts.
 */
static void render_status_texts(MtpPage *page, Skin *skin) {
    SDL_Renderer *renderer = skin->renderer;
    const MtpServerStatus *status = &page->status;
    bool is_connected = status->is_connected;

    StringId title = is_connected ? STR_MTP_CONNECTED_TITLE : STR_MTP_WAITING_TITLE;
    StringId hint = is_connected ? STR_MTP_CONNECTED_TEXT : STR_MTP_WAITING_TEXT;
    text_texture_set(&page->title, renderer, skin_get_font(skin, TITLE_FONT_SIZE, true), i18n_get(title), 0);
    text_texture_set(&page->hint, renderer, skin_get_font(skin, HINT_FONT_SIZE, false), i18n_get(hint), STATE_TEXT_WIDTH);

    char amount[96];
    format_amount_speed(status->session.received, page->received_speed, amount, sizeof(amount));
    set_fact(&page->facts[FACT_RECEIVED], skin, i18n_get(STR_TRANSFERS_RECEIVED), amount);
    format_amount_speed(status->session.sent, page->sent_speed, amount, sizeof(amount));
    set_fact(&page->facts[FACT_SENT], skin, i18n_get(STR_TRANSFERS_SENT), amount);

    char text[TEXT_LENGTH];
    for (int index = 0; index < status->session.activity_count; index++) {
        const MtpActivity *activity = &status->session.activities[index];
        MtpPageRow *row = &page->rows[index];
        bool is_running = activity->state == MTP_ACTIVITY_RUNNING;
        bool is_installed = activity->kind == MTP_ACTIVITY_INSTALL && activity->state == MTP_ACTIVITY_DONE;

        format_state(activity, text, sizeof(text));
        text_texture_set(&row->state, renderer, skin_get_font(skin, ROW_STATE_FONT_SIZE, is_running || is_installed), text, 0);

        format_kinds(activity, text, sizeof(text));
        text_texture_destroy(&row->pill);
        if (text[0] != '\0') text_texture_set(&row->pill, renderer, skin_get_font(skin, PILL_FONT_SIZE, true), text, 0);

        // The name leaves room for the pill and the state, on the same line
        char name[MTP_NAME_LENGTH];
        format_shown_name(activity, name, sizeof(name));
        int state_width = (int)row->state.width + (is_installed ? ROW_CHECK_SIZE + ROW_CHECK_GAP : 0);
        int pill_width = row->pill.texture != NULL ? (int)row->pill.width + PILL_PADDING_X * 2 + PILL_GAP : 0;
        int name_width = ROW_TEXT_WIDTH - state_width - ROW_STATE_GAP - pill_width;
        text_texture_set_fitted(&row->name, renderer, skin_get_font(skin, ROW_NAME_FONT_SIZE, true), name, name_width);

        char initials[INITIALS_LENGTH];
        format_initials(name, initials);
        text_texture_set(&row->initials, renderer, skin_get_font(skin, ROW_TILE_FONT_SIZE, true), initials, 0);

        double speed = activity->kind == MTP_ACTIVITY_SENT ? page->sent_speed : page->received_speed;
        format_detail(activity, speed, text, sizeof(text));
        text_texture_set_fitted(&row->detail, renderer, skin_get_font(skin, ROW_DETAIL_FONT_SIZE, false), text, ROW_TEXT_WIDTH);
    }

    page->shown_revision = status->session.revision;
    page->is_shown_connected = is_connected;
    page->render_time = 0.0f;
}

/**
 * @brief Asks before stopping the server while a file is being copied.
 * @param page Open page.
 * @param context Shared resources and settings.
 * @param name Name of the file being copied.
 */
static void open_stop_dialog(MtpPage *page, TabContext *context, const char *name) {
    DialogContent content = {
        .title = STR_MTP_STOP_TITLE,
        .message = STR_MTP_STOP_MESSAGE,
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
static void handle_stop_result(MtpPage *page, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    dialog_close(&page->stop_dialog);
    if (result == DIALOG_RESULT_CONFIRMED) mtp_page_close(page);
}

bool mtp_page_open(MtpPage *page, TabContext *context) {
    *page = (MtpPage){ 0 };
    const Settings *settings = context->settings;
    MtpConfig config = { .is_install_enabled = settings->is_mtp_install_enabled, .is_album_shown = settings->is_mtp_album_shown };
    config.install_storage = settings->mtp_install_target == SETTINGS_INSTALL_CONSOLE ? INSTALL_STORAGE_NAND : INSTALL_STORAGE_SD_CARD;
    snprintf(config.sd_root, sizeof(config.sd_root), "%s", platform_get_sd_root());

    page->server = mtp_server_start(&config);
    if (page->server == NULL) return false;

    // A copy must not stop because the console fell asleep
    platform_set_keep_awake(true);
    page->is_open = true;
    page->is_install_enabled = config.is_install_enabled;
    page->is_album_shown = config.is_album_shown;
    mtp_server_get_status(page->server, &page->status);
    mtp_page_refresh_texts(page, context);
    return true;
}

void mtp_page_close(MtpPage *page) {
    if (!page->is_open) return;

    mtp_server_stop(page->server);
    page->server = NULL;
    platform_set_keep_awake(false);
    page->is_open = false;

    dialog_close(&page->stop_dialog);
    TextTexture *texts[] = {
        &page->breadcrumb_root, &page->breadcrumb_page, &page->title, &page->hint, &page->activity_title,
        &page->empty_title, &page->empty_text, &page->info,
    };
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++) text_texture_destroy(texts[index]);

    for (int index = 0; index < MTP_PAGE_FACT_COUNT; index++) {
        text_texture_destroy(&page->facts[index].label);
        text_texture_destroy(&page->facts[index].value);
    }

    for (int index = 0; index < MTP_MAX_ACTIVITIES; index++) {
        text_texture_destroy(&page->rows[index].initials);
        text_texture_destroy(&page->rows[index].name);
        text_texture_destroy(&page->rows[index].pill);
        text_texture_destroy(&page->rows[index].state);
        text_texture_destroy(&page->rows[index].detail);
    }
}

void mtp_page_refresh_texts(MtpPage *page, TabContext *context) {
    if (!page->is_open) return;

    Skin *skin = context->skin;
    SDL_Renderer *renderer = skin->renderer;
    text_texture_set(&page->breadcrumb_root, renderer, skin_get_font(skin, BREADCRUMB_FONT_SIZE, false), i18n_get(STR_TAB_TRANSFERS), 0);
    text_texture_set(&page->breadcrumb_page, renderer, skin_get_font(skin, BREADCRUMB_FONT_SIZE, true), i18n_get(STR_TRANSFERS_MTP_TITLE), 0);
    text_texture_set(&page->activity_title, renderer, skin_get_font(skin, LIST_TITLE_FONT_SIZE, true), i18n_get(STR_FTP_ACTIVITY), 0);
    text_texture_set(&page->empty_title, renderer, skin_get_font(skin, EMPTY_TITLE_FONT_SIZE, true), i18n_get(STR_MTP_EMPTY_TITLE), 0);

    char text[TEXT_LENGTH];
    if (page->is_install_enabled) snprintf(text, sizeof(text), i18n_get(STR_MTP_EMPTY_FORMAT), i18n_get(STR_FTP_INSTALL_FOLDER));
    else snprintf(text, sizeof(text), "%s", i18n_get(STR_FTP_ACTIVITY_EMPTY));
    text_texture_set_centered(&page->empty_text, renderer, skin_get_font(skin, EMPTY_FONT_SIZE, false), text, EMPTY_TEXT_WIDTH);

    int info_width = LAYOUT_CONTENT_WIDTH - INFO_ICON_SIZE - INFO_ICON_GAP;
    text_texture_set(&page->info, renderer, skin_get_font(skin, INFO_FONT_SIZE, false), i18n_get(STR_MTP_AWAKE_INFO), info_width);

    // The drives the PC sees, as the card of the tab lists them
    int length = snprintf(text, sizeof(text), "%s", i18n_get(STR_MTP_TARGET_SD));
    if (page->is_install_enabled) length += snprintf(text + length, sizeof(text) - (size_t)length, ", %s", i18n_get(STR_MTP_INSTALL_DRIVE_SHORT));
    if (page->is_album_shown) snprintf(text + length, sizeof(text) - (size_t)length, ", %s", i18n_get(STR_MTP_ALBUM_DRIVE));
    set_fact(&page->facts[FACT_DRIVES], skin, i18n_get(STR_TRANSFERS_MTP_DRIVES), text);

    render_status_texts(page, skin);
    dialog_refresh_texts(&page->stop_dialog, skin);
}

void mtp_page_update(MtpPage *page, TabContext *context, float delta_time) {
    if (!page->is_open) return;

    page->poll_time += delta_time;
    page->render_time += delta_time;
    if (page->poll_time < POLL_INTERVAL) return;

    double seconds = page->poll_time;
    page->poll_time = 0.0f;
    mtp_server_get_status(page->server, &page->status);
    update_speed(&page->received_speed, page->last_received, page->status.session.received, seconds);
    update_speed(&page->sent_speed, page->last_sent, page->status.session.sent, seconds);
    page->last_received = page->status.session.received;
    page->last_sent = page->status.session.sent;

    bool is_changed = page->status.session.revision != page->shown_revision || page->status.is_connected != page->is_shown_connected;
    if (is_changed || page->render_time >= RENDER_INTERVAL) render_status_texts(page, context->skin);
}

void mtp_page_handle_actions(MtpPage *page, TabContext *context, uint32_t actions) {
    if (page->stop_dialog.is_open) {
        handle_stop_result(page, dialog_handle_actions(&page->stop_dialog, actions));
        return;
    }

    if (!(actions & (1u << ACTION_BACK))) return;

    // Stopping cuts the copy in progress, so it is confirmed first
    MtpServerStatus status;
    mtp_server_get_status(page->server, &status);
    if (status.session.is_transferring) {
        sound_play(SOUND_EFFECT_POPUP);
        open_stop_dialog(page, context, status.session.transfer_name);
        return;
    }

    sound_play(SOUND_EFFECT_BACK);
    mtp_page_close(page);
}

void mtp_page_handle_tap(MtpPage *page, TabContext *context, float x, float y) {
    (void)context;
    if (page->stop_dialog.is_open) handle_stop_result(page, dialog_handle_tap(&page->stop_dialog, x, y));
}

bool mtp_page_is_modal(const MtpPage *page) {
    return page->stop_dialog.is_open;
}

FooterLabels mtp_page_get_footer_labels(void) {
    return (FooterLabels){ FOOTER_NO_LABEL, STR_HINT_STOP, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

/**
 * @brief Draws the breadcrumb: Transfers, then MTP.
 * @param page Page.
 * @param skin Skin providing the icons.
 * @param theme Theme providing the colors.
 */
static void draw_breadcrumb(const MtpPage *page, Skin *skin, const Theme *theme) {
    float x = LAYOUT_SCREEN_MARGIN;
    float center_y = PAGE_TOP + page->breadcrumb_root.height / 2.0f;
    draw_text(skin->renderer, &page->breadcrumb_root, x, center_y - page->breadcrumb_root.height / 2.0f, theme->colors.text_secondary);
    x += page->breadcrumb_root.width + BREADCRUMB_GAP;
    draw_icon(skin, ICON_CHEVRON_RIGHT, BREADCRUMB_CHEVRON_SIZE, x, center_y - BREADCRUMB_CHEVRON_SIZE / 2.0f, theme->colors.text_secondary);
    x += BREADCRUMB_CHEVRON_SIZE + BREADCRUMB_GAP;
    draw_text(skin->renderer, &page->breadcrumb_page, x, center_y - page->breadcrumb_page.height / 2.0f, theme->colors.text_primary);
}

/**
 * @brief Draws the state card: the cable, what it means, then its lines at the bottom.
 * @param page Page.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_state_card(const MtpPage *page, Skin *skin, const Theme *theme, SDL_FRect card) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    float x = card.x + CARD_PADDING;
    float y = card.y + CARD_PADDING;

    // Green once the PC is there, the accent while the cable is awaited
    bool is_connected = page->status.is_connected;
    SDL_Color tile = is_connected ? theme->colors.success_soft : theme->colors.accent_soft;
    SDL_Color icon = is_connected ? theme->colors.success : theme->colors.accent;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, ICON_TILE_SIZE, ICON_TILE_SIZE }, THEME_RADIUS_INNER, tile);
    float icon_offset = (ICON_TILE_SIZE - ICON_SIZE) / 2.0f;
    draw_icon(skin, ICON_USB, ICON_SIZE, x + icon_offset, y + icon_offset, icon);
    y += ICON_TILE_SIZE + CARD_GAP;

    float title_center = y + page->title.height / 2.0f;
    SDL_FRect dot = { x, title_center - TITLE_DOT_SIZE / 2.0f, TITLE_DOT_SIZE, TITLE_DOT_SIZE };
    draw_rounded_rect(skin, dot, TITLE_DOT_SIZE / 2, is_connected ? theme->colors.success : theme->colors.text_secondary);
    draw_text(skin->renderer, &page->title, x + TITLE_DOT_SIZE + TITLE_DOT_GAP, y, theme->colors.text_primary);
    y += page->title.height + TITLE_GAP;
    draw_text(skin->renderer, &page->hint, x, y, theme->colors.text_secondary);

    // The lines end at the bottom padding, each with a separator above
    float right = card.x + card.w - CARD_PADDING;
    float line_height = page->facts[0].label.height + FACT_PADDING * 2;
    float line_y = card.y + card.h - CARD_PADDING - line_height * MTP_PAGE_FACT_COUNT;
    for (int index = 0; index < MTP_PAGE_FACT_COUNT; index++) {
        const MtpPageFact *fact = &page->facts[index];
        draw_rect(skin->renderer, (SDL_FRect){ x, line_y, right - x, 1 }, theme->colors.line);
        draw_text(skin->renderer, &fact->label, x, line_y + FACT_PADDING, theme->colors.text_secondary);
        draw_text(skin->renderer, &fact->value, right - fact->value.width, line_y + FACT_PADDING, theme->colors.text_primary);
        line_y += line_height;
    }
}

/**
 * @brief Draws what stands for a transfer at the start of its row: the tile of the game for an installation, an arrow
 * for a copy.
 * @param page Page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param index Index of the transfer.
 * @param tile Rectangle of the tile.
 */
static void draw_row_tile(const MtpPage *page, Skin *skin, const Theme *theme, int index, SDL_FRect tile) {
    const MtpActivity *activity = &page->status.session.activities[index];
    const MtpPageRow *row = &page->rows[index];
    float center_y = tile.y + tile.h / 2.0f;

    if (activity->kind == MTP_ACTIVITY_INSTALL) {
        char name[MTP_NAME_LENGTH];
        format_shown_name(activity, name, sizeof(name));
        draw_rounded_rect(skin, tile, ROW_TILE_RADIUS, pick_tile_color(name));
        float initials_x = tile.x + (tile.w - row->initials.width) / 2.0f;
        draw_text(skin->renderer, &row->initials, initials_x, center_y - row->initials.height / 2.0f, TILE_TEXT_COLOR);
        return;
    }

    bool is_running = activity->state == MTP_ACTIVITY_RUNNING;
    draw_rounded_rect(skin, tile, ROW_TILE_RADIUS, is_running ? theme->colors.accent_soft : theme->colors.surface_raised);
    IconId arrow = activity->kind == MTP_ACTIVITY_RECEIVED ? ICON_ARROW_DOWN : ICON_ARROW_UP;
    float offset = (tile.w - ROW_ICON_SIZE) / 2.0f;
    draw_icon(skin, arrow, ROW_ICON_SIZE, tile.x + offset, tile.y + offset, is_running ? theme->colors.accent : theme->colors.text_secondary);
}

/**
 * @brief Draws one transfer: its tile, its name with what an installation held, its state, the bar while it runs,
 * and its detail.
 * @param page Page.
 * @param skin Skin providing the shapes and icons.
 * @param theme Theme providing the colors.
 * @param index Index of the transfer.
 * @param rect Row of the transfer.
 */
static void draw_row(const MtpPage *page, Skin *skin, const Theme *theme, int index, SDL_FRect rect) {
    const MtpActivity *activity = &page->status.session.activities[index];
    const MtpPageRow *row = &page->rows[index];
    bool is_running = activity->state == MTP_ACTIVITY_RUNNING;
    bool is_installed = activity->kind == MTP_ACTIVITY_INSTALL && activity->state == MTP_ACTIVITY_DONE;
    float progress = 0.0f;
    bool has_bar = get_bar_progress(activity, &progress);

    // The transfer in progress stands out from the ones that ended
    if (is_running) draw_rounded_rect(skin, rect, THEME_RADIUS_INNER, theme->colors.surface_raised);

    float center_y = rect.y + rect.h / 2.0f;
    float tile_x = rect.x + ROW_PADDING_X;
    draw_row_tile(page, skin, theme, index, (SDL_FRect){ tile_x, center_y - ROW_TILE_SIZE / 2.0f, ROW_TILE_SIZE, ROW_TILE_SIZE });

    float x = tile_x + ROW_TILE_SIZE + ROW_TILE_GAP;
    float right = rect.x + rect.w - ROW_PADDING_X;
    float block_height = row->name.height + ROW_LINE_GAP + row->detail.height;
    if (has_bar) block_height += ROW_BAR_HEIGHT + ROW_LINE_GAP;

    float y = center_y - block_height / 2.0f;
    draw_text(skin->renderer, &row->name, x, y, theme->colors.text_primary);

    if (row->pill.texture != NULL) {
        float pill_x = x + row->name.width + PILL_GAP;
        float pill_y = y + (row->name.height - PILL_HEIGHT) / 2.0f;
        SDL_FRect pill = { pill_x, pill_y, row->pill.width + PILL_PADDING_X * 2, PILL_HEIGHT };
        draw_rounded_rect(skin, pill, PILL_HEIGHT / 2, theme->colors.accent_soft);
        draw_text(skin->renderer, &row->pill, pill_x + PILL_PADDING_X, pill_y + (PILL_HEIGHT - row->pill.height) / 2.0f, theme->colors.accent);
    }

    SDL_Color state_color = is_running ? theme->colors.text_primary : theme->colors.text_secondary;
    if (is_installed) state_color = theme->colors.success;
    if (activity->state == MTP_ACTIVITY_FAILED) state_color = theme->colors.warning;
    float state_x = right - row->state.width;
    float state_y = y + (row->name.height - row->state.height) / 2.0f;
    draw_text(skin->renderer, &row->state, state_x, state_y, state_color);
    if (is_installed) {
        float check_y = state_y + (row->state.height - ROW_CHECK_SIZE) / 2.0f;
        draw_icon(skin, ICON_CHECK, ROW_CHECK_SIZE, state_x - ROW_CHECK_GAP - ROW_CHECK_SIZE, check_y, state_color);
    }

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
 * @brief Draws the activity, the newest first, or what it will show when there is none.
 * @param page Page.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 */
static void draw_list_card(const MtpPage *page, Skin *skin, const Theme *theme, SDL_FRect card) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    float x = card.x + CARD_PADDING;
    float right = card.x + card.w - CARD_PADDING;
    float y = card.y + CARD_PADDING;

    draw_text(skin->renderer, &page->activity_title, x, y, theme->colors.text_primary);
    y += page->activity_title.height + LIST_HEADER_GAP;

    if (page->status.session.activity_count == 0) {
        float block_height = EMPTY_ICON_SIZE + EMPTY_GAP + page->empty_title.height + EMPTY_GAP + page->empty_text.height;
        float empty_y = y + (card.y + card.h - CARD_PADDING - y - block_height) / 2.0f;
        draw_icon(skin, ICON_INSTALL, EMPTY_ICON_SIZE, card.x + (card.w - EMPTY_ICON_SIZE) / 2.0f, empty_y, theme->colors.text_secondary);
        empty_y += EMPTY_ICON_SIZE + EMPTY_GAP;
        draw_text(skin->renderer, &page->empty_title, card.x + (card.w - page->empty_title.width) / 2.0f, empty_y, theme->colors.text_primary);
        empty_y += page->empty_title.height + EMPTY_GAP;
        draw_text(skin->renderer, &page->empty_text, card.x + (card.w - page->empty_text.width) / 2.0f, empty_y, theme->colors.text_secondary);
        return;
    }

    float bottom = card.y + card.h - CARD_PADDING;
    for (int index = 0; index < page->status.session.activity_count; index++) {
        float progress = 0.0f;
        bool has_bar = get_bar_progress(&page->status.session.activities[index], &progress);
        float height = has_bar ? ROW_WITH_BAR_HEIGHT : ROW_HEIGHT;
        if (y + height > bottom) break;

        draw_row(page, skin, theme, index, (SDL_FRect){ x, y, right - x, height });
        y += height + ROW_GAP;
    }
}

void mtp_page_draw(const MtpPage *page, TabContext *context) {
    if (!page->is_open) return;

    Skin *skin = context->skin;
    const Theme *theme = context->theme;
    draw_breadcrumb(page, skin, theme);

    float info_y = SCREEN_HEIGHT - FOOTER_HEIGHT - PAGE_BOTTOM_GAP - page->info.height;
    float section_height = info_y - SECTION_GAP - SECTION_TOP;
    draw_state_card(page, skin, theme, (SDL_FRect){ LAYOUT_SCREEN_MARGIN, SECTION_TOP, STATE_CARD_WIDTH, section_height });
    draw_list_card(page, skin, theme, (SDL_FRect){ LIST_CARD_X, SECTION_TOP, LIST_CARD_WIDTH, section_height });

    float info_icon_y = info_y + (page->info.height - INFO_ICON_SIZE) / 2.0f;
    draw_icon(skin, ICON_INFO, INFO_ICON_SIZE, LAYOUT_SCREEN_MARGIN, info_icon_y, theme->colors.text_secondary);
    draw_text(skin->renderer, &page->info, LAYOUT_SCREEN_MARGIN + INFO_ICON_SIZE + INFO_ICON_GAP, info_y, theme->colors.text_secondary);
}

void mtp_page_draw_dialog(const MtpPage *page, TabContext *context) {
    dialog_draw(&page->stop_dialog, context->skin, context->theme);
}
