/* V.23 calls: the V.23 engine (modem/v23) end to end, and the library's
 * caller (modem/orig) against its answerer (modem/answer) and against
 * pre-V.8 V.23 ends, over a 2-wire line (sim/v32line). Asymmetric both
 * ways round, half duplex with its turnaround, the backward channel under
 * the forward one's echo, noise and level sweeps, mode 1, and the
 * answer-tone / no-V.8 starts. Text is carried through V.14 start-stop
 * framers and compared. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include <stdlib.h>
#include "test.h"
#include "../modem/v23.h"
#include "../modem/orig.h"
#include "../modem/answer.h"
#include "../modem/v14.h"
#include "v32line.h"
#include "callpeer.h"

#define FS 8000
#define TWO_PI 6.283185307179586
#define PI 3.141592653589793
#define MS(ms) ((long)(ms) * FS / 1000)

static const char up_text[] = "3615 ULLA";                       /* what a terminal types */
static const char down_text[] = "Bienvenue: 0123456789 abcdefghijklmnopqrstuvwxyz";

static int16_t clip(double x) { long q = lrint(x); return (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q); }

/* ------------------------------------------------------------------
 * The line: the library's caller (O) or a raw V.23 terminal (PC) on the
 * calling side; on the answering side the library's answerer (A) or a
 * pre-V.8 answerer (ANS, then a raw V.23 end PA). */
/* the calling side: the library's caller, a raw V.23 end, a pre-V.8 V.22bis
 * caller (sim/callpeer), a pre-V.8 V.21 or Bell 103 caller that sends its
 * mark from c_after_ms on, or a V.25 calling tone (1300 Hz, 0.6 s on, 1.8 s
 * off) until c_after_ms and a raw V.23 end from then on; speech-like noise;
 * a 2100 Hz pulse (5 ms in 50) with a raw end listening */
enum { C_ORIG, C_RAW, C_V22, C_V21, C_B103, C_CT, C_SPEECH, C_PULSE };
enum { A_ANSWER, A_RAW_ANS, A_SILENT };
static int ckind, akind, a_ans_ms;
static unsigned g_seed = 7;
static long g_delay = 80;           /* one way, samples */
static long c_after_ms;
static double a_gain = 1.0;         /* the raw answering end's level on the line */
static callpeer_t CP;
static v21mod_t CM;
static long a_n;
static orig_t O; static answer_t A;
static v23_t PC, PA;
static v14_t c_dte, a_dte;
static v32line_t L;
static long now;
static int16_t c_rx;

static double ans(long n, long ans_ms)
{
    double t = (double)n / FS, ph = TWO_PI * 2100 * t;
    if (n >= MS(ans_ms)) return 0;
    if (((long)(t / 0.45)) % 2) ph += PI;
    return 4243 * cos(ph);
}

static double peer(void *u, double rx)
{
    int16_t r = clip(rx);
    (void)u;
    a_n++;
    switch (akind) {
    case A_ANSWER: return answer_tick(&A, r);
    case A_RAW_ANS:
        /* V.25: the answer tone, 75 ms of silence, then the V.23 end */
        if (a_n < MS(a_ans_ms + 75)) { (void)v23_tick(&PA, 0); PA.t = 0; return ans(a_n, a_ans_ms); }
        return a_gain * v23_tick(&PA, r);
    default: return 0;
    }
}

static int16_t caller_tick(int16_t rx)
{
    int done;
    double t = (double)now / FS;
    switch (ckind) {
    case C_ORIG: return orig_tick(&O, rx);
    case C_V22:  return callpeer_tick(&CP, rx);
    case C_V21: case C_B103:
        return now < MS(c_after_ms) ? 0 : v21mod_tick(&CM, 1, &done);
    case C_CT:
        if (now < MS(c_after_ms)) {
            (void)v23_tick(&PC, rx); PC.t = 0;
            return fmod(t, 2.4) < 0.6 ? clip(3000 * sin(TWO_PI * 1300 * t)) : 0;
        }
        return v23_tick(&PC, rx);
    case C_SPEECH: {
        /* speech-like: hiss in syllables of some 200 ms, 4 a second, at
         * about -20 dBm0 */
        static uint32_t s = 12345;
        double env = 0.5 + 0.5 * sin(TWO_PI * 4 * t);
        s = s * 1103515245u + 12345u;
        (void)rx;
        return clip(env * env * 9000.0 * ((double)(s >> 16 & 0x7fff) / 16384.0 - 1.0));
    }
    case C_PULSE:
        /* 2100 Hz, 5 ms in every 50: busy now and then, never a carrier */
        (void)rx;
        return (now % MS(50)) < MS(5) ? clip(8000 * sin(TWO_PI * 2100 * t)) : 0;
    default:     return v23_tick(&PC, rx);
    }
}

static void line_cfg(v32line_cfg *lc, double loss, double noise, double echo_db)
{
    memset(lc, 0, sizeof *lc);
    lc->mulaw = 1; lc->seed = g_seed; lc->delay = (int)g_delay;
    lc->loss_db = loss;
    lc->noise_a_dbm0 = lc->noise_c_dbm0 = noise;
    lc->near_db = lc->c_near_db = echo_db;
    lc->far_db = lc->c_far_db = echo_db + 6;
    lc->freq_offset = 0; lc->ppm = 0;
}

static void raw_cfg(v23_cfg *c, int plan, int start, int answering, int mode1, v14_t *dte)
{
    memset(c, 0, sizeof *c);
    c->plan = plan; c->start = start; c->answering = answering; c->mode1 = mode1;
    c->amp = 4243; c->wait = (int32_t)MS(60000); c->v8 = 1;
    c->getbit = v14_getbit; c->putbit = v14_putbit; c->user = dte;
}

static void begin(const v32line_cfg *lc)
{
    v32line_init(&L, lc);
    now = 0; c_rx = 0; a_n = 0; a_gain = 1.0;
}

static void run(long samples)
{
    while (samples-- > 0) { c_rx = v32line_tick(&L, caller_tick(c_rx), peer, NULL); now++; }
}

static int c_connected(void) { return ckind == C_ORIG ? O.connected : ckind == C_V22 ? CP.connected : PC.connected; }
static int a_connected(void) { return akind == A_ANSWER ? A.connected : PA.connected; }
static int c_failed(void) { return ckind == C_ORIG ? O.phase == ORIG_FAILED : ckind == C_RAW || ckind == C_CT ? PC.state == V23S_FAILED : 0; }

static double to_data(long max_ms)
{
    long end = now + MS(max_ms);
    while (now < end) {
        run(8);
        if (c_failed()) return -1;
        if (c_connected() && a_connected()) return now / (double)FS;
    }
    return -1;
}

