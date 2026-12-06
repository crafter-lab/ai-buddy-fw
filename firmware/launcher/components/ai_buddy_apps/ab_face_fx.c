/* ai-buddy faces v4: procedural drawing helpers (see ab_face_fx.h). Project code. */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ab_face_fx.h"
#include "ab_perf_stats.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include "src/misc/cache/instance/lv_image_header_cache.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#define FX_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#define FX_FREE(p) heap_caps_free(p)
#else
#define FX_ALLOC(sz) malloc(sz)
#define FX_FREE(p) free(p)
#endif

/* ------------------------------------------------------------------ dirty box (dry run with l == NULL) */
static bool s_bb_any;
static float s_bb[4];
static void bb_add(float x0, float y0, float x1, float y1)
{
    if (x1 < x0) { const float t = x0; x0 = x1; x1 = t; }
    if (y1 < y0) { const float t = y0; y0 = y1; y1 = t; }
    if (!s_bb_any) { s_bb[0] = x0; s_bb[1] = y0; s_bb[2] = x1; s_bb[3] = y1; s_bb_any = true; return; }
    if (x0 < s_bb[0]) { s_bb[0] = x0; }
    if (y0 < s_bb[1]) { s_bb[1] = y0; }
    if (x1 > s_bb[2]) { s_bb[2] = x1; }
    if (y1 > s_bb[3]) { s_bb[3] = y1; }
}
void ab_fx_bbox_begin(void) { s_bb_any = false; }
bool ab_fx_bbox_end(lv_area_t *out)
{
    if (!s_bb_any) { return false; }
    out->x1 = (int32_t)floorf(s_bb[0]) - 2; out->y1 = (int32_t)floorf(s_bb[1]) - 2;
    out->x2 = (int32_t)ceilf(s_bb[2]) + 2;  out->y2 = (int32_t)ceilf(s_bb[3]) + 2;
    return true;
}
/* ------------------------------------------------------------------ partial-refresh stale-pixel guard */
/* Animated face renderers (ab_petface and external backends such as watt_face) advance their continuous
 * animation clocks via ab_fx_clock_step() every 30 ms, then may skip ab_fx_invalidate_diff() (or only
 * invalidate an accent sub-box) when a quantized frame hash stays in the same bucket while draw() still
 * evaluates continuous floats (breathing scale, spring, gaze smoothing, blink envelope). On partial-refresh
 * displays that leaves stale pixels outside the invalidated region.
 *
 * We track the active face object and its last drawn screen bbox; if ab_fx_clock_step() ran without a
 * matching ab_fx_invalidate_diff(), LV_EVENT_REFR_START (which fires before LVGL checks dirty areas,
 * including inside lv_refr_now()) invalidates the face's tracked bbox expanded by a small motion margin
 * (not the whole 466x466 screen) and unions it into s_fx_painted so the next diff always clears it. */
#define FX_MOTION_PAD 12
static lv_obj_t *s_fx_obj;
static lv_area_t s_fx_box, s_fx_painted;
static bool s_fx_box_valid, s_fx_painted_valid, s_fx_clock_stepped;
static lv_display_t *s_fx_refr_disp;

static bool fx_hidden_up(lv_obj_t *o)
{
    for (; o; o = lv_obj_get_parent(o)) {
        if (lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) { return true; }
    }
    return false;
}
static void fx_area_union(lv_area_t *dst, bool *dst_valid, const lv_area_t *src)
{
    if (!*dst_valid) { *dst = *src; *dst_valid = true; return; }
    dst->x1 = LV_MIN(dst->x1, src->x1); dst->y1 = LV_MIN(dst->y1, src->y1);
    dst->x2 = LV_MAX(dst->x2, src->x2); dst->y2 = LV_MAX(dst->y2, src->y2);
}
static void fx_obj_deleted(lv_event_t *e)
{
    if (lv_event_get_target_obj(e) == s_fx_obj) {
        s_fx_obj = NULL;
        s_fx_box_valid = false;
        s_fx_painted_valid = false;
        s_fx_clock_stepped = false;
    }
}
static void fx_refr_start(lv_event_t *e)
{
    (void)e;
    if (!s_fx_clock_stepped || !s_fx_obj) { return; }
    s_fx_clock_stepped = false;
    if (!lv_obj_is_valid(s_fx_obj) || fx_hidden_up(s_fx_obj)) { return; }
    if (ab_fx_legacy || !s_fx_box_valid) {
        lv_obj_invalidate(s_fx_obj);
        return;
    }
    lv_area_t coords, area;
    lv_obj_get_coords(s_fx_obj, &coords);
    area.x1 = LV_MAX(s_fx_box.x1 - FX_MOTION_PAD, coords.x1);
    area.y1 = LV_MAX(s_fx_box.y1 - FX_MOTION_PAD, coords.y1);
    area.x2 = LV_MIN(s_fx_box.x2 + FX_MOTION_PAD, coords.x2);
    area.y2 = LV_MIN(s_fx_box.y2 + FX_MOTION_PAD, coords.y2);
    if (area.x1 > area.x2 || area.y1 > area.y2) { return; }
    fx_area_union(&s_fx_painted, &s_fx_painted_valid, &area);
    lv_obj_invalidate_area(s_fx_obj, &area);
}
void ab_fx_track_face(lv_obj_t *obj)
{
    if (!obj) { return; }
    if (s_fx_obj != obj) {
        if (s_fx_obj && lv_obj_is_valid(s_fx_obj)) {
            lv_obj_remove_event_cb(s_fx_obj, fx_obj_deleted);
        }
        s_fx_obj = obj;
        s_fx_box_valid = false;
        s_fx_painted_valid = false;
        s_fx_clock_stepped = false;
        lv_obj_add_event_cb(obj, fx_obj_deleted, LV_EVENT_DELETE, NULL);
    }
    lv_display_t *d = lv_obj_get_display(obj);
    if (!d) { d = lv_display_get_default(); }
    if (d && s_fx_refr_disp != d) {
        lv_display_add_event_cb(d, fx_refr_start, LV_EVENT_REFR_START, NULL);
        s_fx_refr_disp = d;
    }
}

