/* modem/ecfind: the correlation against the sum written out, and the verdict
 * on an echo that moved, stayed, or is not there, under a far end's signal
 * 25 dB louder; and the hint of a slot the host filled (Will Sowerbutts,
 * voip-fixes 690d636 and 3ebd21f). */
#include "test.h"
#include "../sim/noise.h"
#include "../modem/ecfind.h"

#define N 20000
static ecfind_t f;
static int32_t E[N], Y[N];
static double noise_rms = 4300;  /* the far end's signal, the search's noise */
static int late;                 /* (0.9.0, #32) the history only this much before the search */

static int half(int32_t v) { v >>= 1; return v > 16383 ? 16383 : v < -16383 ? -16383 : v; }

/* the echo at samples later (gain g), a search from sample 2000 on; judged
 * every 1024 samples, as v34dx does */
static int search_h(rng_t *r, int at, double g, int hint, int *d, int *n)
{
    int k, v = ECF_OPEN;
    memset(&f, 0, sizeof f);
    for (k = 0; k < N; k++) E[k] = (int32_t)floor(240 * rng_gauss(r) + 0.5);
    for (k = 0; k < N && v == ECF_OPEN; k++) {
        double y = noise_rms * rng_gauss(r);
        if (k >= at && k - at < N) y += g * E[k - at];
        if (k == 2000) { ecfind_start(&f); if (late) f.from = f.pos - (uint32_t)late; }
        ecfind_put(&f, E[k], (int32_t)floor(y + 0.5));
        if (f.on && f.n > 0 && f.n % 1024 == 0 && f.pos + 1 == f.upto) v = ecfind_verdict(&f, hint, d);
    }
    *n = f.n;
    return v;
}
static int search(rng_t *r, int at, double g, int *d, int *n) { return search_h(r, at, g, 0, d, n); }

