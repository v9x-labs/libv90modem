/* v90d/vfc: the 3429-baud modulator against the spec's reference waveform
 * of vfc_p9 (vfc_ref_ans2p9.s16: the answerer's sequence 2 through E, then
 * 14000 data symbols, the waveform the Courier accepted; vfc_impl_spec.md
 * 5.1, 7.6, 11), built from the vectors' quadrants (part C2) and points
 * (vfc_data14400_p9.txt). Integer output: its checksum is golden. */
#include "test.h"
#include "tv.h"
#include "vfc_priv.h"

/* the reference's error, dB below its power; and the samples' checksum */
static double compare(const int16_t *got, const int16_t *ref, int n, uint32_t *sum)
{
    double e = 0, p = 0;
    int i;
    *sum = 2166136261u;
    for (i = 0; i < n; i++) {
        double d = (double)got[i] - ref[i];
        e += d * d; p += (double)ref[i] * ref[i];
        *sum = (*sum ^ (uint16_t)got[i]) * 16777619u;
    }
    return 10 * log10(e / p + 1e-30);
}

static void test_ans2p9(void)
{
    static uint8_t q[3000];
    static vfc_pt_t pts[7000];
    int16_t *ref, *got;
    int nref = tv_raw("vfc_ref_ans2p9.s16", &ref), nq = tv_quads("C2", q, 3000);
    int np = tv_points("vfc_data14400_p9.txt", pts, 7000), n, k = 0, peak = 0;
    vfc_mod_t m;
    uint32_t sum;
    double db;
    printf("modulator: vfc_p9's sequence 2, E and 14000 data symbols\n");
    CHECK_EQ_I(nq, 2267); CHECK_EQ_I(np, 6840); CHECK_EQ_I(nref, 37998);
    CHECK_EQ_I(q[2266], 1);     /* the last E symbol: qE = 1, so data at rot 3 (spec 7.6) */
    got = malloc((size_t)nref * sizeof *got);
    vfc_mod_init(&m, 4096);
    for (n = 0; n < nref; n++) {
        while (vfc_mod_want(&m) && k < nq + 14000) {
            if (k < nq) vfc_mod_push_q(&m, q[k]);
            else vfc_mod_push_pt(&m, VFC_R14400, pts[(k - nq) % np], 3);
            k++;
        }
        got[n] = vfc_mod_out(&m);
        if (abs(got[n]) > peak) peak = abs(got[n]);
    }
    db = compare(got, ref, nref, &sum);
    printf("  error %.1f dB under the reference, peak %d, checksum %08lx\n", db, peak, (unsigned long)sum);
    CHECK(db < -60);
    CHECK_EQ_I(k, nq + 14000);
    /* the training part alone, and the data part alone */
    db = compare(got, ref, 20 + 7 * 1500 / 3, &sum);
    CHECK(db < -60);
    db = compare(got + 6000, ref + 6000, nref - 6000, &sum);
    CHECK(db < -60);
    free(ref); free(got);
}

/* the gain: half of 4096 halves every sample (within the rounding) */
static void test_gain(void)
{
    vfc_mod_t a, b;
    int n, bad = 0;
    printf("modulator: gain\n");
    vfc_mod_init(&a, 4096); vfc_mod_init(&b, 2048);
    for (n = 0; n < 2000; n++) {
        int16_t ya, yb;
        if (vfc_mod_want(&a)) { vfc_mod_push_q(&a, (unsigned)n); vfc_mod_push_q(&b, (unsigned)n); }
        ya = vfc_mod_out(&a); yb = vfc_mod_out(&b);
        bad += abs(ya - 2 * yb) > 2;
    }
    CHECK_EQ_I(bad, 0);
}

int main(void)
{
    test_ans2p9();
    test_gain();
    T_REPORT("vfc test_mod");
}
