/* call-replay: the library's calling side, open loop, on the far end's
 * channel of a recording (0.8.0 C1): what our caller would have done had it
 * been the one calling, and what it decoded of the server's signal. The
 * recording does not answer what we send, so it shows how far our caller
 * follows the server, not whether a call would complete. Only through
 * tools/replay-proof.sh (its gough-call sets).
 *
 *   call-replay [-x | -k] [-a] FILE
 *
 * FILE: a bare one-direction G.711 file, the server's channel (a Gough
 * channel's _L). -x: offer x2 (with V.34); -k: offer K56flex (with V.34);
 * neither: V.34 alone. -a: the file is A-law (and our caller's line too).
 *
 * Prints, sample numbers from the file's first:
 *   onset N         the first 10 ms block whose 2100 Hz share of the power
 *                   (Goertzel) is at least 0.3 (as tools/g711pair2rec.py),
 *                   or -1
 *   tone N KIND     our caller told the answer tone (v8orig: ANSam or ANS)
 *   phase N NAME    each change of the caller's phase (orig.h)
 *   then what the engine of the call saw (the x2 and K56flex clients add
 *   their lines: the server's INFO0a, the marker, the script and training
 *   segments recognised) and "end N PHASE END" at the end of the file.
 * Exits 0, 2 on a file it cannot read. Host tool, not installed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../modem/orig.h"
#include "../v90/v90_pcm.h"
#include "rec.h"

static uint8_t file[(24 << 20) + 64];

static int nop_get(void *u) { (void)u; return 1; }
static void nop_put(void *u, int b) { (void)u; (void)b; }

static const char *phase_name(int p)
{
    static const char *n[] = { "V8", "LEGACY", "V22", "V21", "FAILED", "V32", "V34", "V90", "BELL", "X2", "K56" };
    return p >= 0 && p < (int)(sizeof n / sizeof n[0]) ? n[p] : "?";
}

/* the onset rule of tools/g711pair2rec.py: 10 ms blocks, 2100 Hz share */
static long onset_of(const uint8_t *g, long n, int alaw)
{
    double w = 2.0 * 3.14159265358979323846 * 2100.0 / 8000.0, c = 2.0 * cos(w);
    long b, k;
    for (b = 0; b + 80 <= n; b += 80) {
        double s1 = 0, s2 = 0, pw = 0, s0, p;
        for (k = 0; k < 80; k++) {
            double x = (double)v90_octet_linear(alaw, g[b + k]);
            pw += x * x;
            s0 = x + c * s1 - s2; s2 = s1; s1 = s0;
        }
        p = s1 * s1 + s2 * s2 - c * s1 * s2;
        if (pw > 0 && 2.0 * p / (80.0 * pw) >= 0.3) return b;
    }
    return -1;
}

/* what the engine of the call saw, as it changes (the x2 and K56flex
 * clients add their lines here) */
