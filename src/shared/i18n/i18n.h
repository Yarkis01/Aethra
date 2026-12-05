#ifndef AETHRA_SHARED_I18N_H
#define AETHRA_SHARED_I18N_H

#include "shared/i18n/i18n_keys.h"

/**
 * @brief Languages supported by the application.
 */
typedef enum {
    LANGUAGE_EN,
    LANGUAGE_FR,
    LANGUAGE_COUNT
} Language;

/**
 * @brief Sets the language used by i18n_get().
 * @param language Language to use, ignored if out of range.
 */
void i18n_set_language(Language language);

/**
 * @brief Gets the current language.
 * @return The language used by i18n_get().
 */
Language i18n_get_language(void);

/**
 * @brief Gets a translated string, falling back to English when the translation is missing.
 * @param id Identifier of the string.
 * @return The translated string, never NULL.
 */
const char *i18n_get(StringId id);

/**
 * @brief Counts the strings that have no translation in a language.
 * @param language Language to check.
 * @return The number of missing strings.
 */
int i18n_count_missing(Language language);

#endif
