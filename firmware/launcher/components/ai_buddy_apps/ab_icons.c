/* ai-buddy procedural icons, LVGL 9.x. Project artwork, drawn with primitives (no bitmaps). See ab_icons.h. */
#include <math.h>
#include <string.h>
#include "ab_icons.h"
#if defined(ESP_PLATFORM)
#include "esp_heap_caps.h"
#define AB_ALLOC(sz) heap_caps_malloc((sz), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
#else
#include <stdlib.h>
#define AB_ALLOC(sz) malloc(sz)
#endif

lv_image_dsc_t ab_icon_asistente_112, ab_icon_ajustes_112, ab_icon_reloj_112;
lv_image_dsc_t ab_img_wifi[4], ab_img_batt[5], ab_img_blank;

#define PI_F 3.14159265f

typedef struct { lv_obj_t *cv; lv_layer_t layer; } pen_t;

static bool begin(lv_image_dsc_t *d, int w, int h, pen_t *p)
{
    const uint32_t stride = lv_draw_buf_width_to_stride(w, LV_COLOR_FORMAT_ARGB8888);
    void *buf = AB_ALLOC((size_t)stride * h);
    if (!buf) { return false; }
    memset(buf, 0, (size_t)stride * h);
    memset(d, 0, sizeof(*d));
    d->header.magic = LV_IMAGE_HEADER_MAGIC;
    d->header.cf = LV_COLOR_FORMAT_ARGB8888;
    d->header.w = w; d->header.h = h; d->header.stride = stride;
    d->data_size = (uint32_t)stride * h;
    d->data = buf;
    p->cv = lv_canvas_create(lv_layer_top());
    lv_obj_add_flag(p->cv, LV_OBJ_FLAG_HIDDEN);
    lv_canvas_set_buffer(p->cv, buf, w, h, LV_COLOR_FORMAT_ARGB8888);
    lv_canvas_fill_bg(p->cv, lv_color_black(), LV_OPA_TRANSP);
    lv_canvas_init_layer(p->cv, &p->layer);
    return true;
}

static void end(pen_t *p)
{
    lv_canvas_finish_layer(p->cv, &p->layer);
    lv_obj_delete(p->cv);
}

static void rect(pen_t *p, float x0, float y0, float x1, float y1, int r, uint32_t c, lv_opa_t opa)
{
    lv_draw_rect_dsc_t d; lv_draw_rect_dsc_init(&d);
    d.bg_color = lv_color_hex(c); d.bg_opa = opa; d.radius = r;
    lv_area_t a = { (int32_t)x0, (int32_t)y0, (int32_t)x1 - 1, (int32_t)y1 - 1 };
    lv_draw_rect(&p->layer, &d, &a);
}
static void disc(pen_t *p, float cx, float cy, float r, uint32_t c, lv_opa_t opa)
{
    rect(p, cx - r, cy - r, cx + r, cy + r, LV_RADIUS_CIRCLE, c, opa);
}
static void line(pen_t *p, float x0, float y0, float x1, float y1, int w, uint32_t c, bool round)
{
    lv_draw_line_dsc_t d; lv_draw_line_dsc_init(&d);
    d.p1.x = x0; d.p1.y = y0; d.p2.x = x1; d.p2.y = y1; d.width = w; d.color = lv_color_hex(c);
    d.round_start = d.round_end = round;
    lv_draw_line(&p->layer, &d);
}
static void arc(pen_t *p, float cx, float cy, float r, int a0, int a1, int w, uint32_t c, lv_opa_t opa)
{
    lv_draw_arc_dsc_t d; lv_draw_arc_dsc_init(&d);
    d.center.x = (int32_t)cx; d.center.y = (int32_t)cy; d.radius = (uint16_t)r;
    d.start_angle = a0; d.end_angle = a1; d.width = w; d.color = lv_color_hex(c); d.opa = opa; d.rounded = 1;
    lv_draw_arc(&p->layer, &d);
}
static void tri(pen_t *p, float x0, float y0, float x1, float y1, float x2, float y2, uint32_t c)
{
    lv_draw_triangle_dsc_t d; lv_draw_triangle_dsc_init(&d);
    d.color = lv_color_hex(c);
    d.p[0].x = x0; d.p[0].y = y0; d.p[1].x = x1; d.p[1].y = y1; d.p[2].x = x2; d.p[2].y = y2;
    lv_draw_triangle(&p->layer, &d);
}