/* text both ways at once for ms (asymmetric); the counts each way */
static void exchange(const char *what, long ms, int *c_ok, int *a_ok, int quiet)
{
    uint8_t cgot[256], agot[256]; int nc = 0, na = 0, k;
    v14_write(&c_dte, (const uint8_t *)up_text, (int)strlen(up_text));
    v14_write(&a_dte, (const uint8_t *)down_text, (int)strlen(down_text));
    for (k = 0; k < ms / 10; k++) {
        run(MS(10));
        nc += v14_read(&c_dte, cgot + nc, (int)sizeof cgot - 1 - nc);
        na += v14_read(&a_dte, agot + na, (int)sizeof agot - 1 - na);
    }
    *c_ok = nc == (int)strlen(down_text) && !memcmp(cgot, down_text, strlen(down_text));
    *a_ok = na == (int)strlen(up_text) && !memcmp(agot, up_text, strlen(up_text));
    if (!quiet)
        printf("    %s: caller got %d of %d octets%s, answerer got %d of %d%s\n", what, nc, (int)strlen(down_text),
               *c_ok ? "" : " (wrong)", na, (int)strlen(up_text), *a_ok ? "" : " (wrong)");
    if (!quiet && !*c_ok) { cgot[nc] = 0; printf("      caller got \"%s\"\n", (char *)cgot); }
    if (!quiet && !*a_ok) { agot[na] = 0; printf("      answerer got \"%s\"\n", (char *)agot); }
}

static void start_orig(unsigned modes, unsigned v23o)
{
    orig_cfg oc;
    memset(&oc, 0, sizeof oc);
    oc.level = 3000; oc.modes = modes; oc.v23_opts = (uint8_t)v23o; oc.getbit = v14_getbit; oc.putbit = v14_putbit; oc.user = &c_dte;
    orig_init(&O, &oc);
    ckind = C_ORIG;
}

static void start_answer(unsigned modes, unsigned v23o)
{
    answer_cfg ac;
    memset(&ac, 0, sizeof ac);
    ac.level = 3000; ac.modes = modes; ac.v23_opts = (uint8_t)v23o; ac.getbit = v14_getbit; ac.putbit = v14_putbit; ac.user = &a_dte;
    answer_init(&A, &ac);
    akind = A_ANSWER;
}

/* ------------------------------------------------------------------ */
static void v8_calls(void)
{
    v32line_cfg lc;
    double t;
    int c_ok, a_ok;

    printf("V.8 then V.23, the library's caller and answerer\n");
    line_cfg(&lc, 10, -45, 12);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23 | V8_MOD_V21, 0); start_answer(V8_MOD_V23 | V8_MOD_V21 | V8_MOD_V22, 0);
    t = to_data(20000);
    printf("  videotex way: data at %.2f s, caller %d/%d bit/s, answerer %d/%d, modulation %d\n", t, O.bitrate, O.rx_bitrate,
           A.bitrate, A.rx_bitrate, O.modulation);
    CHECK(t > 0); CHECK_EQ_I(O.modulation, ORIG_MOD_V23); CHECK_EQ_I(A.modulation, ANS_MOD_V23);
    CHECK_EQ_I(O.used_v8, 1);
    CHECK_EQ_I(O.bitrate, 75); CHECK_EQ_I(O.rx_bitrate, 1200); CHECK_EQ_I(A.bitrate, 1200); CHECK_EQ_I(A.rx_bitrate, 75);
    exchange("1200 down, 75 up", 3000, &c_ok, &a_ok, 0);
    CHECK(c_ok); CHECK(a_ok);
    /* the caller goes away: the backward carrier is lost */
    ckind = C_RAW; memset(&PC, 0, sizeof PC); PC.state = V23S_FAILED;
    run(MS(1000));
    printf("    the caller silent: answerer phase %d, end %d\n", A.phase, A.end);
    CHECK_EQ_I(A.phase, ANS_FAILED); CHECK_EQ_I(A.end, ANS_END_LOST);

    printf("  the calling end sends forward (ORIG_V23_OPT_REV / ANS_V23_OPT_REV)\n");
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23, ORIG_V23_OPT_REV); start_answer(V8_MOD_V23, ANS_V23_OPT_REV);
    t = to_data(20000);
    printf("    data at %.2f s, caller %d/%d bit/s, answerer %d/%d\n", t, O.bitrate, O.rx_bitrate, A.bitrate, A.rx_bitrate);
    CHECK(t > 0); CHECK_EQ_I(O.bitrate, 1200); CHECK_EQ_I(O.rx_bitrate, 75); CHECK_EQ_I(A.bitrate, 75); CHECK_EQ_I(A.rx_bitrate, 1200);
    /* the answerer's text (49 octets) at 75 bit/s takes 6.5 s */
    exchange("1200 up, 75 down", 8000, &c_ok, &a_ok, 0);
    CHECK(c_ok); CHECK(a_ok);

    printf("  mode 1 (ANS_V23_OPT_600 at both ends)\n");
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23, ORIG_V23_OPT_600); start_answer(V8_MOD_V23, ANS_V23_OPT_600);
    t = to_data(20000);
    printf("    data at %.2f s, caller %d/%d bit/s\n", t, O.bitrate, O.rx_bitrate);
    CHECK(t > 0); CHECK_EQ_I(O.rx_bitrate, 600); CHECK_EQ_I(A.bitrate, 600);
    exchange("600 down, 75 up", 3000, &c_ok, &a_ok, 0);
    CHECK(c_ok); CHECK(a_ok);

    printf("  V.23 not offered by the answerer: V.21\n");
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23 | V8_MOD_V21, 0); start_answer(V8_MOD_V21 | V8_MOD_V22, 0);
    t = to_data(20000);
    printf("    data at %.2f s, modulation %d\n", t, O.modulation);
    CHECK(t > 0); CHECK_EQ_I(O.modulation, ORIG_MOD_V21);
}

/* ------------------------------------------------------------------
 * half duplex: one end at a time, turned round by v23_rts */
static v23_t *c_eng(void) { return ckind == C_ORIG ? &O.e.v23 : &PC; }
static v23_t *a_eng(void) { return akind == A_ANSWER ? &A.u.v23 : &PA; }

static long g_tail_ms = 500;
/* one turn: `from` raises RTS, sends its text, drops RTS once the last bit
 * has been taken; then g_tail_ms more are read (what the other end got,
 * junk after the text included) */
