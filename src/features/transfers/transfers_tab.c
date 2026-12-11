#include "features/transfers/transfers_tab.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform/platform.h"
#include "shared/i18n/i18n.h"
#include "shared/logger.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/sound.h"

#define SECTION_HEIGHT 448
#define COLUMN_COUNT 3
#define CARD_WIDTH ((LAYOUT_CONTENT_WIDTH - LAYOUT_PANEL_GAP * (COLUMN_COUNT - 1)) / COLUMN_COUNT)
#define CARD_PADDING 24
#define CARD_GAP 16
#define TEXT_WIDTH (CARD_WIDTH - CARD_PADDING * 2)
#define FOCUS_GAP 4

#define ICON_TILE_SIZE 52
#define ICON_SIZE 28
#define TITLE_FONT_SIZE 24
#define SUBTITLE_FONT_SIZE 15
#define SUBTITLE_GAP 4
#define DESCRIPTION_FONT_SIZE 16

// Pill telling that Aethra closes, shaped like the mode badge of the header
#define PILL_HEIGHT 28
#define PILL_PADDING 12
#define PILL_ICON_SIZE 16
#define PILL_ICON_GAP 8
#define PILL_FONT_SIZE 14

#define MISSING_PADDING_X 14
#define MISSING_PADDING_Y 12
#define MISSING_FONT_SIZE 15
#define MISSING_ICON_SIZE 18
#define MISSING_ICON_GAP 8
#define MISSING_LINE_GAP 6

#define LINE_FONT_SIZE 15
#define LINE_PADDING 8

#define DIALOG_WIDTH 520
#define ALERT_WIDTH 480
#define OPTIONS_DIALOG_WIDTH 560
#define UNKNOWN_TEXT "—"
#define SD_CARD_NAME "microSD"
/** Packages the install drive of MTP takes. */
#define INSTALLED_FORMATS "NSP, XCI, XCZ, NSZ"
#define TEXT_LENGTH 128

/** How often the network is read again while the tab is shown, in seconds: the console may join another one. */
#define NETWORK_REFRESH_INTERVAL 3.0f

/** Shown in place of the password, which stays hidden. */
#define PASSWORD_MASK "••••••••"
#define MAX_PORT 65535

/**
 * @brief Lines of the UMS card.
 */
typedef enum {
    UMS_LINE_DRIVE,
    UMS_LINE_HEKATE
} UmsLine;

/**
 * @brief Lines of the MTP card.
 */
typedef enum {
    MTP_LINE_DRIVES,
    MTP_LINE_FORMATS
} MtpLine;

/**
 * @brief Choices of the MTP options, in their order in the dialog.
 */
typedef enum {
    MTP_OPTION_INSTALL,
    MTP_OPTION_TARGET,
    MTP_OPTION_COUNT
} MtpOption;

/**
 * @brief Lines of the FTP card.
 */
typedef enum {
    FTP_LINE_ADDRESS,
    FTP_LINE_USER
} FtpLine;

/**
 * @brief Choices of the dialog telling that the console has no network.
 */
typedef enum {
    NETWORK_CHOICE_RETRY,
    NETWORK_CHOICE_SETTINGS,
    NETWORK_CHOICE_COUNT
} NetworkChoice;

/**
 * @brief Choices of the FTP options, in their order in the dialog.
 */
typedef enum {
    FTP_OPTION_PORT,
    FTP_OPTION_USER,
    FTP_OPTION_PASSWORD,
    FTP_OPTION_READ_ONLY,
    FTP_OPTION_TARGET,
    FTP_OPTION_COUNT
} FtpOption;

/**
 * @brief Gets the rectangle of a card.
 * @param card Card.
 * @return The rectangle.
 */
static SDL_FRect get_card_rect(TransfersCard card) {
    // The cards follow their order, one per column
    float x = LAYOUT_SCREEN_MARGIN + (CARD_WIDTH + LAYOUT_PANEL_GAP) * (int)card;
    return (SDL_FRect){ x, LAYOUT_CONTENT_TOP, CARD_WIDTH, SECTION_HEIGHT };
}

/**
 * @brief Renders a label and its value.
 * @param line Line to render.
 * @param skin Skin providing the fonts.
 * @param label Label.
 * @param value Value, a dash when empty.
 */
static void set_line(TransfersLine *line, Skin *skin, const char *label, const char *value) {
    text_texture_set(&line->label, skin->renderer, skin_get_font(skin, LINE_FONT_SIZE, false), label, 0);
    text_texture_set(&line->value, skin->renderer, skin_get_font(skin, LINE_FONT_SIZE, true), value[0] != '\0' ? value : UNKNOWN_TEXT, 0);
}

/**
 * @brief Tells whether the console is on a network, which FTP needs.
 * @param tab Tab.
 * @return true with an IP address.
 */
static bool is_network_ready(const TransfersTab *tab) {
    return tab->network.ip_address[0] != '\0';
}

