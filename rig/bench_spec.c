/* The start-up spectrogram on the target: one v90m_spec_t fed SECONDS of a
 * fixed signal (two tones and noise, made once, integer only), for an
 * instruction count under qemu (`make cost-spec`): the difference of two
 * runs is what those seconds cost one spectrogram, the harness's loop
 * included. It prints the slices filled and a hash of the levels (FNV-1a;
 * the host's and the target's agree).
 *
 *   bench_spec SECONDS        (0..20: the spectrogram is full at 20) */
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>
#include "v90modem.h"

static v90m_spec_t s;
static int16_t sec[8000];

int main(int argc, char **argv)
{
    uint32_t lcg = 12345, h = 2166136261u;
    int32_t p1 = 0, p2 = 0;
    long secs, i, j;
    if (argc != 2 || (secs = atol(argv[1])) < 0 || secs > 20) {
        fprintf(stderr, "usage: bench_spec SECONDS (0..20)\n");
        return 2;
    }
    /* one second: 1800 Hz and 600 Hz triangles (a crude tone with
     * harmonics), and noise, some -15 dBm0 together */
    for (i = 0; i < 8000; i++) {
        int32_t t1, t2;
        lcg = lcg * 1103515245u + 12345u;
        p1 = (p1 + 1800 * 65536 / 8000) & 0xFFFF;
        p2 = (p2 + 600 * 65536 / 8000) & 0xFFFF;
        t1 = (p1 < 32768 ? p1 : 65535 - p1) - 16384;
        t2 = (p2 < 32768 ? p2 : 65535 - p2) - 16384;
        sec[i] = (int16_t)(t1 / 4 + t2 / 8 + (int32_t)((lcg >> 16) & 1023) - 512);
    }
    v90m_spec_init(&s);
    for (j = 0; j < secs; j++)
        for (i = 0; i < 8000; i += 160) v90m_spec_put(&s, sec + i, 160);    /* 20 ms blocks, as a modem's */
    for (i = 0; i < (long)s.n; i++)
        for (j = 0; j < V90M_SPEC_BANDS; j++) h = (h ^ s.lvl[i][j]) * 16777619u;
    printf("%u slices, levels %08" PRIx32 "\n", (unsigned)s.n, h);
    return 0;
}