static int half_turn(v23_t *from, v14_t *fdte, v14_t *tdte, const char *text, long ms, int *gotn)
{
    uint8_t got[512]; int n = 0, sent = 0;
    long k, left = -1;
    (void)ms;
    v14_write(fdte, (const uint8_t *)text, (int)strlen(text));
    v23_rts(from, 1);
    for (k = 0; k < 10000 && left != 0; k++) {
        run(MS(1));
        if (!sent && (v14_tx_pending(fdte) == 0)) { v23_rts(from, 0); sent = 1; left = g_tail_ms; }
        else if (left > 0) left--;
        n += v14_read(tdte, got + n, (int)sizeof got - 1 - n);
    }
    *gotn = n;
    if (getenv("V23_SHOW")) { int i; printf("      got (%d):", n); for (i = 0; i < n; i++) printf(" %02x", got[i]); printf(" [carrier %d floor %lld th %lld]\n", from->carrier, (long long)from->floor, (long long)from->th_on); }
    return n == (int)strlen(text) && !memcmp(got, text, strlen(text));
}

static void half_duplex(void)
{
    v32line_cfg lc;
    double t;
    int ok, n, k, turns, seen_tx = 0, seen_rx = 0;

    printf("V.23 half duplex (V.8's V.23 half-duplex mode)\n");
    /* noise under the carrier detector's off threshold (-48 dBm, V.23 8.4):
     * above it the line between turns reads as a carrier (see sweeps) */
    line_cfg(&lc, 10, -55, 12);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23HD, ORIG_V23_OPT_HALF); start_answer(V8_MOD_V23HD | V8_MOD_V21, ANS_V23_OPT_HALF);
    t = to_data(20000);
    printf("  data at %.2f s, %d/%d bit/s both ends, modulation %d\n", t, O.bitrate, O.rx_bitrate, O.modulation);
    CHECK(t > 0); CHECK_EQ_I(O.bitrate, 1200); CHECK_EQ_I(O.rx_bitrate, 1200); CHECK_EQ_I(A.bitrate, 1200);
    CHECK_EQ_I(v23_turn(c_eng()), 0); CHECK_EQ_I(v23_turn(a_eng()), 0);
    run(MS(500));
    CHECK_EQ_I(v23_turn(c_eng()), 0);         /* nobody asked to send: the line is quiet */
    turns = 0;
    for (k = 0; k < 3; k++) {
        ok = half_turn(c_eng(), &c_dte, &a_dte, up_text, 400, &n);
        printf("    turn %d, the caller sends: the answerer got %d of %d%s\n", 2 * k + 1, n, (int)strlen(up_text), ok ? "" : " (wrong)");
        turns += ok;
        ok = half_turn(a_eng(), &a_dte, &c_dte, down_text, 700, &n);
        printf("    turn %d, the answerer sends: the caller got %d of %d%s\n", 2 * k + 2, n, (int)strlen(down_text), ok ? "" : " (wrong)");
        turns += ok;
    }
    CHECK_EQ_I(turns, 6);
    /* both ask at once: the calling end (15 ms of quiet against 60) goes
     * first, the answering end once the line is quiet again */
    {
        uint8_t cg[256], ag[256]; int nc = 0, na = 0, cdone = 0, adone = 0;
        v14_write(&c_dte, (const uint8_t *)up_text, (int)strlen(up_text));
        v14_write(&a_dte, (const uint8_t *)down_text, (int)strlen(down_text));
        v23_rts(c_eng(), 1); v23_rts(a_eng(), 1);
        for (k = 0; k < 1500; k++) {
            run(MS(1));
            if (v23_turn(c_eng()) == 1 && v23_turn(a_eng()) == 2) seen_tx = 1;
            if (v23_turn(a_eng()) == 1 && v23_turn(c_eng()) == 2) seen_rx = 1;
            if (!cdone && (v14_tx_pending(&c_dte) == 0)) { v23_rts(c_eng(), 0); cdone = 1; }
            if (!adone && (v14_tx_pending(&a_dte) == 0)) { v23_rts(a_eng(), 0); adone = 1; }
            nc += v14_read(&c_dte, cg + nc, (int)sizeof cg - 1 - nc);
            na += v14_read(&a_dte, ag + na, (int)sizeof ag - 1 - na);
        }
        printf("    both ask at once: the caller first %d, then the answerer %d; caller got %d, answerer %d\n",
               seen_tx, seen_rx, nc, na);
        CHECK(seen_tx); CHECK(seen_rx);
        CHECK(nc == (int)strlen(down_text) && !memcmp(cg, down_text, strlen(down_text)));
        CHECK(na == (int)strlen(up_text) && !memcmp(ag, up_text, strlen(up_text)));
    }
    /* a half-duplex call has no carrier between turns: it does not end */
    run(MS(3000));
    CHECK(O.connected); CHECK(A.connected);
}

/* ------------------------------------------------------------------
 * no V.8: the answer tone, then V.23 */
