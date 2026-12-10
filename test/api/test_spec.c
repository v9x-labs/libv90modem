/* The start-up spectrogram (v90m_spec_*) through the public API: tones land
 * in their band at the level the window's arithmetic says (a double
 * reference of the same transform), silence stays at the floor, a frozen
 * or full one takes nothing, the record round-trips, and a modem attached
 * to two of them feeds exactly the samples before its own data mode (or
 * its end), then freezes them itself and feeds nothing more. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "v90modem.h"
#include "test.h"

#define PI 3.14159265358979323846

/* ---- the reference: the same transform in double ---- */
/* the levels (as unrounded bytes) of the slice ending with sample `end`
 * (exclusive) of x, zeros before x[0] */
static void ref_slice(const int16_t *x, long end, double out[V90M_SPEC_BANDS])
{
    double re[128], im[128];
    int k, n;
    for (k = 0; k < 128; k++) {
        re[k] = im[k] = 0;
        for (n = 0; n < 256; n++) {
            long i = end - 256 + n;
            double v = i >= 0 ? x[i] : 0, w = 0.5 * (1 - cos(2 * PI * n / 256));
            re[k] += v * w * cos(2 * PI * k * n / 256);
            im[k] -= v * w * sin(2 * PI * k * n / 256);
        }
    }
    for (k = 0; k < V90M_SPEC_BANDS; k++) {
        double p = re[2 * k] * re[2 * k] + im[2 * k] * im[2 * k] + re[2 * k + 1] * re[2 * k + 1] + im[2 * k + 1] * im[2 * k + 1];
        /* 2 (dBm0 + 100): the band's share of the power (x 16 / (3 N^2)) against 15770^2 */
        double b = p > 0 ? 2 * (10 * log10(p * 16 / (3.0 * 256 * 256) / (15770.0 * 15770.0)) + 100) : -1e9;
        out[k] = b < 0 ? 0 : b > 200 ? 200 : b;
    }
}

static int16_t sig[8000 * 26];
static v90m_spec_t sp, sp2;

static void tone(double f, double dbm0, long n)
{
    double a = 15770.0 * sqrt(2.0) * pow(10, dbm0 / 20);
    long i;
    for (i = 0; i < n; i++) sig[i] = (int16_t)lrint(a * sin(2 * PI * f * i / 8000 + 0.3));
}

/* a tone at f, dBm0: its strongest band, its level against the reference
 * and against the tone's, and the bands around it */
static void tone_case(double f, double dbm0)
{
    double ref[V90M_SPEC_BANDS];
    const int j = 20;                       /* a slice well inside the tone */
    const uint8_t *l;
    int b, peak = 0, want = (int)floor((f + 15.625) / 62.5), worst = 0, d;
    tone(f, dbm0, 8000);
    v90m_spec_init(&sp);
    v90m_spec_put(&sp, sig, 8000);
    CHECK_EQ_I(sp.n, 50);
    l = sp.lvl[j];
    ref_slice(sig, 160L * (j + 1), ref);
    for (b = 1; b < V90M_SPEC_BANDS; b++) if (l[b] > l[peak]) peak = b;
    /* every band within 80 dB of the peak: within 1 dB (2 steps) of the
     * reference; below that, at least 75 dB under the peak */
    for (b = 0; b < V90M_SPEC_BANDS; b++) {
        if (ref[b] >= ref[want] - 160) {
            d = (int)lrint(fabs(l[b] - ref[b]) * 10);
            if (d > worst) worst = d;
            CHECK(fabs(l[b] - ref[b]) <= 2);
        } else CHECK(l[b] + 150 <= l[peak]);
    }
    printf("%4.0f Hz %3.0f dBm0: band %2d (want %2d) %3d = %+5.1f dBm0, the tone %+5.1f dB, the reference %+4.1f steps;"
           " bands -2..+2: %3d %3d %3d %3d %3d; worst within 80 dB %.1f steps\n",
           f, dbm0, peak, want, l[peak], (l[peak] - 200) / 2.0, (l[peak] - 200) / 2.0 - dbm0, l[peak] - ref[peak],
           l[peak - 2], l[peak - 1], l[peak], l[peak + 1], l[peak + 2], worst / 10.0);
    CHECK_EQ_I(peak, want);
    /* the tone's own level: the window's share of it in one band, 0.2 to
     * 3 dB under it */
    CHECK(l[peak] <= 200 + 2 * dbm0 + 1 && l[peak] >= 200 + 2 * dbm0 - 6);
    /* the neighbours: 1 dB lower at least next to it (1800 Hz sits near
     * the edge of 28 and 29), 25 dB two bands away, 40 dB further */
    for (b = 0; b < V90M_SPEC_BANDS; b++) {
        d = b > peak ? b - peak : peak - b;
        if (d == 1) CHECK(l[b] + 2 <= l[peak]);
        else if (d == 2) CHECK(l[b] + 50 <= l[peak]);
        else if (d > 2) CHECK(l[b] + 80 <= l[peak]);
    }
    /* every slice from the window's second on reads the same within a step */
    for (b = 2; b < 50; b++) CHECK(abs((int)sp.lvl[b][peak] - (int)l[peak]) <= 1);
}

