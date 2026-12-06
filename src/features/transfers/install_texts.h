#ifndef AETHRA_FEATURES_TRANSFERS_INSTALL_TEXTS_H
#define AETHRA_FEATURES_TRANSFERS_INSTALL_TEXTS_H

#include "features/install/installer.h"
#include "shared/i18n/i18n.h"

/**
 * @brief Gets the text telling why an installation failed.
 * @param error Reason of the failure.
 * @return The text to show.
 */
StringId install_get_error_text(InstallError error);

#endif
