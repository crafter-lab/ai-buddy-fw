/* ai-buddy faces v4, column B: pet face (see ab_petface.h). Project code. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ab_petface.h"
#include "ab_face_fx.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include "esp_random.h"
#define PF_RAND() esp_random()
#define PF_PS_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define PF_PS_FREE(p) heap_caps_free(p)
#else
#define PF_RAND() ((uint32_t)rand())
#define PF_PS_ALLOC(sz) malloc(sz)
#define PF_PS_FREE(p) free(p)
#endif

#define PF_MAGIC 0x50464143u   /* 'PFAC' */
#define PF_TICK_MS AB_FX_TICK_MS
#define PF_CELL_466 14.4f      /* px per grid cell at 466 (sheet v4: 24-cell grid = 345 px) */

typedef struct {
    uint32_t magic;
    lv_obj_t *root;
    lv_timer_t *tm;
    int d, pet;                /* diameter, pet index */
    float px;                  /* px per 24-grid cell */
    float hpx;                 /* px per cell of the grid actually drawn (hd grid when the pet has one) */
    int gn;                    /* cells per side of that grid (24 or hd_n) */
    ab_fx_aura_t *aura;        /* soft glow around the silhouette (pets with aura), cached in PSRAM */
    uint16_t *comp_buf;        /* 0.4.9: pre-composited RGB565 (aura + sprite) for 1-blit rendering */
    lv_image_dsc_t comp_img;
    int comp_w, comp_h;
    int32_t comp_x0, comp_y0;
    int comp_ex;               /* expression currently baked into comp_buf (-1 = none) */
    lv_area_t drawn;           /* screen area of the last frame (dirty box); x2 < x1 = none */
    lv_area_t next_drawn;      /* precomputed dirty box from invalidate_next (avoids per-strip dry-run) */
    bool has_next_drawn;
    bool fresh;                /* set by invalidate_next: the next refresh repaints the whole union */
    uint32_t last_tick;        /* lv_tick of the previous animation step */
    ab_mood_t base, shown;     /* base mood; mood currently drawn (a one-shot may override) */
    uint32_t accent;
    uint32_t t_ms;             /* animation clock */
    int32_t blink_at, oneshot_until, hop_until;
    int frame;                 /* last drawn animation frame key (skip invalidation when equal) */
    uint32_t mood_ms;          /* time since the last expression change (spring, accent stagger) */
    float ring_phase;          /* turns, advanced by the mic level */
    int level;                 /* 0..100 */
    bool frozen;
} pf_t;

ab_pet_expr_t ab_pet_expr_of(ab_mood_t m)
{
    switch (m) {
    case AB_MOOD_BLINK: return AB_PEX_BLINK;
    case AB_MOOD_HAPPY: case AB_MOOD_JOY: case AB_MOOD_CLOSED_HAPPY: case AB_MOOD_CELEBRATE: return AB_PEX_HAPPY;
    case AB_MOOD_LISTENING: return AB_PEX_LISTEN;
    case AB_MOOD_THINKING: case AB_MOOD_CONFUSED: case AB_MOOD_FOCUSED: return AB_PEX_THINK;
    case AB_MOOD_SPEAKING: return AB_PEX_TALK;
    case AB_MOOD_TIRED: return AB_PEX_SLEEP;
    case AB_MOOD_SURPRISED: return AB_PEX_SURPRISE;
    case AB_MOOD_SAD: return AB_PEX_SAD;
    case AB_MOOD_WINK: return AB_PEX_WINK;
    case AB_MOOD_HEART: return AB_PEX_LOVE;
    case AB_MOOD_ANGRY: return AB_PEX_ANGRY;
    default: return AB_PEX_REST;
    }
}

static pf_t *st_of(lv_obj_t *o)
{
    if (!o || !lv_obj_is_valid(o)) { return NULL; }
    pf_t *s = (pf_t *)lv_obj_get_user_data(o);
    return (s && s->magic == PF_MAGIC && s->root == o) ? s : NULL;
}

