/* V.32bis's and V.32terbo's slip watch (0.9.0, #58: V90M_OPT_V32_SLIP_REPAIR)
 * through the public API: our caller against our answerer over sim/impair's
 * packet bearer (test/bearerrun.h's modulations and profiles), 60 s of data
 * from 15 s into the call, the option off and on at both ends.
 *   - drift+100 and drift-100 (a sample dropped or repeated every 1.25 s
 *     each way): off, no slip repair; on, repairs at both ends (each a
 *     record: rule v32_slip, action repair, cause rx_frames, not shadow,
 *     modulation V.32bis, and conn V.32terbo above 14400, else V.32bis),
 *     the call up, at least 900 per mille delivered right and more than
 *     off delivered;
 *   - clean and loss: on, no repair at all and the same bits as off (the
 *     watch reads no slip where there is none);
 *   - V.34 over loss: the option changes nothing (the same bits).
 * Printed per case: per mille delivered right, bits checked and wrong,
 * renegotiations, retrains, and each end's slip repairs. Linked with the
 * development archive alone (sim/impair, sim/bert). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "v90modem.h"
#include "test.h"
#include "bearerrun.h"

typedef struct {
    br_res_t r;
    int      slips[2];      /* v32_slip records: the answerer's, the caller's */
    int      bad_rec;       /* v32_slip records not as described above */
} run_t;

static void drain(v90m_t *m, int *slips, int *bad)
{
    v90m_decision d;
    while (v90m_get_decision(m, &d, sizeof d) > 0) {
        if (d.rule != V90M_RULE_V32_SLIP) continue;
        (*slips)++;
        if (d.action != V90M_ACT_REPAIR || d.cause != V90M_CAUSE_RX_FRAMES || d.shadow) (*bad)++;
        /* (Unreleased) modulation V.32bis as before; conn by the rate in force */
        if (d.modulation != V90M_CONN_V32BIS
            || d.conn != (d.tx_bps > 14400 ? V90M_CONN_V32TERBO : V90M_CONN_V32BIS)) (*bad)++;
    }
}

/* br_run's call (bearerrun.h), the records read as it goes */
static void run(const char *mod, const char *profile, uint32_t opts, run_t *x)
{
    static cpair_t p;
    const br_mod_t *m = br_mod(mod);
    bearer_cfg bc;
    cp_ber_t ta, tb;
    v90m_stats sa, sb;
    long first = 8000L * 15, shift = 1, k_end;
    br_res_t *r = &x->r;
    memset(x, 0, sizeof *x);
    CHECK(m != NULL);
    if (!m) return;
    bearer_cfg_clear(&bc);
    CHECK(impair_profile(&bc.ab, profile, first + shift) == 0);
    CHECK(impair_profile(&bc.ba, profile, first + shift + 8000L * 3) == 0);
    bc.ab.seed = 12; bc.ba.seed = 24; bc.seed = 4322;
    cp_options = opts;
    CHECK(cp_init(&p, m->mods, m->mods, m->conn, &bc) == 0);
    cp_options = 0;
    while (p.t_data < 0 && p.k < 8000L * 60) {
        if (!cp_step(&p)) break;
        drain(p.a.m, &x->slips[0], &x->bad_rec); drain(p.b.m, &x->slips[1], &x->bad_rec);
    }
    if (p.t_data >= 0) {
        r->data = 1;
        ta = cp_ber(&p.a); tb = cp_ber(&p.b);
        k_end = p.k + 8000L * 60;
        while (p.k < k_end) {
            int on = cp_step(&p);
            drain(p.a.m, &x->slips[0], &x->bad_rec); drain(p.b.m, &x->slips[1], &x->bad_rec);
            if (!on) break;
        }
        r->secs = (p.k - p.t_data) / 8000.0;
        ta = cp_ber_since(&p.a, ta); tb = cp_ber_since(&p.b, tb);
        r->bits = ta.bits + tb.bits; r->errs = ta.errs + tb.errs;
    }
    r->up = p.a.s.end == V90M_END_NONE && p.b.s.end == V90M_END_NONE;
    r->a_bps = p.a.s.rx_bps; r->b_bps = p.b.s.rx_bps;
    r->expect = (long)((r->a_bps + r->b_bps) * r->secs);
    v90m_get_stats(p.a.m, &sa); v90m_get_stats(p.b.m, &sb);
    r->retrains = sa.retrains + sb.retrains; r->renegs = sa.renegotiations + sb.renegotiations;
    cp_free(&p);
}

static void show(const char *mod, const char *profile, const char *arm, const run_t *x)
{
    printf("  %-9s %-9s %-3s %s %4ld per mille; checked %ld, wrong %ld; renegotiations %u, retrains %u;"
           " slip repairs %d / %d\n", mod, profile, arm, !x->r.data ? "no data" : x->r.up ? "up  " : "LOST",
           br_good_permille(&x->r), x->r.bits, x->r.errs, x->r.renegs, x->r.retrains, x->slips[0], x->slips[1]);
}

int main(void)
{
    static const char *const v32[] = { "V.32bis", "V.32terbo" };
    static const char *const drift[] = { "drift+100", "drift-100" };
    static const char *const none[] = { "clean", "loss" };
    run_t off, on;
    int i, j;
    printf("v32_slip: the slip watch (V90M_OPT_V32_SLIP_REPAIR) off and on, both ends\n");
    for (i = 0; i < 2; i++) {
        for (j = 0; j < 2; j++) {
            run(v32[i], drift[j], 0, &off);
            run(v32[i], drift[j], V90M_OPT_V32_SLIP_REPAIR, &on);
            show(v32[i], drift[j], "off", &off); show(v32[i], drift[j], "on", &on);
            CHECK(off.r.data); CHECK(on.r.data);
            CHECK_EQ_I(off.slips[0] + off.slips[1], 0);
            CHECK(on.slips[0] > 0); CHECK(on.slips[1] > 0);
            CHECK_EQ_I(on.bad_rec, 0);
            CHECK(on.r.up);
            CHECK(br_good_permille(&on.r) >= 900);
            CHECK(br_good_permille(&on.r) > br_good_permille(&off.r));
            CHECK(on.r.bits - on.r.errs > off.r.bits - off.r.errs);
        }
        for (j = 0; j < 2; j++) {
            run(v32[i], none[j], 0, &off);
            run(v32[i], none[j], V90M_OPT_V32_SLIP_REPAIR, &on);
            show(v32[i], none[j], "on", &on);
            CHECK(on.r.data); CHECK(on.r.up);
            CHECK_EQ_I(on.slips[0] + on.slips[1], 0);
            CHECK_EQ_I(on.r.bits, off.r.bits); CHECK_EQ_I(on.r.errs, off.r.errs);
            CHECK_EQ_I(on.r.renegs, off.r.renegs); CHECK_EQ_I(on.r.retrains, off.r.retrains);
        }
    }
    run("V.34", "loss", 0, &off);
    run("V.34", "loss", V90M_OPT_V32_SLIP_REPAIR, &on);
    show("V.34", "loss", "on", &on);
    CHECK(on.r.data);
    CHECK_EQ_I(on.slips[0] + on.slips[1], 0);
    CHECK_EQ_I(on.r.bits, off.r.bits); CHECK_EQ_I(on.r.errs, off.r.errs);
    CHECK_EQ_I(on.r.renegs, off.r.renegs); CHECK_EQ_I(on.r.retrains, off.r.retrains);
    T_REPORT("v32_slip");
}
