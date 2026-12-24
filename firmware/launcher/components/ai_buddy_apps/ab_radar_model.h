/* ai-buddy 0.8.9: pure-C Dragon Radar 3-mode model (host-testable, zero LVGL/ESP-IDF deps). */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define AB_RADAR_MAX_BLIPS 12
#define AB_RADAR_LABEL_MAX 24
#define AB_RADAR_DETAIL_MAX 24

typedef enum {
    AB_RADAR_MODE_AGENTS = 0,
    AB_RADAR_MODE_WIFI = 1,
    AB_RADAR_MODE_WAYPOINTS = 2,
    AB_RADAR_MODE_COUNT = 3,
} ab_radar_mode_t;

typedef struct {
    char label[AB_RADAR_LABEL_MAX];
    char detail[AB_RADAR_DETAIL_MAX];
    float norm_x;       /* normalized world X in [-1.0, 1.0] at 1x zoom */
    float norm_y;       /* normalized world Y in [-1.0, 1.0] at 1x zoom (negative = north/up) */
    uint8_t priority;   /* 0=low, 1=normal, 2=urgent/dragon-ball */
    uint8_t stars;      /* 1..7 for Dragon Ball waypoints, 0 otherwise */
    bool active;
} ab_radar_blip_t;

typedef struct {
    const char *id;
    const char *name;
    uint8_t presence;   /* 0=unknown, 1=idle, 2=busy, 3=wait */
    int unread;
    bool live_mac;
} ab_radar_agent_in_t;

typedef struct {
    const char *ssid;
    uint8_t bssid[6];
    int8_t rssi;
    uint8_t channel;
    bool secure;
} ab_radar_wifi_in_t;

typedef struct {
    uint8_t mode;            /* ab_radar_mode_t */
    uint8_t zoom;            /* 0=1x, 1=2x, 2=4x */
    float heading_deg;       /* [0, 360) rotated by gyro Z */
    float sweep_deg;         /* [0, 360) continuous sonar sweep */
    uint32_t elapsed_ms;     /* total elapsed time for pulse animations */
    uint32_t last_ping_ms;   /* cooldown guard for sonar ping SFX */
    uint32_t last_blip_ping_ms[AB_RADAR_MAX_BLIPS];
    int selected_idx;        /* -1 if none, else 0..blip_count-1 */
    int blip_count;
    ab_radar_blip_t blips[AB_RADAR_MAX_BLIPS];
} ab_radar_t;

void ab_radar_init(ab_radar_t *r, uint8_t mode, uint8_t zoom);
void ab_radar_set_mode(ab_radar_t *r, uint8_t mode);
void ab_radar_next_mode(ab_radar_t *r);
void ab_radar_next_zoom(ab_radar_t *r);
void ab_radar_next_target(ab_radar_t *r);
float ab_radar_zoom_scale(uint8_t zoom);

/* Advance sweep and gyro heading. Returns true when a sonar ping SFX should trigger. */
bool ab_radar_tick(ab_radar_t *r, uint32_t dt_ms, float gyro_z_dps);

/* Project blip[idx] into screen coordinates around (cx, cy) within radius_px.
 * Returns false if idx is invalid or inactive. */
bool ab_radar_project(const ab_radar_t *r, int idx, int cx, int cy, int radius_px,
                      int *out_x, int *out_y, bool *out_clamped);

/* Deterministic helpers for Wi-Fi RSSI mode. */
float ab_radar_bssid_angle_deg(const uint8_t bssid[6], const char *ssid);
float ab_radar_rssi_to_dist(int8_t rssi);

/* Mode loaders. */
void ab_radar_load_agents(ab_radar_t *r, const ab_radar_agent_in_t *agents, int n);
void ab_radar_load_wifi(ab_radar_t *r, const ab_radar_wifi_in_t *aps, int n);
void ab_radar_load_default_waypoints(ab_radar_t *r);

/* Parse semicolon-separated waypoints: "Name,bearing_deg,dist_km;..." (max 7).
 * Returns number of valid waypoints loaded (0 if empty/malformed). */
int ab_radar_parse_waypoints(ab_radar_t *r, const char *spec);

#ifdef __cplusplus
}
#endif