/**
 * @brief Renders the texts of the FTP card that follow the network and the settings.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void render_ftp_card_texts(TransfersTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    const Settings *settings = context->settings;
    char text[TEXT_LENGTH];

    if (is_network_ready(tab) && tab->network.network_name[0] != '\0')
        snprintf(text, sizeof(text), i18n_get(STR_TRANSFERS_FTP_NETWORK_FORMAT), tab->network.network_name);
    else snprintf(text, sizeof(text), "%s", i18n_get(STR_TRANSFERS_FTP_OFFLINE));
    text_texture_set_fitted(&tab->ftp_subtitle, skin->renderer, skin_get_font(skin, SUBTITLE_FONT_SIZE, false), text, TEXT_WIDTH);

    text[0] = '\0';
    bool is_standard_port = settings->ftp_port == FTP_STANDARD_PORT;
    if (is_network_ready(tab) && is_standard_port) snprintf(text, sizeof(text), "%s", tab->network.ip_address);
    else if (is_network_ready(tab)) snprintf(text, sizeof(text), "%s:%d", tab->network.ip_address, settings->ftp_port);
    set_line(&tab->ftp_lines[FTP_LINE_ADDRESS], skin, i18n_get(STR_TRANSFERS_ADDRESS), text);

    const char *user = settings->ftp_user[0] != '\0' ? settings->ftp_user : i18n_get(STR_TRANSFERS_ANONYMOUS);
    set_line(&tab->ftp_lines[FTP_LINE_USER], skin, i18n_get(STR_TRANSFERS_USER), user);
}

/**
 * @brief Renders the texts of the MTP card that follow the settings: the drives shown and the formats installed.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void render_mtp_card_texts(TransfersTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    bool is_install_enabled = context->settings->is_mtp_install_enabled;
    StringId description = is_install_enabled ? STR_TRANSFERS_MTP_DESCRIPTION : STR_TRANSFERS_MTP_DESCRIPTION_NO_INSTALL;
    text_texture_set(&tab->mtp_description, skin->renderer, skin_get_font(skin, DESCRIPTION_FONT_SIZE, false), i18n_get(description), TEXT_WIDTH);

    char drives[TEXT_LENGTH];
    int length = snprintf(drives, sizeof(drives), "%s", SD_CARD_NAME);
    if (is_install_enabled) length += snprintf(drives + length, sizeof(drives) - (size_t)length, ", %s", i18n_get(STR_MTP_INSTALL_DRIVE_SHORT));
    snprintf(drives + length, sizeof(drives) - (size_t)length, ", %s", i18n_get(STR_MTP_ALBUM_DRIVE));
    set_line(&tab->mtp_lines[MTP_LINE_DRIVES], skin, i18n_get(STR_TRANSFERS_MTP_DRIVES), drives);
    const char *formats = is_install_enabled ? INSTALLED_FORMATS : i18n_get(STR_MTP_INSTALL_OFF);
    set_line(&tab->mtp_lines[MTP_LINE_FORMATS], skin, i18n_get(STR_TRANSFERS_MTP_FORMATS), formats);
}

/**
 * @brief Reads the network again and renders what depends on it.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void refresh_network(TransfersTab *tab, TabContext *context) {
    platform_read_network(&tab->network);
    tab->network_time = 0.0f;
    render_ftp_card_texts(tab, context);
}

/**
 * @brief Opens a dialog that only informs, closed with A or B.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param title Title.
 * @param message Message.
 */
static void open_message_dialog(TransfersTab *tab, TabContext *context, StringId title, const char *message) {
    DialogContent content = {
        .title = title,
        .message = DIALOG_NO_TEXT,
        .confirm_label = STR_DIALOG_OK,
        .cancel_label = STR_DIALOG_OK,
        .width = DIALOG_WIDTH,
        .is_cancel_hidden = true,
    };
    snprintf(content.custom_message, sizeof(content.custom_message), "%s", message);
    sound_play(SOUND_EFFECT_ERROR);
    dialog_open(&tab->message_dialog, context->skin, &content, 0);
}

/**
 * @brief Opens the alert telling that the console has no network, which offers to look again or to connect.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_network_dialog(TransfersTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_FTP_NO_NETWORK_TITLE,
        .message = STR_FTP_NO_NETWORK_MESSAGE,
        .item_count = NETWORK_CHOICE_COUNT,
        .confirm_label = STR_DIALOG_CONFIRM,
        .cancel_label = STR_HINT_CLOSE,
        .width = ALERT_WIDTH,
        .is_alert = true,
        .alert_icon = ICON_WIFI_OFF,
    };
    content.items[NETWORK_CHOICE_RETRY] = (DialogItem){ .icon = ICON_RESTART, .title = STR_NETWORK_RETRY, .subtitle = DIALOG_NO_TEXT, .is_enabled = true };
    content.items[NETWORK_CHOICE_SETTINGS] = (DialogItem){ .icon = ICON_WIFI, .title = STR_NETWORK_SETTINGS, .subtitle = DIALOG_NO_TEXT, .is_enabled = true };
    sound_play(SOUND_EFFECT_ERROR);
    dialog_open(&tab->network_dialog, context->skin, &content, NETWORK_CHOICE_RETRY);
}

/**
 * @brief Starts the FTP server and opens its page, or tells why it cannot.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void start_ftp(TransfersTab *tab, TabContext *context) {
    refresh_network(tab, context);
    if (!is_network_ready(tab)) {
        open_network_dialog(tab, context);
        return;
    }

    if (!ftp_page_open(&tab->ftp_page, context, &tab->network)) {
        char message[DIALOG_TEXT_LENGTH];
        snprintf(message, sizeof(message), i18n_get(STR_FTP_START_FAILED_FORMAT), context->settings->ftp_port);
        open_message_dialog(tab, context, STR_FTP_START_FAILED_TITLE, message);
        return;
    }

    sound_play(SOUND_EFFECT_CONFIRM);
}

/**
 * @brief Starts the MTP server and opens its page, or tells why it cannot.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void start_mtp(TransfersTab *tab, TabContext *context) {
    if (!mtp_page_open(&tab->mtp_page, context)) {
        open_message_dialog(tab, context, STR_MTP_START_FAILED_TITLE, i18n_get(STR_MTP_START_FAILED_MESSAGE));
        return;
    }

    sound_play(SOUND_EFFECT_CONFIRM);
}

/**
 * @brief Fills the choice of where the games are installed, the same in the FTP and MTP options.
 * @param item Choice to fill.
 * @param settings Settings holding the place.
 * @param is_enabled false when this server installs nothing.
 */