void ab_fx_invalidate_diff(lv_obj_t *obj, const lv_area_t *prev, const lv_area_t *next, bool has_next)
{
    ab_fx_track_face(obj);
    lv_area_t u;
    const bool has_prev = prev->x2 >= prev->x1;
    bool has_u = has_prev || has_next;
    if (has_prev && has_next) {
        u.x1 = LV_MIN(prev->x1, next->x1); u.y1 = LV_MIN(prev->y1, next->y1);
        u.x2 = LV_MAX(prev->x2, next->x2); u.y2 = LV_MAX(prev->y2, next->y2);
    } else if (has_u) {
        u = has_prev ? *prev : *next;
    }
    if (s_fx_painted_valid) {
        fx_area_union(&u, &has_u, &s_fx_painted);
        s_fx_painted_valid = false;
    }
    s_fx_clock_stepped = false;
    if (has_next) { s_fx_box = *next; s_fx_box_valid = true; }
    else { s_fx_box_valid = false; }
    if (!has_u) { return; }
    lv_obj_invalidate_area(obj, &u);   /* LVGL clips it to the object and the screen */
}
void ab_fx_drawn_note(lv_area_t *drawn, bool *fresh)
{
    lv_area_t b;
    const bool has = ab_fx_bbox_end(&b);
    if (*fresh) {
        *fresh = false;
        if (has) { *drawn = b; s_fx_box = b; s_fx_box_valid = true; }
        else { drawn->x1 = 0; drawn->x2 = -1; s_fx_box_valid = false; }
        return;
    }
    if (!has) { return; }
    fx_area_union(&s_fx_box, &s_fx_box_valid, &b);
    if (drawn->x2 < drawn->x1) { *drawn = b; return; }
    drawn->x1 = LV_MIN(drawn->x1, b.x1); drawn->y1 = LV_MIN(drawn->y1, b.y1);
    drawn->x2 = LV_MAX(drawn->x2, b.x2); drawn->y2 = LV_MAX(drawn->y2, b.y2);
}
uint32_t ab_fx_clock_step(uint32_t *last, uint32_t nominal_ms)
{
    const uint32_t now = lv_tick_get();
    s_fx_clock_stepped = true;
    if (ab_fx_legacy) { *last = now; return 33; }
    uint32_t dt = *last ? (uint32_t)(now - *last) : nominal_ms;
    *last = now;
    if (dt < 1) { dt = 1; }
    if (dt > 100) { dt = 100; }
    return dt;
}
volatile bool ab_fx_legacy;