/* expression actually drawn now (idle blink in REST, beak flap while talking) */
static ab_pet_expr_t cur_expr(const pf_t *s)
{
    ab_pet_expr_t ex = ab_pet_expr_of(s->shown);
    if (ex == AB_PEX_REST && s->blink_at >= 0 && (int32_t)(s->t_ms - s->blink_at) >= 0 && (int32_t)(s->t_ms - s->blink_at) < 140) {
        return AB_PEX_BLINK;
    }
    if (ex == AB_PEX_TALK && ((s->t_ms / 200) & 1)) { return AB_PEX_REST; }
    return ex;
}

static uint16_t rgb888_to_565(uint32_t rgb)
{
    return (uint16_t)((((rgb >> 16) & 0xF8u) << 8) | (((rgb >> 8) & 0xFCu) << 3) | ((rgb & 0xF8u) >> 3));
}
static bool ensure_comp(pf_t *s, const ab_pet_t *p, ab_pet_expr_t ex)
{
    if (!s->aura || !p || !p->rows[0]) { return false; }
    if (s->comp_buf && s->comp_ex == (int)ex) { return true; }
    int W = 0, H = 0; int32_t x0 = 0, y0 = 0;
    ab_fx_aura_dims(s->aura, &W, &H, &x0, &y0);
    if (W <= 0 || H <= 0) { return false; }
    if (s->comp_buf) { lv_image_cache_drop(&s->comp_img); lv_image_header_cache_drop(&s->comp_img); }
    if (!s->comp_buf || s->comp_w != W || s->comp_h != H) {
        uint16_t *nb = (uint16_t *)PF_PS_ALLOC((size_t)W * H * 2);
        if (!nb) { return false; }
        if (s->comp_buf) { PF_PS_FREE(s->comp_buf); }
        s->comp_buf = nb; s->comp_w = W; s->comp_h = H; s->comp_x0 = x0; s->comp_y0 = y0;
        memset(&s->comp_img, 0, sizeof(s->comp_img));
        s->comp_img.header.magic = LV_IMAGE_HEADER_MAGIC;
        s->comp_img.header.cf = LV_COLOR_FORMAT_RGB565;
        s->comp_img.header.w = W; s->comp_img.header.h = H; s->comp_img.header.stride = (uint32_t)W * 2;
        s->comp_img.data = (const uint8_t *)nb; s->comp_img.data_size = (uint32_t)W * H * 2;
    }
    ab_fx_aura_fill_rgb565(s->aura, s->comp_buf);
    const int n = s->gn; const float hp = s->hpx;
    for (int gy = 0; gy < n; gy++) {
        const char *row = n == AB_PET_N ? ab_pet_row(p, ex, gy) : ab_pet_hd_row(p, ex, gy);
        if (!row) { continue; }
        int ry0 = (int)lroundf(gy * hp) - y0, ry1 = (int)lroundf((gy + 1) * hp) - y0;
        if (ry0 < 0) { ry0 = 0; } if (ry1 > H) { ry1 = H; }
        int gx = 0;
        while (gx < n && row[gx]) {
            const char k = row[gx];
            int e = gx + 1;
            while (e < n && row[e] == k) { e++; }
            uint32_t rgb;
            if (ab_pet_key_rgb(p, k, &rgb)) {
                int rx0 = (int)lroundf(gx * hp) - x0, rx1 = (int)lroundf(e * hp) - x0;
                if (rx0 < 0) { rx0 = 0; } if (rx1 > W) { rx1 = W; }
                const uint16_t c565 = rgb888_to_565(rgb);
                for (int y = ry0; y < ry1; y++) {
                    uint16_t *dst = s->comp_buf + y * W + rx0;
                    for (int x = rx0; x < rx1; x++) { *dst++ = c565; }
                }
            }
            gx = e;
        }
    }
    s->comp_ex = (int)ex;
    return true;
}