static void set_target_item(DialogItem *item, const Settings *settings, bool is_enabled) {
    *item = (DialogItem){
        .icon = DIALOG_NO_ICON,
        .title = STR_MTP_OPTION_TARGET,
        .subtitle = DIALOG_NO_TEXT,
        .is_enabled = is_enabled,
        .control = DIALOG_CONTROL_CHOICE,
    };
    StringId target = settings->install_target == SETTINGS_INSTALL_CONSOLE ? STR_MTP_TARGET_CONSOLE : STR_MTP_TARGET_SD;
    snprintf(item->value, sizeof(item->value), "%s", i18n_get(target));
}

/**
 * @brief Moves the installations to the other place: there are two only.
 * @param settings Settings to change.
 */
static void switch_install_target(Settings *settings) {
    bool is_console = settings->install_target == SETTINGS_INSTALL_CONSOLE;
    settings->install_target = is_console ? SETTINGS_INSTALL_SD_CARD : SETTINGS_INSTALL_CONSOLE;
    sound_play(SOUND_EFFECT_CONFIRM);
}

/**
 * @brief Opens the options of the MTP server.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param focused_option Choice focused first.
 */
static void open_mtp_options(TransfersTab *tab, TabContext *context, MtpOption focused_option) {
    const Settings *settings = context->settings;
    DialogContent content = {
        .title = STR_MTP_OPTIONS_TITLE,
        .message = DIALOG_NO_TEXT,
        .item_count = MTP_OPTION_COUNT,
        .confirm_label = STR_HINT_EDIT,
        .cancel_label = STR_HINT_CLOSE,
        .width = OPTIONS_DIALOG_WIDTH,
    };

    content.items[MTP_OPTION_INSTALL] = (DialogItem){
        .icon = DIALOG_NO_ICON,
        .title = STR_MTP_OPTION_INSTALL,
        .subtitle = STR_MTP_OPTION_INSTALL_HINT,
        .is_enabled = true,
        .control = DIALOG_CONTROL_SWITCH,
        .is_on = settings->is_mtp_install_enabled,
    };

    // Where the games go only matters while they are installed
    set_target_item(&content.items[MTP_OPTION_TARGET], settings, settings->is_mtp_install_enabled);

    dialog_open(&tab->mtp_options_dialog, context->skin, &content, focused_option);
}

/**
 * @brief Changes the chosen option, then shows the options again with the new values.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did with the options.
 */
