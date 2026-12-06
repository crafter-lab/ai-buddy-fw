/* ai-buddy 0.5.9-e: AbPerf v2 window statistics (#69). Pure C, host-tested (tests/perf/t_perf.c).
 * One window = up to AB_PERF_WIN samples per series (3 s of 30 fps = 90). */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
#define AB_PERF_WIN 128
typedef struct { uint32_t v[AB_PERF_WIN]; uint16_t n; uint32_t dropped; } ab_perf_series_t;
void ab_perf_series_reset(ab_perf_series_t *s);
void ab_perf_series_add(ab_perf_series_t *s, uint32_t x);       /* beyond AB_PERF_WIN samples only counts them as dropped */
uint32_t ab_perf_series_pct(const ab_perf_series_t *s, int pct); /* nearest-rank percentile (pct 1..100); 0 when empty */
uint32_t ab_perf_series_avg(const ab_perf_series_t *s);
/* #69 verdict: draw+flush average <= 33 ms, its p95 <= 38 ms, lowest internal heap >= 45 KB */
bool ab_perf_ok30(uint32_t df_avg_us, uint32_t df_p95_us, uint32_t int_min_bytes);
#ifdef __cplusplus
}
#endif
