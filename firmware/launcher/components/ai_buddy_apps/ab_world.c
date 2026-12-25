/* ai-buddy world engine (see ab_world.h). Project code, no artwork. */
#include <string.h>
#include <math.h>
#include "ab_world.h"
#include "ab_pets.h"

static const ab_world_pack_t *s_pack;
void ab_world_register(const ab_world_pack_t *p) { s_pack = p; }
const ab_world_pack_t *ab_world_pack(void) { return s_pack; }

static bool world_id_eq(const char *a, const char *b)
{
    if (!a || !b) { return false; }
    if (!strcmp(a, b)) { return true; }
    if (!strcmp(a, "mascota") && !strcmp(b, "theveller")) { return true; }
    if (!strcmp(a, "theveller") && !strcmp(b, "mascota")) { return true; }
    return false;
}
const ab_world_img_t *ab_world_office(const char *id)
{
    if (!s_pack || !id) { return NULL; }
    for (int i = 0; i < s_pack->n_offices; i++) {
        if (world_id_eq(s_pack->offices[i].id, id)) { return &s_pack->offices[i]; }
    }
    return NULL;
}
const char *ab_world_office_name(const char *id)
{
    if (!s_pack || !id || !s_pack->office_names) { return NULL; }
    for (int i = 0; i < s_pack->n_offices; i++) {
        if (world_id_eq(s_pack->offices[i].id, id)) { return s_pack->office_names[i]; }
    }
    return NULL;
}

bool ab_world_decode(const ab_world_img_t *img, uint16_t *dst)
{
    if (!img || !img->rle || !dst) { return false; }
    const uint32_t total = (uint32_t)img->w * img->h; uint32_t n = 0;
    for (uint32_t i = 0; i + 3 <= img->len; i += 3) {
        const uint32_t c = img->rle[i]; const uint16_t v = (uint16_t)(img->rle[i + 1] | img->rle[i + 2] << 8);
        if (!c || n + c > total) { return false; }
        for (uint32_t k = 0; k < c; k++) { dst[n++] = v; }
    }
    return n == total;
}

int ab_world_pan_for(int wx)
{
    int ox = wx - AB_PATIO_VIEW / 2;
    if (ox < 0) { ox = 0; }
    if (ox > AB_PATIO_W - AB_PATIO_VIEW) { ox = AB_PATIO_W - AB_PATIO_VIEW; }
    return ox;
}

void ab_world_bot_at(int i, uint32_t ms, int *x, int *y, bool *flip)
{
    const ab_world_bot_t *b = s_pack && i >= 0 && i < s_pack->n_bots ? &s_pack->bots[i] : NULL;
    if (!b) { *x = *y = 0; *flip = false; return; }
    /* a slow ellipse of 6x2 world px, period 9..14 s, phase per bot; facing follows the horizontal direction */
    const float period = 9000.0f + (float)((i * 1237) % 5000);
    const float a = 6.2831853f * (float)(ms % (uint32_t)period) / period + (float)i * 0.7f;
    *x = b->x + (int)lroundf(6.0f * sinf(a));
    *y = b->y + (int)lroundf(2.0f * cosf(a));
    const bool moving_left = cosf(a) < 0.0f;
    *flip = b->flip ? !moving_left : moving_left;
    if (ms == 0) { *x = b->x; *y = b->y; *flip = b->flip; }
}

static int to_screen(int w, int ox) { return (w - ox) * 3 - 7; }

int ab_world_hit_bot(int ox, int sx, int sy, uint32_t ms)
{
    if (!s_pack) { return -1; }
    int best = -1, bd = 1 << 30;
    for (int i = 0; i < s_pack->n_bots; i++) {
        int x, y; bool f; ab_world_bot_at(i, ms, &x, &y, &f);
        const int cx = to_screen(x, ox), cy = to_screen(y, 0) - 30;   /* body centre ~10 world px above the feet */
        const int dx = sx - cx, dy = sy - cy, d = dx * dx + dy * dy;
        if (d < 40 * 40 && d < bd) { bd = d; best = i; }
    }
    return best;
}