static void handle_mtp_options_result(TransfersTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    MtpOption option = (MtpOption)dialog_get_focused(&tab->mtp_options_dialog);
    dialog_close(&tab->mtp_options_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return;

    Settings *settings = context->settings;
    if (option == MTP_OPTION_INSTALL) {
        settings->is_mtp_install_enabled = !settings->is_mtp_install_enabled;
        sound_play(settings->is_mtp_install_enabled ? SOUND_EFFECT_TOGGLE_ON : SOUND_EFFECT_TOGGLE_OFF);
    } else {
        switch_install_target(settings);
    }

    render_mtp_card_texts(tab, context);
    open_mtp_options(tab, context, option);
}

/**
 * @brief Fills one field of the FTP options.
 * @param item Choice to fill.
 * @param title Title.
 * @param subtitle Hint under the title, DIALOG_NO_TEXT for none.
 * @param value Value shown in the field.
 * @param is_placeholder true when the value only tells that the field is empty.
 */
static void set_field_item(DialogItem *item, StringId title, StringId subtitle, const char *value, bool is_placeholder) {
    *item = (DialogItem){
        .icon = DIALOG_NO_ICON,
        .title = title,
        .subtitle = subtitle,
        .is_enabled = true,
        .control = DIALOG_CONTROL_FIELD,
        .is_value_placeholder = is_placeholder,
    };
    snprintf(item->value, sizeof(item->value), "%s", value);
}

/**
 * @brief Opens the options of the FTP server.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param focused_option Choice focused first.
 */
static void open_ftp_options(TransfersTab *tab, TabContext *context, FtpOption focused_option) {
    const Settings *settings = context->settings;
    DialogContent content = {
        .title = STR_FTP_OPTIONS_TITLE,
        .message = DIALOG_NO_TEXT,
        .item_count = FTP_OPTION_COUNT,
        .confirm_label = STR_HINT_EDIT,
        .cancel_label = STR_HINT_CLOSE,
        .width = OPTIONS_DIALOG_WIDTH,
    };

    char port[16];
    snprintf(port, sizeof(port), "%d", settings->ftp_port);
    set_field_item(&content.items[FTP_OPTION_PORT], STR_FTP_OPTION_PORT, DIALOG_NO_TEXT, port, false);

    bool has_user = settings->ftp_user[0] != '\0';
    const char *user = has_user ? settings->ftp_user : i18n_get(STR_TRANSFERS_ANONYMOUS);
    set_field_item(&content.items[FTP_OPTION_USER], STR_TRANSFERS_USER, STR_FTP_OPTION_USER_HINT, user, !has_user);

    // Without a user name the access is anonymous: a password would never be asked
    bool has_password = settings->ftp_password[0] != '\0';
    const char *password = has_password ? PASSWORD_MASK : i18n_get(STR_FTP_OPTION_NO_PASSWORD);
    set_field_item(&content.items[FTP_OPTION_PASSWORD], STR_FTP_OPTION_PASSWORD, STR_FTP_OPTION_PASSWORD_HINT, password, !has_password);
    content.items[FTP_OPTION_PASSWORD].is_enabled = has_user;

    content.items[FTP_OPTION_READ_ONLY] = (DialogItem){
        .icon = DIALOG_NO_ICON,
        .title = STR_FTP_OPTION_READ_ONLY,
        .subtitle = STR_FTP_OPTION_READ_ONLY_HINT,
        .is_enabled = true,
        .control = DIALOG_CONTROL_SWITCH,
        .is_on = settings->is_ftp_read_only,
    };

    // A server in read only refuses the files, so it installs none
    set_target_item(&content.items[FTP_OPTION_TARGET], settings, !settings->is_ftp_read_only);

    dialog_open(&tab->ftp_options_dialog, context->skin, &content, focused_option);
}

/**
 * @brief Removes the spaces around a text typed on the keyboard, which the settings file would lose anyway.
 * @param text Text to trim, in place.
 */
static void trim_text(char *text) {
    size_t start = strspn(text, " ");
    size_t length = strlen(text + start);
    memmove(text, text + start, length + 1);
    while (length > 0 && text[length - 1] == ' ') text[--length] = '\0';
}

/**
 * @brief Asks for a new port on the keyboard. A text that is no port is refused.
 * @param settings Settings to change.
 */
static void edit_ftp_port(Settings *settings) {
    char initial[16];
    char typed[16];
    snprintf(initial, sizeof(initial), "%d", settings->ftp_port);
    if (!platform_show_keyboard(i18n_get(STR_FTP_PORT_GUIDE), initial, typed, sizeof(typed))) return;

    char *end = NULL;
    long port = strtol(typed, &end, 10);
    if (end == typed || *end != '\0' || port < 1 || port > MAX_PORT) {
        sound_play(SOUND_EFFECT_ERROR);
        return;
    }

    settings->ftp_port = (int)port;
}

/**
 * @brief Asks for a text of the FTP settings on the keyboard.
 * @param guide Text shown in the empty field.
 * @param target Setting to change, of SETTINGS_FTP_TEXT_LENGTH bytes.
 */
static void edit_ftp_text(StringId guide, char *target) {
    char typed[SETTINGS_FTP_TEXT_LENGTH];
    if (!platform_show_keyboard(i18n_get(guide), target, typed, sizeof(typed))) return;

    trim_text(typed);
    snprintf(target, SETTINGS_FTP_TEXT_LENGTH, "%s", typed);
}

/**
 * @brief Changes the chosen option, then shows the options again with the new values.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did with the options.
 */
static void handle_ftp_options_result(TransfersTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    FtpOption option = (FtpOption)dialog_get_focused(&tab->ftp_options_dialog);
    dialog_close(&tab->ftp_options_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return;

    Settings *settings = context->settings;
    switch (option) {
    case FTP_OPTION_PORT: edit_ftp_port(settings); break;
    case FTP_OPTION_USER: edit_ftp_text(STR_FTP_USER_GUIDE, settings->ftp_user); break;
    case FTP_OPTION_PASSWORD: edit_ftp_text(STR_FTP_PASSWORD_GUIDE, settings->ftp_password); break;
    case FTP_OPTION_TARGET: switch_install_target(settings); break;
    default:
        settings->is_ftp_read_only = !settings->is_ftp_read_only;
        sound_play(settings->is_ftp_read_only ? SOUND_EFFECT_TOGGLE_ON : SOUND_EFFECT_TOGGLE_OFF);
        break;
    }

    // Without a user name, a password left behind would be asked by nothing
    if (settings->ftp_user[0] == '\0') settings->ftp_password[0] = '\0';

    render_ftp_card_texts(tab, context);
    open_ftp_options(tab, context, option);
}

/**
 * @brief Looks for the network again, or opens the Wi-Fi settings of the console then looks again: FTP starts once
 * the console is connected.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param result What the user did with the alert.
 */
static void handle_network_result(TransfersTab *tab, TabContext *context, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return;

    NetworkChoice choice = (NetworkChoice)dialog_get_focused(&tab->network_dialog);
    dialog_close(&tab->network_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return;

    if (choice == NETWORK_CHOICE_SETTINGS && !platform_open_wifi_settings()) sound_play(SOUND_EFFECT_ERROR);
    start_ftp(tab, context);
}

/**
 * @brief Opens the confirmation of the restart into UMS.
 * @param tab Tab.
 * @param context Shared resources and settings.
 */
static void open_ums_dialog(TransfersTab *tab, TabContext *context) {
    DialogContent content = {
        .title = STR_UMS_CONFIRM_TITLE,
        .message = STR_UMS_CONFIRM_MESSAGE,
        .confirm_label = STR_HINT_RESTART,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };
    snprintf(content.warning, sizeof(content.warning), "%s", i18n_get(STR_UMS_CONFIRM_WARNING));
    dialog_open(&tab->ums_dialog, context->skin, &content, 0);
}

/**
 * @brief Restarts into UMS once confirmed. On success the system closes Aethra, so the application quits.
 * @param tab Tab.
 * @param result What the user did with the confirmation.
 * @return What the application must do next.
 */
static TabRequest handle_ums_result(TransfersTab *tab, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    dialog_close(&tab->ums_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return TAB_REQUEST_NONE;

    LOG_INFO("Transfers: restart to Hekate UMS");
    if (platform_reboot_to_ums()) return TAB_REQUEST_QUIT;

    LOG_ERROR("Transfers: restart to Hekate UMS failed");
    sound_play(SOUND_EFFECT_ERROR);
    return TAB_REQUEST_NONE;
}

/**
 * @brief Quits once confirmed: the servers stop with the tab.
 * @param tab Tab.
 * @param result What the user did with the confirmation.
 * @return What the application must do next.
 */
static TabRequest handle_quit_result(TransfersTab *tab, DialogResult result) {
    if (result == DIALOG_RESULT_NONE) return TAB_REQUEST_NONE;

    dialog_close(&tab->quit_dialog);
    if (result != DIALOG_RESULT_CONFIRMED) return TAB_REQUEST_NONE;

    LOG_INFO("Quit while a server runs, confirmed");
    return TAB_REQUEST_QUIT;
}

/**
 * @brief Runs what a card offers: MTP starts or stops, FTP starts its server, UMS asks to restart.
 * @param tab Tab.
 * @param context Shared resources and settings.
 * @param card Card.
 */
static void activate_card(TransfersTab *tab, TabContext *context, TransfersCard card) {
    if (card == TRANSFERS_CARD_MTP) start_mtp(tab, context);
    else if (card == TRANSFERS_CARD_FTP) start_ftp(tab, context);
    else if (tab->is_hekate_available) open_ums_dialog(tab, context);
}

/**
 * @brief Moves the focus to the next card on one side.
 * @param tab Tab.
 * @param step -1 for the left, 1 for the right.
 */
static void move_focus(TransfersTab *tab, int step) {
    int card = (int)tab->focused_card + step;
    if (card < 0 || card >= TRANSFERS_CARD_COUNT) {
        sound_play(SOUND_EFFECT_GRID_LIMIT);
        return;
    }

    tab->focused_card = (TransfersCard)card;
    sound_play(SOUND_EFFECT_GRID_FOCUS);
}

/**
 * @brief Draws the frame of a card and its icon tile.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 * @param icon Icon of the card.
 * @param is_available false to dim the icon, when the card has nothing to start.
 * @param is_focused true to draw the focus ring.
 */
static void draw_card_frame(Skin *skin, const Theme *theme, SDL_FRect card, IconId icon, bool is_available, bool is_focused) {
    draw_rounded_rect(skin, card, THEME_RADIUS_PANEL, theme->colors.surface);
    if (is_focused) draw_focus_ring(skin, card, THEME_RADIUS_PANEL, FOCUS_GAP, theme->colors.accent);

    float x = card.x + CARD_PADDING;
    float y = card.y + CARD_PADDING;
    SDL_Color tile_color = is_available ? theme->colors.accent_soft : theme->colors.surface_raised;
    SDL_Color icon_color = is_available ? theme->colors.accent : theme->colors.text_secondary;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, ICON_TILE_SIZE, ICON_TILE_SIZE }, THEME_RADIUS_INNER, tile_color);
    float icon_offset = (ICON_TILE_SIZE - ICON_SIZE) / 2.0f;
    draw_icon(skin, icon, ICON_SIZE, x + icon_offset, y + icon_offset, icon_color);
}

/**
 * @brief Draws the title and the subtitle of a card, under its icon tile.
 * @param skin Skin providing the renderer.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 * @param title Rendered title.
 * @param subtitle Rendered subtitle.
 * @return Top of what comes next.
 */
static float draw_card_heading(Skin *skin, const Theme *theme, SDL_FRect card, const TextTexture *title, const TextTexture *subtitle) {
    float x = card.x + CARD_PADDING;
    float y = card.y + CARD_PADDING + ICON_TILE_SIZE + CARD_GAP;
    draw_text(skin->renderer, title, x, y, theme->colors.text_primary);
    y += title->height + SUBTITLE_GAP;
    draw_text(skin->renderer, subtitle, x, y, theme->colors.text_secondary);
    return y + subtitle->height + CARD_GAP;
}

/**
 * @brief Draws the lines of a card, the last one ending at the bottom padding, each with a separator above.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param card Rectangle of the card.
 * @param lines Lines.
 * @param count Number of lines.
 * @param warning_line Line whose value is drawn in the warning color, -1 for none.
 */
static void draw_card_lines(Skin *skin, const Theme *theme, SDL_FRect card, const TransfersLine *lines, int count, int warning_line) {
    float left = card.x + CARD_PADDING;
    float right = card.x + card.w - CARD_PADDING;
    float line_height = lines[0].label.height + LINE_PADDING * 2;
    float y = card.y + card.h - CARD_PADDING - line_height * count;

    for (int index = 0; index < count; index++) {
        const TransfersLine *line = &lines[index];
        SDL_Color value_color = index == warning_line ? theme->colors.warning : theme->colors.text_primary;
        draw_rect(skin->renderer, (SDL_FRect){ left, y, right - left, 1 }, theme->colors.line);
        draw_text(skin->renderer, &line->label, left, y + LINE_PADDING, theme->colors.text_secondary);
        draw_text(skin->renderer, &line->value, right - line->value.width, y + LINE_PADDING, value_color);
        y += line_height;
    }
}

/**
 * @brief Draws the pill telling that Aethra closes.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge.
 * @param y Top edge.
 */
static void draw_closes_pill(const TransfersTab *tab, Skin *skin, const Theme *theme, float x, float y) {
    float width = PILL_PADDING * 2 + PILL_ICON_SIZE + PILL_ICON_GAP + tab->ums_closes.width;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, width, PILL_HEIGHT }, PILL_HEIGHT / 2, theme->colors.surface_raised);

    float icon_x = x + PILL_PADDING;
    draw_icon(skin, ICON_EXIT, PILL_ICON_SIZE, icon_x, y + (PILL_HEIGHT - PILL_ICON_SIZE) / 2.0f, theme->colors.text_secondary);
    float text_x = icon_x + PILL_ICON_SIZE + PILL_ICON_GAP;
    draw_text(skin->renderer, &tab->ums_closes, text_x, y + (PILL_HEIGHT - tab->ums_closes.height) / 2.0f, theme->colors.text_secondary);
}

