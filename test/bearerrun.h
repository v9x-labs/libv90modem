/* One call of this library's modems over a packet bearer with a named
 * fault profile (sim/impair) on both directions, data both ways checked
 * (test/callpair.h): what test/api/test_bearer.c runs for each modulation
 * and profile, `make bearer-soak` for longer, and tools/bearer_trial.c for
 * one seed of an A/B comparison (tools/ab-run.sh). Test side only. */
#ifndef V90D_TEST_BEARERRUN_H
#define V90D_TEST_BEARERRUN_H
#include <stdio.h>
#include <string.h>
#include "callpair.h"

typedef struct { const char *name; unsigned mods; v90m_conn conn; } br_mod_t;
static const br_mod_t BR_MODS[] = {
    { "V.32bis", V90M_MOD_V32BIS, V90M_CONN_V32BIS },
    { "V.22bis", V90M_MOD_V22, V90M_CONN_V22BIS },
    { "V.34", V90M_MOD_V34 | V90M_MOD_V22, V90M_CONN_V34 },
    { "V.90", V90M_MOD_V90 | V90M_MOD_V34, V90M_CONN_V90 },
    /* by name only (br_mod): test_bearer and ber_long run the four above */
    { "V.32terbo", V90M_MOD_V32BIS | V90M_MOD_V32TERBO, V90M_CONN_V32BIS },
    /* (0.9.0, #31) V.92: PCM upstream too, the answerer's rate-up (V90M_OPT_V92_RATE_UP) */
    { "V.92", V90M_MOD_V90 | V90M_MOD_V92 | V90M_MOD_V34, V90M_CONN_V92 },
};
#define BR_NMODS 4
#define BR_NMODS_ALL 6

static inline const br_mod_t *br_mod(const char *name)
{
    int i;
    for (i = 0; i < BR_NMODS_ALL; i++) if (!strcmp(BR_MODS[i].name, name) || !strcmp(BR_MODS[i].name + 2, name)) return &BR_MODS[i];
    return NULL;
}

typedef struct {
    int      data;          /* data mode reached */
    int      up;            /* the call still up at the end */
    double   t_data;        /* s from the call's start */
    double   secs;          /* of data mode run */
    int      a_bps, b_bps;  /* each end's receive rate at the end */
    long     stops;         /* data stopped (both ends) */
    unsigned retrains, renegs;
    long     bits, errs, unchecked, losses;     /* both directions */
    long     expect;        /* bits the rates at the end would have carried */
    impair_stats ab, ba;
} br_res_t;

/* an end set up again with v90m_cfg.options = opts, as cp_end_init made it */
static inline int br_end_opts(cp_end_t *e, v90m_role role, unsigned mods, int alaw, unsigned opts)
{
    v90m_cfg c;
    v90m_cfg_default(&c);
    c.role = role; c.modulations = mods; c.alaw = alaw; c.options = opts;
    c.getbit = cp_get; c.putbit = cp_put; c.user = e;
    return v90m_reset(e->m, &c) == V90M_OK ? 0 : -1;
}

/* the profile on both directions, its first event `first` samples into the
 * call (the B -> A side 3 s after); seed moves both by up to 1 s and seeds
 * the noise fill; data mode run for `secs`; both ends with v90m_cfg.options
 * opts; and (0.9.0, #31) a burst of noise of RMS burst_rms (16-bit units)
 * heard by the answerer for burst_ms, 5 s into data mode and moved as the
 * profile is (0: none). 0, or -1 for a name unknown */