static void draw_pet(lv_layer_t *l, pf_t *s, float ox, float oy, ab_pet_expr_t ex)
{
    const ab_pet_t *p = ab_pet(s->pet);
    const float px = s->px;
    if (!p || !p->rows[0]) {   /* public build: neutral placeholder disc */
        ab_fx_dot(l, ox + 12 * px, oy + 12 * px, 10 * px, 0x6B7280, LV_OPA_COVER);
        ab_fx_dot(l, ox + 12 * px, oy + 12 * px, 5 * px, 0x2A2F38, LV_OPA_COVER);
        return;
    }
    if (s->aura && !ab_fx_legacy && ex != AB_PEX_LISTEN) {
        if (!l) { ab_fx_aura_draw(NULL, s->aura, ox, oy); return; }
        if (ensure_comp(s, p, ex)) {
            const int32_t x = (int32_t)lroundf(ox + s->comp_x0), y = (int32_t)lroundf(oy + s->comp_y0);
            lv_draw_image_dsc_t d;
            lv_draw_image_dsc_init(&d);
            d.src = &s->comp_img;
            lv_area_t ar = { x, y, x + s->comp_w - 1, y + s->comp_h - 1 };
            lv_draw_image(l, &d, &ar);
            return;
        }
    }
    const int n = s->gn; const float hp = s->hpx;
    if (s->aura) { ab_fx_aura_draw(l, s->aura, ox, oy); }
    for (int gy = 0; gy < n; gy++) {
        const char *row = n == AB_PET_N ? ab_pet_row(p, ex, gy) : ab_pet_hd_row(p, ex, gy);
        if (!row) { continue; }
        int gx = 0;
        while (gx < n && row[gx]) {
            const char k = row[gx];
            int e = gx + 1;
            while (e < n && row[e] == k) { e++; }
            uint32_t rgb;
            if (ab_pet_key_rgb(p, k, &rgb)) {
                ab_fx_rect(l, ox + gx * hp, oy + gy * hp, ox + e * hp, oy + (gy + 1) * hp, 0, rgb, LV_OPA_COVER);
            }
            gx = e;
        }
    }
}

/* l == NULL: dry run, only grows the ab_fx dirty box */
static void paint(pf_t *s, lv_layer_t *l, const lv_area_t *ap)
{
    const lv_area_t a = *ap;
    const float cx = a.x1 + s->d / 2.0f, cy = a.y1 + s->d / 2.0f, k = s->d / 466.0f;
    const ab_pet_expr_t ex = cur_expr(s);
    /* motion: breathing bob (2 px, 3 s), spring on an expression change (drops 10 px, overshoots 3 px up, settles in ~350 ms),
     * and the hop of JOY_HOP; whole-cell offsets only would jitter, so the sprite moves in float px and rounds at the rects */
    const float mt = s->mood_ms / 1000.0f, t = s->t_ms / 1000.0f;
    float hop = 0;
    if ((int32_t)(s->hop_until - s->t_ms) > 0) { hop = fabsf(sinf(s->t_ms * 0.012f)) * 14 * k; }
    const float bob = 1.0f * (1.0f - cosf(6.2831853f * t / 3.0f)) * k;                       /* 0..2 px at 466 */
    const float spring = 10.0f * k * expf(-9.0f * mt) * cosf(22.0f * mt);                    /* + = down */
    const float ox = cx - 12 * s->px, oy = cy - 12 * s->px - 2.4f * k - hop - bob + spring;
    if (ex == AB_PEX_LISTEN) {
        ab_fx_audio_ring(l, cx, cy, k, s->ring_phase, s->level / 100.0f, s->accent);
        /* little mic on a stand at the pet's right, drawn in grey (sheet v4) */
        ab_fx_rect(l, a.x1 + 370 * k, a.y1 + 182 * k, a.x1 + 376 * k, a.y1 + 292 * k, 0, 0xB8B8B8, LV_OPA_COVER);
        ab_fx_rect(l, a.x1 + 369 * k, a.y1 + 166 * k, a.x1 + 387 * k, a.y1 + 182 * k, (int32_t)(3 * k), 0xE6E2DA, LV_OPA_COVER);
    }
    draw_pet(l, s, ox, oy, ex);
    /* accents stagger in: 90 + 70 ms per item, 200 ms ease-out fade, rising 8 px */
#define PF_U(i) ab_fx_ease_out(((float)s->mood_ms - (90.0f + 70.0f * (i))) / 200.0f)
    if (ex == AB_PEX_THINK) {
        const int ph = (int)(t * 2.5f) % 3;
        const float u0 = PF_U(0), u1 = PF_U(1);
        if (u0 > 0) { ab_fx_dot(l, a.x1 + 353 * k, a.y1 + (82 + 8 * (1 - u0)) * k, 8.5f * k, s->accent, (lv_opa_t)((ph >= 1 ? 255 : 64) * u0)); }
        if (u1 > 0) { ab_fx_dot(l, a.x1 + 380 * k, a.y1 + (57 + 8 * (1 - u1)) * k, 11.0f * k, s->accent, (lv_opa_t)((ph >= 2 ? 255 : 64) * u1)); }
    } else if (ex == AB_PEX_SLEEP || (s->shown == AB_MOOD_TIRED)) {
        const float f = fmodf(t / 3.2f, 1.0f);
        for (int i = 0; i < 2; i++) {
            const float g = fmodf(f + 0.5f * i, 1.0f), fade = sinf(g * 3.14159f);
            ab_fx_z(l, a.x1 + ((i ? 391 : 355) + 6 * g) * k, a.y1 + ((i ? 73 : 112) - 14 * g) * k, (i ? 22 : 13) * k, (i ? 5.0f : 3.5f) * k + 0.5f, s->accent, (lv_opa_t)(255.0f * fade));
        }
    }
#undef PF_U
}