/**
 * @brief Draws the box telling that Hekate is missing.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 * @param x Left edge.
 * @param y Top edge.
 */
static void draw_missing_box(const TransfersTab *tab, Skin *skin, const Theme *theme, float x, float y) {
    float title_height = tab->missing_title.height > MISSING_ICON_SIZE ? tab->missing_title.height : MISSING_ICON_SIZE;
    float height = MISSING_PADDING_Y * 2 + title_height + MISSING_LINE_GAP + tab->missing_message.height;
    draw_rounded_rect(skin, (SDL_FRect){ x, y, TEXT_WIDTH, height }, THEME_RADIUS_INNER, theme->colors.warning_soft);

    float left = x + MISSING_PADDING_X;
    float title_y = y + MISSING_PADDING_Y;
    draw_icon(skin, ICON_WARNING, MISSING_ICON_SIZE, left, title_y + (title_height - MISSING_ICON_SIZE) / 2.0f, theme->colors.warning);
    float title_x = left + MISSING_ICON_SIZE + MISSING_ICON_GAP;
    draw_text(skin->renderer, &tab->missing_title, title_x, title_y + (title_height - tab->missing_title.height) / 2.0f, theme->colors.warning);
    draw_text(skin->renderer, &tab->missing_message, left, title_y + title_height + MISSING_LINE_GAP, theme->colors.warning);
}

