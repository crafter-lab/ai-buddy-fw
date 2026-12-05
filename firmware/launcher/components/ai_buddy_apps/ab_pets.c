/* ai-buddy: agent pets registry + nearest-neighbour renderer (see ab_pets.h). Project code, no artwork. */
#include <string.h>
#include "ab_pets.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#define AB_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#include <stdlib.h>
#define AB_ALLOC(sz) malloc(sz)
#endif

/* Public roster (names only, docs/ROADMAP.md plantilla + the 14-agent list): placeholder art. */
/* v6 Agentes order (docs/ROADMAP.md): xiaozhi, Grok Bot, Claude Code, Orca, Hermes/Pana, T3 Code, Instinct, Cue,
 * OpenBot, ZeroClaw, NullClaw, OpenClaw, Codex, Antigravity, Meta Muse, Tu mascota last. Public roster is names only. */
static const ab_pet_t k_roster[] = {
    {"xiaozhi", "xiaozhi"}, {"grokbot", "Grok Bot"}, {"claude", "Claude Code"}, {"orca", "Orca"}, {"hermes", "Hermes/Pana"},
    {"t3code", "T3 Code"}, {"instinct", "Instinct"}, {"cue", "Cue"}, {"openbot", "OpenBot"}, {"zeroclaw", "ZeroClaw"},
    {"nullclaw", "NullClaw"}, {"openclaw", "OpenClaw"}, {"codex", "Codex"}, {"antigravity", "Antigravity"}, {"metamuse", "Meta Muse"},
    {"mascota", "Tu mascota"},
};
/* Meta Muse was hidden in 0.4.7 until its art was approved (t1184u); approved 4-dic (t1198u), shown again in 0.4.8. Define
 * AB_PETS_HIDE_METAMUSE to hide it. */
#define AB_PETS_MAX 24
static const ab_pet_t *s_src = k_roster;
static int s_src_n = (int)(sizeof(k_roster) / sizeof(k_roster[0]));
static ab_pet_t s_view[AB_PETS_MAX];
static int s_n = -1;

static void build_view(void)
{
    s_n = 0;
    for (int i = 0; i < s_src_n && s_n < AB_PETS_MAX; i++) {
#if defined(AB_PETS_HIDE_METAMUSE)
        if (s_src[i].id && !strcmp(s_src[i].id, "metamuse")) { continue; }
#endif
        s_view[s_n++] = s_src[i];
    }
}

void ab_pets_register(const ab_pet_t *pets, int n) { if (pets && n > 0) { s_src = pets; s_src_n = n; s_n = -1; } }
int ab_pets_count(void) { if (s_n < 0) { build_view(); } return s_n; }
const ab_pet_t *ab_pet(int idx) { if (s_n < 0) { build_view(); } return (idx >= 0 && idx < s_n) ? &s_view[idx] : NULL; }

/* Frozen 0.5.2 roster order for NVS face_style = 3 + i. Display order (k_roster) may change; ids must not. */
static const char *const k_nvs_id[] = {
    "xiaozhi", "claude", "grokbot", "hermes", "cue",
    "instinct", "openbot", "orca", "t3code", "zeroclaw",
    "nullclaw", "openclaw", "codex", "antigravity", "metamuse",
};
#define AB_NVS_N ((int)(sizeof k_nvs_id / sizeof k_nvs_id[0]))

int ab_pet_find_id(const char *id)
{
    if (!id) { return -1; }
    const int n = ab_pets_count();
    for (int i = 0; i < n; i++) {
        const ab_pet_t *p = ab_pet(i);
        if (p && p->id && !strcmp(p->id, id)) { return i; }
    }
    return -1;
}
int ab_pet_style_code(int display_idx)
{
    const ab_pet_t *p = ab_pet(display_idx);
    if (!p || !p->id) { return 0; }
    if (!strcmp(p->id, "mascota")) { return 2; }
    for (int i = 0; i < AB_NVS_N; i++) {
        if (!strcmp(p->id, k_nvs_id[i])) { return 3 + i; }
    }
    return 0;
}
int ab_pet_from_style(int face_style)
{
    if (face_style < 3) { return -1; }
    const int i = face_style - 3;
    if (i < 0 || i >= AB_NVS_N) { return -1; }
    return ab_pet_find_id(k_nvs_id[i]);
}

