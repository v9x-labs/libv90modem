/* bearer-trial: one call of this library's modems over a packet bearer
 * with one of sim/impair's fault profiles, for A/B comparisons
 * (tools/ab-run.sh): one line of result, exit 0 for a pass, 1 for a fail, 2
 * for a usage error.
 *
 *   build/bearer-trial [-s SECS] [-f FIRST] [-g PERMILLE] [-o OPTIONS] [-n RMS [-b MS]] MOD PROFILE SEED
 *
 *   MOD       V.32bis, V.22bis, V.34, V.90, V.32terbo, V.92 (or 32bis, 22bis,
 *             34, 90, 32terbo, 92)
 *   PROFILE   one of sim/impair's (clean, loss, late, dup, drift+100,
 *             drift-100, ht802v2, ht802v2-sntp, ht802v2-wrap, audiocodes)
 *   SEED      moves the profile's events by up to a second and seeds the
 *             noise fill: each seed is another trial of the same fault
 *   -s SECS   data mode to run, 60 by default
 *   -f FIRST  the first events this many seconds into the call (15)
 *   -o N      v90m_cfg.options for both ends, decimal (2: V90M_OPT_NO_ECHO_SEARCH,
 *             the echo search off, on by default since #69; 1024:
 *             V90M_OPT_ECHO_SEARCH, which turned it on before #69, now nothing;
 *             4096: V90M_OPT_V32_SLIP_REPAIR; 64: V90M_OPT_RETRAIN_CLEAN;
 *             32: V90M_OPT_V92_RATE_UP; 512: V90M_OPT_V90_SLIP_REPAIR;
 *             8: V90M_OPT_CLICK_RENEG)
 *   -g N      a pass needs the call up at the end and at least N per
 *             thousand of the data delivered right (900)
 *   -n RMS    (0.9.0, #31) a burst of noise heard by the answerer, RMS in
 *             16-bit units, 5 s into data mode (moved by SEED as the
 *             profile is), on top of the profile: 0 none (the default)
 *   -b MS     the burst's length (800)
 *
 * The line: PASS|FAIL MOD PROFILE SEED up|LOST|nodata good=N/1000
 * stops=N retrains=N renegs=N bits=N errs=N rates=A/B (each end's receive
 * rate at the end: A answers). Host tool (test side: double),
 * not installed; `make build/bearer-trial` (any BUILD). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "v90modem.h"
#include "bearerrun.h"

static int usage(void)
{
    fprintf(stderr, "usage: bearer-trial [-s SECS] [-f FIRST] [-g PERMILLE] [-o OPTIONS] [-n RMS [-b MS]] MOD PROFILE SEED\n");
    return 2;
}

int main(int argc, char **argv)
{
    double secs = 60, first = 15, burst = 0, burst_ms = 800;
    long good_min = 900;
    unsigned opts = 0;
    int i = 1, pass;
    const br_mod_t *m;
    br_res_t r;
    char *end;
    unsigned long seed;
    while (i < argc && argv[i][0] == '-' && argv[i][1] && argv[i][2] == 0 && i + 1 < argc) {
        char o = argv[i][1];
        double v = strtod(argv[i + 1], &end);
        if (*end || v < 0) return usage();
        if (o == 's') secs = v; else if (o == 'f') first = v; else if (o == 'g') good_min = (long)v;
        else if (o == 'o') opts = (unsigned)v; else if (o == 'n') burst = v; else if (o == 'b') burst_ms = v;
        else return usage();
        i += 2;
    }
    if (argc - i != 3) return usage();
    m = br_mod(argv[i]);
    seed = strtoul(argv[i + 2], &end, 10);
    if (!m || *end) return usage();
    if (br_run_burst(m, argv[i + 1], (uint32_t)seed, (long)(first * 8000), secs, opts, burst, (long)burst_ms, &r)) {
        fprintf(stderr, "bearer-trial: no profile %s, or options 0x%x refused\n", argv[i + 1], opts);
        return 2;
    }
    pass = r.data && r.up && br_good_permille(&r) >= good_min;
    printf("%s %s %s %lu %s good=%ld/1000 stops=%ld retrains=%u renegs=%u bits=%ld errs=%ld rates=%d/%d\n",
           pass ? "PASS" : "FAIL",
           m->name, argv[i + 1], seed, !r.data ? "nodata" : r.up ? "up" : "LOST", br_good_permille(&r), r.stops,
           r.retrains, r.renegs, r.bits, r.errs, r.a_bps, r.b_bps);
    return pass ? 0 : 1;
}