/**
 * @brief Draws the MTP card: its state, description and lines.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_mtp_card(const TransfersTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect card = get_card_rect(TRANSFERS_CARD_MTP);
    bool is_focused = tab->focused_card == TRANSFERS_CARD_MTP;
    draw_card_frame(skin, theme, card, ICON_USB, true, is_focused);

    float y = draw_card_heading(skin, theme, card, &tab->mtp_title, &tab->mtp_subtitle);
    draw_text(skin->renderer, &tab->mtp_description, card.x + CARD_PADDING, y, theme->colors.text_secondary);
    draw_card_lines(skin, theme, card, tab->mtp_lines, TRANSFERS_MTP_LINE_COUNT, -1);
}

/**
 * @brief Draws the FTP card: its network, description and lines.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_ftp_card(const TransfersTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect card = get_card_rect(TRANSFERS_CARD_FTP);
    bool is_focused = tab->focused_card == TRANSFERS_CARD_FTP;
    draw_card_frame(skin, theme, card, ICON_WIFI, is_network_ready(tab), is_focused);

    float y = draw_card_heading(skin, theme, card, &tab->ftp_title, &tab->ftp_subtitle);
    draw_text(skin->renderer, &tab->ftp_description, card.x + CARD_PADDING, y, theme->colors.text_secondary);
    draw_card_lines(skin, theme, card, tab->ftp_lines, TRANSFERS_FTP_LINE_COUNT, -1);
}

/**
 * @brief Draws the UMS card: its icon, title, description or missing Hekate, and lines.
 * @param tab Tab.
 * @param skin Skin providing the shapes.
 * @param theme Theme providing the colors.
 */
static void draw_ums_card(const TransfersTab *tab, Skin *skin, const Theme *theme) {
    SDL_FRect card = get_card_rect(TRANSFERS_CARD_UMS);
    bool is_focused = tab->focused_card == TRANSFERS_CARD_UMS;
    // Without Hekate the card has nothing to start, so its icon is dimmed
    draw_card_frame(skin, theme, card, ICON_TRANSFER_UMS, tab->is_hekate_available, is_focused);

    float x = card.x + CARD_PADDING;
    float y = draw_card_heading(skin, theme, card, &tab->ums_title, &tab->ums_subtitle);
    if (tab->is_hekate_available) {
        draw_text(skin->renderer, &tab->ums_description, x, y, theme->colors.text_secondary);
        draw_closes_pill(tab, skin, theme, x, y + tab->ums_description.height + CARD_GAP);
    } else {
        draw_missing_box(tab, skin, theme, x, y);
    }

    int warning_line = tab->is_hekate_available ? -1 : UMS_LINE_HEKATE;
    draw_card_lines(skin, theme, card, tab->ums_lines, TRANSFERS_UMS_LINE_COUNT, warning_line);
}

/**
 * @brief Tells whether a point is inside a rectangle.
 * @param rect Rectangle.
 * @param x Horizontal position.
 * @param y Vertical position.
 * @return true if the point is inside.
 */
static bool is_inside(SDL_FRect rect, float x, float y) {
    return x >= rect.x && x < rect.x + rect.w && y >= rect.y && y < rect.y + rect.h;
}

void transfers_tab_init(TransfersTab *tab, TabContext *context) {
    *tab = (TransfersTab){ 0 };
    tab->is_hekate_available = platform_is_hekate_available();

    SystemInfo info;
    platform_read_system_info(&info);
    snprintf(tab->hekate_version, sizeof(tab->hekate_version), "%s", info.hekate);
    tab->network = info;

    transfers_tab_refresh_texts(tab, context);
}

void transfers_tab_destroy(TransfersTab *tab) {
    mtp_page_close(&tab->mtp_page);
    ftp_page_close(&tab->ftp_page);
    dialog_close(&tab->network_dialog);
    dialog_close(&tab->quit_dialog);
    dialog_close(&tab->ums_dialog);
    dialog_close(&tab->mtp_options_dialog);
    dialog_close(&tab->ftp_options_dialog);
    dialog_close(&tab->message_dialog);

    TextTexture *texts[] = {
        &tab->mtp_title, &tab->mtp_subtitle, &tab->mtp_description, &tab->ftp_title, &tab->ftp_subtitle,
        &tab->ftp_description, &tab->ums_title, &tab->ums_subtitle,
        &tab->ums_description, &tab->ums_closes, &tab->missing_title, &tab->missing_message,
    };
    for (size_t index = 0; index < sizeof(texts) / sizeof(texts[0]); index++) text_texture_destroy(texts[index]);

    for (int index = 0; index < TRANSFERS_MTP_LINE_COUNT; index++) {
        text_texture_destroy(&tab->mtp_lines[index].label);
        text_texture_destroy(&tab->mtp_lines[index].value);
    }

    for (int index = 0; index < TRANSFERS_FTP_LINE_COUNT; index++) {
        text_texture_destroy(&tab->ftp_lines[index].label);
        text_texture_destroy(&tab->ftp_lines[index].value);
    }

    for (int index = 0; index < TRANSFERS_UMS_LINE_COUNT; index++) {
        text_texture_destroy(&tab->ums_lines[index].label);
        text_texture_destroy(&tab->ums_lines[index].value);
    }
}

