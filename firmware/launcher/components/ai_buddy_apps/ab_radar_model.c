/* ai-buddy 0.8.9: pure-C Dragon Radar 3-mode model. Project code. */
#include "ab_radar_model.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const float kPi = 3.14159265f;
static const float kDegToRad = 0.0174532925f;
static const float kSweepDps = 96.0f;       /* 3.75 s per full 360-deg revolution */
static const float kGyroDeadDps = 3.0f;     /* ignore stationary IMU bias drift */
static const uint32_t kPingCooldownMs = 650u;

static uint32_t fnv1a_bytes(const uint8_t *data, size_t len)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < len; i++) {
        h ^= (uint32_t)data[i];
        h *= 16777619u;
    }
    return h;
}

static uint32_t fnv1a_str(const char *s)
{
    if (!s) { return 0u; }
    return fnv1a_bytes((const uint8_t *)s, strlen(s));
}

static float wrap360(float deg)
{
    while (deg >= 360.0f) { deg -= 360.0f; }
    while (deg < 0.0f) { deg += 360.0f; }
    return deg;
}

static void copy_str(char *dst, size_t dst_sz, const char *src)
{
    if (!dst || dst_sz == 0) { return; }
    if (!src) { dst[0] = '\0'; return; }
    size_t n = strlen(src);
    if (n >= dst_sz) { n = dst_sz - 1; }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

float ab_radar_zoom_scale(uint8_t zoom)
{
    switch (zoom % 3u) {
    case 1: return 2.0f;
    case 2: return 4.0f;
    default: return 1.0f;
    }
}

void ab_radar_init(ab_radar_t *r, uint8_t mode, uint8_t zoom)
{
    if (!r) { return; }
    memset(r, 0, sizeof(*r));
    r->mode = (mode < AB_RADAR_MODE_COUNT) ? mode : (uint8_t)AB_RADAR_MODE_AGENTS;
    r->zoom = (uint8_t)(zoom % 3u);
    r->selected_idx = -1;
}

void ab_radar_set_mode(ab_radar_t *r, uint8_t mode)
{
    if (!r) { return; }
    r->mode = (mode < AB_RADAR_MODE_COUNT) ? mode : (uint8_t)AB_RADAR_MODE_AGENTS;
    r->selected_idx = (r->blip_count > 0) ? 0 : -1;
}

void ab_radar_next_mode(ab_radar_t *r)
{
    if (!r) { return; }
    r->mode = (uint8_t)((r->mode + 1u) % (uint8_t)AB_RADAR_MODE_COUNT);
    r->selected_idx = -1;
}

void ab_radar_next_zoom(ab_radar_t *r)
{
    if (!r) { return; }
    r->zoom = (uint8_t)((r->zoom + 1u) % 3u);
}

void ab_radar_next_target(ab_radar_t *r)
{
    if (!r) { return; }
    if (r->blip_count <= 0) { r->selected_idx = -1; return; }
    r->selected_idx = (r->selected_idx + 1) % r->blip_count;
}

/* Check whether sweep advancing from prev_deg to cur_deg (mod 360) crossed target_deg. */
static bool angle_crossed(float prev_deg, float cur_deg, float target_deg)
{
    const float span = wrap360(cur_deg - prev_deg);
    if (span <= 0.001f || span > 180.0f) { return false; }
    const float rel = wrap360(target_deg - prev_deg);
    return rel <= span;
}

bool ab_radar_tick(ab_radar_t *r, uint32_t dt_ms, float gyro_z_dps)
{
    if (!r) { return false; }
    if (dt_ms > 250u) { dt_ms = 250u; }
    const float dt = (float)dt_ms * 0.001f;
    r->elapsed_ms += dt_ms;

    if (fabsf(gyro_z_dps) >= kGyroDeadDps) {
        r->heading_deg = wrap360(r->heading_deg + gyro_z_dps * dt);
    }

    const float prev_sweep = r->sweep_deg;
    r->sweep_deg = wrap360(r->sweep_deg + kSweepDps * dt);

    bool crossed_any = false;
    for (int i = 0; i < r->blip_count && i < AB_RADAR_MAX_BLIPS; i++) {
        if (!r->blips[i].active) { continue; }
        /* Bearing in radar-screen coordinates (0 deg = up/north, clockwise). */
        const float world_rad = atan2f(r->blips[i].norm_x, -r->blips[i].norm_y);
        const float screen_deg = wrap360(world_rad / kDegToRad - r->heading_deg);
        if (angle_crossed(prev_sweep, r->sweep_deg, screen_deg)) {
            r->last_blip_ping_ms[i] = r->elapsed_ms;
            crossed_any = true;
        }
    }

    if (crossed_any && (r->last_ping_ms == 0u || (r->elapsed_ms - r->last_ping_ms) >= kPingCooldownMs)) {
        r->last_ping_ms = r->elapsed_ms;
        return true;
    }
    return false;
}

bool ab_radar_project(const ab_radar_t *r, int idx, int cx, int cy, int radius_px,
                      int *out_x, int *out_y, bool *out_clamped)
{
    if (!r || idx < 0 || idx >= r->blip_count || idx >= AB_RADAR_MAX_BLIPS) { return false; }
    const ab_radar_blip_t *b = &r->blips[idx];
    if (!b->active || radius_px <= 12) { return false; }

    const float rad = -r->heading_deg * kDegToRad;
    const float cs = cosf(rad);
    const float sn = sinf(rad);
    const float scale = ab_radar_zoom_scale(r->zoom);

    float rx = (b->norm_x * cs - b->norm_y * sn) * scale;
    float ry = (b->norm_x * sn + b->norm_y * cs) * scale;

    const float max_r = (float)(radius_px - 10);
    float px = rx * max_r;
    float py = ry * max_r;
    const float dist = sqrtf(px * px + py * py);
    bool clamped = false;
    if (dist > max_r && dist > 0.001f) {
        const float k = max_r / dist;
        px *= k;
        py *= k;
        clamped = true;
    }

    if (out_x) { *out_x = cx + (int)lroundf(px); }
    if (out_y) { *out_y = cy + (int)lroundf(py); }
    if (out_clamped) { *out_clamped = clamped; }
    return true;
}

float ab_radar_bssid_angle_deg(const uint8_t bssid[6], const char *ssid)
{
    bool any = false;
    if (bssid) {
        for (int i = 0; i < 6; i++) {
            if (bssid[i] != 0) { any = true; break; }
        }
    }
    uint32_t h = any ? fnv1a_bytes(bssid, 6) : fnv1a_str(ssid ? ssid : "");
    return (float)(h % 3600u) * 0.1f;
}

float ab_radar_rssi_to_dist(int8_t rssi)
{
    /* -30 dBm (very close) -> 0.15, -95 dBm (far) -> 0.92 */
    float r = (float)rssi;
    if (r > -30.0f) { r = -30.0f; }
    if (r < -95.0f) { r = -95.0f; }
    const float t = (-30.0f - r) / 65.0f;
    return 0.15f + t * 0.77f;
}

static void clear_blips(ab_radar_t *r)
{
    memset(r->blips, 0, sizeof(r->blips));
    memset(r->last_blip_ping_ms, 0, sizeof(r->last_blip_ping_ms));
    r->blip_count = 0;
    r->selected_idx = -1;
}

void ab_radar_load_agents(ab_radar_t *r, const ab_radar_agent_in_t *agents, int n)
{
    if (!r) { return; }
    clear_blips(r);
    if (!agents || n <= 0) { return; }

    for (int i = 0; i < n && r->blip_count < AB_RADAR_MAX_BLIPS; i++) {
        const ab_radar_agent_in_t *a = &agents[i];
        const char *key = (a->id && a->id[0]) ? a->id : (a->name ? a->name : "agent");
        const uint32_t h = fnv1a_str(key);
        const float deg = (float)(h % 360u);
        const float jitter = ((float)((h >> 8) & 0xFFu) / 255.0f) * 0.14f;

        float dist = 0.74f + jitter;
        uint8_t prio = 0u;
        const char *st = "idle";
        if (a->unread > 0 || a->presence == 3u) {
            dist = 0.20f + jitter * 0.7f;
            prio = 2u;
            st = (a->unread > 0) ? "DM" : "wait";
        } else if (a->presence == 2u || a->live_mac) {
            dist = 0.38f + jitter;
            prio = 2u;
            st = a->presence == 2u ? "busy" : "live";
        } else if (a->presence == 1u) {
            dist = 0.58f + jitter;
            prio = 1u;
            st = "idle";
        }

        ab_radar_blip_t *b = &r->blips[r->blip_count++];
        copy_str(b->label, sizeof(b->label), (a->name && a->name[0]) ? a->name : key);
        if (a->unread > 0) {
            snprintf(b->detail, sizeof(b->detail), "%s (%d)", st, a->unread);
        } else {
            copy_str(b->detail, sizeof(b->detail), st);
        }
        const float rad = deg * kDegToRad;
        b->norm_x = sinf(rad) * dist;
        b->norm_y = -cosf(rad) * dist;
        b->priority = prio;
        b->stars = 0u;
        b->active = true;
    }
    if (r->blip_count > 0) { r->selected_idx = 0; }
}

void ab_radar_load_wifi(ab_radar_t *r, const ab_radar_wifi_in_t *aps, int n)
{
    if (!r) { return; }
    clear_blips(r);
    if (!aps || n <= 0) { return; }

    for (int i = 0; i < n && r->blip_count < AB_RADAR_MAX_BLIPS; i++) {
        const ab_radar_wifi_in_t *ap = &aps[i];
        const char *name = (ap->ssid && ap->ssid[0]) ? ap->ssid : "<hidden>";
        const float deg = ab_radar_bssid_angle_deg(ap->bssid, name);
        const float dist = ab_radar_rssi_to_dist(ap->rssi);
        const float rad = deg * kDegToRad;

        ab_radar_blip_t *b = &r->blips[r->blip_count++];
        copy_str(b->label, sizeof(b->label), name);
        snprintf(b->detail, sizeof(b->detail), "%d dBm ch%u", (int)ap->rssi, (unsigned)ap->channel);
        b->norm_x = sinf(rad) * dist;
        b->norm_y = -cosf(rad) * dist;
        b->priority = (ap->rssi >= -55) ? 2u : (ap->rssi >= -75 ? 1u : 0u);
        b->stars = 0u;
        b->active = true;
    }
    if (r->blip_count > 0) { r->selected_idx = 0; }
}

void ab_radar_load_default_waypoints(ab_radar_t *r)
{
    if (!r) { return; }
    clear_blips(r);
    /* Authentic 7 Dragon Balls spread across bearings and ranges (km). */
    static const struct { uint8_t stars; float deg; float dist_norm; float km; } kBalls[7] = {
        {1,  28.0f, 0.34f, 0.8f},
        {2,  82.0f, 0.62f, 2.4f},
        {3, 144.0f, 0.48f, 1.5f},
        {4, 198.0f, 0.24f, 0.4f},
        {5, 246.0f, 0.78f, 4.1f},
        {6, 298.0f, 0.56f, 1.9f},
        {7, 336.0f, 0.86f, 5.2f},
    };
    for (int i = 0; i < 7; i++) {
        ab_radar_blip_t *b = &r->blips[r->blip_count++];
        snprintf(b->label, sizeof(b->label), "%u-Star Ball", (unsigned)kBalls[i].stars);
        snprintf(b->detail, sizeof(b->detail), "%.1f km · %u deg", kBalls[i].km, (unsigned)kBalls[i].deg);
        const float rad = kBalls[i].deg * kDegToRad;
        b->norm_x = sinf(rad) * kBalls[i].dist_norm;
        b->norm_y = -cosf(rad) * kBalls[i].dist_norm;
        b->priority = 2u;
        b->stars = kBalls[i].stars;
        b->active = true;
    }
    r->selected_idx = 3; /* default highlight: 4-Star Ball */
}

int ab_radar_parse_waypoints(ab_radar_t *r, const char *spec)
{
    if (!r || !spec || !spec[0]) { return 0; }
    ab_radar_blip_t parsed[7];
    memset(parsed, 0, sizeof(parsed));
    int count = 0;

    const char *p = spec;
    while (*p && count < 7) {
        while (*p == ' ' || *p == ';') { p++; }
        if (!*p) { break; }
        const char *semi = strchr(p, ';');
        size_t seg_len = semi ? (size_t)(semi - p) : strlen(p);
        if (seg_len > 0 && seg_len < 64) {
            char seg[64];
            memcpy(seg, p, seg_len);
            seg[seg_len] = '\0';

            char *c1 = strchr(seg, ',');
            char *c2 = c1 ? strchr(c1 + 1, ',') : NULL;
            if (c1 && c2) {
                *c1 = '\0';
                *c2 = '\0';
                const char *name = seg;
                char *end1 = NULL, *end2 = NULL;
                float deg = strtof(c1 + 1, &end1);
                float km = strtof(c2 + 1, &end2);
                if (name[0] && end1 != c1 + 1 && end2 != c2 + 1 && isfinite(deg) && isfinite(km) && km >= 0.0f) {
                    deg = wrap360(deg);
                    float dist = km / 6.0f;
                    if (dist < 0.14f) { dist = 0.14f; }
                    if (dist > 0.90f) { dist = 0.90f; }
                    const float rad = deg * kDegToRad;
                    ab_radar_blip_t *b = &parsed[count];
                    copy_str(b->label, sizeof(b->label), name);
                    snprintf(b->detail, sizeof(b->detail), "%.1f km", km);
                    b->norm_x = sinf(rad) * dist;
                    b->norm_y = -cosf(rad) * dist;
                    b->priority = 2u;
                    b->stars = (uint8_t)(count + 1);
                    b->active = true;
                    count++;
                }
            }
        }
        p = semi ? semi + 1 : p + seg_len;
    }

    if (count > 0) {
        clear_blips(r);
        for (int i = 0; i < count; i++) {
            r->blips[i] = parsed[i];
        }
        r->blip_count = count;
        r->selected_idx = 0;
    }
    (void)kPi;
    return count;
}