static void host_cases(void)
{
    static const double fs[] = { 500, 1800, 2100, 3000 }, ls[] = { -10, -30 };
    static uint8_t buf[V90M_SPEC_HDR + V90M_SPEC_SLICES * V90M_SPEC_BANDS + 8];
    unsigned i, k;
    size_t need;
    int ok;

    CHECK_EQ_I(sizeof(v90m_spec_t), 65552);
    CHECK_EQ_I(V90M_SPEC_SLICES, 1000);
    for (i = 0; i < 4; i++) for (k = 0; k < 2; k++) tone_case(fs[i], ls[k]);

    /* full scale: 0 dBm0 + 3 dB clamps at 200, never 255 */
    tone(1000, 3.17, 8000);
    v90m_spec_init(&sp); v90m_spec_put(&sp, sig, 8000);
    for (i = 0, ok = 1; i < 50; i++) for (k = 0; k < V90M_SPEC_BANDS; k++) if (sp.lvl[i][k] > 200) ok = 0;
    printf("1000 Hz at full scale: band 16 %d, band 15 %d\n", sp.lvl[20][16], sp.lvl[20][15]);
    CHECK(ok); CHECK_EQ_I(sp.lvl[20][16], 200);

    /* silence: the floor everywhere */
    memset(sig, 0, sizeof sig);
    v90m_spec_init(&sp); v90m_spec_put(&sp, sig, 16000);
    for (i = 0, ok = 1; i < 100; i++) for (k = 0; k < V90M_SPEC_BANDS; k++) if (sp.lvl[i][k]) ok = 0;
    printf("silence: %d slices, all 0: %d\n", sp.n, ok);
    CHECK_EQ_I(sp.n, 100); CHECK(ok);

    /* a slice every 160 samples, whatever the blocks: 1 + 159 + 1 ... */
    tone(700, -20, 8000);
    v90m_spec_init(&sp); v90m_spec_init(&sp2);
    v90m_spec_put(&sp, sig, 8000);
    for (i = 0, k = 1; i < 8000; i += k, k = k * 7 % 331 + 1) v90m_spec_put(&sp2, sig + i, i + k > 8000 ? 8000 - i : k);
    CHECK_EQ_I(sp2.n, 50); CHECK(!memcmp(sp.lvl, sp2.lvl, sizeof sp.lvl)); CHECK_EQ_I(sp2.fed, 8000);
    v90m_spec_put(&sp2, sig, 159);
    CHECK_EQ_I(sp2.n, 50); CHECK_EQ_I(sp2.hop, 159);

    /* frozen: nothing more, the window's samples gone */
    sp = sp2;
    v90m_spec_freeze(&sp2);
    CHECK_EQ_I(sp2.frozen, 1); CHECK_EQ_I(sp2.hop, 0);
    for (i = 0, ok = 1; i < 256; i++) if (sp2.win[i] || sp2.work[i]) ok = 0;
    CHECK(ok);
    v90m_spec_put(&sp2, sig, 8000);
    CHECK_EQ_I(sp2.n, 50); CHECK_EQ_I(sp2.fed, 8159); CHECK(!memcmp(sp.lvl, sp2.lvl, sizeof sp.lvl));

    /* full after 1000 slices (20 s), and nothing after */
    tone(1200, -15, 8000L * 26);
    v90m_spec_init(&sp);
    v90m_spec_put(&sp, sig, 8000L * 19);
    CHECK_EQ_I(sp.n, 950);
    v90m_spec_put(&sp, sig + 8000L * 19, 8000L * 7);
    printf("26 s fed: %d slices, %lu samples taken\n", sp.n, (unsigned long)sp.fed);
    CHECK_EQ_I(sp.n, V90M_SPEC_SLICES); CHECK_EQ_I(sp.fed, 160000); CHECK_EQ_I(sp.frozen, 0);
    sp2 = sp;
    v90m_spec_put(&sp, sig, 8000);
    CHECK(!memcmp(&sp, &sp2, sizeof sp));

    /* the record: size asked, nothing written short, then all of it */
    sp.start_ms = 0x01020304;
    need = v90m_spec_write(&sp, NULL, 0);
    CHECK_EQ_I(need, 14 + 64000);
    memset(buf, 0xAA, sizeof buf);
    CHECK_EQ_I(v90m_spec_write(&sp, buf, need - 1), need);
    for (i = 0, ok = 1; i < sizeof buf; i++) if (buf[i] != 0xAA) ok = 0;
    CHECK(ok);
    CHECK_EQ_I(v90m_spec_write(&sp, buf, sizeof buf), need);
    CHECK(!memcmp(buf, "V9SP", 4)); CHECK_EQ_I(buf[4], 1); CHECK_EQ_I(buf[5], 64); CHECK_EQ_I(buf[6], 50); CHECK_EQ_I(buf[7], 0);
    CHECK_EQ_I(buf[8] | buf[9] << 8, 1000);
    CHECK_EQ_I((uint32_t)buf[10] | (uint32_t)buf[11] << 8 | (uint32_t)buf[12] << 16 | (uint32_t)buf[13] << 24, 0x01020304);
    CHECK(!memcmp(buf + 14, sp.lvl, 64000)); CHECK_EQ_I(buf[need], 0xAA);
    /* a short one: 14 + 64 n */
    v90m_spec_init(&sp2); v90m_spec_put(&sp2, sig, 1000);
    CHECK_EQ_I(v90m_spec_write(&sp2, buf, sizeof buf), 14 + 6 * 64);
    CHECK_EQ_I(buf[8] | buf[9] << 8, 6); CHECK(!memcmp(buf + 14, sp2.lvl, 6 * 64)); CHECK_EQ_I(buf[10], 0);
    /* NULL */
    CHECK_EQ_I(v90m_spec_write(NULL, buf, sizeof buf), 0);
    v90m_spec_init(NULL); v90m_spec_freeze(NULL); v90m_spec_put(NULL, sig, 10);
    sp2 = sp; v90m_spec_put(&sp, NULL, 10); CHECK(!memcmp(&sp, &sp2, sizeof sp));
}

