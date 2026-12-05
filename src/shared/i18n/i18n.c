#include "shared/i18n/i18n.h"

#include <stddef.h>

// Tables defined in lang_*.c, indexed by StringId
extern const char *const LANG_EN[STR_COUNT];
extern const char *const LANG_FR[STR_COUNT];

static const char *const *const LANGUAGE_TABLES[LANGUAGE_COUNT] = {
    [LANGUAGE_EN] = LANG_EN,
    [LANGUAGE_FR] = LANG_FR,
};

static Language s_current_language = LANGUAGE_EN;

void i18n_set_language(Language language) {
    if (language < 0 || language >= LANGUAGE_COUNT) return;

    s_current_language = language;
}

Language i18n_get_language(void) {
    return s_current_language;
}

const char *i18n_get(StringId id) {
    if (id < 0 || id >= STR_COUNT) return "";

    const char *translated = LANGUAGE_TABLES[s_current_language][id];
    if (translated != NULL) return translated;

    // English is the reference language, it must always be complete
    const char *fallback = LANG_EN[id];
    return fallback != NULL ? fallback : "";
}

int i18n_count_missing(Language language) {
    if (language < 0 || language >= LANGUAGE_COUNT) return 0;

    int missing_count = 0;
    for (int id = 0; id < STR_COUNT; id++) {
        if (LANGUAGE_TABLES[language][id] == NULL) missing_count++;
    }

    return missing_count;
}