static void no_v8(void)
{
    v32line_cfg lc;
    v23_cfg c;
    double t;
    int c_ok, a_ok;
    static const struct { const char *what; unsigned modes, opts; int plan, mode1; } menus[] = {
        { "V.23 alone", V8_MOD_V23, 0, V23_SEND_BWD, 0 },
        { "V.22bis, V.22 and V.23: V.23 after V.22's 30 s", V8_MOD_V22 | V8_MOD_V23, 0, V23_SEND_BWD, 0 },
        { "V.22, V.21 and V.23: V.23 after 8 s of V.22 and V.21's 20 s", V8_MOD_V22 | V8_MOD_V21 | V8_MOD_V23, 0, V23_SEND_BWD, 0 },
        { "V.23 alone, turned round (the terminal sends forward)", V8_MOD_V23, ANS_V23_OPT_REV, V23_SEND_FWD, 0 },
        { "V.23 alone, mode 1", V8_MOD_V23, ANS_V23_OPT_600, V23_SEND_BWD, 1 },
    };
    unsigned i;

    printf("a pre-V.8 V.23 terminal calls the library's answerer (ANSam, no CM)\n");
    line_cfg(&lc, 10, -45, 12);
    for (i = 0; i < sizeof menus / sizeof menus[0]; i++) {
        v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
        raw_cfg(&c, menus[i].plan, V23_START_LISTEN, 0, menus[i].mode1, &c_dte);
        v23_init(&PC, &c); ckind = C_RAW;
        start_answer(menus[i].modes, menus[i].opts);
        t = to_data(40000);
        printf("  %s: data at %.2f s, answerer %d/%d bit/s, V.8 %d\n", menus[i].what, t, A.bitrate, A.rx_bitrate, A.used_v8);
        CHECK(t > 0); CHECK_EQ_I(A.modulation, ANS_MOD_V23); CHECK_EQ_I(A.used_v8, 0);
        exchange("text", menus[i].plan == V23_SEND_FWD ? 8000 : 3000, &c_ok, &a_ok, 0);
        CHECK(c_ok); CHECK(a_ok);
    }
    begin(&lc);
    ckind = C_RAW; memset(&PC, 0, sizeof PC); PC.state = V23S_FAILED;   /* a caller that never answers */
    start_answer(V8_MOD_V23, 0);
    run(MS(36000));
    printf("  a silent caller, V.23 alone: answerer phase %d, end %d after 36 s\n", A.phase, A.end);
    CHECK_EQ_I(A.phase, ANS_FAILED); CHECK_EQ_I(A.end, ANS_END_FAILED);
    {
        /* half duplex as a fallback hears nothing and says nothing: it is
         * never connected, and it ends */
        long k, conn = 0;
        begin(&lc);
        ckind = C_RAW; memset(&PC, 0, sizeof PC); PC.state = V23S_FAILED;
        start_answer(V8_MOD_V22 | V8_MOD_V21 | V8_MOD_V23HD, ANS_V23_OPT_HALF);
        for (k = 0; k < 130; k++) { run(MS(1000)); if (A.connected) conn = 1; }
        printf("  a silent caller, V.22, V.21 and V.23 half duplex: connected %ld, answerer phase %d, end %d after 130 s\n",
               conn, A.phase, A.end);
        CHECK_EQ_I(conn, 0); CHECK_EQ_I(A.phase, ANS_FAILED); CHECK_EQ_I(A.end, ANS_END_FAILED);
    }

    printf("the library's caller calls a pre-V.8 V.23 service (ANS, then 1300 Hz)\n");
    {
        static const struct { const char *what; unsigned modes, opts; int plan, mode1; } cm[] = {
            { "V.23 alone", V8_MOD_V23, 0, V23_SEND_FWD, 0 },
            { "V.22, V.21 and V.23", V8_MOD_V22 | V8_MOD_V21 | V8_MOD_V23, 0, V23_SEND_FWD, 0 },
            { "V.32bis, V.22, V.21 and V.23", V8_MOD_V32 | V8_MOD_V22 | V8_MOD_V21 | V8_MOD_V23, 0, V23_SEND_FWD, 0 },
            { "V.23 alone, turned round (390 Hz)", V8_MOD_V23, ORIG_V23_OPT_REV, V23_SEND_BWD, 0 },
            { "V.23 alone, mode 1", V8_MOD_V23, ORIG_V23_OPT_600, V23_SEND_FWD, 1 },
        };
        for (i = 0; i < sizeof cm / sizeof cm[0]; i++) {
            v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
            start_orig(cm[i].modes, cm[i].opts);
            raw_cfg(&c, cm[i].plan, V23_START_MARK, 1, cm[i].mode1, &a_dte);
            v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 3300;
            t = to_data(30000);
            printf("  %s: data at %.2f s, caller %d/%d bit/s, modulation %d, V.8 %d\n", cm[i].what, t, O.bitrate, O.rx_bitrate,
                   O.modulation, O.used_v8);
            CHECK(t > 0); CHECK_EQ_I(O.modulation, ORIG_MOD_V23); CHECK_EQ_I(O.used_v8, 0);
            exchange("text", cm[i].plan == V23_SEND_BWD ? 8000 : 3000, &c_ok, &a_ok, 0);
            CHECK(c_ok); CHECK(a_ok);
        }
    }
    printf("  ... a half-duplex one (ANS, then silence until it has something to say)\n");
    line_cfg(&lc, 10, -55, 12);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23HD, ORIG_V23_OPT_HALF);
    raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte);
    c.v8 = 0;
    v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 3300;
    while (now < MS(6000) && O.phase != ORIG_V23) run(8);
    printf("    in V.23 at %.2f s, connected %d (nothing heard yet), %d/%d bit/s\n", now / (double)FS, O.connected,
           O.e.v23.tx_bps, O.e.v23.rx_bps);
    CHECK_EQ_I(O.phase, ORIG_V23); CHECK(now < MS(4000)); CHECK_EQ_I(O.connected, 0);
    {
        int n, ok = half_turn(&PA, &a_dte, &c_dte, down_text, 700, &n);
        printf("    the service sends: the caller got %d of %d, connected %d\n", n, (int)strlen(down_text), O.connected);
        CHECK(ok); CHECK_EQ_I(O.connected, 1);
        ok = half_turn(&O.e.v23, &c_dte, &a_dte, up_text, 400, &n);
        printf("    the caller sends: the service got %d of %d\n", n, (int)strlen(up_text));
        CHECK(ok);
    }
    printf("  ... none: an ANS answerer that then stays silent\n");
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23, 0);
    raw_cfg(&c, V23_SEND_FWD, V23_START_MARK, 1, 0, &a_dte);
    v23_init(&PA, &c); PA.state = V23S_FAILED; akind = A_RAW_ANS; a_ans_ms = 3300;
    run(MS(40000));
    printf("    caller phase %d, end %d\n", O.phase, O.end);
    CHECK_EQ_I(O.phase, ORIG_FAILED); CHECK_EQ_I(O.end, ORIG_END_NO_CARRIER);
}

/* ------------------------------------------------------------------
 * V.23 offered must not shorten what the answerer offers others: callers
 * without V.8 against an answerer without V.23, with V.23, and with V.23
 * half duplex: the same modulation at the same time */
static void others_kept(void)
{
    v32line_cfg lc;
    static const struct { const char *what; int kind; long after_ms; unsigned modes; int want; } callers[] = {
        { "a V.22bis caller", C_V22, 0, V8_MOD_V22 | V8_MOD_V21, ANS_MOD_V22BIS },
        { "a V.21 caller whose mark comes 12 s late", C_V21, 12000, V8_MOD_V22 | V8_MOD_V21, ANS_MOD_V21 },
        { "a Bell 103 caller whose mark comes 2 s late", C_B103, 2000, V8_MOD_V22 | V8_MOD_V21 | ANS_MODE_BELL103, ANS_MOD_BELL103 },
        { "a V.21 caller, 6 s late, V.21 alone with V.23", C_V21, 6000, V8_MOD_V21, ANS_MOD_V21 },
    };
    static const struct { const char *what; unsigned modes, opts; } with[] = {
        { "no V.23", 0, 0 }, { "V.23", V8_MOD_V23, 0 }, { "V.23 half duplex", V8_MOD_V23HD, ANS_V23_OPT_HALF },
    };
    unsigned i, j;
    printf("callers without V.8 against an answerer with V.23 on: as without it\n");
    line_cfg(&lc, 10, -50, 12);
    for (i = 0; i < sizeof callers / sizeof callers[0]; i++) {
        double t0 = -1;
        for (j = 0; j < sizeof with / sizeof with[0]; j++) {
            double t;
            v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
            ckind = callers[i].kind; c_after_ms = callers[i].after_ms;
            if (ckind == C_V22) callpeer_init(&CP, 0, 0, 1, 3000);
            else if (ckind == C_V21) v21mod_init(&CM, V21L_MARK, V21L_SPACE, FS, 300, 4243);
            else v21mod_init(&CM, BELL103_O_MARK, BELL103_O_SPACE, FS, 300, 4243);
            start_answer(callers[i].modes | with[j].modes, with[j].opts);
            while (now < MS(40000) && !A.connected && A.phase != ANS_FAILED) run(8);
            t = A.connected ? now / (double)FS : -1;
            printf("  %s, %s: modulation %d at %.2f s\n", callers[i].what, with[j].what, A.modulation, t);
            CHECK_EQ_I(A.modulation, callers[i].want);
            if (j == 0) t0 = t; else CHECK(t == t0);
        }
    }
}