int ab_world_hit_door(int ox, int sx, int sy)
{
    if (!s_pack) { return -1; }
    if (sy < to_screen(34, 0) || sy > to_screen(56, 0)) { return -1; }
    for (int i = 0; i < s_pack->n_doors; i++) {
        const int x0 = to_screen((int)AB_PATIO_DOOR_X(i), ox);
        if (sx >= x0 - 3 && sx <= x0 + 33) { return i; }
    }
    return -1;
}

static uint16_t rgb565(uint32_t c) { return (uint16_t)(((c >> 19) & 0x1F) << 11 | ((c >> 10) & 0x3F) << 5 | ((c >> 3) & 0x1F)); }
static uint16_t darken(uint16_t v, int keep256)   /* shadow: rgba(0,0,0,.35) -> keep 166/256 */
{
    int r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    return (uint16_t)(((r * keep256) >> 8) << 11 | ((g * keep256) >> 8) << 5 | ((b * keep256) >> 8));
}

void ab_world_blit_pet(uint16_t *w, int idx, int wx, int wy, bool flip)
{
    const ab_pet_t *p = ab_pet(idx);
    if (!p || !w) { return; }
    /* shadow: ellipse rx 6, ry 1.5 centred one px under the feet (sheet: shadowLo) */
    for (int dy = -1; dy <= 1; dy++) {
        const int hw = (int)lroundf(6.0f * sqrtf(fmaxf(0.0f, 1.0f - (dy * dy) / 2.25f)));
        const int y = wy + 1 + dy; if (y < 0 || y >= AB_PATIO_H) { continue; }
        for (int x = wx - hw; x < wx + hw; x++) { if (x >= 0 && x < AB_PATIO_W) { w[y * AB_PATIO_W + x] = darken(w[y * AB_PATIO_W + x], 166); } }
    }
    int y1 = 0;   /* last row with art: the feet line up with wy */
    for (int r = 0; r < AB_PET_N; r++) { const char *row = ab_pet_row(p, AB_PEX_REST, r); if (row) { for (int c = 0; c < AB_PET_N; c++) { if (row[c] != '.') { y1 = r; break; } } } }
    for (int r = 0; r < AB_PET_N; r++) {
        const char *row = ab_pet_row(p, AB_PEX_REST, r); if (!row) { continue; }
        const int y = wy - y1 + r; if (y < 0 || y >= AB_PATIO_H) { continue; }
        for (int c = 0; c < AB_PET_N; c++) {
            uint32_t rgb; if (row[c] == '.' || !ab_pet_key_rgb(p, row[c], &rgb)) { continue; }
            const int x = wx - 12 + (flip ? 23 - c : c); if (x < 0 || x >= AB_PATIO_W) { continue; }
            w[y * AB_PATIO_W + x] = rgb565(rgb);
        }
    }
}

ab_office_tab_t ab_office_tab_next(ab_office_tab_t cur)
{
    int v = (int)cur;
    if (v < 0 || v >= AB_OFF_TAB_COUNT) { return AB_OFF_TAB_HABLAR; }
    return (ab_office_tab_t)((v + 1) % AB_OFF_TAB_COUNT);
}
ab_office_tab_t ab_office_tab_prev(ab_office_tab_t cur)
{
    int v = (int)cur;
    if (v < 0 || v >= AB_OFF_TAB_COUNT) { return AB_OFF_TAB_HABLAR; }
    return (ab_office_tab_t)((v + AB_OFF_TAB_COUNT - 1) % AB_OFF_TAB_COUNT);
}
ab_office_tab_t ab_office_tab_set(int idx)
{
    if (idx < 0 || idx >= AB_OFF_TAB_COUNT) { return AB_OFF_TAB_HABLAR; }
    return (ab_office_tab_t)idx;
}
const char *ab_office_tab_label(ab_office_tab_t tab)
{
    switch (tab) {
    case AB_OFF_TAB_HABLAR:   return "Hablar";
    case AB_OFF_TAB_ENCARGOS: return "Encargos";
    case AB_OFF_TAB_USO:      return "Uso";
    case AB_OFF_TAB_APROBAR:  return "Aprobar";
    default:                  return "Hablar";
    }
}