/* ---- a modem feeding its own: two of this library's modems back to back,
 * the answerer through v90m_process_g711 (the ISP's way), the caller
 * linear. A spectrogram of the host's own beside each attached one takes
 * the same samples as long as that modem has not reached data mode or
 * ended (its event comes inside the sample that does: that sample is not
 * fed): they must come out the same, byte for byte. */
typedef struct {
    v90m_t *m;
    v90m_async_t *a;
    long k_conn, k_end;     /* the sample of V90M_EV_CONNECTED / _ENDED, -1 none */
    long k;                 /* the sample under way */
    int cut;                /* the modem's cut has come (data mode or end) */
} end_t;
static int  get_bit(void *u) { return v90m_async_getbit(((end_t *)u)->a); }
static void put_bit(void *u, int bit) { v90m_async_putbit(((end_t *)u)->a, bit); }
static void on_event(void *u, v90m_event ev)
{
    end_t *e = u;
    if (ev == V90M_EV_CONNECTED && e->k_conn < 0) { e->k_conn = e->k; e->cut = 1; }
    if (ev == V90M_EV_ENDED && e->k_end < 0) { e->k_end = e->k; e->cut = 1; }
}
static end_t cl, an;
static v90m_spec_t cl_rx, cl_tx, an_rx, an_tx, r_cl_rx, r_cl_tx, r_an_rx, r_an_tx;

static int open_end(end_t *e, v90m_role role, unsigned mods)
{
    v90m_cfg c;
    int err;
    memset(e, 0, sizeof *e);
    e->k_conn = e->k_end = -1;
    e->a = v90m_async_create(&err);
    v90m_cfg_default(&c);
    c.role = role; c.modulations = mods;
    c.getbit = get_bit; c.putbit = put_bit; c.on_event = on_event; c.user = e;
    e->m = v90m_create(&c, &err);
    return err;
}

/* one sample each way; the references fed while their modem's cut has
 * not come (from k0 on: the attach's time) */