/* ------------------------------------------------------------------
 * a V.25 calling tone (1300 Hz, V.23's forward mark) before the call
 * proper is no V.23 forward carrier to an answerer that receives it */
static void calling_tone(void)
{
    v32line_cfg lc;
    v23_cfg c;
    long k, conn = 0;
    int c_ok, a_ok;
    double t;
    printf("a V.25 calling tone (1300 Hz, 0.6 s on, 1.8 s off) to an answerer that receives forward\n");
    line_cfg(&lc, 10, -50, 12);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    raw_cfg(&c, V23_SEND_FWD, V23_START_LISTEN, 0, 0, &c_dte);
    v23_init(&PC, &c); ckind = C_CT; c_after_ms = 100000;
    start_answer(V8_MOD_V23, ANS_V23_OPT_REV);
    for (k = 0; k < 25; k++) { run(MS(1000)); if (A.connected) conn = 1; }
    printf("  the tone alone for 25 s: answerer connected %ld, phase %d\n", conn, A.phase);
    CHECK_EQ_I(conn, 0);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    raw_cfg(&c, V23_SEND_FWD, V23_START_LISTEN, 0, 0, &c_dte);
    v23_init(&PC, &c); ckind = C_CT; c_after_ms = 7000;
    start_answer(V8_MOD_V23, ANS_V23_OPT_REV);
    t = to_data(30000);
    printf("  the tone for 7 s, then the terminal: data at %.2f s\n", t);
    CHECK(t > 7.0);
    exchange("text", 8000, &c_ok, &a_ok, 0);
    CHECK(c_ok); CHECK(a_ok);
}

/* ------------------------------------------------------------------
 * half duplex on a line with echo and delay (a SIP leg's round trip), and
 * two ends that ask at once; raw ends after the start (as after V.8) */
static void half_start(double noise, double echo, long one_way_ms, int tell_rt)
{
    v32line_cfg lc;
    v23_cfg c;
    long saved = g_delay;
    g_delay = MS(one_way_ms) > 0 ? MS(one_way_ms) : 1;
    line_cfg(&lc, 10, noise, echo);
    g_delay = saved;
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    raw_cfg(&c, V23_HALF, V23_START_LISTEN, 0, 0, &c_dte);
    if (tell_rt) c.rt = (int32_t)(2 * MS(one_way_ms));
    v23_init(&PC, &c); ckind = C_RAW;
    raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte);
    if (tell_rt) c.rt = (int32_t)(2 * MS(one_way_ms));
    v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
    run(MS(200));
}

/* a turn each way, three times; octets right at the far end, and what the
 * sender read back of its own (its echo taken for the far end's) */
static void echo_turns(long one_way_ms, int tell_rt, int *right, int *own)
{
    int k, n;
    uint8_t junk[512];
    *right = 0; *own = 0;
    half_start(-55, 6, one_way_ms, tell_rt);
    for (k = 0; k < 3; k++) {
        if (half_turn(&PC, &c_dte, &a_dte, up_text, 0, &n)) *right += 1;
        *own += v14_read(&c_dte, junk, (int)sizeof junk);
        if (half_turn(&PA, &a_dte, &c_dte, down_text, 0, &n)) *right += 1;
        *own += v14_read(&a_dte, junk, (int)sizeof junk);
    }
}

static void half_line(void)
{
    static const long rtt[] = { 40, 60, 80, 100, 140, 200 };
    static const long owd[] = { 0, 10, 30, 50, 100 };
    unsigned i;
    int right, own;
    long saved_tail = g_tail_ms;

    printf("half duplex, echo 6 dB down at each end, a round trip of (turns right of 6, octets read back from our own echo):\n");
    for (i = 0; i < sizeof rtt / sizeof rtt[0]; i++) {
        g_tail_ms = 500 + rtt[i];
        echo_turns(rtt[i] / 2, 0, &right, &own);
        printf("  %3ld ms: round trip not told %d, %d", rtt[i], right, own);
        /* 8.5 i)'s 150 ms clamp holds our echo out up to a round trip of
         * 110 ms (150 less the 40 ms of our fade and the detector) */
        if (rtt[i] <= 100) { CHECK_EQ_I(right, 6); CHECK_EQ_I(own, 0); }
        echo_turns(rtt[i] / 2, 1, &right, &own);
        printf("; told (echo_delay) %d, %d\n", right, own);
        CHECK_EQ_I(right, 6); CHECK_EQ_I(own, 0);
    }
    printf("half duplex, both ends ask at once, one-way delay (both texts whole; the calling end's first):\n");
    for (i = 0; i < sizeof owd / sizeof owd[0]; i++) {
        int t;
        for (t = 0; t < 2; t++) {
            uint8_t cg[512], ag[512]; int nc = 0, na = 0, cdone = 0, adone = 0, first = 0;
            long k;
            half_start(-55, 12, owd[i], t);
            v14_write(&c_dte, (const uint8_t *)up_text, (int)strlen(up_text));
            v14_write(&a_dte, (const uint8_t *)down_text, (int)strlen(down_text));
            v23_rts(&PC, 1); v23_rts(&PA, 1);
            for (k = 0; k < 4000; k++) {
                run(MS(1));
                if (!first && PC.turn != V23T_QUIET) first = 1;
                if (!first && PA.turn != V23T_QUIET) first = 2;
                if (!cdone && v14_tx_pending(&c_dte) == 0) { v23_rts(&PC, 0); cdone = 1; }
                if (!adone && v14_tx_pending(&a_dte) == 0) { v23_rts(&PA, 0); adone = 1; }
                nc += v14_read(&c_dte, cg + nc, (int)sizeof cg - 1 - nc);
                na += v14_read(&a_dte, ag + na, (int)sizeof ag - 1 - na);
            }
            {
                int ok = nc == (int)strlen(down_text) && !memcmp(cg, down_text, strlen(down_text))
                         && na == (int)strlen(up_text) && !memcmp(ag, up_text, strlen(up_text));
                printf("  %3ld ms, delay %s: %s first, both whole %d\n", owd[i], t ? "told" : "not told",
                       first == 1 ? "caller" : first == 2 ? "answerer" : "nobody", ok);
                /* the answering end defers by the round trip and 50 ms:
                 * not told, a one-way delay up to 20 ms is covered */
                if (t || owd[i] <= 10) { CHECK(ok); CHECK_EQ_I(first, 1); }
            }
        }
    }
    g_tail_ms = saved_tail;
}

