/* host test for components/ai_buddy_apps/ab_strings.def: no empty strings, every glyph exists in the Hanken subset,
 * printf conversions match between languages. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static const char *const T[][3] = {
#define X(id, es, en) { #id, es, en },
#include "../../components/ai_buddy_apps/ab_strings.def"
#undef X
};
static int glyph_ok(uint32_t c)
{
    static const uint32_t ok[] = {0xA1,0xBF,0xC1,0xC9,0xCD,0xD1,0xD3,0xDA,0xDC,0xE1,0xE9,0xED,0xF1,0xF3,0xFA,0xFC,0xB7,0x2026,0xB0};
    if (c == '\n' || (c >= 0x20 && c <= 0x7E)) return 1;
    for (unsigned i = 0; i < sizeof ok / sizeof *ok; i++) if (ok[i] == c) return 1;
    return 0;
}
static int check(const char *id, const char *lang, const char *s)
{
    int bad = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p;) {
        uint32_t c; int n;
        if (*p < 0x80) { c = *p; n = 1; } else if ((*p & 0xE0) == 0xC0) { c = (*p & 0x1F) << 6 | (p[1] & 0x3F); n = 2; }
        else { c = (*p & 0x0F) << 12 | (p[1] & 0x3F) << 6 | (p[2] & 0x3F); n = 3; }
        if (!glyph_ok(c)) { printf("FAIL %s/%s: glyph U+%04X not in the font\n", id, lang, c); bad = 1; }
        p += n;
    }
    return bad;
}
static void convs(const char *s, char *out)
{
    int k = 0;
    for (; *s; s++) if (*s == '%') { s++; if (*s == '%') continue; while (strchr("0123456789.-+ #lh", *s)) s++; out[k++] = *s; }
    out[k] = 0;
}
int main(void)
{
    int fail = 0, n = (int)(sizeof T / sizeof *T);
    for (int i = 0; i < n; i++) {
        if (!T[i][1][0] || !T[i][2][0]) { printf("FAIL %s empty\n", T[i][0]); fail = 1; }
        fail |= check(T[i][0], "es", T[i][1]); fail |= check(T[i][0], "en", T[i][2]);
        char a[16], b[16]; convs(T[i][1], a); convs(T[i][2], b);
        if (strcmp(a, b)) { printf("FAIL %s: formats '%s' vs '%s'\n", T[i][0], a, b); fail = 1; }
    }
    printf("%d strings, %s\n", n, fail ? "FAIL" : "PASS");
    return fail;
}
