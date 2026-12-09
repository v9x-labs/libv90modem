/* The echo search's storage (#26; unless V90M_OPT_NO_ECHO_SEARCH): the answering
 * modem keeps it in answer_t's union (u.v34w.srch), which x2's, K56flex's,
 * V.32bis's, V.92's and the others' engines share; the calling modem in
 * orig_t, a member of its own. The union is safe only if the V.34 engine,
 * the one thing that reads u.v34w.srch, never runs while another engine owns u:
 * V.34 is entered only through V.8's choice (ans_start_v34: a fresh engine,
 * the search cleared at its Phase 3), and left for good (x2's marker or
 * K56flex's flagged INFO1a, from Phase 2; the call's end). Checked here on
 * every sample of whole calls with the search on at both ends, closed loop
 * over a digital line (test/origpair.h):
 *
 *   - a V.34 call through a retrain of each end's, a renegotiation of each
 *     end's and a cleardown: while V.34 trains or moves data its engine's
 *     search is u.v34w.srch; no other engine's phase comes between, none after;
 *     after the end nothing writes u, nor the caller's search, and the V.34
 *     engine does not run (its sample count stands still);
 *   - an x2 client, which V.8 sends to V.34 and its marker in Phase 2 to x2
 *     (u.x2 over u.v34w.srch): the V.34 engine never ran a sample of Phase 3 or
 *     data (the search never wrote u), and never runs after; x2 carries
 *     data; the caller's search, never started, is all zero.
 *
 * Run under UBSan (make check-ubsan) and ASan (make check-asan-echo) too;
 * ASan cannot see inside a struct, which is why the checks are these. */
#include <stdio.h>
#include <string.h>
#include "test.h"
#include "origpair.h"

/* what one call did, sample by sample */
typedef struct {
    unsigned phases_after;      /* answerer phases seen after its first ANS_V34 (bit per phase) */
    int      in_v34, left_v34;  /* the answerer: in ANS_V34 now; has left it */
    long     reentries;         /* ANS_V34 again after leaving it */
    long     bad_ptr;           /* the V.34 engine running with another search than u.v34w.srch */
    uint32_t dx_now_left;       /* the V.34 engine's sample count when the answerer left V.34 */
    long     dx_ran_after;      /* samples on which that count moved after */
    long     o_reentries;       /* the caller: ORIG_V34 again after leaving it */
    int      o_in_v34, o_left_v34;
    long     o_bad_ptr;
} watch_t;
static watch_t W;

static void watch(int search)
{
    int a_v34 = A.phase == ANS_V34, o_v34 = O.phase == ORIG_V34;
    if (W.in_v34 || W.left_v34) W.phases_after |= 1u << (unsigned)A.phase;
    if (a_v34 && W.left_v34 && !W.in_v34) W.reentries++;
    if (!a_v34 && W.in_v34) { W.left_v34 = 1; W.dx_now_left = A.v34.dx.now; }
    W.in_v34 = a_v34;
    if (a_v34 && search && (A.v34.state == V34A_TRAINING || A.v34.state == V34A_DATA || A.v34.state == V34A_RENEG)
        && A.v34.dx.cfg.srch != &A.u.v34w.srch)
        W.bad_ptr++;
    if (!a_v34 && W.left_v34 && A.v34.dx.now != W.dx_now_left) W.dx_ran_after++;
    if (o_v34 && W.o_left_v34 && !W.o_in_v34) W.o_reentries++;
    if (!o_v34 && W.o_in_v34) W.o_left_v34 = 1;
    W.o_in_v34 = o_v34;
    if (o_v34 && search && (O.e.v34.state == V34O_TRAINING || O.e.v34.state == V34O_DATA || O.e.v34.state == V34O_RENEG)
        && O.e.v34.dx.cfg.srch != &O.srch)
        W.o_bad_ptr++;
}

static void wrun(long ms)
{
    long lim = L.n + 8L * ms;
    while (L.n < lim && !(O.phase == ORIG_FAILED && A.phase == ANS_FAILED)) { step(); watch(1); }
}
static int wdata(long ms)
{
    long lim = L.n + 8L * ms;
    while (L.n < lim && O.phase != ORIG_FAILED && A.phase != ANS_FAILED && !(orig_moving(&O) && answer_moving(&A))) {
        step(); watch(1);
    }
    return orig_moving(&O) && answer_moving(&A);
}
/* the frames each way while ms of data run, from 0.5 s on: some, and
 * (strict) none bad */
static void frames_ok(const char *what, long ms, int strict)
{
    long ga, go, ba, bo;
    wrun(500);      /* (the frame under way when data resumed is not counted) */
    ga = HA.good; go = HO.good; ba = HA.bad; bo = HO.bad;
    wrun(ms);
    printf("  %s: %ld / %ld frames received, %ld / %ld bad\n", what, HA.good - ga, HO.good - go, HA.bad - ba, HO.bad - bo);
    CHECK(HA.good - ga > 20); CHECK(HO.good - go > 20);
    if (strict) { CHECK_EQ_I((int)(HA.bad - ba), 0); CHECK_EQ_I((int)(HO.bad - bo), 0); }
}

static void search_on(void)
{
    /* (start() has no answer_cfg hook for it: the option is read at
     * ans_start_v34, after V.8, long after answer_init) */
    A.cfg.v8_opts |= ANS_V8_OPT_V34_ECHO_SEARCH;
}