/* hiss over V.23's on threshold: no carrier latched on it, no characters
 * made of it, and turns still go */
static void hiss(void)
{
    long k, on = 0, n;
    int right = 0, own, i;
    uint8_t junk[512];
    printf("half duplex in hiss at -42 dBm0 (over the -43 dBm on threshold), the far end at -24.5 dBm0:\n");
    half_start(-42, 300, 10, 0);
    for (k = 0; k < MS(5000); k++) { run(1); on += PC.carrier; }
    n = v14_read(&c_dte, junk, (int)sizeof junk) + v14_read(&a_dte, junk, (int)sizeof junk);
    printf("  5 s of a quiet line: the carrier on %ld %% of it, %ld characters out of the hiss\n", on * 100 / MS(5000), n);
    CHECK(on * 100 / MS(5000) < 5); CHECK_EQ_I(n, 0);
    g_tail_ms = 3000;
    for (i = 0; i < 2; i++) {
        int m;
        right += half_turn(&PC, &c_dte, &a_dte, up_text, 0, &m);
        right += half_turn(&PA, &a_dte, &c_dte, down_text, 0, &m);
    }
    own = v14_read(&c_dte, junk, (int)sizeof junk) + v14_read(&a_dte, junk, (int)sizeof junk);
    printf("  four turns: %d whole (each read 3 s on), %d more characters\n", right, own);
    CHECK_EQ_I(right, 4); CHECK_EQ_I(own, 0);
    g_tail_ms = 500;
}

/* the end of a turn: a request to send in its hang resumes it */
static void hang_resume(void)
{
    uint8_t got[256]; int n = 0;
    long k;
    printf("half duplex: RTS again in the hang (20 ms of mark after the data) resumes the turn\n");
    half_start(-55, 12, 10, 0);
    v14_write(&c_dte, (const uint8_t *)"ab", 2);
    v23_rts(&PC, 1);
    for (k = 0; k < 2000 && !(v14_tx_pending(&c_dte) == 0); k++) run(MS(1));
    v23_rts(&PC, 0);
    for (k = 0; k < 400 && PC.turn != V23T_HANG; k++) run(1);
    CHECK_EQ_I(PC.turn, V23T_HANG);
    v14_write(&c_dte, (const uint8_t *)"cd", 2);
    v23_rts(&PC, 1);
    run(MS(5));
    CHECK_EQ_I(PC.turn, V23T_SEND);
    for (k = 0; k < 2000 && !(v14_tx_pending(&c_dte) == 0); k++) run(MS(1));
    v23_rts(&PC, 0);
    run(MS(500));
    n = v14_read(&a_dte, got, (int)sizeof got - 1); got[n] = 0;
    printf("  the answerer got \"%s\"\n", (char *)got);
    CHECK(n == 4 && !memcmp(got, "abcd", 4));
}
/* ------------------------------------------------------------------
 * the reviewer's probes: a level step in continuous text, the far end's
 * long page while we hold RTS, a heard call quiet for 70 s, a line busy
 * with something that is no carrier, speech to a half-duplex answerer */
static uint8_t big[4000];
static int top_up(v14_t *d, int q, int total)
{
    if (q < total && v14_tx_pending(d) < 200) { int m = total - q < 200 ? total - q : 200; q += v14_write(d, big + q, m); }
    return q;
}

static void level_step(void)
{
    static uint8_t got[8192];
    v32line_cfg lc;
    v23_cfg c;
    int k, n, step, half;
    for (k = 0; k < (int)sizeof big; k++) big[k] = (uint8_t)('A' + k % 26);

    printf("600 octets of continuous text, the forward channel's level 8 dB down at 2 s into them:\n");
    for (half = 0; half < 2; half++)
        for (step = 0; step < 2; step++) {
            int q, bad = 0;
            line_cfg(&lc, 10, -60, 12);
            v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
            raw_cfg(&c, half ? V23_HALF : V23_SEND_BWD, V23_START_LISTEN, 0, 0, &c_dte); v23_init(&PC, &c); ckind = C_RAW;
            raw_cfg(&c, half ? V23_HALF : V23_SEND_FWD, V23_START_MARK, 1, 0, &a_dte); v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
            for (k = 0; k < 5000 && !(PC.connected && PA.connected); k++) run(MS(1));
            run(MS(300));
            q = top_up(&a_dte, 0, 600);
            if (half) v23_rts(&PA, 1);
            n = 0;
            for (k = 0; k < 7000; k++) {
                if (step && k == 2000) a_gain = 0.4;
                q = top_up(&a_dte, q, 600);
                if (half && q >= 600 && v14_tx_pending(&a_dte) == 0) v23_rts(&PA, 0);
                run(MS(1));
                n += v14_read(&c_dte, got + n, (int)sizeof got - n);
            }
            for (k = 0; k < n && k < 600; k++) if (got[k] != big[k]) bad++;
            bad += n < 600 ? 600 - n : n - 600;
            printf("  %s, %s: the caller got %d of 600, %d wrong or missing\n", half ? "half duplex" : "asymmetric",
                   step ? "8 dB step" : "no step", n, bad);
            CHECK_EQ_I(n, 600); CHECK_EQ_I(bad, 0);
        }
}

static void long_page(void)
{
    static uint8_t got[8192];
    v32line_cfg lc;
    v23_cfg c;
    int k, n;
    for (k = 0; k < (int)sizeof big; k++) big[k] = (uint8_t)('A' + k % 26);

    printf("half duplex: the far end's page of 1800 octets (15 s) while we hold RTS with a key queued\n");
    {
        int q, sent = 0;
        line_cfg(&lc, 10, -60, 12);
        v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
        raw_cfg(&c, V23_HALF, V23_START_LISTEN, 0, 0, &c_dte); v23_init(&PC, &c); ckind = C_RAW;
        raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte); v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
        run(MS(300));
        q = top_up(&a_dte, 0, 1800); v23_rts(&PA, 1);
        for (k = 0; k < 500; k++) { run(MS(1)); q = top_up(&a_dte, q, 1800); }
        v14_write(&c_dte, (const uint8_t *)"X", 1); v23_rts(&PC, 1);
        n = 0;
        for (k = 0; k < 20000 && PC.state != V23S_FAILED; k++) {
            run(MS(1)); q = top_up(&a_dte, q, 1800);
            if (q >= 1800 && v14_tx_pending(&a_dte) == 0) v23_rts(&PA, 0);
            if (!sent && v14_tx_pending(&c_dte) == 0) { v23_rts(&PC, 0); sent = 1; }
            n += v14_read(&c_dte, got + n, (int)sizeof got - n);
        }
        k = v14_read(&a_dte, got + n, 8);
        printf("  our state %d, end %d; we got %d of 1800; then our key reached the far end: %d\n", PC.state, PC.end, n,
               k == 1 && got[n] == 'X');
        CHECK(PC.state != V23S_FAILED); CHECK_EQ_I(n, 1800); CHECK(k == 1 && got[n] == 'X');
    }
}