static void on_draw(lv_event_t *e)
{
    lv_obj_t *o = lv_event_get_target_obj(e);
    pf_t *s = st_of(o);
    if (!s) { return; }
    lv_area_t a; lv_obj_get_coords(o, &a);
    if (s->fresh) {
        s->fresh = false;
        if (s->has_next_drawn) { s->drawn = s->next_drawn; }
        else { ab_fx_bbox_begin(); paint(s, NULL, &a); s->fresh = true; ab_fx_drawn_note(&s->drawn, &s->fresh); }
    } else if (s->drawn.x2 < s->drawn.x1) {
        ab_fx_bbox_begin(); paint(s, NULL, &a);
        ab_fx_drawn_note(&s->drawn, &s->fresh);
    }
    paint(s, lv_event_get_layer(e), &a);
    ab_fx_perf_mark();
}

/* invalidate only what changes: the box of the last drawn frame plus the box of the next one (0.4.7 invalidated the whole 466 px face) */
static void invalidate_next(pf_t *s)
{
    s->fresh = true;
    if (ab_fx_legacy) { s->has_next_drawn = false; lv_obj_invalidate(s->root); return; }
    lv_area_t a; lv_obj_get_coords(s->root, &a);
    lv_area_t nb;
    ab_fx_bbox_begin(); paint(s, NULL, &a);
    const bool has = ab_fx_bbox_end(&nb);
    s->has_next_drawn = has;
    if (has) { s->next_drawn = nb; } else { s->next_drawn.x1 = 0; s->next_drawn.x2 = -1; }
    ab_fx_invalidate_diff(s->root, &s->drawn, &nb, has);
}

static int frame_key(const pf_t *s)
{
    const ab_pet_expr_t ex = cur_expr(s);
    const uint32_t q = ab_fx_legacy ? 100u : 30u;
    int f = (int)ex * 1000;
    if (ex == AB_PEX_LISTEN) { f += (int)((s->t_ms / q) % 1000); }
    else if (ex == AB_PEX_THINK) { f += (int)((s->t_ms / 400) % 3); }
    else if (ex == AB_PEX_SLEEP) { f += (int)((s->t_ms / (ab_fx_legacy ? 150u : 60u)) % 1000); }
    if ((int32_t)(s->hop_until - s->t_ms) > 0) { f += 500 + (int)((s->t_ms / 30) % 400); }
    f = f * 31 + (int)((s->t_ms / q) % 100);                                     /* breathing bob: smooth 33 Hz in 0.4.9 */
    if (s->mood_ms < 700) { f = f * 31 + (int)(s->t_ms / 30); }                  /* spring and accent stagger: every tick */
    if (ex == AB_PEX_LISTEN) { f = f * 31 + s->level; }
    return f;
}

