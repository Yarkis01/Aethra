#ifndef AETHRA_FEATURES_TRANSFERS_INSTALL_TEXTS_H
#define AETHRA_FEATURES_TRANSFERS_INSTALL_TEXTS_H

#include <stddef.h>

#include "features/install/installer.h"
#include "shared/i18n/i18n.h"

/**
 * @brief Gets the text telling why an installation failed.
 * @param error Reason of the failure.
 * @return The text to show.
 */
StringId install_get_error_text(InstallError error);

/**
 * @brief Writes what an installation held, such as "Update 1.1.3" or "Game + Update 1.1.3".
 * @param kinds Bit mask of InstallKind; nothing is written for 0.
 * @param version Version shown of the update, empty when unknown.
 * @param out Buffer.
 * @param length Size of the buffer.
 */
void install_format_kinds(unsigned int kinds, const char *version, char *out, size_t length);

#endif
