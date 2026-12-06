#include "features/transfers/install_texts.h"

#include <stdio.h>

/** Joins the kinds of content a package held. */
#define KIND_SEPARATOR " + "

/** Texts telling why an installation failed, indexed by InstallError. */
static const StringId INSTALL_ERROR_TEXTS[] = {
    [INSTALL_ERROR_NONE] = STR_INSTALL_ERROR_PACKAGE,
    [INSTALL_ERROR_PACKAGE] = STR_INSTALL_ERROR_PACKAGE,
    [INSTALL_ERROR_COMPRESSED] = STR_INSTALL_ERROR_COMPRESSED,
    [INSTALL_ERROR_WRITE] = STR_INSTALL_ERROR_WRITE,
    [INSTALL_ERROR_CORRUPT] = STR_INSTALL_ERROR_CORRUPT,
    [INSTALL_ERROR_META] = STR_INSTALL_ERROR_META,
    [INSTALL_ERROR_TICKET] = STR_INSTALL_ERROR_TICKET,
    [INSTALL_ERROR_RECORD] = STR_INSTALL_ERROR_RECORD,
};

StringId install_get_error_text(InstallError error) {
    return INSTALL_ERROR_TEXTS[error];
}

void install_format_kinds(unsigned int kinds, const char *version, char *out, size_t length) {
    out[0] = '\0';
    size_t used = 0;
    if (kinds & INSTALL_KIND_GAME) used += (size_t)snprintf(out + used, length - used, "%s", i18n_get(STR_MTP_KIND_GAME));

    if ((kinds & INSTALL_KIND_UPDATE) && used < length) {
        const char *separator = used > 0 ? KIND_SEPARATOR : "";
        if (version[0] != '\0') {
            char update[64];
            snprintf(update, sizeof(update), i18n_get(STR_MTP_KIND_UPDATE_FORMAT), version);
            used += (size_t)snprintf(out + used, length - used, "%s%s", separator, update);
        } else {
            used += (size_t)snprintf(out + used, length - used, "%s%s", separator, i18n_get(STR_MTP_KIND_UPDATE));
        }
    }

    if ((kinds & INSTALL_KIND_DLC) && used < length) snprintf(out + used, length - used, "%s%s", used > 0 ? KIND_SEPARATOR : "", i18n_get(STR_MTP_KIND_DLC));
}