static int16_t l_cl_rx, l_an_rx;        /* what each hears next, linear */
static void step(long k, long k0)
{
    int16_t ct, at;
    uint8_t ar = v90m_g711_encode(0, l_an_rx), atx;
    int16_t crx = l_cl_rx, arx = v90m_g711_decode(0, ar);
    cl.k = an.k = k;
    v90m_process_linear(cl.m, &crx, &ct, 1);
    v90m_process_g711(an.m, &ar, &atx, 1);
    at = v90m_g711_decode(0, atx);
    if (k >= k0 && !cl.cut) { v90m_spec_put(&r_cl_rx, &crx, 1); v90m_spec_put(&r_cl_tx, &ct, 1); }
    if (k >= k0 && !an.cut) { v90m_spec_put(&r_an_rx, &arx, 1); v90m_spec_put(&r_an_tx, &at, 1); }
    l_an_rx = ct; l_cl_rx = at;
}

static int same(const char *who, const v90m_spec_t *s, const v90m_spec_t *r, long fed, long start_ms)
{
    int ok = s->n == r->n && s->fed == r->fed && !memcmp(s->lvl, r->lvl, sizeof s->lvl);
    printf("  %s: %4d slices, %6lu samples taken (want %6ld), start %5lu ms, frozen %d, as the host's own: %s\n", who,
           s->n, (unsigned long)s->fed, fed, (unsigned long)s->start_ms, s->frozen, ok ? "yes" : "NO");
    CHECK(ok); CHECK_EQ_I(s->fed, fed); CHECK_EQ_I(s->frozen, 1); CHECK_EQ_I(s->start_ms, start_ms);
    return ok;
}

/* a call: caller offering cmods, answerer amods, the spectrograms attached
 * at sample k0; then `after` seconds of line past both cuts */
static void call_case(const char *what, unsigned cmods, unsigned amods, long k0, long max_s)
{
    static v90m_spec_t snap[4];
    long k, k_both = -1;
    v90m_state sc, sa;
    l_cl_rx = l_an_rx = 0;
    CHECK_EQ_I(open_end(&cl, V90M_ROLE_ORIGINATE, cmods), V90M_OK);
    CHECK_EQ_I(open_end(&an, V90M_ROLE_ANSWER, amods), V90M_OK);
    v90m_spec_init(&cl_rx); v90m_spec_init(&cl_tx); v90m_spec_init(&an_rx); v90m_spec_init(&an_tx);
    v90m_spec_init(&r_cl_rx); v90m_spec_init(&r_cl_tx); v90m_spec_init(&r_an_rx); v90m_spec_init(&r_an_tx);
    for (k = 0; k < 8000L * max_s; k++) {
        if (k == k0) {
            CHECK_EQ_I(v90m_spec_attach(cl.m, &cl_rx, &cl_tx), V90M_OK);
            CHECK_EQ_I(v90m_spec_attach(an.m, &an_rx, &an_tx), V90M_OK);
        }
        step(k, k0);
        if (k_both < 0 && cl.cut && an.cut) {
            k_both = k;
            snap[0] = cl_rx; snap[1] = cl_tx; snap[2] = an_rx; snap[3] = an_tx;
        }
        if (k_both >= 0 && k >= k_both + 8000L * 3) break;
    }
    v90m_get_state(cl.m, &sc); v90m_get_state(an.m, &sa);
    printf("%s: attached at %.2f s; caller %s at %.3f s (end %ld), answerer %s at %.3f s (end %ld); %.2f s run\n", what, k0 / 8000.0,
           cl.k_conn >= 0 ? v90m_conn_name(sc.modulation) : "-", cl.k_conn / 8000.0, cl.k_end,
           an.k_conn >= 0 ? v90m_conn_name(sa.modulation) : "-", an.k_conn / 8000.0, an.k_end, k / 8000.0);
    CHECK(k_both >= 0);
    {
        long ccut = cl.k_conn >= 0 ? cl.k_conn : cl.k_end, acut = an.k_conn >= 0 ? an.k_conn : an.k_end;
        same("caller rx  ", &cl_rx, &r_cl_rx, ccut - k0, k0 / 8);
        same("caller tx  ", &cl_tx, &r_cl_tx, ccut - k0, k0 / 8);
        same("answerer rx", &an_rx, &r_an_rx, acut - k0, k0 / 8);
        same("answerer tx", &an_tx, &r_an_tx, acut - k0, k0 / 8);
    }
    /* 3 s past both cuts: not a byte more */
    CHECK(!memcmp(&snap[0], &cl_rx, sizeof cl_rx)); CHECK(!memcmp(&snap[1], &cl_tx, sizeof cl_tx));
    CHECK(!memcmp(&snap[2], &an_rx, sizeof an_rx)); CHECK(!memcmp(&snap[3], &an_tx, sizeof an_tx));
    /* the host cannot undo the cut: a fresh spectrogram, attached again,
     * is refused, and one made afresh in place of an attached one takes
     * nothing either (the modem let go of them at the cut) */
    CHECK_EQ_I(v90m_spec_attach(cl.m, &sp, NULL), V90M_ESTATE);
    v90m_spec_init(&an_rx);
    for (k = 0; k < 8000; k++) step(k_both + 1, 1L << 30);
    CHECK_EQ_I(an_rx.fed, 0); CHECK_EQ_I(an_rx.n, 0);
    /* detach is always fine */
    CHECK_EQ_I(v90m_spec_attach(cl.m, NULL, NULL), V90M_OK);
    v90m_destroy(cl.m); v90m_async_destroy(cl.a);
    v90m_destroy(an.m); v90m_async_destroy(an.a);
}