/* ------------------------------------------------------------------ frame monitor (0.4.9: +draw/flush ms +heap/DMA/PSRAM) */
static volatile bool s_perf;
static bool s_marked;
static uint32_t s_last_face, s_win_t0, s_n, s_sum, s_worst, s_hitch;
static uint32_t s_rf_n, s_draw_us_sum, s_draw_us_max, s_flush_us_sum, s_flush_us_max;
static uint32_t s_win_int_min, s_win_dma_min;
static int64_t s_ren_t0, s_fl_t0, s_fw_t0, s_fl_frame_us;
static lv_display_t *s_perf_disp;
static ab_perf_series_t s_ser_dt, s_ser_df;   /* 0.5.9-e AbPerf v2 (#69): face frame interval (ms) and draw+flush per refresh (us) */
static void perf_reset_win(uint32_t now)
{
    ab_perf_series_reset(&s_ser_dt); ab_perf_series_reset(&s_ser_df);
    s_win_t0 = now;
    s_n = s_sum = s_worst = s_hitch = 0;
    s_rf_n = s_draw_us_sum = s_draw_us_max = s_flush_us_sum = s_flush_us_max = 0;
    s_win_int_min = UINT32_MAX; s_win_dma_min = UINT32_MAX;
}
#if defined(ESP_PLATFORM)
static void perf_render_start(lv_event_t *e) { (void)e; if (!s_perf) { return; } s_ren_t0 = esp_timer_get_time(); s_fl_frame_us = 0; s_fl_t0 = 0; s_fw_t0 = 0; }
static void perf_flush_start(lv_event_t *e)  { (void)e; if (s_perf) { s_fl_t0 = esp_timer_get_time(); } }
static void perf_flush_finish(lv_event_t *e) { (void)e; if (s_perf && s_fl_t0) { s_fl_frame_us += esp_timer_get_time() - s_fl_t0; s_fl_t0 = 0; } }
static void perf_fwait_start(lv_event_t *e)  { (void)e; if (s_perf) { s_fw_t0 = esp_timer_get_time(); } }
static void perf_fwait_finish(lv_event_t *e) { (void)e; if (s_perf && s_fw_t0) { s_fl_frame_us += esp_timer_get_time() - s_fw_t0; s_fw_t0 = 0; } }
static void perf_render_ready(lv_event_t *e)
{
    (void)e;
    if (!s_perf || !s_ren_t0) { return; }
    const int64_t ren = esp_timer_get_time() - s_ren_t0;
    s_ren_t0 = 0;
    if (!s_marked) { return; }
    const uint32_t fl = s_fl_frame_us > 0 ? (uint32_t)s_fl_frame_us : 0;
    const uint32_t drw = ren > s_fl_frame_us ? (uint32_t)(ren - s_fl_frame_us) : 0;
    s_rf_n++; s_draw_us_sum += drw; s_flush_us_sum += fl;
    ab_perf_series_add(&s_ser_df, drw + fl);
    if (drw > s_draw_us_max) { s_draw_us_max = drw; }
    if (fl > s_flush_us_max) { s_flush_us_max = fl; }
}
#endif
static void perf_refr(lv_event_t *e)
{
    (void)e;
    if (!s_perf) { return; }
    const uint32_t now = lv_tick_get();
    if (s_marked) {
        s_marked = false;
        if (s_last_face) {
            const uint32_t dt = (uint32_t)(now - s_last_face);
            if (dt < 400) {   /* longer gaps are idle holds (nothing to animate), not dropped frames */
                s_n++; s_sum += dt; if (dt > s_worst) { s_worst = dt; }
                ab_perf_series_add(&s_ser_dt, dt);
                if (dt > 50) { s_hitch++; }   /* > 1.5 x the 33 ms frame */
            }
        }
        s_last_face = now;
    }
#if defined(ESP_PLATFORM)
    {
        const uint32_t fi = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        const uint32_t dm = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
        if (fi < s_win_int_min) { s_win_int_min = fi; }
        if (dm < s_win_dma_min) { s_win_dma_min = dm; }
    }
#endif
    if ((uint32_t)(now - s_win_t0) >= 3000) {
#if defined(ESP_PLATFORM)
        const uint32_t d_avg = s_rf_n ? s_draw_us_sum / s_rf_n : 0;
        const uint32_t f_avg = s_rf_n ? s_flush_us_sum / s_rf_n : 0;
        const uint32_t fi = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
        const uint32_t fmin = (uint32_t)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        const uint32_t dma = (uint32_t)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
        const uint32_t ps = (uint32_t)heap_caps_get_free_size(MALLOC_CAP_SPIRAM);
        const uint32_t wmin = s_win_int_min == UINT32_MAX ? fi : s_win_int_min;
        const uint32_t wdma = s_win_dma_min == UINT32_MAX ? dma : s_win_dma_min;
        ESP_LOGI("AbPerf", "face frames %u avg %u.%u ms (%u fps) worst %u ms hitches>50ms %u draw %u.%u/%u.%u flush %u.%u/%u.%u ms int %u min %u winmin %u dma %u windma %u psram %u legacy %d",
                 (unsigned)s_n, (unsigned)(s_n ? s_sum / s_n : 0), (unsigned)(s_n ? (s_sum * 10 / s_n) % 10 : 0),
                 (unsigned)(s_sum ? s_n * 1000 / s_sum : 0), (unsigned)s_worst, (unsigned)s_hitch,
                 (unsigned)(d_avg / 1000), (unsigned)((d_avg / 100) % 10),
                 (unsigned)(s_draw_us_max / 1000), (unsigned)((s_draw_us_max / 100) % 10),
                 (unsigned)(f_avg / 1000), (unsigned)((f_avg / 100) % 10),
                 (unsigned)(s_flush_us_max / 1000), (unsigned)((s_flush_us_max / 100) % 10),
                 (unsigned)fi, (unsigned)fmin, (unsigned)wmin, (unsigned)dma, (unsigned)wdma, (unsigned)ps, (int)ab_fx_legacy);
        {   /* AbPerf v2 (#69): one WARN line (shows at the default log level) with the percentiles and the 30 fps verdict */
            const uint32_t df_avg = ab_perf_series_avg(&s_ser_df), df_p95 = ab_perf_series_pct(&s_ser_df, 95);
            ESP_LOGW("AbPerf2", "frames %u dt avg %u p95 %u max %u ms | draw+flush avg %u.%u p95 %u.%u max %u.%u ms (n %u) | int min %u winmin %u | ok30 %d",
                     (unsigned)s_ser_dt.n, (unsigned)ab_perf_series_avg(&s_ser_dt), (unsigned)ab_perf_series_pct(&s_ser_dt, 95), (unsigned)ab_perf_series_pct(&s_ser_dt, 100),
                     (unsigned)(df_avg / 1000), (unsigned)((df_avg / 100) % 10), (unsigned)(df_p95 / 1000), (unsigned)((df_p95 / 100) % 10),
                     (unsigned)(ab_perf_series_pct(&s_ser_df, 100) / 1000), (unsigned)((ab_perf_series_pct(&s_ser_df, 100) / 100) % 10), (unsigned)s_ser_df.n,
                     (unsigned)fmin, (unsigned)wmin, s_ser_df.n ? (int)ab_perf_ok30(df_avg, df_p95, fmin) : -1);
        }
#endif
        perf_reset_win(now);
    }
}
void ab_fx_perf_mark(void) { if (s_perf) { s_marked = true; } }
bool ab_fx_perf_on(void) { return s_perf; }
void ab_fx_perf_enable(bool on)
{
    lv_display_t *d = lv_display_get_default();
    if (on && d && s_perf_disp != d) {
#if defined(ESP_PLATFORM)
        lv_display_add_event_cb(d, perf_render_start, LV_EVENT_RENDER_START, NULL);
        lv_display_add_event_cb(d, perf_flush_start,  LV_EVENT_FLUSH_START, NULL);
        lv_display_add_event_cb(d, perf_flush_finish, LV_EVENT_FLUSH_FINISH, NULL);
        lv_display_add_event_cb(d, perf_fwait_start,  LV_EVENT_FLUSH_WAIT_START, NULL);
        lv_display_add_event_cb(d, perf_fwait_finish, LV_EVENT_FLUSH_WAIT_FINISH, NULL);
        lv_display_add_event_cb(d, perf_render_ready, LV_EVENT_RENDER_READY, NULL);
#endif
        lv_display_add_event_cb(d, perf_refr, LV_EVENT_REFR_READY, NULL);
        s_perf_disp = d;
    }
    s_perf = on; s_marked = false; s_last_face = 0; s_ren_t0 = s_fl_t0 = s_fw_t0 = s_fl_frame_us = 0;
    perf_reset_win(lv_tick_get());
}
void ab_fx_perf_mem_log(const char *tag)
{
#if defined(ESP_PLATFORM)
    ESP_LOGI("AbMem", "[%s] int %u min %u dma %u psram %u", tag ? tag : "now",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA),
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
#else
    (void)tag;
#endif
}

#define FX_PI 3.14159265f

void ab_fx_rect(lv_layer_t *l, float x0, float y0, float x1, float y1, int32_t radius, uint32_t rgb, lv_opa_t opa)
{
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_color = lv_color_hex(rgb);
    r.bg_opa = opa;
    r.radius = radius;
    lv_area_t a = { (int32_t)lroundf(x0), (int32_t)lroundf(y0), (int32_t)lroundf(x1) - 1, (int32_t)lroundf(y1) - 1 };
    if (a.x2 < a.x1 || a.y2 < a.y1) { return; }
    if (!l) { bb_add(x0, y0, x1, y1); return; }
    lv_draw_rect(l, &r, &a);
}

void ab_fx_ring(lv_layer_t *l, float cx, float cy, float r_out, float width, uint32_t rgb, lv_opa_t opa)
{
    if (!l) { bb_add(cx - r_out, cy - r_out, cx + r_out, cy + r_out); return; }
    lv_draw_rect_dsc_t r;
    lv_draw_rect_dsc_init(&r);
    r.bg_opa = LV_OPA_TRANSP;
    r.border_color = lv_color_hex(rgb);
    r.border_opa = opa;
    r.border_width = (int32_t)lroundf(width);
    r.radius = LV_RADIUS_CIRCLE;
    lv_area_t a = { (int32_t)lroundf(cx - r_out), (int32_t)lroundf(cy - r_out), (int32_t)lroundf(cx + r_out) - 1, (int32_t)lroundf(cy + r_out) - 1 };
    lv_draw_rect(l, &r, &a);
}