static void quiet_call(void)
{
    v32line_cfg lc;
    v23_cfg c;

    printf("half duplex: a call heard both ways, then 70 s with nobody sending (a page being read)\n");
    {
        int m;
        line_cfg(&lc, 10, -60, 12);
        v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
        raw_cfg(&c, V23_HALF, V23_START_LISTEN, 0, 0, &c_dte); c.v8 = 0; v23_init(&PC, &c); ckind = C_RAW;
        raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte); c.v8 = 0; v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
        run(MS(300));
        (void)half_turn(&PA, &a_dte, &c_dte, down_text, 0, &m);
        (void)half_turn(&PC, &c_dte, &a_dte, up_text, 0, &m);
        printf("  heard: caller %d, answerer %d\n", PC.connected, PA.connected);
        CHECK_EQ_I(PC.connected, 1); CHECK_EQ_I(PA.connected, 1);
        run(MS(70000));
        printf("  after 70 s quiet: caller state %d, answerer state %d\n", PC.state, PA.state);
        CHECK(PC.state != V23S_FAILED); CHECK(PA.state != V23S_FAILED);
        CHECK(half_turn(&PA, &a_dte, &c_dte, down_text, 0, &m));
    }
}

static void busy_line(void)
{
    v32line_cfg lc;
    v23_cfg c;
    int k;

    printf("half duplex: a line busy now and then (2100 Hz, 5 ms in 50) and never a carrier, RTS held\n");
    {
        line_cfg(&lc, 10, -60, 300);
        v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
        ckind = C_PULSE;
        raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte); v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
        v14_write(&a_dte, (const uint8_t *)down_text, (int)strlen(down_text)); v23_rts(&PA, 1);
        for (k = 0; k < MS(13000) && PA.state != V23S_FAILED; k++) run(1);
        printf("  our turn waited %.1f s: state %d, end %d\n", k / (double)FS, PA.state, PA.end);
        CHECK_EQ_I(PA.state, V23S_FAILED); CHECK_EQ_I(PA.end, V23_END_LOST);
    }
}

static void gone_silent(void)
{
    v32line_cfg lc;
    v23_cfg c;
    int k;

    printf("asymmetric: the far end goes silent in data mode on a noisy line (the reviewer's probe)\n");
    {
        static const double nz[] = { -55, -50, -48, -45 };
        unsigned i;
        for (i = 0; i < sizeof nz / sizeof nz[0]; i++) {
            line_cfg(&lc, 10, nz[i], 300);
            v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
            raw_cfg(&c, V23_SEND_BWD, V23_START_LISTEN, 0, 0, &c_dte); v23_init(&PC, &c); ckind = C_RAW;
            raw_cfg(&c, V23_SEND_FWD, V23_START_MARK, 1, 0, &a_dte); v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
            for (k = 0; k < 5000 && !(PC.connected && PA.connected); k++) run(MS(1));
            run(MS(500));
            a_gain = 0;
            for (k = 0; k < 5000 && PC.state != V23S_FAILED; k++) run(MS(1));
            printf("  noise %3.0f dBm0: the caller ended %d (end %d) after %d ms\n", nz[i], PC.state == V23S_FAILED, PC.end, k);
            CHECK_EQ_I(PC.state, V23S_FAILED); CHECK_EQ_I(PC.end, V23_END_LOST); CHECK(k <= 1000);
        }
    }
}

static void never_heard(void)
{
    v32line_cfg lc;
    v23_cfg c;
    int k;

    printf("half duplex fallback never heard, a V.25 calling tone repeated (0.6 s in 2.4 s) for 180 s\n");
    {
        int lf;
        for (lf = 0; lf < 2; lf++) {
            line_cfg(&lc, 10, -60, 300);
            v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
            raw_cfg(&c, V23_SEND_FWD, V23_START_LISTEN, 0, 0, &c_dte); v23_init(&PC, &c);
            ckind = C_CT; c_after_ms = 1000000;
            raw_cfg(&c, V23_HALF, V23_START_MARK, 1, 0, &a_dte); c.v8 = 0; c.listen_first = lf;
            v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
            for (k = 0; k < 180 && PA.state != V23S_FAILED; k++) run(MS(1000));
            printf("  listen_first %d: ended %d (end %d) after %d s, connected %d\n", lf, PA.state == V23S_FAILED, PA.end, k, PA.connected);
            CHECK_EQ_I(PA.state, V23S_FAILED); CHECK_EQ_I(PA.end, V23_END_NO_CARRIER); CHECK(k <= 62); CHECK_EQ_I(PA.connected, 0);
        }
    }
}

static void speech(void)
{
    static uint8_t got[8192];
    v32line_cfg lc;
    int k, n;

    printf("half duplex without V.8 (the answerer's V.23 alone): 30 s of speech on the line\n");
    {
        long conn = 0;
        line_cfg(&lc, 10, -60, 12);
        v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
        ckind = C_SPEECH;
        start_answer(V8_MOD_V23HD, ANS_V23_OPT_HALF);
        for (k = 0; k < 36; k++) { run(MS(1000)); if (A.connected) conn = 1; }
        n = v14_read(&a_dte, got, (int)sizeof got);
        printf("  connected %ld, characters out of it %d, answerer phase %d\n", conn, n, A.phase);
        CHECK_EQ_I(conn, 0);
    }
}
/* ------------------------------------------------------------------
 * the engine alone, two raw ends with no V.8 (the start as after an
 * answer tone): receive levels, the backward channel under our own
 * forward channel's echo, and noise, each a call with text both ways */
static int sweep_call(double loss, double noise, double echo, int mode1, int half)
{
    v32line_cfg lc;
    v23_cfg c;
    int c_ok, a_ok, n1, n2;
    line_cfg(&lc, loss, noise, echo);
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    raw_cfg(&c, half ? V23_HALF : V23_SEND_BWD, V23_START_LISTEN, 0, mode1, &c_dte); v23_init(&PC, &c); ckind = C_RAW;
    raw_cfg(&c, half ? V23_HALF : V23_SEND_FWD, V23_START_MARK, 1, mode1, &a_dte); v23_init(&PA, &c); akind = A_RAW_ANS; a_ans_ms = 0;
    if (to_data(5000) < 0) return 0;
    if (half) {
        /* each turn read 3 s on: nothing but the text comes out */
        int ok;
        g_tail_ms = 3000;
        ok = half_turn(&PA, &a_dte, &c_dte, down_text, 0, &n1) && half_turn(&PC, &c_dte, &a_dte, up_text, 0, &n2);
        g_tail_ms = 500;
        return ok;
    }
    exchange("", 3000, &c_ok, &a_ok, 1);
    return c_ok && a_ok;
}