/* ---- 112 px launcher icons ---- */
static void icon_asistente(void)   /* white tile, blue robot head, dark eyes, yellow antenna light */
{
    pen_t p; if (!begin(&ab_icon_asistente_112, 112, 112, &p)) { return; }
    rect(&p, 0, 0, 112, 112, 26, 0xFFFFFF, LV_OPA_COVER);
    line(&p, 56, 24, 56, 34, 4, 0x1E6FD9, true);
    disc(&p, 56, 20, 7, 0xFFD23F, LV_OPA_COVER);
    rect(&p, 20, 34, 92, 86, 18, 0x1E6FD9, LV_OPA_COVER);
    rect(&p, 12, 50, 20, 70, 4, 0x1E6FD9, LV_OPA_COVER);
    rect(&p, 92, 50, 100, 70, 4, 0x1E6FD9, LV_OPA_COVER);
    disc(&p, 40, 56, 8, 0xFFFFFF, LV_OPA_COVER); disc(&p, 72, 56, 8, 0xFFFFFF, LV_OPA_COVER);
    disc(&p, 41, 57, 4, 0x0B2A55, LV_OPA_COVER); disc(&p, 73, 57, 4, 0x0B2A55, LV_OPA_COVER);
    arc(&p, 56, 62, 16, 30, 150, 4, 0xFFFFFF, LV_OPA_COVER);
    end(&p);
}

static void icon_ajustes(void)     /* dark tile, grey 8-tooth gear, blue hub */
{
    pen_t p; if (!begin(&ab_icon_ajustes_112, 112, 112, &p)) { return; }
    rect(&p, 0, 0, 112, 112, 26, 0x1F2937, LV_OPA_COVER);
    for (int i = 0; i < 8; i++) {
        float a = i * PI_F / 4;
        line(&p, 56 + 24 * cosf(a), 56 + 24 * sinf(a), 56 + 40 * cosf(a), 56 + 40 * sinf(a), 13, 0x9CA3AF, false);
    }
    disc(&p, 56, 56, 31, 0x9CA3AF, LV_OPA_COVER);
    disc(&p, 56, 56, 15, 0x1F2937, LV_OPA_COVER);
    disc(&p, 56, 56, 8, 0x2EE6A6, LV_OPA_COVER);
    end(&p);
}

static void icon_reloj(void)       /* black tile, white clock face, hands, two yellow "eyes" */
{
    pen_t p; if (!begin(&ab_icon_reloj_112, 112, 112, &p)) { return; }
    rect(&p, 0, 0, 112, 112, 26, 0x111111, LV_OPA_COVER);
    disc(&p, 56, 56, 42, 0xFFFFFF, LV_OPA_COVER);
    disc(&p, 56, 56, 36, 0x111111, LV_OPA_COVER);
    line(&p, 56, 56, 56, 30, 6, 0xFFFFFF, true);
    line(&p, 56, 56, 76, 64, 6, 0xFFFFFF, true);
    disc(&p, 56, 56, 5, 0xFFFFFF, LV_OPA_COVER);
    rect(&p, 36, 70, 48, 82, 4, 0xFFC43D, LV_OPA_COVER);
    rect(&p, 64, 70, 76, 82, 4, 0xFFC43D, LV_OPA_COVER);
    end(&p);
}

/* ---- 36 px status bar icons (white, alpha) ---- */
static void icon_wifi(int idx)
{
    pen_t p; if (!begin(&ab_img_wifi[idx], 36, 36, &p)) { return; }
    const float cx = 18, cy = 29;
    for (int lvl = 1; lvl <= 3; lvl++) {
        arc(&p, cx, cy, 6.0f + 7.0f * lvl, 225, 315, 3, 0xFFFFFF, (idx >= lvl) ? LV_OPA_COVER : LV_OPA_30);
    }
    disc(&p, cx, cy, 2.5f, 0xFFFFFF, idx >= 1 ? LV_OPA_COVER : LV_OPA_30);
    if (idx == 0) { line(&p, 6, 5, 30, 31, 3, 0xFFFFFF, true); }
    end(&p);
}