void ab_fx_arc(lv_layer_t *l, float cx, float cy, float r, float width, int a0, int a1, uint32_t rgb, lv_opa_t opa)
{
    if (!l) {   /* tight box of the swept band (0 deg = 3 o'clock, clockwise, screen y down) plus the round caps */
        const float Ro = r + width / 2, Ri = fmaxf(0.0f, r - width / 2), cap = width / 2 + 1;
        int e = a1; while (e < a0) { e += 360; }
        for (int d = a0; ; d += 10) {
            const int dd = d > e ? e : d; const float t = dd * (FX_PI / 180.0f), ct = cosf(t), st = sinf(t);
            bb_add(cx + Ro * ct - 1, cy + Ro * st - 1, cx + Ro * ct + 1, cy + Ro * st + 1);
            if (dd == a0 || dd == e) {
                bb_add(cx + Ri * ct, cy + Ri * st, cx + Ri * ct, cy + Ri * st);
                bb_add(cx + r * ct - cap, cy + r * st - cap, cx + r * ct + cap, cy + r * st + cap);
            }
            if (dd == e) { break; }
        }
        return;
    }
    lv_draw_arc_dsc_t a;
    lv_draw_arc_dsc_init(&a);
    a.color = lv_color_hex(rgb);
    a.opa = opa;
    a.width = (int32_t)lroundf(width);
    a.rounded = 1;
    a.center.x = (int32_t)lroundf(cx);
    a.center.y = (int32_t)lroundf(cy);
    a.radius = (uint16_t)lroundf(r + width / 2);   /* r = middle of the stroke */
    a.start_angle = a0;
    a.end_angle = a1;
    lv_draw_arc(l, &a);
}

void ab_fx_tri(lv_layer_t *l, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t rgb, lv_opa_t opa)
{
    if (!l) { bb_add(fminf(x0, fminf(x1, x2)), fminf(y0, fminf(y1, y2)), fmaxf(x0, fmaxf(x1, x2)), fmaxf(y0, fmaxf(y1, y2))); return; }
    lv_draw_triangle_dsc_t d;
    lv_draw_triangle_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2;
    lv_draw_triangle(l, &d);
}

void ab_fx_line(lv_layer_t *l, float x0, float y0, float x1, float y1, float width, uint32_t rgb, lv_opa_t opa)
{
    if (!l) { const float w = width / 2 + 1; bb_add(fminf(x0, x1) - w, fminf(y0, y1) - w, fmaxf(x0, x1) + w, fmaxf(y0, y1) + w); return; }
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = lv_color_hex(rgb);
    d.opa = opa;
    d.width = (int32_t)lroundf(width);
    d.round_start = 1;
    d.round_end = 1;
    d.p1.x = x0; d.p1.y = y0; d.p2.x = x1; d.p2.y = y1;
    lv_draw_line(l, &d);
}

void ab_fx_dot(lv_layer_t *l, float cx, float cy, float r, uint32_t rgb, lv_opa_t opa)
{
    ab_fx_rect(l, cx - r, cy - r, cx + r, cy + r, LV_RADIUS_CIRCLE, rgb, opa);
}

void ab_fx_heart(lv_layer_t *l, float cx, float cy, float w, float h, uint32_t rgb, lv_opa_t opa)
{
    const float r = w / 4, top = cy - h / 2;
    ab_fx_dot(l, cx - r, top + r, r, rgb, opa);
    ab_fx_dot(l, cx + r, top + r, r, rgb, opa);
    /* lower point: from the outer sides of both lobes down to the tip */
    ab_fx_tri(l, cx - 2 * r + 0.5f, top + r * 1.25f, cx + 2 * r - 0.5f, top + r * 1.25f, cx, cy + h / 2, rgb, opa);
    ab_fx_rect(l, cx - r, top + r, cx + r, top + r * 1.6f, 0, rgb, opa);   /* fills the notch below the lobes */
}

void ab_fx_z(lv_layer_t *l, float cx, float cy, float s, float w, uint32_t rgb, lv_opa_t opa)
{
    const float h = s / 2;
    ab_fx_line(l, cx - h, cy - h, cx + h, cy - h, w, rgb, opa);
    ab_fx_line(l, cx + h, cy - h, cx - h, cy + h, w, rgb, opa);
    ab_fx_line(l, cx - h, cy + h, cx + h, cy + h, w, rgb, opa);
}

void ab_fx_question(lv_layer_t *l, float cx, float cy, float s, uint32_t rgb, lv_opa_t opa)
{
    const float w = fmaxf(2.0f, s * 0.12f), r = s * 0.2f, top = cy - s / 2;
    ab_fx_arc(l, cx, top + r + w / 2, r, w, 180, 45, rgb, opa);                          /* hook */
    const float ex = cx + r * 0.7071f, ey = top + r + w / 2 + r * 0.7071f;
    ab_fx_line(l, ex, ey, cx, cy + s * 0.12f, w, rgb, opa);                                /* stem */
    ab_fx_dot(l, cx, cy + s * 0.42f, w * 0.65f, rgb, opa);                                 /* dot */
}

void ab_fx_sparkle(lv_layer_t *l, float cx, float cy, float s, uint32_t rgb, lv_opa_t opa)
{
    const float a = s / 2, b = s * 0.13f;
    ab_fx_tri(l, cx - b, cy, cx + b, cy, cx, cy - a, rgb, opa);
    ab_fx_tri(l, cx - b, cy, cx + b, cy, cx, cy + a, rgb, opa);
    ab_fx_tri(l, cx, cy - b, cx, cy + b, cx - a, cy, rgb, opa);
    ab_fx_tri(l, cx, cy - b, cx, cy + b, cx + a, cy, rgb, opa);
}

float ab_fx_ease_out(float t) { t = t < 0 ? 0 : (t > 1 ? 1 : t); const float u = 1.0f - t; return 1.0f - u * u * u; }
float ab_fx_ease_in(float t) { t = t < 0 ? 0 : (t > 1 ? 1 : t); return t * t; }