static void trace(const orig_t *o, long k)
{
    static int said0a, saidmk;
    /* V.34's Phase 2: the server's INFO0a (bits 21-23 max_sr_diff, 24 CME) */
    if (o->phase == ORIG_V34 && o->e.v34.state == V34O_PHASE2 && o->e.v34.p2.got0a && !said0a) {
        const info0_t *i = &o->e.v34.p2.info0a;
        said0a = 1;
        printf("info0a %ld bit21 %d bit22 %d bit23 %d bit24 %d (max_sr_diff %d, cme %d)\n", k, i->max_sr_diff & 1,
               (i->max_sr_diff >> 1) & 1, (i->max_sr_diff >> 2) & 1, i->cme, i->max_sr_diff, i->cme);
    }
    /* x2: the server is x2 and our marker is due (orig.c start_x2) */
    if (o->phase == ORIG_X2 && !saidmk) {
        saidmk = 1;
        printf("x2 %ld marker due at %ld (body %02x)\n", k, k + (long)o->e.x2.cfg.mark_in, X2C_MARKER_BODY);
    }
    /* K56flex: V.8bis as the responding station, and Phase 2's INFO1a */
    if (o->k56_on) {
        static int last_r = -1, said_res, said_1a, said_cl;
        if (orig_phase_now(o) == ORIG_V8 && !o->k56_res && (int)o->e.k56r.state != last_r) {
            last_r = (int)o->e.k56r.state;
            printf("k56 %ld V.8bis state %d%s\n", k, last_r, last_r == V8R_GAP_CRD ? (o->e.k56r.mre ? " (MRe heard)" : " (CRe heard)") : "");
        }
        if (orig_phase_now(o) == ORIG_V8 && !o->k56_res && o->e.k56r.cl_vers >= 0 && !said_cl) {
            said_cl = 1;
            printf("k56 %ld the server's CL: version octet %02x\n", k, o->e.k56r.cl_vers);
        }
        if (o->k56_res && !said_res) {
            said_res = 1;
            printf("k56 %ld V.8bis result %d (our MS version %d)\n", k, o->k56_res, o->k56_ver);
        }
        if ((o->phase == ORIG_V34 || o->phase == ORIG_K56) && !said_1a
            && (o->phase == ORIG_K56 || o->e.v34.p2.t_info1a >= 0)) {
            said_1a = 1;
            if (o->phase == ORIG_K56)
                printf("k56 %ld INFO1a flagged K56flex (A-law %d)\n", k, o->e.k56.cfg.alaw);
            else
                printf("k56 %ld INFO1a offset %03x (K56flex %d, A-law %d)\n", k, (unsigned)o->e.v34.p2.info1a.freq_off & 0x3ff,
                       k56c_info1a_k56(o->e.v34.p2.info1a.freq_off), k56c_info1a_alaw(o->e.v34.p2.info1a.freq_off));
        }
    }
    if (o->k56_ran) {
        /* the K56flex client: the training's parts as it found them */
        static int last_ds = -1, last_st = -1, said_mp, said_mpa;
        const k56c_t *c = &o->e.k56;
        if (c->ds != last_ds) {
            last_ds = c->ds;
            printf("k56 %ld downstream part %d (R1 %ld, TRN1B %s, grid0 %ld, rbs %02x, pad %d, line N %d, rate %d)\n", k,
                   c->ds, (long)c->r1_at, c->trn1b ? "yes" : "no", (long)c->grid0, c->rbs, c->pad, c->line_n, c->rate);
        }
        if ((int)c->state != last_st) { last_st = (int)c->state; printf("k56 %ld state %d error %d\n", k, last_st, c->error); }
        if (c->got_mp && !said_mp) {
            said_mp = 1;
            printf("k56 %ld the server's MP: rate_ca %d rate_ac %d mask %04x\n", k, c->far_mp.max_ca, c->far_mp.max_ac, c->far_mp.rates);
        }
        if (c->got_mpa && !said_mpa) { said_mpa = 1; printf("k56 %ld the server's MP'\n", k); }
    }
    if (o->x2_ran) {
        /* the client's states, and what it found of the server's script */
        static const char *const st[] = { "MARK_WAIT", "MARKER", "P3", "QUIET", "P4", "MP", "START", "DATA", "RENEG",
                                          "RT", "ENDED" };
        static int last_st = -1, last_ds = -1, said_pad, said_rec;
        const x2c_t *c = &o->e.x2;
        if ((int)c->state != last_st) {
            last_st = (int)c->state;
            printf("x2 %ld state %s%s", k, last_st >= 0 && last_st <= X2CL_ENDED ? st[last_st] : "?",
                   c->state == X2CL_ENDED ? "" : "\n");
            if (c->state == X2CL_ENDED) printf(" error %d\n", c->error);
        }
        if (c->ds != last_ds) {
            last_ds = c->ds;
            printf("x2 %ld downstream part %d (k %ld; J words good %d; line N %d)\n", k, c->ds, (long)c->k, c->jw_good, c->line_n);
        }
        if (c->pad_frames >= 64 && !said_pad) { said_pad = 1; printf("x2 %ld pad measured %d\n", k, c->pad); }
        if (c->recs && !said_rec) {
            said_rec = 1;
            printf("x2 %ld the server's record %04x %04x (up N %d)\n", k, c->rec_w0, c->rec_w1, c->rec_up_n);
        }
    }
}

int main(int argc, char **argv)
{
    int alaw = 0, i, last = -1, told = 0;
    unsigned mods = 0;
    long len, k;
    orig_cfg oc;
    static orig_t o;
    for (i = 1; i < argc - 1; i++) {
        if (!strcmp(argv[i], "-a")) alaw = 1;
        else if (!strcmp(argv[i], "-x")) mods |= ORIG_MODE_X2;
        else if (!strcmp(argv[i], "-k")) mods |= ORIG_MODE_K56;
        else break;
    }
    if (i != argc - 1) { fprintf(stderr, "usage: call-replay [-x | -k] [-a] FILE\n"); return 2; }
    len = rec_read("call-replay", argv[i], file, sizeof file);
    if (len < 0) { fprintf(stderr, "call-replay: cannot read %s\n", argv[i]); return 2; }
    printf("onset %ld\n", onset_of(file, len, alaw));
    memset(&oc, 0, sizeof oc);
    oc.level = 3000;
    oc.modes = V8_MOD_V34 | mods;
    oc.echo_delay = -1;
    oc.law = alaw ? 2 : 1;
    if (alaw) oc.opts |= K56C_OPT_ALAW | X2C_OPT_ALAW;
    oc.getbit = nop_get; oc.putbit = nop_put; oc.user = NULL;
    orig_init(&o, &oc);
    for (k = 0; k < len; k++) {
        (void)orig_tick(&o, (int16_t)v90_octet_linear(alaw, file[k]));
        if (!told && o.v8.answer_tone != ANST_NONE) {
            printf("tone %ld %s\n", k, o.v8.answer_tone == ANST_ANSAM ? "ANSam" : "ANS");
            told = 1;
        }
        if ((int)o.phase != last) { last = (int)o.phase; printf("phase %ld %s\n", k, phase_name(last)); }
        trace(&o, k);
    }
    printf("end %ld %s %d\n", len, phase_name((int)o.phase), o.end);
    return 0;
}