static void icon_batt(int idx)     /* idx 0..3 = quarter fill levels 1..4 mapped to 25..100 %, 4 = charging bolt */
{
    pen_t p; if (!begin(&ab_img_batt[idx], 36, 36, &p)) { return; }
    lv_draw_rect_dsc_t fr; lv_draw_rect_dsc_init(&fr);
    fr.bg_opa = LV_OPA_TRANSP; fr.radius = 3; fr.border_width = 2; fr.border_color = lv_color_white(); fr.border_opa = LV_OPA_COVER;
    lv_area_t fa = { 4, 10, 29, 25 };
    lv_draw_rect(&p.layer, &fr, &fa);
    rect(&p, 30, 14, 33, 22, 1, 0xFFFFFF, LV_OPA_COVER);
    if (idx < 4) {
        const float w = 20.0f * (idx + 1) / 4.0f;
        rect(&p, 7, 13, 7 + w, 23, 1, 0xFFFFFF, LV_OPA_COVER);
    } else {
        tri(&p, 19, 8, 11, 19, 18, 19, 0xFFFFFF);
        tri(&p, 17, 28, 25, 17, 18, 17, 0xFFFFFF);
    }
    end(&p);
}

static void blank(void)
{
    static uint8_t px[4] = {0, 0, 0, 0};
    memset(&ab_img_blank, 0, sizeof(ab_img_blank));
    ab_img_blank.header.magic = LV_IMAGE_HEADER_MAGIC;
    ab_img_blank.header.cf = LV_COLOR_FORMAT_ARGB8888;
    ab_img_blank.header.w = 1; ab_img_blank.header.h = 1; ab_img_blank.header.stride = 4;
    ab_img_blank.data_size = 4; ab_img_blank.data = px;
}