/* Measured on the sheet at 466 px (white vs distance from the core edge): 111 @3, 57 @6, 40 @10, 28 @15, 16 @20, 7 @30, 4 @40 (of 255, neutral).
 * The panel path is RGB565 and LVGL mixes with mix=(opa+4)>>3 (0..31) and floors per channel, so layers under opa 12 vanish on R/B
 * and a plain white halo turns green. Layer opacities are therefore multiples of 8 and the halo colour has G6=56 (0xE3) so the 5-bit R/B and
 * 6-bit G climb together; fitted offline with a bit-exact model of lv_color_16_16_mix (model and QEMU agreed on the old layers: 82/97/82 at 3 px). */
static const struct { float pad; int opa; } kH[6] = { {40, 16}, {26, 16}, {16, 24}, {10, 32}, {6, 56}, {3.5f, 56} };   /* outer to inner */

bool ab_fx_halo_layer(int i, float *pad, int *opa)
{
    if (i < 0 || i >= 6) { return false; }
    *pad = kH[i].pad; *opa = kH[i].opa;
    return true;
}

/* 1-pass A8 halo cache (0.4.9): replaces 6 stacked translucent rects (or 156 triangles for tilted capsules) with a single
 * distance-field A8 mask in PSRAM (recolored 0xFFFBFF for neutral greyscale on RGB565):
 *   pad<=40:16, <=26:24, <=16:40, <=10:64, <=6:96, <=3.5:128 (exact multiples of 8, G6=2*R5+1).
 * 6 LRU slots with active-strip pass guard prevent intra-frame buffer reuse while LVGL defers draw tasks. */
static const uint8_t kH_a8[6] = { 16, 24, 40, 64, 96, 128 };
enum { HALO_CACHE_N = 6 };
typedef struct {
    int kind;                          /* -1 = invalid, 0 = rounded rect, 1 = tilted tall capsule, 2 = tilted flat capsule */
    int16_t w2, h2, r2, tilt4, k100;   /* quantized geometry keys */
    uint8_t hollow;
    uint32_t age, used_pass;
    int w, h;
    size_t cap;
    uint8_t *buf;
    lv_image_dsc_t img;
} halo_slot_t;
static halo_slot_t s_hcache[HALO_CACHE_N];
static uint32_t s_hage, s_hpass;
static const lv_layer_t *s_hcur_layer;
static lv_area_t s_hcur_clip;