static void v34_call(void)
{
    static uint8_t u_end[sizeof A.u], o_end[sizeof O.srch];
    int keeps;
    memset(&W, 0, sizeof W);
    lc_reset();
    start(V8_MOD_V34 | V8_MOD_V22 | V8_MOD_V21, V8_MOD_V34, ORIG_OPT_ECHO_SEARCH, 0);
    search_on();
    CHECK_EQ_I(wdata(30000), 1);
    CHECK_EQ_I(A.phase, ANS_V34); CHECK_EQ_I(O.phase, ORIG_V34);
    frames_ok("V.34, both searches on", 6000, 1);
    keeps = A.u.v34w.srch.keeps;
    CHECK(keeps > 0); CHECK(O.srch.keeps > 0);                 /* (live: snapshots of the receiver) */

    CHECK_EQ_I(answer_retrain(&A), 0);
    while (L.n < 8000L * 120 && answer_moving(&A)) { step(); watch(1); }
    CHECK_EQ_I(wdata(30000), 1);
    printf("  after the answerer's retrain: the search's snapshots %d (were %d)\n", A.u.v34w.srch.keeps, keeps);
    CHECK(A.u.v34w.srch.keeps < keeps);                              /* cleared at its Phase 3 */
    frames_ok("after the answerer's retrain", 4000, 1);

    CHECK_EQ_I(orig_retrain(&O), 0);
    while (L.n < 8000L * 200 && orig_moving(&O)) { step(); watch(1); }
    CHECK_EQ_I(wdata(30000), 1);
    frames_ok("after the caller's retrain", 4000, 1);

    CHECK_EQ_I(answer_renegotiate(&A), 0);
    wrun(200);
    CHECK_EQ_I(wdata(10000), 1);
    CHECK_EQ_I(orig_renegotiate(&O, 0), 0);
    wrun(200);
    CHECK_EQ_I(wdata(10000), 1);
    frames_ok("after a renegotiation of each end's", 4000, 1);

    CHECK_EQ_I(orig_cleardown(&O), 0);
    wrun(10000);
    CHECK_EQ_I(A.phase, ANS_FAILED); CHECK_EQ_I(O.phase, ORIG_FAILED);
    /* nothing writes the union, nor the caller's search, after the end */
    memcpy(u_end, &A.u, sizeof u_end); memcpy(o_end, &O.srch, sizeof o_end);
    { long n; for (n = 0; n < 8000L * 2; n++) { (void)answer_tick_pcm(&A, 0xff); (void)orig_tick(&O, 0); watch(1); } }
    CHECK(memcmp(u_end, &A.u, sizeof u_end) == 0);
    CHECK(memcmp(o_end, &O.srch, sizeof o_end) == 0);

    printf("  answerer: phases after V.34 %#x, re-entries %ld, engine's search elsewhere %ld, V.34 ran after %ld; "
           "caller: re-entries %ld, search elsewhere %ld\n",
           W.phases_after, W.reentries, W.bad_ptr, W.dx_ran_after, W.o_reentries, W.o_bad_ptr);
    CHECK_EQ_I((int)(W.phases_after & ~((1u << ANS_V34) | (1u << ANS_FAILED))), 0);
    CHECK_EQ_I((int)W.reentries, 0); CHECK_EQ_I((int)W.bad_ptr, 0); CHECK_EQ_I((int)W.dx_ran_after, 0);
    CHECK_EQ_I((int)W.o_reentries, 0); CHECK_EQ_I((int)W.o_bad_ptr, 0);
}

static void x2_call(void)
{
    static const uint8_t zero[sizeof O.srch];
    memset(&W, 0, sizeof W);
    lc_reset();
    start(ANS_MODE_V90 | V8_MOD_V34 | V8_MOD_V22 | V8_MOD_V21 | ANS_MODE_X2, V8_MOD_V34 | ORIG_MODE_X2, ORIG_OPT_ECHO_SEARCH, 0);
    search_on();
    CHECK_EQ_I(wdata(40000), 1);
    CHECK_EQ_I(A.phase, ANS_X2); CHECK_EQ_I(O.phase, ORIG_X2);
    CHECK_EQ_I(W.left_v34, 1);                                  /* (it went by V.34's Phase 2) */
    /* (not strict: this harness's x2 upstream loses a frame here, the
     * same with the searches off) */
    frames_ok("x2 after V.34's Phase 2, both searches on", 6000, 0);
    printf("  answerer: phases after V.34 %#x, re-entries %ld, V.34 engine's samples %u, ran after %ld\n",
           W.phases_after, W.reentries, (unsigned)A.v34.dx.now, W.dx_ran_after);
    CHECK_EQ_I((int)(W.phases_after & ~(1u << ANS_V34)), 1 << ANS_X2);
    CHECK_EQ_I((int)W.reentries, 0);
    CHECK_EQ_I((int)A.v34.dx.now, 0);                           /* no Phase 3: u.v34w.srch never written */
    CHECK(memcmp(zero, &O.srch, sizeof zero) == 0);             /* the caller's: never started */
}

int main(void)
{
    printf("echo_union: the echo search's storage, both ends, whole calls\n");
    v34_call();
    x2_call();
    T_REPORT("echo_union");
}
