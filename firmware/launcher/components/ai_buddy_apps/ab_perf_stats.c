/* ai-buddy 0.5.9-e: AbPerf v2 window statistics (see ab_perf_stats.h). */
#include <string.h>
#include "ab_perf_stats.h"

void ab_perf_series_reset(ab_perf_series_t *s) { s->n = 0; s->dropped = 0; }
void ab_perf_series_add(ab_perf_series_t *s, uint32_t x)
{
    if (s->n < AB_PERF_WIN) { s->v[s->n++] = x; } else { s->dropped++; }
}
uint32_t ab_perf_series_avg(const ab_perf_series_t *s)
{
    if (!s->n) { return 0; }
    uint64_t t = 0;
    for (int i = 0; i < s->n; i++) { t += s->v[i]; }
    return (uint32_t)(t / s->n);
}
uint32_t ab_perf_series_pct(const ab_perf_series_t *s, int pct)
{
    if (!s->n) { return 0; }
    if (pct < 1) { pct = 1; } else if (pct > 100) { pct = 100; }
    uint32_t a[AB_PERF_WIN];
    const int n = s->n;
    memcpy(a, s->v, (size_t)n * sizeof a[0]);
    for (int i = 1; i < n; i++) { const uint32_t x = a[i]; int j = i - 1; while (j >= 0 && a[j] > x) { a[j + 1] = a[j]; j--; } a[j + 1] = x; }   /* n <= 128, once per 3 s */
    int rank = (pct * n + 99) / 100;   /* nearest rank, ceil(p/100 * n) */
    if (rank < 1) { rank = 1; }
    return a[rank - 1];
}
bool ab_perf_ok30(uint32_t df_avg_us, uint32_t df_p95_us, uint32_t int_min_bytes)
{
    return df_avg_us <= 33000u && df_p95_us <= 38000u && int_min_bytes >= 45u * 1024u;
}