static uint32_t halo_cur_pass(const lv_layer_t *l)
{
    if (l != s_hcur_layer || l->_clip_area.x1 != s_hcur_clip.x1 || l->_clip_area.y1 != s_hcur_clip.y1 ||
        l->_clip_area.x2 != s_hcur_clip.x2 || l->_clip_area.y2 != s_hcur_clip.y2) {
        s_hcur_layer = l; s_hcur_clip = l->_clip_area;
        if (++s_hpass == 0) { s_hpass = 1; }
    }
    return s_hpass;
}
static halo_slot_t *halo_slot_find(const lv_layer_t *l, int kind, int16_t w2, int16_t h2, int16_t r2, int16_t tilt4, int16_t k100, uint8_t hol, bool *hit)
{
    const uint32_t pass = halo_cur_pass(l);
    int best = -1; uint32_t oldest = UINT32_MAX;
    for (int i = 0; i < HALO_CACHE_N; i++) {
        halo_slot_t *s = &s_hcache[i];
        if (s->buf && s->kind == kind && s->w2 == w2 && s->h2 == h2 && s->r2 == r2 && s->tilt4 == tilt4 && s->k100 == k100 && s->hollow == hol) {
            s->age = ++s_hage; s->used_pass = pass; *hit = true; return s;
        }
        if (!s->buf) { if (best < 0 || s_hcache[best].buf) { best = i; oldest = 0; } }
        else if (s->used_pass != pass && s->age < oldest) { oldest = s->age; best = i; }
    }
    *hit = false;
    return best >= 0 ? &s_hcache[best] : NULL;
}
static bool halo_slot_alloc(halo_slot_t *s, int W, int H)
{
    if (!s || W <= 0 || H <= 0) { return false; }
    const size_t need = (size_t)W * H;
    if (s->buf) { lv_image_cache_drop(&s->img); lv_image_header_cache_drop(&s->img); }
    if (need > s->cap) {
        uint8_t *nb = (uint8_t *)FX_ALLOC(need);
        if (!nb) { return false; }
        if (s->buf) { FX_FREE(s->buf); }
        s->buf = nb; s->cap = need;
    }
    s->w = W; s->h = H;
    memset(&s->img, 0, sizeof(s->img));
    s->img.header.magic = LV_IMAGE_HEADER_MAGIC;
    s->img.header.cf = LV_COLOR_FORMAT_A8;
    s->img.header.w = W; s->img.header.h = H; s->img.header.stride = W;
    s->img.data = s->buf; s->img.data_size = (uint32_t)need;
    return true;
}
static void halo_slot_commit(halo_slot_t *s, int kind, int16_t w2, int16_t h2, int16_t r2, int16_t tilt4, int16_t k100, uint8_t hol)
{
    s->kind = kind; s->w2 = w2; s->h2 = h2; s->r2 = r2; s->tilt4 = tilt4; s->k100 = k100; s->hollow = hol;
    s->age = ++s_hage; s->used_pass = s_hpass;
}
static inline uint8_t halo_tier(float d2, const float r2[6])
{
    if (d2 > r2[0]) { return 0; }
    if (d2 <= r2[5]) { return kH_a8[5]; }
    if (d2 <= r2[4]) { return kH_a8[4]; }
    if (d2 <= r2[3]) { return kH_a8[3]; }
    if (d2 <= r2[2]) { return kH_a8[2]; }
    if (d2 <= r2[1]) { return kH_a8[1]; }
    return kH_a8[0];
}
static void halo_draw_slot(lv_layer_t *l, const halo_slot_t *s, float cx, float cy, int scale)
{
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &s->img;
    d.recolor = lv_color_hex(0xFFFBFF);
    d.recolor_opa = LV_OPA_COVER;
    d.opa = (lv_opa_t)(scale >= 256 ? LV_OPA_COVER : (scale <= 0 ? 0 : (scale * 255) / 256));
    const int32_t x0 = (int32_t)lroundf(cx - s->w * 0.5f), y0 = (int32_t)lroundf(cy - s->h * 0.5f);
    lv_area_t ar = { x0, y0, x0 + s->w - 1, y0 + s->h - 1 };
    lv_draw_image(l, &d, &ar);
}
static bool halo_rrect_fast(lv_layer_t *l, float cx, float cy, float w, float h, float radius, float k, int scale, bool hollow)
{
    const float gmax = kH[0].pad * k;
    const float r = fminf(radius, fminf(w, h) * 0.5f);
    const int W = (int)ceilf(w + 2.0f * gmax) + 2, H = (int)ceilf(h + 2.0f * gmax) + 2;
    const int16_t w2 = (int16_t)lroundf(w * 2.0f), h2 = (int16_t)lroundf(h * 2.0f), r2k = (int16_t)lroundf(r * 2.0f), k100 = (int16_t)lroundf(k * 100.0f);
    const uint8_t hol = hollow ? 1 : 0;
    bool hit = false;
    halo_slot_t *s = halo_slot_find(l, 0, w2, h2, r2k, 0, k100, hol, &hit);
    if (!s) { return false; }
    if (!hit) {
        if (!halo_slot_alloc(s, W, H)) { return false; }
        float r2[6];
        for (int i = 0; i < 6; i++) { const float R = r + kH[i].pad * k; r2[i] = R * R; }
        const float hw = w * 0.5f, hh = h * 0.5f, ix = fmaxf(0.0f, hw - r), iy = fmaxf(0.0f, hh - r);
        const float rin = fmaxf(0.0f, r - 2.0f), rin2 = rin * rin;
        const float hcx = (W - 1) * 0.5f, hcy = (H - 1) * 0.5f;
        const int my = (H + 1) / 2, mx = (W + 1) / 2;
        uint8_t *buf = s->buf;
        for (int y = 0; y < my; y++) {
            const float py = fabsf((float)y - hcy);
            const float qy = py > iy ? (py - iy) : 0.0f;
            const float qy2 = qy * qy;
            uint8_t *row_t = buf + y * W, *row_b = buf + (H - 1 - y) * W;
            for (int x = 0; x < mx; x++) {
                const float px = fabsf((float)x - hcx);
                const float qx = px > ix ? (px - ix) : 0.0f;
                const float d2 = qx * qx + qy2;
                uint8_t a;
                if (hollow && px <= hw - 2.0f && py <= hh - 2.0f && (qx == 0.0f || qy == 0.0f || d2 <= rin2)) { a = 0; }
                else { a = halo_tier(d2, r2); }
                const int xr = W - 1 - x;
                row_t[x] = a; row_t[xr] = a; row_b[x] = a; row_b[xr] = a;
            }
        }
        halo_slot_commit(s, 0, w2, h2, r2k, 0, k100, hol);
    }
    halo_draw_slot(l, s, cx, cy, scale);
    return true;
}
static bool halo_capsule_fast(lv_layer_t *l, float cx, float cy, float W_core, float len, float ax, float ay, float tilt_deg, bool tall, float k, int scale, bool hollow)
{
    const float gmax = kH[0].pad * k, Rmax = W_core * 0.5f + gmax;
    const float hlen = len * 0.5f, hx = fabsf(ax) * hlen, hy = fabsf(ay) * hlen;
    const int W = (int)ceilf(2.0f * (hx + Rmax)) + 2, H = (int)ceilf(2.0f * (hy + Rmax)) + 2;
    const int kind = tall ? 1 : 2;
    const int16_t w2 = (int16_t)lroundf(W_core * 2.0f), h2 = (int16_t)lroundf(len * 2.0f), tilt4 = (int16_t)lroundf(tilt_deg * 4.0f), k100 = (int16_t)lroundf(k * 100.0f);
    const uint8_t hol = hollow ? 1 : 0;
    bool hit = false;
    halo_slot_t *s = halo_slot_find(l, kind, w2, h2, 0, tilt4, k100, hol, &hit);
    if (!s) { return false; }
    if (!hit) {
        if (!halo_slot_alloc(s, W, H)) { return false; }
        float r2[6];
        for (int i = 0; i < 6; i++) { const float R = W_core * 0.5f + kH[i].pad * k; r2[i] = R * R; }
        const float rin = fmaxf(0.0f, W_core * 0.5f - 2.0f), rin2 = rin * rin;
        const float hcx = (W - 1) * 0.5f, hcy = (H - 1) * 0.5f;
        const int my = (H + 1) / 2;
        uint8_t *buf = s->buf;
        for (int y = 0; y < my; y++) {
            const float py = (float)y - hcy;
            uint8_t *row_t = buf + y * W, *row_b = buf + (H - 1 - y) * W;
            for (int x = 0; x < W; x++) {
                const float px = (float)x - hcx;
                float proj = px * ax + py * ay;
                if (proj < -hlen) { proj = -hlen; } else if (proj > hlen) { proj = hlen; }
                const float dx = px - proj * ax, dy = py - proj * ay, d2 = dx * dx + dy * dy;
                const uint8_t a = (hollow && d2 <= rin2) ? 0 : halo_tier(d2, r2);
                row_t[x] = a;
                row_b[W - 1 - x] = a;   /* point symmetry about centre */
            }
        }
        halo_slot_commit(s, kind, w2, h2, 0, tilt4, k100, hol);
    }
    halo_draw_slot(l, s, cx, cy, scale);
    return true;
}

static void capsule_halo_legacy(lv_layer_t *l, float cx, float cy, float W, float len, float ax, float ay, float hx, float hy, bool tall, bool upright, float k, int halo_scale)
{
    for (int i = 0; i < 6; i++) {
        const int o = kH[i].opa * halo_scale / 256;
        if (o < 1) { continue; }
        const float g = kH[i].pad * k, R = W / 2 + g;
        if (upright) {
            const float ex = tall ? R : (len / 2 + R), ey = tall ? (len / 2 + R) : R;
            ab_fx_rect(l, cx - ex, cy - ey, cx + ex, cy + ey, (int32_t)R, 0xFFE3FF, (lv_opa_t)o);
            continue;
        }
        enum { N = 12 };
        float vx[2 * (N + 1)], vy[2 * (N + 1)];
        const float a0 = atan2f(ay, ax);
        for (int j = 0; j <= N; j++) {
            const float t1 = a0 - FX_PI / 2 + FX_PI * j / N, t0 = a0 + FX_PI / 2 + FX_PI * j / N;
            vx[j] = cx + hx + R * cosf(t1);         vy[j] = cy + hy + R * sinf(t1);
            vx[N + 1 + j] = cx - hx + R * cosf(t0); vy[N + 1 + j] = cy - hy + R * sinf(t0);
        }
        for (int j = 0; j < 2 * (N + 1); j++) {
            const int n = (j + 1) % (2 * (N + 1));
            ab_fx_tri(l, cx, cy, vx[j], vy[j], vx[n], vy[n], 0xFFE3FF, (lv_opa_t)o);
        }
    }
}

