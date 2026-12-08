/* The answering modem (modem/answer) and V.FC (ANS_V8_OPT_VFC, issue #43):
 * sim/vfccall's 800 Hz under our answer tone takes the call to ANS_VFC and
 * data at 14400 both ways, bit for bit, until the caller goes (ANS_END_LOST),
 * with V.8's ANSam or (ANS_V8_OPT_NO_V8) the plain answer tone; without the option the same caller
 * never reaches it; with it, callers of other kinds (V.8 and V.32bis, AA
 * and V.32bis, V.22bis without V.8) connect as before. */
#include <stdio.h>
#include <string.h>
#include <math.h>
#include "test.h"
#include "../modem/answer.h"
#include "../sim/v8call.h"
#include "../sim/v32call.h"
#include "../sim/v32line.h"
#include "../sim/callpeer.h"
#include "../sim/vfccall.h"

/* 200 zeros, a one, then a pseudo-random stream; the checker finds the
 * one (V.FC's receivers deliver their first 25 bits as ones) */
typedef struct { uint32_t l; int n; } src_t;
typedef struct { uint32_t l; int zeros, synced; long bits, errs; } chk_t;
static int src_bit(void *u)
{
    src_t *s = u;
    if (s->n < 201) return s->n++ == 200;
    s->l = s->l * 1103515245u + 12345u;
    return (s->l >> 16) & 1;
}
static void chk_bit(void *u, int b)
{
    chk_t *c = u;
    if (!c->synced) {
        if (!b) c->zeros++;
        else { if (c->zeros >= 48) c->synced = 1; c->zeros = 0; }
        return;
    }
    c->l = c->l * 1103515245u + 12345u;
    c->bits++;
    c->errs += b != (int)((c->l >> 16) & 1);
}

enum { PEER_VFC, PEER_V32_V8, PEER_V32_AA, PEER_V22 };
static answer_t A; static vfccall_t F; static v32call_t C; static v8call_t V8; static callpeer_t P; static v32line_t L;
static src_t a_src, c_src; static chk_t a_chk, c_chk;
static int peer_kind, mute; static long c_wait; static int16_t a_rx; static long now;

static int  a_get(void *u) { (void)u; return src_bit(&a_src); }
static void a_put(void *u, int b) { (void)u; chk_bit(&a_chk, b); }
static int  c_get(void *u) { (void)u; return src_bit(&c_src); }
static void c_put(void *u, int b) { (void)u; chk_bit(&c_chk, b); }

static double peer(void *u, double rx)
{
    long q = lrint(rx);
    int16_t x = (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q);
    (void)u;
    if (mute) return 0;
    switch (peer_kind) {
    case PEER_VFC: return vfccall_tick(&F, x);
    case PEER_V22: return callpeer_tick(&P, x);
    case PEER_V32_V8:
        if (V8.state != V8C_DONE) { int16_t tx = 0; v8call_tick(&V8, x, &tx); return tx; }
        return v32call_tick(&C, rx);
    default:
        if (c_wait > 0) { c_wait--; return 0; }
        return v32call_tick(&C, rx);
    }
}

static void start(int kind, unsigned v8_opts)
{
    const unsigned ALL = ANS_MODE_V90 | V8_MOD_V34 | V8_MOD_V32 | V8_MOD_V22 | V8_MOD_V21;
    answer_cfg ac; vc_cfg cc; v32line_cfg lc; v8_menu_t cm;
    memset(&a_src, 0, sizeof a_src); memset(&c_src, 0, sizeof c_src);
    memset(&a_chk, 0, sizeof a_chk); memset(&c_chk, 0, sizeof c_chk);
    a_src.l = c_chk.l = 1; c_src.l = a_chk.l = 7;
    memset(&lc, 0, sizeof lc);
    /* our hybrid's echo 20 dB down (our canceller's); the callers' 20 dB
     * too, but none for sim/vfccall, which has no canceller */
    lc.mulaw = 1; lc.loss_db = 6; lc.delay = 200; lc.near_db = 20; lc.far_db = 300;
    lc.c_near_db = kind == PEER_VFC ? 300 : 20; lc.c_far_db = 300;
    lc.noise_a_dbm0 = -60; lc.noise_c_dbm0 = -60; lc.seed = 1;
    memset(&ac, 0, sizeof ac);
    ac.level = 3000; ac.modes = ALL; ac.v8_opts = (uint8_t)v8_opts; ac.getbit = a_get; ac.putbit = a_put;
    answer_init(&A, &ac);
    peer_kind = kind; c_wait = 8000; mute = 0;
    vfccall_init(&F, c_get, c_put, NULL);
    memset(&cc, 0, sizeof cc);
    cc.level = 3000; cc.rates = V32_RALL; cc.trn_len = 1280; cc.getbit = c_get; cc.putbit = c_put; cc.user = NULL;
    v32call_init(&C, &cc);
    memset(&cm, 0, sizeof cm);
    cm.call_function = V8_CALLF_DATA; cm.modes = V8_MOD_V32 | V8_MOD_V22; cm.n_mod_octets = 3;
    v8call_init(&V8, 8000, 4243, &cm);
    callpeer_init(&P, 0, 0, 1, 3000);
    v32line_init(&L, &lc);
    a_rx = 0; now = 0;
}

static void run(long samples)
{
    while (samples-- > 0) { a_rx = v32line_tick(&L, answer_tick(&A, a_rx), peer, NULL); now++; }
}