static void schedule_blink(pf_t *s) { s->blink_at = (int32_t)(s->t_ms + 3000 + PF_RAND() % 3000); }   /* every 3 to 6 s */

static bool hidden_up(lv_obj_t *o)
{
    for (; o; o = lv_obj_get_parent(o)) { if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return true; } }
    return false;
}

static void tick(lv_timer_t *t)
{
    pf_t *s = (pf_t *)lv_timer_get_user_data(t);
    if (!s || s->magic != PF_MAGIC) { return; }
    if (s->frozen || hidden_up(s->root)) { return; }
    lv_timer_set_period(t, ab_fx_legacy ? 33 : PF_TICK_MS);   /* bench A/B: legacy = the 0.4.7 33 ms timer */
    const uint32_t dt = ab_fx_clock_step(&s->last_tick, PF_TICK_MS);   /* real time: a slow frame never slows the animation down */
    s->t_ms += dt; s->mood_ms += dt;
    s->level = ab_lockface_level();
    if (ab_pet_expr_of(s->shown) == AB_PEX_LISTEN) { s->ring_phase += (dt / 1000.0f) * (0.04f + 0.55f * s->level / 100.0f); }
    if (s->oneshot_until && (int32_t)(s->t_ms - s->oneshot_until) >= 0) { s->oneshot_until = 0; s->shown = s->base; }
    if (ab_pet_expr_of(s->shown) == AB_PEX_REST && (int32_t)(s->t_ms - s->blink_at) >= 140) { schedule_blink(s); }
    /* paint() evaluates continuous t_ms / mood_ms / ring_phase (breathing bob, spring, hop, Z's, ring);
     * always run the tight prev|next diff invalidation when the clock advances instead of skipping on a
     * quantized frame_key bucket (which can leave stale pixels when dt < 30 ms or in legacy mode). */
    s->frame = frame_key(s);
    invalidate_next(s);
}

static ab_fx_aura_t *s_aura;           /* cache: at most one aura alive (~0.75 MB PSRAM at 466 px) */
static const ab_pet_t *s_aura_pet;
static int s_aura_d, s_aura_refs;

static void on_delete(lv_event_t *e)
{
    pf_t *s = st_of(lv_event_get_target_obj(e));
    if (!s) { return; }
    if (s->tm) { lv_timer_delete(s->tm); }
    if (s->comp_buf) { lv_image_cache_drop(&s->comp_img); lv_image_header_cache_drop(&s->comp_img); PF_PS_FREE(s->comp_buf); s->comp_buf = NULL; }
    if (s->aura) { s_aura_refs--; s->aura = NULL; }   /* the cached aura stays (s_aura) */
    s->magic = 0;
    lv_obj_set_user_data(s->root, NULL);
    lv_free(s);
}


/* silhouette of the base art (any non-transparent key) for the aura */
static bool aura_mask(void *ctx, int x, int y)
{
    const pf_t *s = (const pf_t *)ctx;
    const ab_pet_t *p = ab_pet(s->pet);
    const char *row = s->gn == AB_PET_N ? ab_pet_row(p, AB_PEX_REST, y) : ab_pet_hd_row(p, AB_PEX_REST, y);
    return row && row[x] && row[x] != '.';
}