void ab_fx_capsule(lv_layer_t *l, float cx, float cy, float w, float h, float tilt_deg, float k, int halo_scale, uint32_t rgb, lv_opa_t opa)
{
    const float t = tilt_deg * (FX_PI / 180.0f), st = sinf(t), ct = cosf(t);
    const bool tall = h >= w;
    float W, len, ax, ay;
    if (tall) { W = w; len = h - w; ax = st; ay = ct; }          /* tall: axis runs top (left when tilted) to bottom */
    else      { W = h; len = w - h; ax = ct; ay = -st; }         /* flat (a blink): axis runs sideways */
    const float hx = ax * len / 2, hy = ay * len / 2;
    if (len < 1.0f) {   /* a circle: a zero-length line draws nothing */
        if (halo_scale > 0) {
            if (!l) { const float R = W * 0.5f + kH[0].pad * k; bb_add(cx - R, cy - R, cx + R, cy + R); }
            else if (ab_fx_legacy || !halo_rrect_fast(l, cx, cy, W, W, W * 0.5f, k, halo_scale, opa == LV_OPA_COVER)) {
                for (int i = 0; i < 6; i++) {
                    const int o = kH[i].opa * halo_scale / 256;
                    if (o >= 1) { ab_fx_dot(l, cx, cy, W / 2 + kH[i].pad * k, 0xFFE3FF, (lv_opa_t)o); }
                }
            }
        }
        ab_fx_dot(l, cx, cy, W / 2, rgb, opa);
        return;
    }
    const bool upright = fabsf(tilt_deg) < 0.4f;
    if (halo_scale > 0) {
        if (!l) {
            const float R = W * 0.5f + kH[0].pad * k;
            const float ex = upright ? (tall ? R : (len * 0.5f + R)) : (fabsf(hx) + R);
            const float ey = upright ? (tall ? (len * 0.5f + R) : R) : (fabsf(hy) + R);
            bb_add(cx - ex, cy - ey, cx + ex, cy + ey);
        } else if (!ab_fx_legacy) {
            const bool hollow = (opa == LV_OPA_COVER);
            const bool ok = upright
                ? halo_rrect_fast(l, cx, cy, tall ? W : (len + W), tall ? (len + W) : W, W * 0.5f, k, halo_scale, hollow)
                : halo_capsule_fast(l, cx, cy, W, len, ax, ay, tilt_deg, tall, k, halo_scale, hollow);
            if (!ok) { capsule_halo_legacy(l, cx, cy, W, len, ax, ay, hx, hy, tall, upright, k, halo_scale); }
        } else {
            capsule_halo_legacy(l, cx, cy, W, len, ax, ay, hx, hy, tall, upright, k, halo_scale);
        }
    }
    if (upright) {
        const float ex = tall ? W * 0.5f : (len + W) * 0.5f, ey = tall ? (len + W) * 0.5f : W * 0.5f;
        ab_fx_rect(l, cx - ex, cy - ey, cx + ex, cy + ey, (int32_t)(W * 0.5f), rgb, opa);
    } else {
        ab_fx_line(l, cx - hx, cy - hy, cx + hx, cy + hy, W, rgb, opa);
    }
}

void ab_fx_halo(lv_layer_t *l, float x0, float y0, float x1, float y1, float radius, float k, int scale)
{
    if (scale <= 0) { return; }
    if (!l) {
        const float g = kH[0].pad * k;
        bb_add(x0 - g, y0 - g, x1 + g, y1 + g);
        return;
    }
    if (!ab_fx_legacy && halo_rrect_fast(l, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, x1 - x0, y1 - y0, radius, k, scale, false)) {
        return;
    }
    for (int i = 0; i < 6; i++) {
        const float g = kH[i].pad * k;
        const int o = kH[i].opa * scale / 256;
        if (o < 1) { continue; }
        ab_fx_rect(l, x0 - g, y0 - g, x1 + g, y1 + g, (int32_t)(radius + g), 0xFFE3FF, (lv_opa_t)o);
    }
}

static bool s_ring_lut_ok;
static float s_ring_ca[72], s_ring_sa[72];
static void ring_lut_init(void)
{
    if (s_ring_lut_ok) { return; }
    for (int i = 0; i < 72; i++) {
        const float ang = ((float)i / 72.0f * 2.0f - 0.5f) * FX_PI;
        s_ring_ca[i] = cosf(ang); s_ring_sa[i] = sinf(ang);
    }
    s_ring_lut_ok = true;
}
void ab_fx_audio_ring(lv_layer_t *l, float cx, float cy, float k, float phase, float level, uint32_t rgb)
{
    const int n = 72;
    const float w = fmaxf(2.0f, 4.0f * k), pad = w * 0.5f + 2.0f;
    if (!l) {
        const float rmax = (209.0f + 21.0f) * k + pad;
        bb_add(cx - rmax, cy - rmax, cx + rmax, cy + rmax);
        return;
    }
    ring_lut_init();
    if (level < 0.0f) { level = 0.0f; }
    const lv_area_t clip = l->_clip_area;
    const float TP = 2.0f * FX_PI;
    for (int i = 0; i < n; i++) {
        const float ca = s_ring_ca[i], sa = s_ring_sa[i];
        const float rmax_t = 230.0f * k, rmin_t = 188.0f * k;
        /* quick strip cull before trig: skip ticks completely outside this partial render strip */
        const float y_a = cy + sa * rmin_t, y_b = cy + sa * rmax_t;
        const float y0 = y_a < y_b ? y_a : y_b, y1 = y_a < y_b ? y_b : y_a;
        if (y1 + pad < clip.y1 || y0 - pad > clip.y2) { continue; }
        const float x_a = cx + ca * rmin_t, x_b = cx + ca * rmax_t;
        const float x0 = x_a < x_b ? x_a : x_b, x1 = x_a < x_b ? x_b : x_a;
        if (x1 + pad < clip.x1 || x0 - pad > clip.x2) { continue; }
        const float a = (float)i / n;
        float p = 0.5f + 0.5f * (0.55f * sinf(TP * (3 * a + phase)) + 0.30f * sinf(TP * (7 * a - phase * 1.7f) + 1.0f) + 0.15f * sinf(TP * (13 * a + phase * 2.3f) + 2.0f));
        float e = 0.10f + level * (0.18f + 0.82f * p);
        if (e > 1.0f) { e = 1.0f; }
        const float rc = 209.0f * k, len = (8.0f + 33.0f * e) * k, r0 = rc - len / 2;   /* ticks centred on r=209 (sheet: 188..230 at the longest) */
        const lv_opa_t opa = (lv_opa_t)(55 + 200 * e);
        ab_fx_line(l, cx + ca * r0, cy + sa * r0, cx + ca * (r0 + len), cy + sa * (r0 + len), w, rgb, opa);
    }
}

