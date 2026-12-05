#ifndef AETHRA_APP_TAB_CONTEXT_H
#define AETHRA_APP_TAB_CONTEXT_H

#include "app/settings.h"
#include "ui/skin.h"
#include "ui/theme.h"

/**
 * @brief What a tab can use: the shared resources and the settings.
 * A tab changes the settings in place; the application applies and saves them afterwards.
 */
typedef struct {
    Skin *skin;
    const Theme *theme;
    Settings *settings;
} TabContext;

/**
 * @brief What a tab asks the application to do after handling an input.
 */
typedef enum {
    TAB_REQUEST_NONE,
    /** Close Aethra, for example to start a homebrew or before the console restarts. */
    TAB_REQUEST_QUIT
} TabRequest;

#endif