lv_obj_t *ab_petface_create(lv_obj_t *parent, int d, int pet_idx)
{
    pf_t *s = (pf_t *)lv_malloc(sizeof(pf_t));
    if (!s) { return NULL; }
    memset(s, 0, sizeof(*s));
    lv_obj_t *o = lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_size(o, d, d);
    lv_obj_center(o);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    s->magic = PF_MAGIC; s->root = o; s->d = d; s->pet = pet_idx; s->px = d * PF_CELL_466 / 466.0f; if (s->px < 2) { s->px = 2; }
   
    {
        const ab_pet_t *p = ab_pet(pet_idx);
        const bool hd = p && p->hd_rows && p->hd_n > AB_PET_N && d >= 300;   /* the fine grid only pays off on the big Cara */
        s->gn = hd ? p->hd_n : AB_PET_N; s->hpx = s->px * AB_PET_N / s->gn;
        if (hd && p->aura) {   /* big Cara only. One cached aura (pet, size), refcounted: building it costs ~0.1 s, kept for the next time */
            if (s_aura && !s_aura_refs && (s_aura_pet != p || s_aura_d != d)) { ab_fx_aura_free(s_aura); s_aura = NULL; }
            if (!s_aura) { s_aura = ab_fx_aura_new(s->gn, s->gn, s->hpx, d / 466.0f, aura_mask, (void *)s); s_aura_pet = p; s_aura_d = d; }
            if (s_aura && s_aura_pet == p && s_aura_d == d) { s->aura = s_aura; s_aura_refs++; }   /* else (another size in use): no aura, never a free under a live face */
        }
    }
    s->base = s->shown = AB_MOOD_SOFT; s->accent = 0x2EE6A6; s->frame = -1; s->comp_ex = -1; s->drawn.x1 = 0; s->drawn.x2 = -1;
    schedule_blink(s);
    lv_obj_set_user_data(o, s);
    lv_obj_add_event_cb(o, on_draw, LV_EVENT_DRAW_MAIN, NULL);
    lv_obj_add_event_cb(o, on_delete, LV_EVENT_DELETE, NULL);
    s->tm = lv_timer_create(tick, PF_TICK_MS, s);
    return o;
}

void ab_petface_set_mood(lv_obj_t *face, ab_mood_t m)
{
    pf_t *s = st_of(face);
    if (!s) { return; }
    s->base = m;
    if (!s->oneshot_until && s->shown != m) { s->mood_ms = 0; }
    if (!s->oneshot_until) { s->shown = m; }
    schedule_blink(s);
    s->frame = -1; s->fresh = true; s->has_next_drawn = false; lv_obj_invalidate(face);
}

void ab_petface_play(lv_obj_t *face, ab_anim_t a, ab_mood_t base)
{
    pf_t *s = st_of(face);
    if (!s) { return; }
    s->base = base; s->mood_ms = 0;
    switch (a) {
    case AB_ANIM_LAUGH: s->shown = AB_MOOD_HAPPY; s->oneshot_until = s->t_ms + 1600; break;
    case AB_ANIM_JOY_HOP: s->shown = AB_MOOD_HAPPY; s->oneshot_until = s->t_ms + 1600; s->hop_until = s->t_ms + 900; break;
    case AB_ANIM_WINK: s->shown = AB_MOOD_WINK; s->oneshot_until = s->t_ms + 600; break;
    default: s->shown = base; s->oneshot_until = 0; break;
    }
    if (!s->oneshot_until) { s->oneshot_until = 0; }
    s->frame = -1; s->fresh = true; s->has_next_drawn = false; lv_obj_invalidate(face);
}

void ab_petface_set_accent(lv_obj_t *face, uint32_t rgb)
{
    pf_t *s = st_of(face);
    if (!s) { return; }
    s->accent = rgb; s->fresh = true; s->has_next_drawn = false; lv_obj_invalidate(face);
}

void ab_petface_debug_at(lv_obj_t *face, uint32_t t_ms, uint32_t mood_ms, int blink_off_ms)
{
    pf_t *s = st_of(face);
    if (!s) { return; }
    s->frozen = true; s->t_ms = t_ms; s->mood_ms = mood_ms; s->level = ab_lockface_level(); s->blink_at = blink_off_ms >= 0 ? (int32_t)t_ms - blink_off_ms : (int32_t)t_ms - 1000000; s->ring_phase = 0.31f;
    s->frame = -1; s->fresh = true; s->has_next_drawn = false; lv_obj_invalidate(face);
}