const char *ab_pet_row(const ab_pet_t *p, ab_pet_expr_t ex, int row)
{
    if (!p || row < 0 || row >= AB_PET_N || !p->rows[0]) { return NULL; }
    for (int i = 0; i < p->n_patches; i++) {
        if (p->patches[i].expr == ex && p->patches[i].row == row) { return p->patches[i].line; }
    }
    return p->rows[row];
}

const char *ab_pet_hd_row(const ab_pet_t *p, ab_pet_expr_t ex, int row)
{
    if (!p || !p->hd_rows || row < 0 || row >= p->hd_n) { return NULL; }
    for (int i = 0; i < p->hd_n_patches; i++) {
        if (p->hd_patches[i].expr == ex && p->hd_patches[i].row == row) { return p->hd_patches[i].line; }
    }
    return p->hd_rows[row];
}

int ab_pet_mine(void) { return ab_pets_count() - 1; }

static uint32_t key_rgb(const ab_pet_t *p, char k, bool *ok)
{
    const char *f = p->keys ? strchr(p->keys, k) : NULL;
    *ok = f != NULL && k != '.' && k != 0;
    return *ok ? p->rgb[f - p->keys] : 0;
}

bool ab_pet_key_rgb(const ab_pet_t *p, char k, uint32_t *rgb)
{
    bool ok; const uint32_t c = key_rgb(p, k, &ok);
    if (ok && rgb) { *rgb = c; }
    return ok;
}

bool ab_pet_render(int idx, int scale, int max_px, lv_image_dsc_t *dst)
{
    const ab_pet_t *p = ab_pet(idx);
    if (!p || scale < 1) { return false; }
    int side = AB_PET_N * scale;
    if (side > max_px) { side = max_px; scale = max_px / AB_PET_N; side = AB_PET_N * scale; }
    const uint32_t stride = (uint32_t)max_px * 4;
    if (!dst->data) {
        void *buf = AB_ALLOC((size_t)stride * max_px);
        if (!buf) { return false; }
        memset(dst, 0, sizeof(*dst));
        dst->header.magic = LV_IMAGE_HEADER_MAGIC;
        dst->header.cf = LV_COLOR_FORMAT_ARGB8888;
        dst->data = (const uint8_t *)buf;
    }
    uint8_t *px = (uint8_t *)dst->data;
    memset(px, 0, (size_t)stride * max_px);
    dst->header.w = side; dst->header.h = side; dst->header.stride = stride;
    dst->data_size = stride * side;
    if (!p->rows[0]) {   /* placeholder: neutral grey disc + darker core (fixed colours, never the accent) */
        const int c = side / 2, r = side * 5 / 12, r2 = side / 5;
        for (int y = 0; y < side; y++) for (int x = 0; x < side; x++) {
            const int dx = x - c, dy = y - c, d2 = dx * dx + dy * dy;
            if (d2 > r * r) { continue; }
            const uint32_t col = d2 <= r2 * r2 ? 0x2A2F38 : 0x6B7280;
            uint8_t *q = px + y * stride + x * 4;
            q[0] = col & 0xFF; q[1] = (col >> 8) & 0xFF; q[2] = (col >> 16) & 0xFF; q[3] = 0xFF;
        }
        return true;
    }
    for (int gy = 0; gy < AB_PET_N; gy++) {
        const char *row = p->rows[gy];
        for (int gx = 0; gx < AB_PET_N && row && row[gx]; gx++) {
            bool ok; const uint32_t col = key_rgb(p, row[gx], &ok);
            if (!ok) { continue; }
            for (int sy = 0; sy < scale; sy++) {
                uint8_t *q = px + (gy * scale + sy) * stride + gx * scale * 4;
                for (int sx = 0; sx < scale; sx++, q += 4) { q[0] = col & 0xFF; q[1] = (col >> 8) & 0xFF; q[2] = (col >> 16) & 0xFF; q[3] = 0xFF; }
            }
        }
    }
    return true;
}