/* ------------------------------------------------------------------ aura (pets, 0.4.9: A8 mask = 1/4 PSRAM of ARGB8888) */
struct ab_fx_aura { int w, h; int32_t x0, y0; lv_image_dsc_t img; };
/* the v4 halo curve, white over distance from the edge in 466 px (see kH above): 111 @3, 57 @6, 40 @10, 28 @15, 16 @20, 7 @30, 4 @40 */
static int aura_alpha(float d)
{
    static const float D[] = {0, 3, 6, 10, 15, 20, 30, 40, 44}, A[] = {150, 111, 57, 40, 28, 16, 7, 4, 0};
    if (d <= 0) { return 0; }
    for (int i = 1; i < 9; i++) { if (d <= D[i]) { const float t = (d - D[i - 1]) / (D[i] - D[i - 1]); return (int)(A[i - 1] + (A[i] - A[i - 1]) * t); } }
    return 0;
}
ab_fx_aura_t *ab_fx_aura_new(int mw, int mh, float px, float k, bool (*mask)(void *ctx, int x, int y), void *ctx)
{
    const float pad = 44.0f * k;
    const int W = (int)ceilf(mw * px + 2 * pad), H = (int)ceilf(mh * px + 2 * pad);
    ab_fx_aura_t *a = (ab_fx_aura_t *)FX_ALLOC(sizeof(ab_fx_aura_t));
    uint8_t *buf = (uint8_t *)FX_ALLOC((size_t)W * H);
    uint16_t *dist = (uint16_t *)FX_ALLOC((size_t)W * H * 2);
    if (!a || !buf || !dist) { if (a) { FX_FREE(a); } if (buf) { FX_FREE(buf); } if (dist) { FX_FREE(dist); } return NULL; }
    /* chamfer 3-4 distance transform (in 1/3 px) from the silhouette edge, outside only */
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        const int mx = (int)floorf((x - pad) / px), my = (int)floorf((y - pad) / px);
        const bool in = mx >= 0 && my >= 0 && mx < mw && my < mh && x - pad >= 0 && y - pad >= 0 && mask(ctx, mx, my);
        dist[y * W + x] = in ? 0 : 60000;
    }
#define DT(i, j, c) do { const uint32_t v = (uint32_t)dist[(j) * W + (i)] + (c); if (v < dist[y * W + x]) { dist[y * W + x] = (uint16_t)v; } } while (0)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        if (x > 0) { DT(x - 1, y, 3); }
        if (y > 0) { DT(x, y - 1, 3); if (x > 0) { DT(x - 1, y - 1, 4); } if (x < W - 1) { DT(x + 1, y - 1, 4); } }
    }
    for (int y = H - 1; y >= 0; y--) for (int x = W - 1; x >= 0; x--) {
        if (x < W - 1) { DT(x + 1, y, 3); }
        if (y < H - 1) { DT(x, y + 1, 3); if (x < W - 1) { DT(x + 1, y + 1, 4); } if (x > 0) { DT(x - 1, y + 1, 4); } }
    }
#undef DT
    for (int i = 0; i < W * H; i++) {
        buf[i] = (uint8_t)(dist[i] == 0 ? 0 : aura_alpha(dist[i] / 3.0f / k));
    }
    FX_FREE(dist);
    memset(a, 0, sizeof(*a));
    a->w = W; a->h = H; a->x0 = (int32_t)lroundf(-pad); a->y0 = (int32_t)lroundf(-pad);
    a->img.header.magic = LV_IMAGE_HEADER_MAGIC; a->img.header.cf = LV_COLOR_FORMAT_A8;
    a->img.header.w = W; a->img.header.h = H; a->img.header.stride = W;
    a->img.data = buf; a->img.data_size = (uint32_t)W * H;
    return a;
}
void ab_fx_aura_dims(const ab_fx_aura_t *a, int *w, int *h, int32_t *x0, int32_t *y0)
{
    if (!a) { return; }
    if (w) { *w = a->w; } if (h) { *h = a->h; } if (x0) { *x0 = a->x0; } if (y0) { *y0 = a->y0; }
}
void ab_fx_aura_fill_rgb565(const ab_fx_aura_t *a, uint16_t *dst)
{
    if (!a || !dst || !a->img.data) { return; }
    const uint8_t *al = a->img.data;
    const int n = a->w * a->h;
    /* neutral RGB565 greyscale glow over black: G6 = 2*R5 so 5-bit R/B and 6-bit G climb together with zero tint */
    for (int i = 0; i < n; i++) {
        const uint32_t r = ((uint32_t)al[i] * 31u + 127u) / 255u;
        dst[i] = r ? (uint16_t)((r << 11) | ((r << 1) << 5) | r) : 0;
    }
}
void ab_fx_aura_draw(lv_layer_t *l, const ab_fx_aura_t *a, float ox, float oy)
{
    if (!a) { return; }
    const float x = ox + a->x0, y = oy + a->y0;
    if (!l) { bb_add(x, y, x + a->w, y + a->h); return; }
    lv_draw_image_dsc_t d;
    lv_draw_image_dsc_init(&d);
    d.src = &a->img;
    d.recolor = lv_color_hex(0xFFFBFF);
    d.recolor_opa = LV_OPA_COVER;
    lv_area_t ar = { (int32_t)lroundf(x), (int32_t)lroundf(y), (int32_t)lroundf(x) + a->w - 1, (int32_t)lroundf(y) + a->h - 1 };
    lv_draw_image(l, &d, &ar);
}
void ab_fx_aura_free(ab_fx_aura_t *a)
{
    if (!a) { return; }
    lv_image_cache_drop(&a->img); lv_image_header_cache_drop(&a->img);   /* both caches are 0 in this config; kept for safety */
    if (a->img.data) { FX_FREE((void *)a->img.data); }
    FX_FREE(a);
}
