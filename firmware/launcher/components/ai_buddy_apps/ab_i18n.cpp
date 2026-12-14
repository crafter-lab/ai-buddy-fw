#include "ab_i18n.hpp"
#include "ab_lockscreen.hpp"
#include "ab_system.hpp"

namespace ai_buddy {
static const char *const kTable[LANG_COUNT][T_COUNT] = {
    {
#define X(id, es, en) es,
#include "ab_strings.def"
#undef X
    },
    {
#define X(id, es, en) en,
#include "ab_strings.def"
#undef X
    },
};
static int s_lang = -1;
int language() { if (s_lang < 0) { int v = sys::ext_int("lang", LANG_ES); s_lang = (v == LANG_EN) ? LANG_EN : LANG_ES; } return s_lang; }
extern "C" int ab_i18n_lang_c(void) { return language(); }   /* Phase C: for C units (ab_world_ui.c) */
extern "C" const char *ab_i18n_str_c(int id) { return tr(id); }   /* Phase C: string table for C units */
extern "C" const char *ab_i18n_patio_needs_c(void) { return tr(T_PATIO_NEEDS); }
const char *tr(int id) { return (id >= 0 && id < T_COUNT) ? kTable[language()][id] : ""; }
bool set_language(int lang) { s_lang = (lang == LANG_EN) ? LANG_EN : LANG_ES; return sys::ext_set_int("lang", s_lang); }
const char *language_code() { return language() == LANG_EN ? "en" : "es"; }
}
