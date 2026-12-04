/* host test for the Música synth: lengths, clipping, end-of-tune, writes WAVs to /tmp for listening */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ab_music.h"
static void wav(const char *fn, const int16_t *d, int n)
{
    FILE *f = fopen(fn, "wb"); int br = 32000, ds = n * 2, rs = 36 + ds; short a = 1, ch = 1, ba = 2, bps = 16; int sr = 16000, sc = 16;
    fwrite("RIFF", 1, 4, f); fwrite(&rs, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&sc, 4, 1, f); fwrite(&a, 2, 1, f); fwrite(&ch, 2, 1, f);
    fwrite(&sr, 4, 1, f); fwrite(&br, 4, 1, f); fwrite(&ba, 2, 1, f); fwrite(&bps, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&ds, 4, 1, f); fwrite(d, 2, n, f); fclose(f);
}
int main(void)
{
    int fail = 0;
    for (int i = 0; i < ab_music_count(); i++) {
        const int ms = ab_music_tune_ms(i), n = ms * 16 + 3200;
        int16_t *b = malloc(n * 2); int peak = 0, end = -1;
        for (int p = 0; p < n; p += 320) { bool more = ab_music_render(i, p, b + p, (n - p) < 320 ? n - p : 320); if (!more && end < 0) end = p; }
        for (int k = 0; k < n; k++) { int v = abs(b[k]); if (v > peak) peak = v; }
        /* rendering from an arbitrary offset must match the continuous render */
        int16_t c[320]; ab_music_render(i, 12345, c, 320); int same = !memcmp(c, b + 12345, sizeof c);
        char fn[64]; snprintf(fn, sizeof fn, "/tmp/ab_music_%d.wav", i); wav(fn, b, n);
        printf("%-22s %5d ms  peak %5d  end@%d ms  seek %s\n", ab_music_tune(i)->title, ms, peak, end / 16, same ? "ok" : "BAD");
        if (peak < 3000 || peak > 32000 || end < 0 || end / 16 < ms - 30 || !same) fail = 1;
        free(b);
    }
    printf(fail ? "FAIL\n" : "PASS\n"); return fail;
}