static void attach_cases(void)
{
    v90m_t *m;
    v90m_cfg c;
    int err;
    int16_t z[400], o[400];
    unsigned i;
    v90m_cfg_default(&c);
    m = v90m_create(&c, &err);
    CHECK(m != NULL);
    CHECK_EQ_I(v90m_spec_attach(NULL, &sp, &sp2), V90M_EINVAL);
    CHECK_EQ_I(v90m_spec_attach(m, &sp, &sp), V90M_EINVAL);
    /* rx only; then a new pair: the old one not taken again is frozen */
    v90m_spec_init(&sp); v90m_spec_init(&sp2);
    CHECK_EQ_I(v90m_spec_attach(m, &sp, NULL), V90M_OK);
    for (i = 0; i < 400; i++) z[i] = (int16_t)(i * 37 % 2001 - 1000);
    v90m_process_linear(m, z, o, 400);
    CHECK_EQ_I(sp.fed, 400); CHECK_EQ_I(sp.n, 2); CHECK_EQ_I(sp.start_ms, 0); CHECK_EQ_I(sp.frozen, 0);
    CHECK_EQ_I(v90m_spec_attach(m, NULL, &sp), V90M_OK);           /* rx -> tx: kept, not frozen */
    CHECK_EQ_I(sp.frozen, 0);
    v90m_process_linear(m, z, o, 400);
    CHECK_EQ_I(sp.fed, 800);
    CHECK_EQ_I(v90m_spec_attach(m, &sp2, NULL), V90M_OK);          /* sp let go: frozen */
    CHECK_EQ_I(sp.frozen, 1); CHECK_EQ_I(sp2.frozen, 0);
    v90m_process_linear(m, z, o, 400);
    CHECK_EQ_I(sp2.fed, 400); CHECK_EQ_I(sp2.start_ms, 100);       /* the call's 800th sample: 100 ms */
    /* reset: a new call, the record frozen and let go */
    CHECK_EQ_I(v90m_reset(m, &c), V90M_OK);
    CHECK_EQ_I(sp2.frozen, 1);
    v90m_spec_init(&sp);
    CHECK_EQ_I(v90m_spec_attach(m, &sp, &sp2), V90M_OK);
    v90m_spec_init(&sp2);
    v90m_process_linear(m, z, o, 400);
    CHECK_EQ_I(sp.fed, 400); CHECK_EQ_I(sp2.fed, 400); CHECK_EQ_I(sp.start_ms, 0);
    /* destroy: frozen */
    v90m_destroy(m);
    CHECK_EQ_I(sp.frozen, 1); CHECK_EQ_I(sp2.frozen, 1);
    printf("attach: NULL, the same twice, a pair replaced, reset and destroy: as documented\n");
}

int main(void)
{
    host_cases();
    attach_cases();
    call_case("V.90, attached before the first sample", V90M_MOD_V90 | V90M_MOD_V34 | V90M_MOD_V22,
              V90M_MOD_V21 | V90M_MOD_V22 | V90M_MOD_V32BIS | V90M_MOD_V34 | V90M_MOD_V90, 0, 40);
    call_case("V.34, attached 1 s into the start-up", V90M_MOD_V34 | V90M_MOD_V22,
              V90M_MOD_V22 | V90M_MOD_V34, 8000, 40);
    call_case("nothing in common: frozen at the end", V90M_MOD_V34,
              V90M_MOD_V32BIS, 0, 90);
    T_REPORT("spec");
}