/* our side connected (and the V.FC caller decoding our data); 0 if either fails or time runs out */
static int to_data(int max_ms)
{
    long end = now + 8L * max_ms;
    while (now < end) {
        run(8);
        if (A.phase == ANS_FAILED) return 0;
        if (A.connected && (peer_kind != PEER_VFC || vfccall_data(&F))) return 1;
    }
    return 0;
}

static void vfc_call(void)
{
    printf("a V.FC caller, ANS_V8_OPT_VFC\n");
    start(PEER_VFC, ANS_V8_OPT_VFC);
    CHECK_EQ_I(to_data(20000), 1);
    printf("  phase %d, %d bit/s, connected at %.2f s\n", A.phase, A.bitrate, now / 8000.0);
    CHECK_EQ_I(A.phase, ANS_VFC); CHECK_EQ_I(A.used_v8, 0);
    CHECK_EQ_I(A.modulation, ANS_MOD_VFC); CHECK_EQ_I(A.bitrate, 14400);
    CHECK_EQ_I(A.u.vfc.r_far, VFC_RATE_14400); CHECK_EQ_I(A.u.vfc.e_far, VFC_E_14400);
    run(8000L * 4);
    printf("  4 s of data: %ld / %ld bits (caller / us), %ld / %ld bad; SNR %.1f dB\n",
           c_chk.bits, a_chk.bits, c_chk.errs, a_chk.errs, vfc_ans_snr_db10(&A.u.vfc) / 10.0);
    CHECK_EQ_I(A.phase, ANS_VFC); CHECK_EQ_I(A.connected, 1);
    CHECK(c_chk.bits > 14400L * 3); CHECK(a_chk.bits > 14400L * 3);
    CHECK_EQ_I(c_chk.errs, 0); CHECK_EQ_I(a_chk.errs, 0);
    CHECK(vfc_ans_snr_db10(&A.u.vfc) > 250);
    /* the caller goes away: lost after 1 s of no carrier */
    mute = 1;
    {
        long t;
        for (t = 0; t < 8000L * 3 && A.phase != ANS_FAILED; t += 8) run(8);
        printf("  the caller gone: phase %d end %d after %.2f s\n", A.phase, A.end, t / 8000.0);
        CHECK_EQ_I(A.phase, ANS_FAILED); CHECK_EQ_I(A.end, ANS_END_LOST); CHECK_EQ_I(A.connected, 0);
        CHECK(t >= 8000L && t < 8000L * 3 / 2);
    }
}

/* with no V.8 at all (ANS_V8_OPT_NO_V8): the same under the plain answer tone */
static void vfc_no_v8(void)
{
    printf("a V.FC caller, ANS_V8_OPT_VFC and ANS_V8_OPT_NO_V8\n");
    start(PEER_VFC, ANS_V8_OPT_VFC | ANS_V8_OPT_NO_V8);
    CHECK_EQ_I(to_data(20000), 1);
    printf("  phase %d, %d bit/s, connected at %.2f s\n", A.phase, A.bitrate, now / 8000.0);
    CHECK_EQ_I(A.phase, ANS_VFC); CHECK_EQ_I(A.modulation, ANS_MOD_VFC);
    run(8000L * 2);
    CHECK(a_chk.bits > 14400L); CHECK(c_chk.bits > 14400L);
    CHECK_EQ_I(c_chk.errs, 0); CHECK_EQ_I(a_chk.errs, 0);
}

/* the same caller, the option off: its 800 Hz is not listened for */
static void vfc_off(void)
{
    long t;
    int seen = 0;
    printf("a V.FC caller, the option off\n");
    start(PEER_VFC, 0);
    for (t = 0; t < 8000L * 8; t += 8) { run(8); seen |= A.phase == ANS_VFC; }
    printf("  phase %d after 8 s, connected %d\n", A.phase, A.connected);
    CHECK_EQ_I(seen, 0); CHECK_EQ_I(A.connected, 0);
}

/* other callers with the option on: as without it */
static void others(void)
{
    printf("other callers, ANS_V8_OPT_VFC\n");
    start(PEER_V32_V8, ANS_V8_OPT_VFC);
    CHECK_EQ_I(to_data(30000), 1);
    CHECK_EQ_I(A.phase, ANS_V32); CHECK_EQ_I(A.used_v8, 1); CHECK_EQ_I(A.modulation, ANS_MOD_V32BIS);
    run(8000L * 2);
    CHECK(a_chk.bits > 14400L); CHECK_EQ_I(a_chk.errs, 0); CHECK_EQ_I(c_chk.errs, 0);
    printf("  V.8 and V.32bis: %d bit/s, %ld bits, %ld bad\n", A.bitrate, a_chk.bits, a_chk.errs);
    start(PEER_V32_AA, ANS_V8_OPT_VFC);
    CHECK_EQ_I(to_data(30000), 1);
    CHECK_EQ_I(A.phase, ANS_V32); CHECK_EQ_I(A.used_v8, 0); CHECK_EQ_I(A.modulation, ANS_MOD_V32BIS);
    printf("  AA and V.32bis: %d bit/s\n", A.bitrate);
    start(PEER_V22, ANS_V8_OPT_VFC);
    CHECK_EQ_I(to_data(30000), 1);
    CHECK_EQ_I(A.phase, ANS_V22); CHECK_EQ_I(A.used_v8, 0);
    printf("  V.22bis without V.8: %d bit/s\n", A.bitrate);
}

int main(void)
{
    vfc_call();
    vfc_no_v8();
    vfc_off();
    others();
    T_REPORT("test_answer_vfc");
}