void transfers_tab_refresh_texts(TransfersTab *tab, TabContext *context) {
    Skin *skin = context->skin;
    SDL_Renderer *renderer = skin->renderer;
    TTF_Font *title_font = skin_get_font(skin, TITLE_FONT_SIZE, true);
    TTF_Font *subtitle_font = skin_get_font(skin, SUBTITLE_FONT_SIZE, false);
    TTF_Font *description_font = skin_get_font(skin, DESCRIPTION_FONT_SIZE, false);

    text_texture_set(&tab->mtp_title, renderer, title_font, i18n_get(STR_TRANSFERS_MTP_TITLE), 0);
    text_texture_set(&tab->mtp_subtitle, renderer, subtitle_font, i18n_get(STR_TRANSFERS_MTP_VIA), 0);
    render_mtp_card_texts(tab, context);

    text_texture_set(&tab->ftp_title, renderer, title_font, i18n_get(STR_TRANSFERS_FTP_TITLE), 0);
    text_texture_set(&tab->ftp_description, renderer, description_font, i18n_get(STR_TRANSFERS_FTP_DESCRIPTION), TEXT_WIDTH);
    render_ftp_card_texts(tab, context);

    text_texture_set(&tab->ums_title, renderer, title_font, i18n_get(STR_TRANSFERS_UMS_TITLE), 0);
    text_texture_set(&tab->ums_subtitle, renderer, subtitle_font, i18n_get(STR_TRANSFERS_UMS_SUBTITLE), 0);
    text_texture_set(&tab->ums_description, renderer, description_font, i18n_get(STR_TRANSFERS_UMS_DESCRIPTION), TEXT_WIDTH);
    text_texture_set(&tab->ums_closes, renderer, skin_get_font(skin, PILL_FONT_SIZE, true), i18n_get(STR_TRANSFERS_UMS_CLOSES), 0);
    text_texture_set(&tab->missing_title, renderer, skin_get_font(skin, MISSING_FONT_SIZE, true), i18n_get(STR_TRANSFERS_HEKATE_MISSING), 0);
    text_texture_set(
        &tab->missing_message,
        renderer,
        skin_get_font(skin, MISSING_FONT_SIZE, false),
        i18n_get(STR_TRANSFERS_HEKATE_MISSING_MESSAGE),
        TEXT_WIDTH - MISSING_PADDING_X * 2
    );

    set_line(&tab->ums_lines[UMS_LINE_DRIVE], skin, i18n_get(STR_TRANSFERS_DRIVE), SD_CARD_NAME);
    const char *hekate = tab->is_hekate_available ? tab->hekate_version : i18n_get(STR_TRANSFERS_NOT_FOUND);
    set_line(&tab->ums_lines[UMS_LINE_HEKATE], skin, i18n_get(STR_SYSTEM_HEKATE), hekate);

    dialog_refresh_texts(&tab->ums_dialog, skin);
    dialog_refresh_texts(&tab->mtp_options_dialog, skin);
    dialog_refresh_texts(&tab->ftp_options_dialog, skin);
    dialog_refresh_texts(&tab->message_dialog, skin);
    dialog_refresh_texts(&tab->network_dialog, skin);
    dialog_refresh_texts(&tab->quit_dialog, skin);
    mtp_page_refresh_texts(&tab->mtp_page, context);
    ftp_page_refresh_texts(&tab->ftp_page, context);
}

void transfers_tab_update(TransfersTab *tab, TabContext *context, float delta_time, bool is_active) {
    ftp_page_update(&tab->ftp_page, context, delta_time);
    mtp_page_update(&tab->mtp_page, context, delta_time);
    if (!is_active || transfers_tab_has_page(tab)) return;

    tab->network_time += delta_time;
    if (tab->network_time >= NETWORK_REFRESH_INTERVAL) refresh_network(tab, context);
}

bool transfers_tab_has_page(const TransfersTab *tab) {
    return tab->ftp_page.is_open || tab->mtp_page.is_open;
}

TabRequest transfers_tab_handle_actions(TransfersTab *tab, TabContext *context, uint32_t actions) {
    if (tab->quit_dialog.is_open) return handle_quit_result(tab, dialog_handle_actions(&tab->quit_dialog, actions));

    if (tab->mtp_page.is_open) {
        mtp_page_handle_actions(&tab->mtp_page, context, actions);
        return TAB_REQUEST_NONE;
    }

    if (tab->ftp_page.is_open) {
        ftp_page_handle_actions(&tab->ftp_page, context, actions);
        if (!tab->ftp_page.is_open) refresh_network(tab, context);
        return TAB_REQUEST_NONE;
    }

    if (tab->message_dialog.is_open) {
        if (dialog_handle_actions(&tab->message_dialog, actions) != DIALOG_RESULT_NONE) dialog_close(&tab->message_dialog);
        return TAB_REQUEST_NONE;
    }

    if (tab->network_dialog.is_open) {
        handle_network_result(tab, context, dialog_handle_actions(&tab->network_dialog, actions));
        return TAB_REQUEST_NONE;
    }

    if (tab->ftp_options_dialog.is_open) {
        handle_ftp_options_result(tab, context, dialog_handle_actions(&tab->ftp_options_dialog, actions));
        return TAB_REQUEST_NONE;
    }

    if (tab->mtp_options_dialog.is_open) {
        handle_mtp_options_result(tab, context, dialog_handle_actions(&tab->mtp_options_dialog, actions));
        return TAB_REQUEST_NONE;
    }

    if (tab->ums_dialog.is_open) return handle_ums_result(tab, dialog_handle_actions(&tab->ums_dialog, actions));

    if (actions & (1u << ACTION_LEFT)) move_focus(tab, -1);
    if (actions & (1u << ACTION_RIGHT)) move_focus(tab, 1);
    if (actions & (1u << ACTION_CONFIRM)) activate_card(tab, context, tab->focused_card);
    if ((actions & (1u << ACTION_MENU)) && tab->focused_card == TRANSFERS_CARD_FTP) {
        sound_play(SOUND_EFFECT_POPUP);
        open_ftp_options(tab, context, FTP_OPTION_PORT);
    }

    if ((actions & (1u << ACTION_MENU)) && tab->focused_card == TRANSFERS_CARD_MTP) {
        sound_play(SOUND_EFFECT_POPUP);
        open_mtp_options(tab, context, MTP_OPTION_INSTALL);
    }

    return TAB_REQUEST_NONE;
}

