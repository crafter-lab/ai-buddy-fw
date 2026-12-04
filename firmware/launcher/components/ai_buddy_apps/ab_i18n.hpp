/* UI language (Ajustes > Idioma): Spanish is the default, English is the other table. The choice lives in nvs_ext ("lang").
 * tr(id) is cheap and always returns a valid string, so screens call it each time they paint. */
#pragma once
namespace ai_buddy {
enum Lang : int { LANG_ES = 0, LANG_EN = 1, LANG_COUNT };
enum StrId : int {
#define X(id, es, en) id,
#include "ab_strings.def"
#undef X
    T_COUNT
};
const char *tr(int id);
int language();                   /* Lang; reads nvs_ext once */
bool set_language(int lang);      /* persists; returns false when it could not be saved (still applied until reboot) */
const char *language_code();      /* "es" / "en", for the voice assistant's Accept-Language later */
}