/* calls out of three line seeds that carried the text whole */
static int of3(double loss, double noise, double echo, int mode1, int half)
{
    int s, ok = 0;
    for (s = 0; s < 3; s++) { g_seed = 7 + 1000u * (unsigned)s; ok += sweep_call(loss, noise, echo, mode1, half); }
    g_seed = 7;
    return ok;
}

/* our ends send 3000 RMS, -14.5 dBm0 */
static void sweep_loss(void)
{
    static const double loss[] = { 0, 10, 20, 26, 30, 36, 42 };
    unsigned i;
    int a, m1, h;

    printf("the engine on its own (raw ends, no V.8): calls out of 3 line seeds with all the text\n");
    printf("  line loss (no noise; echo 6 dB below the transmit level, asymmetric):\n");
    for (i = 0; i < sizeof loss / sizeof loss[0]; i++) {
        a = of3(loss[i], -300, 6, 0, 0); m1 = of3(loss[i], -300, 6, 1, 0); h = of3(loss[i], -300, 300, 0, 1);
        printf("    %2.0f dB (received at %5.1f dBm0): mode 2 %d, mode 1 %d, half duplex %d\n", loss[i], -14.5 - loss[i], a, m1, h);
        /* V.23 8.4: on above -43 dBm, off below -48; between, either */
        if (loss[i] <= 26) { CHECK_EQ_I(a, 3); CHECK_EQ_I(m1, 3); CHECK_EQ_I(h, 3); }
        if (loss[i] >= 36) { CHECK_EQ_I(a, 0); CHECK_EQ_I(m1, 0); CHECK_EQ_I(h, 0); }
    }
}

static void sweep_echo(void)
{
    static const double echo[] = { 12, 6, 0 };
    unsigned i;
    int a, m1;

    printf("  our own signal's echo (20 dB loss: the far end's arrives 20 dB down, plus the echo's own loss):\n");
    for (i = 0; i < sizeof echo / sizeof echo[0]; i++) {
        a = of3(20, -300, echo[i], 0, 0); m1 = of3(20, -300, echo[i], 1, 0);
        printf("    echo %2.0f dB down: mode 2 %d, mode 1 %d\n", echo[i], a, m1);
        CHECK_EQ_I(a, 3); CHECK_EQ_I(m1, 3);
    }
}

static void sweep_noise(void)
{
    static const double noise[] = { -60, -50, -45, -40, -35, -30 };
    unsigned i;
    int a, m1, h;

    printf("  noise at each receiver (10 dB loss: the far end at -24.5 dBm0; echo 12 dB down, asymmetric):\n");
    for (i = 0; i < sizeof noise / sizeof noise[0]; i++) {
        a = of3(10, noise[i], 12, 0, 0); m1 = of3(10, noise[i], 12, 1, 0); h = of3(10, noise[i], 300, 0, 1);
        printf("    %3.0f dBm0: mode 2 %d, mode 1 %d, half duplex %d\n", noise[i], a, m1, h);
        if (noise[i] <= -40) { CHECK_EQ_I(a, 3); CHECK_EQ_I(m1, 3); }
        /* half duplex: hiss over the detector's off threshold reads as a
         * carrier between turns */
        if (noise[i] <= -50) CHECK_EQ_I(h, 3);
    }
}

/* The end of JM can arrive after the caller has switched to V.23.
 * Also check a peer that sends its first preamble immediately. */
static void half_startup(void)
{
    static const uint8_t data[] = { 0x00, 0xff, 0x55, 0xaa, 0x01, 0x80, 0x33, 0x44 };
    uint8_t got[32];
    v32line_cfg lc;
    long saved = g_delay;
    int slow, k, n;

    g_delay = MS(67);
    line_cfg(&lc, 10, -55, 12);
    g_delay = saved;
    v14_init(&c_dte); v14_init(&a_dte); begin(&lc);
    start_orig(V8_MOD_V23HD, ORIG_V23_OPT_HALF);
    start_answer(V8_MOD_V23HD, ANS_V23_OPT_HALF);
    CHECK(to_data(20000) > 0);
    run(MS(300));
    CHECK_EQ_I(v14_read(&c_dte, got, sizeof got), 0);
    CHECK_EQ_I(v14_read(&a_dte, got, sizeof got), 0);

    for (slow = 0; slow <= 1; slow++) {
        v23_cfg c;
        v14_init(&c_dte); v14_init(&a_dte);
        raw_cfg(&c, V23_HALF, V23_START_LISTEN, 0, slow, &c_dte);
        v23_init(&PC, &c);
        raw_cfg(&c, V23_HALF, V23_START_MARK, 1, slow, &a_dte);
        v23_init(&PA, &c);
        PA.quiet_wait = 1;
        v14_write(&a_dte, data, sizeof data);
        v23_rts(&PA, 1);
        for (k = 0; k < MS(300); k++) {
            v23_tick(&PC, v23_tick(&PA, 0));
            if (!v14_tx_pending(&a_dte)) v23_rts(&PA, 0);
        }
        n = v14_read(&c_dte, got, sizeof got);
        CHECK(n == (int)sizeof data && !memcmp(got, data, sizeof data));
    }
}

/* the cases of the ARM runner (SPLIT_TESTS) */
#define NCASES 19
int main(int argc, char **argv)
{
    const int only = t_case_arg(argc, argv, NCASES);
    if (T_CASE(only, 1)) half_startup();
    if (T_CASE(only, 2)) v8_calls();
    if (T_CASE(only, 3)) half_duplex();
    if (T_CASE(only, 4)) no_v8();
    if (T_CASE(only, 5)) others_kept();
    if (T_CASE(only, 6)) calling_tone();
    if (T_CASE(only, 7)) half_line();
    if (T_CASE(only, 8)) hiss();
    if (T_CASE(only, 9)) hang_resume();
    if (T_CASE(only, 10)) level_step();
    if (T_CASE(only, 11)) long_page();
    if (T_CASE(only, 12)) quiet_call();
    if (T_CASE(only, 13)) busy_line();
    if (T_CASE(only, 14)) gone_silent();
    if (T_CASE(only, 15)) never_heard();
    if (T_CASE(only, 16)) speech();
    if (T_CASE(only, 17)) sweep_loss();
    if (T_CASE(only, 18)) sweep_echo();
    if (T_CASE(only, 19)) sweep_noise();
    T_REPORT("v23call");
}