TabRequest transfers_tab_handle_tap(TransfersTab *tab, TabContext *context, float x, float y) {
    if (tab->quit_dialog.is_open) return handle_quit_result(tab, dialog_handle_tap(&tab->quit_dialog, x, y));

    if (tab->mtp_page.is_open) {
        mtp_page_handle_tap(&tab->mtp_page, context, x, y);
        return TAB_REQUEST_NONE;
    }

    if (tab->ftp_page.is_open) {
        ftp_page_handle_tap(&tab->ftp_page, context, x, y);
        if (!tab->ftp_page.is_open) refresh_network(tab, context);
        return TAB_REQUEST_NONE;
    }

    if (tab->message_dialog.is_open) {
        if (dialog_handle_tap(&tab->message_dialog, x, y) != DIALOG_RESULT_NONE) dialog_close(&tab->message_dialog);
        return TAB_REQUEST_NONE;
    }

    if (tab->network_dialog.is_open) {
        handle_network_result(tab, context, dialog_handle_tap(&tab->network_dialog, x, y));
        return TAB_REQUEST_NONE;
    }

    if (tab->ftp_options_dialog.is_open) {
        handle_ftp_options_result(tab, context, dialog_handle_tap(&tab->ftp_options_dialog, x, y));
        return TAB_REQUEST_NONE;
    }

    if (tab->mtp_options_dialog.is_open) {
        handle_mtp_options_result(tab, context, dialog_handle_tap(&tab->mtp_options_dialog, x, y));
        return TAB_REQUEST_NONE;
    }

    if (tab->ums_dialog.is_open) return handle_ums_result(tab, dialog_handle_tap(&tab->ums_dialog, x, y));

    for (int card = 0; card < TRANSFERS_CARD_COUNT; card++) {
        if (!is_inside(get_card_rect((TransfersCard)card), x, y)) continue;

        tab->focused_card = (TransfersCard)card;
        activate_card(tab, context, tab->focused_card);
        break;
    }

    return TAB_REQUEST_NONE;
}

bool transfers_tab_is_modal(const TransfersTab *tab) {
    return tab->ums_dialog.is_open
        || tab->quit_dialog.is_open
        || tab->network_dialog.is_open
        || tab->mtp_options_dialog.is_open
        || tab->ftp_options_dialog.is_open
        || tab->message_dialog.is_open
        || mtp_page_is_modal(&tab->mtp_page)
        || ftp_page_is_modal(&tab->ftp_page);
}

FooterLabels transfers_tab_get_footer_labels(const TransfersTab *tab) {
    if (tab->mtp_page.is_open) return mtp_page_get_footer_labels();
    if (tab->ftp_page.is_open) return ftp_page_get_footer_labels();

    // MTP and FTP start a server and have options, UMS only restarts
    if (tab->focused_card != TRANSFERS_CARD_UMS)
        return (FooterLabels){ STR_HINT_START, FOOTER_NO_LABEL, STR_HINT_OPTIONS, FOOTER_NO_LABEL };

    // Without Hekate there is nothing to start, so A is hidden instead of leading to an error
    StringId confirm = tab->is_hekate_available ? STR_HINT_RESTART : FOOTER_NO_LABEL;
    return (FooterLabels){ confirm, FOOTER_NO_LABEL, FOOTER_NO_LABEL, FOOTER_NO_LABEL };
}

void transfers_tab_draw(const TransfersTab *tab, TabContext *context) {
    if (tab->mtp_page.is_open) {
        mtp_page_draw(&tab->mtp_page, context);
        return;
    }

    if (tab->ftp_page.is_open) {
        ftp_page_draw(&tab->ftp_page, context);
        return;
    }

    draw_mtp_card(tab, context->skin, context->theme);
    draw_ftp_card(tab, context->skin, context->theme);
    draw_ums_card(tab, context->skin, context->theme);
}

void transfers_tab_draw_dialog(const TransfersTab *tab, TabContext *context) {
    dialog_draw(&tab->ums_dialog, context->skin, context->theme);
    dialog_draw(&tab->mtp_options_dialog, context->skin, context->theme);
    dialog_draw(&tab->ftp_options_dialog, context->skin, context->theme);
    dialog_draw(&tab->message_dialog, context->skin, context->theme);
    dialog_draw(&tab->network_dialog, context->skin, context->theme);
    mtp_page_draw_dialog(&tab->mtp_page, context);
    ftp_page_draw_dialog(&tab->ftp_page, context);
    dialog_draw(&tab->quit_dialog, context->skin, context->theme);
}

bool transfers_tab_confirm_quit(TransfersTab *tab, TabContext *context) {
    if (tab->quit_dialog.is_open) return true;
    if (!tab->mtp_page.is_open && !tab->ftp_page.is_open) return false;

    // Quitting stops the server: the PC loses the console, and a copy in progress is cut
    bool is_mtp = tab->mtp_page.is_open;
    bool is_transferring = is_mtp ? tab->mtp_page.status.session.is_transferring : ftp_server_is_transferring(tab->ftp_page.server);
    DialogContent content = {
        .title = STR_QUIT_SERVER_TITLE,
        .message = is_mtp ? STR_QUIT_MTP_MESSAGE : STR_QUIT_FTP_MESSAGE,
        .confirm_label = STR_HINT_QUIT,
        .cancel_label = STR_DIALOG_CANCEL,
        .width = DIALOG_WIDTH,
    };
    if (is_transferring) snprintf(content.warning, sizeof(content.warning), "%s", i18n_get(STR_QUIT_SERVER_WARNING));
    dialog_open(&tab->quit_dialog, context->skin, &content, 0);
    return true;
}