static inline int br_run_burst(const br_mod_t *m, const char *profile, uint32_t seed, long first, double secs, unsigned opts,
                               double burst_rms, long burst_ms, br_res_t *r)
{
    static cpair_t p;
    bearer_cfg bc;
    cp_ber_t ta, tb;
    v90m_stats sa, sb;
    long k_end, shift = (long)(seed % 8000u);
    memset(r, 0, sizeof *r);
    bearer_cfg_clear(&bc);
    if (impair_profile(&bc.ab, profile, first + shift) || impair_profile(&bc.ba, profile, first + shift + 8000L * 3)) return -1;
    bc.ab.seed = 11 + seed; bc.ba.seed = 23 + seed; bc.seed = 4321 + seed;
    if (cp_init(&p, m->mods, m->mods, m->conn, &bc)) return -1;
    if (opts && (br_end_opts(&p.a, V90M_ROLE_ANSWER, m->mods, bc.law == 1, opts)
                 || br_end_opts(&p.b, V90M_ROLE_ORIGINATE, m->mods, bc.law == 1, opts))) { cp_free(&p); return -1; }
    if (cp_to_data(&p, 8000L * 60) == 0) {
        r->data = 1;
        r->t_data = p.t_data / 8000.0;
        ta = cp_ber(&p.a); tb = cp_ber(&p.b);
        k_end = p.k + (long)(secs * 8000);
        if (burst_rms > 0 && burst_ms > 0) {
            long b0 = p.k + 8000L * 5 + shift, b1 = b0 + 8L * burst_ms;
            do p.line.c.noise_a = p.k >= b0 && p.k < b1 ? burst_rms : 0;
            while (p.k < k_end && cp_step(&p));
        } else {
            while (p.k < k_end && cp_step(&p)) ;
        }
        r->secs = (p.k - p.t_data) / 8000.0;
        ta = cp_ber_since(&p.a, ta); tb = cp_ber_since(&p.b, tb);
        r->bits = ta.bits + tb.bits; r->errs = ta.errs + tb.errs;
        r->unchecked = ta.unlocked + tb.unlocked; r->losses = ta.losses + tb.losses;
    }
    r->up = p.a.s.end == V90M_END_NONE && p.b.s.end == V90M_END_NONE;
    r->a_bps = p.a.s.rx_bps; r->b_bps = p.b.s.rx_bps;
    r->expect = (long)((r->a_bps + r->b_bps) * r->secs);
    r->stops = p.a.stops + p.b.stops;
    v90m_get_stats(p.a.m, &sa); v90m_get_stats(p.b.m, &sb);
    r->retrains = sa.retrains + sb.retrains; r->renegs = sa.renegotiations + sb.renegotiations;
    r->ab = p.line.ab.st; r->ba = p.line.ba.st;
    cp_free(&p);
    return 0;
}

static inline int br_run_opts(const br_mod_t *m, const char *profile, uint32_t seed, long first, double secs, unsigned opts,
                              br_res_t *r)
{
    return br_run_burst(m, profile, seed, first, secs, opts, 0, 0, r);
}

static inline int br_run(const br_mod_t *m, const char *profile, uint32_t seed, long first, double secs, br_res_t *r)
{
    return br_run_opts(m, profile, seed, first, secs, 0, r);
}

/* the share of the run's data delivered and found right, per thousand */
static inline long br_good_permille(const br_res_t *r)
{
    long good = r->bits - r->errs;
    if (r->expect <= 0) return 0;
    if (good > r->expect) good = r->expect;
    return (long)((long long)good * 1000 / r->expect);  /* 64-bit: good * 1000 overflows a 32-bit long */
}

static inline void br_print(const br_mod_t *m, const char *profile, const br_res_t *r)
{
    printf("  %-7s %-12s %s", m->name, profile, !r->data ? "no data mode" : r->up ? "up" : "LOST");
    if (r->data)
        printf(" after %.0f s of data; rates %d/%d; data stopped %ldx, retrains %u, renegotiations %u;"
               " %ld bits checked, %ld wrong, %ld unchecked, %ld lock losses; %ld.%ld %% delivered right",
               r->secs, r->a_bps, r->b_bps, r->stops, r->retrains, r->renegs, r->bits, r->errs, r->unchecked,
               r->losses, br_good_permille(r) / 10, br_good_permille(r) % 10);
    printf("\n");
    printf("      faults A->B: lost %ld, late %ld, dup %ld, slips %ld/%ld, jerks %ld, spikes %ld/%ld re-timed, underruns %ld, re-centres %ld;"
           " B->A: lost %ld, late %ld, dup %ld, slips %ld/%ld, jerks %ld, spikes %ld/%ld, underruns %ld, re-centres %ld\n",
           r->ab.lost, r->ab.late, r->ab.dups, r->ab.slips_drop, r->ab.slips_rep, r->ab.jerks,
           r->ab.spikes_retimed, r->ab.spikes_absorbed + r->ab.spikes_retimed, r->ab.underruns, r->ab.recentres,
           r->ba.lost, r->ba.late, r->ba.dups, r->ba.slips_drop, r->ba.slips_rep, r->ba.jerks,
           r->ba.spikes_retimed, r->ba.spikes_absorbed + r->ba.spikes_retimed, r->ba.underruns, r->ba.recentres);
}

#endif