int main(void)
{
    static const int at[] = { 160, -160, 80, 75, -89, 3, -3, ECF_SPAN, -ECF_SPAN };
    rng_t r;
    unsigned k, j;
    int lag, d, n, v, moved = 0, wrong = 0, stayed = 0, worst = 0;

    /* every lag, full scale and past it */
    rng_seed(&r, 1);
    memset(&f, 0, sizeof f);
    for (k = 0; k < N; k++) {
        E[k] = (int32_t)(20000 * rng_gauss(&r)); Y[k] = (int32_t)(20000 * rng_gauss(&r));
        if (k == 2345) ecfind_start(&f);
        ecfind_put(&f, E[k], Y[k]);
    }
    CHECK(f.n > 16000 && f.n % ECF_BLK == 0);
    for (lag = 0; lag < ECF_LAGS; lag++) {
        /* the block under way is in the lags done so far */
        unsigned end = f.upto - ECF_BLK + (lag < f.lag && f.lag < ECF_LAGS ? ECF_BLK : 0), from = f.upto - ECF_BLK - (unsigned)f.n;
        int64_t s = 0;
        for (j = from; j < end; j++) s += (int64_t)half(Y[j - ECF_SPAN]) * half(E[j - (unsigned)lag]);
        if (s != f.c[lag]) wrong++;
    }
    CHECK_EQ_I(wrong, 0);

    /* (0.9.0, #32) the history ecfind_keep puts where nothing is searched
     * (halved only), which ecfind_start makes what ecfind_put would have
     * put: from each start on, the same as ecfind_put's on every sample.
     * Three searches, begun at different places of the rings, two stopped
     * (sup34.c's search_stop) and the history kept again between; values
     * whose halves are past an int16 and within one */
    {
        static ecfind_t g;
        long diff = 0, on = 0;
        rng_seed(&r, 3);
        memset(&f, 0, sizeof f); memset(&g, 0, sizeof g);
        for (k = 0; k < N; k++) {
            int32_t e = (int32_t)((k & 1 ? 70000 : 9000) * rng_gauss(&r)), y = (int32_t)((k & 2 ? 120000 : 9000) * rng_gauss(&r));
            if (k == 1500 || k == 7777 || k == 15001) { ecfind_start(&f); ecfind_start(&g); }
            if (k == 5000 || k == 12000) f.on = g.on = 0;
            ecfind_put(&f, e, y);
            if (g.on) ecfind_put(&g, e, y);
            else ecfind_keep(&g, e, y);
            if (!g.on) continue;
            on++;
            if (memcmp(f.e, g.e, sizeof f.e) || memcmp(f.y, g.y, sizeof f.y) || memcmp(f.c, g.c, sizeof f.c) || f.ee != g.ee
                || f.n != g.n || f.pos != g.pos || f.upto != g.upto || f.lag != g.lag) diff++;
        }
        printf("  the history kept where nothing is searched (ecfind_keep), %ld samples searched: %ld differ from ecfind_put's\n", on, diff);
        CHECK_EQ_I(diff, 0); CHECK(on > 10000);
    }

    /* (0.9.0, #32) a history that begins late (from: V.34's search keeps none
     * in good data, sup34.h): a lag whose block of the estimate would begin
     * before from is left out of that block, every other block summed as
     * ever; then every move below found as with all of it, from the 400
     * samples (160 symbols) V.34's error watch leaves before a search */
    {
        long wrong2 = 0, left = 0;
        unsigned u;
        rng_seed(&r, 4);
        memset(&f, 0, sizeof f);
        for (k = 0; k < N; k++) {
            E[k] = (int32_t)(20000 * rng_gauss(&r)); Y[k] = (int32_t)(20000 * rng_gauss(&r));
            if (k == 2345) { ecfind_start(&f); f.from = 2345 - 400; }
            ecfind_put(&f, E[k], Y[k]);
            if (f.on && f.n >= 2048 && f.lag == ECF_LAGS) break;      /* a block just done */
        }
        for (lag = 0; lag < ECF_LAGS; lag++) {
            int64_t s = 0;
            for (u = f.upto - ECF_BLK - (unsigned)f.n; u < f.upto - ECF_BLK; u += ECF_BLK) {
                if ((int)(u - (unsigned)lag) < 2345 - 400) { left++; continue; }
                for (j = u; j < u + ECF_BLK; j++) s += (int64_t)half(Y[j - ECF_SPAN]) * half(E[j - (unsigned)lag]);
            }
            if (s != f.c[lag]) wrong2++;
        }
        printf("  a history from 400 samples before the search: %ld lag blocks left out, %ld lags' sums wrong\n", left, wrong2);
        CHECK_EQ_I(wrong2, 0); CHECK(left > 0);
        moved = 0; late = 400;
        rng_seed(&r, 2);
        for (k = 0; k < sizeof at / sizeof at[0]; k++) {
            v = search(&r, at[k], 1.0, &d, &n);
            if (v == ECF_MOVED && d == at[k]) moved++;
            printf("  echo %+d samples, the history from 400 samples before: %s %+d after %d samples\n", at[k], v == ECF_MOVED ? "moved" : v == ECF_STAYED ? "stayed" : "open", d, n);
        }
        CHECK_EQ_I(moved, (int)(sizeof at / sizeof at[0]));
        late = 0; moved = 0;
    }

    /* moved: found, to the sample */
    rng_seed(&r, 2);
    for (k = 0; k < sizeof at / sizeof at[0]; k++) {
        v = search(&r, at[k], 1.0, &d, &n);
        if (v == ECF_MOVED && d == at[k]) moved++;
        if (n > worst) worst = n;
        printf("  echo %+d samples: %s %+d after %d samples\n", at[k], v == ECF_MOVED ? "moved" : v == ECF_STAYED ? "stayed" : "open", d, n);
    }
    CHECK_EQ_I(moved, (int)(sizeof at / sizeof at[0])); CHECK(worst <= 16384);
    /* stayed */
    for (k = 0; k < 10; k++) if (search(&r, 0, 1.0, &d, &n) == ECF_STAYED) stayed++;
    CHECK_EQ_I(stayed, 10);
    /* none there, or one three times as loud as the canceller's: neither */
    CHECK_EQ_I(search(&r, 0, 0, &d, &n), ECF_OPEN);
    CHECK_EQ_I(search(&r, 100, 3.0, &d, &n), ECF_OPEN);
    /* two echoes alike: which of them is not for it to say */
    memset(&f, 0, sizeof f);
    for (k = 0, v = ECF_OPEN; k < N && v == ECF_OPEN; k++) {
        double y = 1000 * rng_gauss(&r) + (k >= 200 ? E[k - 200] + E[k - 60] : 0);
        if (k == 2000) ecfind_start(&f);
        ecfind_put(&f, E[k], (int32_t)floor(y + 0.5));
        if (f.on && f.n > 0 && f.n % 1024 == 0 && f.pos + 1 == f.upto) v = ecfind_verdict(&f, 0, &d);
    }
    CHECK_EQ_I(v, ECF_OPEN);
    {
        static const double gs[] = { 6000, 8000, 10000 };
        for (k = 0; k < sizeof gs / sizeof gs[0]; k++) {
            int s, h0 = 0, h1 = 0, w = 0, dd, nn;
            noise_rms = gs[k];
            for (s = 0; s < 10; s++) {
                rng_seed(&r, 100 + s); if (search(&r, 160, 1.0, &dd, &nn) == ECF_MOVED && dd == 160) h0++;
                rng_seed(&r, 100 + s); if (search_h(&r, 160, 1.0, 160, &dd, &nn) == ECF_MOVED && dd == 160) h1++;
                rng_seed(&r, 100 + s); if (search_h(&r, 0, 1.0, 160, &dd, &nn) == ECF_MOVED) w++;
            }
            printf("  echo +160 under a far end of %.0f rms, 10 tries: found %d, with the hint (3ebd21f) %d; hinted where it stayed: moved %d\n", gs[k], h0, h1, w);
            CHECK(h1 >= h0); CHECK_EQ_I(w, 0);
            if (gs[k] == 8000) CHECK(h1 > h0 + 3);
        }
        noise_rms = 4300;
    }
    T_REPORT("ecfind");
}