/* ---- ring v4: 96 px white glyphs for the ring selector preview (project art, primitives only) ---- */
lv_image_dsc_t ab_glyph[AB_GLYPH_COUNT];
#define GW 0xF5F5F7
static void glyph(int g)
{
    pen_t p; if (!begin(&ab_glyph[g], 96, 96, &p)) { return; }
    switch (g) {
    case AB_GLYPH_GEAR:
        for (int i = 0; i < 8; i++) { float a = i * PI_F / 4; line(&p, 48 + 22 * cosf(a), 48 + 22 * sinf(a), 48 + 38 * cosf(a), 48 + 38 * sinf(a), 12, GW, false); }
        disc(&p, 48, 48, 28, GW, LV_OPA_COVER); disc(&p, 48, 48, 12, 0x000000, LV_OPA_COVER); break;
    case AB_GLYPH_CLOCK:
        arc(&p, 48, 48, 38, 0, 360, 7, GW, LV_OPA_COVER);
        line(&p, 48, 48, 48, 24, 7, GW, true); line(&p, 48, 48, 66, 56, 7, GW, true); break;
    case AB_GLYPH_USAGE:
        rect(&p, 16, 56, 32, 82, 4, GW, LV_OPA_COVER); rect(&p, 40, 38, 56, 82, 4, GW, LV_OPA_COVER); rect(&p, 64, 16, 80, 82, 4, GW, LV_OPA_COVER); break;
    case AB_GLYPH_FACE:
        rect(&p, 22, 18, 40, 78, LV_RADIUS_CIRCLE, GW, LV_OPA_COVER); rect(&p, 56, 18, 74, 78, LV_RADIUS_CIRCLE, GW, LV_OPA_COVER); break;
    case AB_GLYPH_FOCUS:
        arc(&p, 48, 48, 38, 0, 360, 6, GW, LV_OPA_COVER); arc(&p, 48, 48, 38, 270, 30, 12, GW, LV_OPA_COVER); disc(&p, 48, 48, 9, GW, LV_OPA_COVER); break;
    case AB_GLYPH_BREATH:
        disc(&p, 48, 48, 40, GW, LV_OPA_30); disc(&p, 48, 48, 28, GW, LV_OPA_60); disc(&p, 48, 48, 16, GW, LV_OPA_COVER); break;
    case AB_GLYPH_ECHO:
        rect(&p, 12, 12, 44, 44, 10, GW, LV_OPA_COVER); rect(&p, 52, 12, 84, 44, 10, GW, LV_OPA_50);
        rect(&p, 12, 52, 44, 84, 10, GW, LV_OPA_50); rect(&p, 52, 52, 84, 84, 10, GW, LV_OPA_COVER); break;
    case AB_GLYPH_PONG:
        rect(&p, 12, 22, 22, 58, 5, GW, LV_OPA_COVER); rect(&p, 74, 40, 84, 76, 5, GW, LV_OPA_COVER); disc(&p, 50, 44, 8, GW, LV_OPA_COVER);
        for (int y = 10; y < 90; y += 14) { rect(&p, 46, y, 50, y + 7, 2, GW, LV_OPA_40); } break;
    case AB_GLYPH_TRACKPAD:
        rect(&p, 12, 16, 84, 70, 12, GW, LV_OPA_COVER); rect(&p, 18, 22, 78, 64, 8, 0x000000, LV_OPA_COVER);
        rect(&p, 12, 74, 46, 84, 5, GW, LV_OPA_COVER); rect(&p, 50, 74, 84, 84, 5, GW, LV_OPA_COVER); break;
    case AB_GLYPH_COMPOSIO:   /* generic "connected actions": two linked rings */
        arc(&p, 34, 48, 20, 0, 360, 8, GW, LV_OPA_COVER); arc(&p, 62, 48, 20, 0, 360, 8, GW, LV_OPA_COVER); break;
    case AB_GLYPH_NETWORK:    /* generic mesh: 3x3 nodes */
        for (int i = 0; i < 9; i++) { int x = 20 + (i % 3) * 28, y = 20 + (i / 3) * 28; disc(&p, x, y, (i % 2) ? 6 : 9, GW, (i % 2) ? LV_OPA_50 : LV_OPA_COVER); } break;
    case AB_GLYPH_MUSIC:      /* two beamed eighth notes */
        disc(&p, 30, 72, 13, GW, LV_OPA_COVER); disc(&p, 70, 64, 13, GW, LV_OPA_COVER);
        line(&p, 40, 72, 40, 22, 7, GW, true); line(&p, 80, 64, 80, 14, 7, GW, true); line(&p, 40, 22, 80, 14, 11, GW, true); break;
    case AB_GLYPH_ESCUCHAR:   /* procedural microphone capsule + cradle + stand + record dot */
        rect(&p, 36, 14, 60, 52, 12, GW, LV_OPA_COVER);
        arc(&p, 48, 46, 22, 0, 180, 6, GW, LV_OPA_COVER);
        line(&p, 48, 68, 48, 82, 6, GW, true);
        line(&p, 32, 82, 64, 82, 6, GW, true);
        disc(&p, 76, 20, 7, 0xEF4444, LV_OPA_COVER); break;
    case AB_GLYPH_PATIO:      /* shared yard: four pads */
        rect(&p, 16, 16, 44, 44, 8, GW, LV_OPA_COVER); rect(&p, 52, 16, 80, 44, 8, GW, LV_OPA_50);
        rect(&p, 16, 52, 44, 80, 8, GW, LV_OPA_50); rect(&p, 52, 52, 80, 80, 8, GW, LV_OPA_COVER); break;
    case AB_GLYPH_DESKTOP:    /* laptop */
        rect(&p, 18, 22, 78, 58, 6, GW, LV_OPA_COVER); rect(&p, 24, 28, 72, 52, 4, 0x000000, LV_OPA_COVER);
        rect(&p, 12, 58, 84, 72, 6, GW, LV_OPA_COVER); break;
    case AB_GLYPH_MCP:        /* three linked nodes */
        disc(&p, 28, 56, 12, GW, LV_OPA_COVER); disc(&p, 68, 32, 12, GW, LV_OPA_COVER); disc(&p, 68, 72, 12, GW, LV_OPA_COVER);
        line(&p, 38, 50, 58, 36, 5, GW, true); line(&p, 38, 62, 58, 68, 5, GW, true); break;
    case AB_GLYPH_STORE:      /* shopping bag */
        rect(&p, 22, 34, 74, 82, 10, GW, LV_OPA_COVER);
        arc(&p, 36, 34, 12, 180, 360, 6, GW, LV_OPA_COVER); arc(&p, 60, 34, 12, 180, 360, 6, GW, LV_OPA_COVER); break;
    case AB_GLYPH_GAMES:      /* rounded d-pad */
        rect(&p, 38, 16, 58, 80, 8, GW, LV_OPA_COVER); rect(&p, 16, 38, 80, 58, 8, GW, LV_OPA_COVER);
        disc(&p, 48, 48, 10, 0x000000, LV_OPA_COVER); break;
    case AB_GLYPH_APPROVE:    /* check in a ring */
        arc(&p, 48, 48, 36, 0, 360, 7, GW, LV_OPA_COVER);
        line(&p, 28, 50, 42, 64, 8, GW, true); line(&p, 42, 64, 70, 32, 8, GW, true); break;
    case AB_GLYPH_HUB:        /* missing host: screen with a gap */
        rect(&p, 18, 22, 78, 62, 8, GW, LV_OPA_COVER); rect(&p, 24, 28, 72, 56, 6, 0x000000, LV_OPA_COVER);
        rect(&p, 40, 62, 56, 72, 4, GW, LV_OPA_COVER); line(&p, 28, 40, 68, 40, 5, GW, true); break;
    case AB_GLYPH_SLOT:       /* generic empty cartridge slot, not a console mark */
        rect(&p, 20, 28, 76, 72, 8, GW, LV_OPA_COVER); rect(&p, 28, 36, 68, 64, 6, 0x000000, LV_OPA_COVER);
        rect(&p, 36, 22, 60, 30, 4, GW, LV_OPA_COVER); break;
    case AB_GLYPH_GAUGE:      /* DialKit: open ring with a needle */
        arc(&p, 48, 50, 36, 135, 45, 8, GW, LV_OPA_COVER);
        line(&p, 48, 50, 66, 30, 7, GW, true); disc(&p, 48, 50, 8, GW, LV_OPA_COVER); break;
    case AB_GLYPH_PAIR:       /* three finder squares + modules (our own pairing mark, not a QR) */
        for (int i = 0; i < 3; i++) {
            const int x = (i == 1) ? 54 : 12, y = (i == 2) ? 54 : 12;
            rect(&p, x, y, x + 30, y + 30, 6, GW, LV_OPA_COVER); rect(&p, x + 6, y + 6, x + 24, y + 24, 3, 0x000000, LV_OPA_COVER); rect(&p, x + 11, y + 11, x + 19, y + 19, 2, GW, LV_OPA_COVER);
        }
        rect(&p, 54, 54, 66, 66, 2, GW, LV_OPA_COVER); rect(&p, 72, 54, 84, 66, 2, GW, LV_OPA_COVER); rect(&p, 54, 72, 66, 84, 2, GW, LV_OPA_COVER); rect(&p, 72, 72, 84, 84, 2, GW, LV_OPA_COVER); break;
    case AB_GLYPH_TERMINAL:   /* window with prompt */
        rect(&p, 10, 18, 86, 78, 10, GW, LV_OPA_COVER); rect(&p, 16, 24, 80, 72, 6, 0x000000, LV_OPA_COVER);
        line(&p, 28, 38, 42, 48, 6, GW, true); line(&p, 42, 48, 28, 58, 6, GW, true); line(&p, 48, 60, 66, 60, 6, GW, true); break;
    case AB_GLYPH_BOOK:       /* open book */
        rect(&p, 10, 20, 47, 76, 8, GW, LV_OPA_COVER); rect(&p, 49, 20, 86, 76, 8, GW, LV_OPA_COVER);
        for (int i = 0; i < 3; i++) { line(&p, 18, 36 + i * 12, 40, 36 + i * 12, 4, 0x000000, true); line(&p, 56, 36 + i * 12, 78, 36 + i * 12, 4, 0x000000, true); } break;
    case AB_GLYPH_CHAT:       /* speech bubble */
        rect(&p, 10, 14, 86, 66, 18, GW, LV_OPA_COVER); tri(&p, 26, 62, 26, 84, 46, 64, GW);
        disc(&p, 32, 40, 5, 0x000000, LV_OPA_COVER); disc(&p, 48, 40, 5, 0x000000, LV_OPA_COVER); disc(&p, 64, 40, 5, 0x000000, LV_OPA_COVER); break;
    case AB_GLYPH_HOME:       /* house */
        tri(&p, 48, 10, 8, 46, 88, 46, GW); rect(&p, 18, 44, 78, 84, 6, GW, LV_OPA_COVER); rect(&p, 40, 58, 56, 84, 3, 0x000000, LV_OPA_COVER); break;
    case AB_GLYPH_CALC:       /* 0.8.9: Calculator body + display + 3x3 key dots */
        rect(&p, 20, 10, 76, 86, 10, GW, LV_OPA_COVER);
        rect(&p, 26, 16, 70, 80, 6, 0x000000, LV_OPA_COVER);
        rect(&p, 30, 22, 66, 36, 4, GW, LV_OPA_80);
        for (int r = 0; r < 3; r++) { for (int c = 0; c < 3; c++) { disc(&p, 35 + c * 13, 48 + r * 12, 4, GW, LV_OPA_COVER); } } break;
    case AB_GLYPH_RADAR:      /* 0.8.9: Dragon Radar circle + crosshair + blips */
        arc(&p, 48, 48, 38, 0, 360, 5, GW, LV_OPA_COVER);
        arc(&p, 48, 48, 22, 0, 360, 3, GW, LV_OPA_50);
        line(&p, 12, 48, 84, 48, 2, GW, false); line(&p, 48, 12, 48, 84, 2, GW, false);
        disc(&p, 34, 32, 6, 0xFFD43B, LV_OPA_COVER); disc(&p, 64, 58, 6, 0xFFD43B, LV_OPA_COVER);
        disc(&p, 48, 48, 5, GW, LV_OPA_COVER); break;
    case AB_GLYPH_CHIP:       /* package with pins */
        for (int i = 0; i < 3; i++) { const int o = 32 + i * 16; line(&p, o, 10, o, 26, 5, GW, true); line(&p, o, 70, o, 86, 5, GW, true); line(&p, 10, o, 26, o, 5, GW, true); line(&p, 70, o, 86, o, 5, GW, true); }
        rect(&p, 22, 22, 74, 74, 10, GW, LV_OPA_COVER); rect(&p, 32, 32, 64, 64, 5, 0x000000, LV_OPA_COVER); rect(&p, 40, 40, 56, 56, 3, GW, LV_OPA_COVER); break;
    default:                  /* AB_GLYPH_AGENTS: three heads */
        disc(&p, 26, 40, 13, GW, LV_OPA_60); disc(&p, 70, 40, 13, GW, LV_OPA_60); disc(&p, 48, 34, 16, GW, LV_OPA_COVER);
        rect(&p, 26, 56, 70, 82, 13, GW, LV_OPA_COVER); break;
    }
    end(&p);
}

void ab_icons_init(void)
{
    blank();
    icon_asistente(); icon_ajustes(); icon_reloj();
    for (int i = 0; i < 4; i++) { icon_wifi(i); }
    for (int i = 0; i < 5; i++) { icon_batt(i); }
    for (int g = 0; g < AB_GLYPH_LAZY_FIRST; g++) { glyph(g); }
}
void ab_glyph_ensure(int g)
{
    if (g >= AB_GLYPH_LAZY_FIRST && g < AB_GLYPH_COUNT && !ab_glyph[g].data) { glyph(g); }
}
