/* v32-scan: the V.32bis start-up on each side of a recorded call, read
 * with the library's own receiver, for V.32terbo's bench evidence (issue
 * #42, gaps G1 to G4: the rate words, then the points of the data).
 *
 *   v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] [-d FILE] [-r R [-M CSV]] FILE...
 *   v32-scan -t                          the self-test (make v32-scan)
 *
 * FILE: as v90m-replay reads it (per 10 ms, 80 codewords heard then 80
 * sent, mu-law, or A-law with -a; or "V90DLIN1", then 80 16-bit linear
 * samples heard and 80 codewords sent); with -w, a 16-bit PCM WAV at 8000
 * or 16000 Hz, mono (heard) or stereo (heard, then sent). The recording
 * holds one signal per channel with no echo of the other (a tap on the
 * line, not the modem's own input): "heard" is the far end's, "sent" ours.
 * By default we answered (the far end is the caller); -c: we called.
 *
 * Each channel goes through a V.32bis receiver (v32/v32_rx.c) of the right
 * role, started the way v32/v32.c and v32_call.c start theirs: the 1800 Hz
 * tone and its phase reversals, S, S-bar, the end of TRN, then every rate
 * signal it reads: R1 (an answerer's first), R2 (a caller's), R3 (an
 * answerer's second) and E, each with its time, the 16 bits as sent (B0
 * first), the rates our receiver knows in it, and B13 and B14, the bits
 * V.32bis reserves. A word the receiver does not know the rates of is
 * printed the same; nothing is decided from it. After E: the agreed rate
 * (E's, when it names one we know) and the descrambler's state and the last
 * 4800 bit/s state at E's end, which are the far transmitter's scrambler
 * and differential encoder at the first symbol of B1 (V.32bis 6): with
 * the DTE idle B1 and the data are scrambled ones, so that every symbol's
 * label can be predicted (-b N: the first N symbols, default 128) and
 * compared with the point received.
 *
 * -p CSV: the equalised points after E, one line per symbol: direction,
 * symbol number (1 = the first after E), time (s), re and im (signal space
 * units: V.32bis's 14400 grid has points at odd integers), the predicted
 * label and its point (empty after the -b symbols). -m N: at most N
 * symbols per channel (default 4096). With an E that names no rate we know
 * (a cleardown, or a rate we cannot yet decode) the points are still
 * written, from the receiver's 4 point decisions: its equaliser is then
 * adapting to a constellation it does not have, so they show where the
 * far end's points fall only coarsely.
 *
 * -r R (rate index 1..6; 5 and 6 are 16800 and 19200 bit/s, 7 and 8 bits
 * a symbol, which V.32bis has no table for): the receiver's equaliser and
 * carrier frequency are frozen at E (they trained on TRN, whose points are
 * V.32bis's, so the points after E stay in V.32bis's units), and the points
 * of the far end's data are analysed at rate R from the predicted labels
 * (docs/v32terbo-spec.md): where the scrambled ones end; how well each
 * hypothesis of the coding (V.32bis's Table 1 and Figure 1, and variants)
 * predicts a label seen again where it was first seen; each label's point
 * (from the ones, from runs of HDLC flags in the data, by the quarter-turn
 * rule the ones show, and last from the trellis); the data decoded with
 * that map (trellis breaks, HDLC flags, frames whose FCS checks); the
 * lattice the points lie on and the radial warp that fits them. -M CSV: the
 * map, one label a line. -d FILE: the data bits our receiver delivers (in
 * its data mode, at a rate it has) and those -r decodes.
 *
 * Exits 0, 2 on a file it cannot read; -t exits 1 on a failed check.
 * Host tool, not installed. The receivers are the library's. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../v32/v32_priv.h"
#include "../v90/v90_pcm.h"
#include "../v32/test/calltest.h"
#include "rec.h"

#define FS 8000
#define MAXS (2L << 20)                 /* samples a channel at most: 262 s */
#define PI 3.14159265358979323846
#define NEAR_UNITS 0.6                  /* a point this near the predicted one (signal space units) matches */

static int16_t ch[2][MAXS];             /* heard, sent */
static long nch[2];
static int nchan;
static uint8_t file[(24 << 20) + 64];

static uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* a recording of v90m-replay's formats */
static int load_rec(long len, int alaw)
{
    rec_t r;
    long i;
    rec_open(&r, file, len);
    if (r.n > MAXS) {
        r.n = MAXS / 80 * 80;
        fprintf(stderr, "v32-scan: only the first %ld s scanned\n", r.n / FS);
    }
    for (i = 0; i < r.n; i++) {
        ch[0][i] = rec_heard(&r, i, alaw);
        ch[1][i] = (int16_t)v90_octet_linear(alaw, rec_sent(&r, i));
    }
    nch[0] = nch[1] = r.n;
    nchan = 2;
    return 0;
}

/* a 16-bit PCM WAV, 8000 or 16000 Hz, mono or stereo */
static int load_wav(long len, const char *name)
{
    long p = 12, rate = 0, chans = 0, bits = 0, i, n;
    const uint8_t *data = NULL;
    long dlen = 0;
    if (len < 12 || memcmp(file, "RIFF", 4) || memcmp(file + 8, "WAVE", 4)) {
        fprintf(stderr, "v32-scan: %s: not a WAV file\n", name);
        return 1;
    }
    while (p + 8 <= len) {
        long sz = (long)le32(file + p + 4);
        if (!memcmp(file + p, "fmt ", 4) && sz >= 16) {
            if (le16(file + p + 8) != 1) break;
            chans = le16(file + p + 10); rate = (long)le32(file + p + 12); bits = le16(file + p + 22);
        } else if (!memcmp(file + p, "data", 4)) {
            data = file + p + 8; dlen = sz < len - p - 8 ? sz : len - p - 8;
            break;
        }
        p += 8 + sz + (sz & 1);
    }
    if (!data || bits != 16 || (chans != 1 && chans != 2) || (rate != 8000 && rate != 16000)) {
        fprintf(stderr, "v32-scan: %s: not 16-bit PCM, mono or stereo, at 8000 or 16000 Hz\n", name);
        return 1;
    }
    n = dlen / (2 * chans);
    nchan = (int)chans;
    if (rate == 8000) {
        if (n > MAXS) { n = MAXS; fprintf(stderr, "v32-scan: only the first %ld s scanned\n", n / FS); }
        for (i = 0; i < n; i++) {
            ch[0][i] = (int16_t)le16(data + 2 * chans * i);
            if (chans == 2) ch[1][i] = (int16_t)le16(data + 2 * chans * i + 2);
        }
        nch[0] = nch[1] = n;
    } else {
        /* halved: a 63-tap windowed-sinc low-pass at 3600 Hz, then every second sample */
        static double h[63];
        int c, k;
        for (k = 0; k < 63; k++) {
            int t = k - 31;
            double v = t == 0 ? 2 * 3600.0 / 16000 : sin(2 * PI * 3600.0 * t / 16000) / (PI * t);
            h[k] = v * (0.42 - 0.5 * cos(2 * PI * k / 62) + 0.08 * cos(4 * PI * k / 62));
        }
        if (n / 2 > MAXS) { n = 2 * MAXS; fprintf(stderr, "v32-scan: only the first %ld s scanned\n", MAXS / FS); }
        for (c = 0; c < chans; c++) {
            for (i = 0; 2 * i < n; i++) {
                double acc = 0, v;
                for (k = 0; k < 63; k++) {
                    long s = 2 * i - k + 31;
                    if (s >= 0 && s < n) acc += h[k] * (int16_t)le16(data + 2 * chans * s + 2 * c);
                }
                v = acc > 32767 ? 32767 : acc < -32768 ? -32768 : acc;
                ch[c][i] = (int16_t)lrint(v);
            }
            nch[c] = i;
        }
    }
    return 0;
}

/* ---- what a channel held ---- */
#define MAXW 8
typedef struct {
    int      nwords;
    uint16_t word[MAXW];        /* rate signals before E, in order */
    long     word_at[MAXW];     /* samples */
    uint16_t e_word;            /* 0: none */
    long     e_at;
    int      rate;              /* E's rate (index), -1: none */
    uint32_t dscr;              /* descrambler state at E's end */
    int      abcd;              /* last 4800 bit/s state at E's end */
    long     npred, nnear, nlabel;     /* symbols compared with the prediction: within NEAR_UNITS, same nearest label */
    double   max_err;           /* the largest distance among the near ones, units */
} scan_t;

static void bits16(uint16_t w, char *s)
{
    int i;
    for (i = 0; i < 16; i++) s[i] = (char)('0' + ((w >> (15 - i)) & 1));
    s[16] = 0;
}

static void rates_str(uint16_t w, char *s)
{
    unsigned r = v32_word_rates(w);
    int k;
    s[0] = 0;
    for (k = 0; k < V32_NRATES; k++)
        if (r & (1u << k)) sprintf(s + strlen(s), "%s%d", s[0] ? " " : "", V32_BITRATE(k));
    if (!s[0]) strcpy(s, "none");
}

static const char *word_name(int rx_answer, int training)
{
    if (rx_answer) return training == 1 ? "R2" : "rate signal";
    return training == 1 ? "R1" : training == 2 ? "R3" : "rate signal";
}

static void word_line(const char *name, const char *side, const char *what, double t, uint16_t w)
{
    char b[17], r[64];
    bits16(w, b); rates_str(w, r);
    printf("%s: %s: %s at %.3f s: 0x%04X, B0..B15 %s, rates %s, B13 %d, B14 %d\n", name, side, what, t, w, b, r,
           (w >> 2) & 1, (w >> 1) & 1);
}

/* the label of the point nearest (x, y) (signal space units) at `rate` */
static int nearest_label(int rate, double x, double y)
{
    int nl = rate == 0 ? 4 : 1 << (3 + rate), l, best = 0;
    double bd = 1e30;
    for (l = 0; l < nl; l++) {
        int px, py;
        double d;
        v32_point(rate, l, &px, &py);
        d = (x - px) * (x - px) + (y - py) * (y - py);
        if (d < bd) { bd = d; best = l; }
    }
    return best;
}

/* ---------------- -r: the label analysis (G2, G3, G4) ----------------
 * From E on the receiver's equaliser and carrier frequency are frozen as E
 * left them: trained on TRN, so the points stay in the units of Figure 2-1
 * whatever constellation follows (with a rate we have no table for, the
 * receiver's own 4 point decisions would otherwise pull them about).
 *
 * Labels come from a hypothesis: the far scrambler's state and the last
 * 4800 bit/s state at E's end, scrambled ones, Table 1 and Figure 1 run
 * forward (V.32bis's rules: label Y0 Y1 Y2 Q3..Qn, Q1 first in time). While
 * the far end sends marking ones (B1, and its DTE idle) a right hypothesis
 * puts every sighting of a label where its first sighting was; once the data
 * are not ones the prediction fails for good (the far scrambler has gone
 * elsewhere), which ends the stretch: the first 16 symbols with 4 or more
 * labels away from their first sighting. "Where" is within RHO of the least
 * distance between the labels of B1 (256 symbols of ones whatever the DTE
 * sends). Inside the stretch each hypothesis is scored by its repeat
 * sightings; no lattice or table is assumed.
 *
 * The map is the mean of each label's sightings in the stretch. Labels it
 * did not show are filled from a quarter turn of a label shown with the same
 * Q3..Qn, when every quarter turn of one shown label onto another keeps
 * Q3..Qn and moves the subset Y0Y1Y2 by one rule (rotational invariance).
 * A lattice (s(odd, odd), or s(i, j) with i + j odd, as V.32bis's 12000 and
 * 14400) is fitted to the inner half of the map, and every point's distance
 * from it, by radius, shows a warp. After the stretch the points are decoded
 * with the map (nearest, with a decision-directed carrier loop): the trellis
 * followed (Y0 must be the encoder's c, Figure 1), Y1Y2 differentially
 * decoded (Table 1), the bits descrambled; a right map gives the far end's
 * V.42 detection pattern (DC1 characters) and HDLC flags, which a wrong one
 * would turn to noise. */
#define MAXP  65536                     /* points kept after E, a channel */
#define MAXL  1024                      /* labels at most (a hypothesis of 7 + 3 bits) */
#define RHO   0.4                       /* "where": this share of the least distance */
#define K_WIN 16                        /* the end of the ones: in this many symbols ... */
#define K_OFF 4                         /* ... this many labels away from their first sighting */
enum { H_V32BIS, H_REVERSED, H_NODIFF, H_SHIFT1, H_FEWER, H_MORE, NHYP };
static const char *const hyp_name[NHYP] = {
    "V.32bis rules (Table 1, Figure 1), label Y0 Y1 Y2 Q3..Qn",
    "the same, uncoded bits in reverse order (Qn..Q3)",
    "no differential coding (Y1Y2 = Q1Q2), trellis kept",
    "symbols one bit later (one scrambled bit skipped at E's end)",
    "one bit fewer a symbol",
    "one bit more a symbol",
};

static double pt_x[MAXP], pt_y[MAXP];   /* the frozen receiver's points after E, units */
static long npt;
static int lab[MAXP], labh[MAXP];       /* labels: V.32bis's rules; another hypothesis */
static uint32_t scr_at[MAXP + 1];       /* the far scrambler before symbol k (V.32bis's rules) */
static int enc_y[MAXP + 1], enc_st[MAXP + 1];  /* its differential and trellis encoders */
static char dbits[MAXP * 9];            /* the bits decoded after the ones, descrambled */
static double mx[MAXL], my[MAXL];       /* the map, units */
static long mn[MAXL];                   /* sightings behind it */
static int msrc[MAXL];                  /* placed: 0 not, 1 from the ones, 2 a quarter turn of one measured, 3 from runs of flags,
                                         * 4 from the trellis, 5 a quarter turn of one from the trellis */

typedef struct { int fam; double gr, gi; } lat_t;   /* site (i, j) at (gr + j gi)(i + j j) */

typedef struct {
    int    nl, seen, filled, left;      /* labels; shown in the ones; filled by a quarter turn; neither (at the end) */
    int    learned, learn_bad;          /* labels from the data (flags), and labels whose votes disagreed */
    int    turn_ok_data;                /* labels from the data that a quarter turn of another confirms */
    long   data_end;                    /* the data (trellis holding) end before this symbol */
    double dmin, rho;                   /* least distance between labels of B1; "where" (units) */
    long   kend, isolated;              /* the ones are symbols 1..kend; sightings away before it */
    long   rep, agree;                  /* repeat sightings in the ones (V.32bis's rules), where the first was */
    double spread;                      /* sightings from their label's mean, rms (units) */
    int    rot_kept, rot_tot, rot_cons; /* quarter turns keeping Q3..Qn; the subset moved by one rule */
    int    rot_perm[8];                 /* that rule: Y0Y1Y2 -> Y0Y1Y2 of the label a quarter turn on */
    int    table_same;                  /* a rate with a table: labels on its point */
    int    fam, distinct;               /* lattice family of the inner half; labels on distinct sites */
    double s, rot, inner_rms, outer_rms, max_off;  /* scale (units), rotation (degrees), off the lattice (steps) */
    double dsub2;                       /* least squared distance inside a subset Y0Y1Y2 / least squared distance */
    long   known, unknown, viol;        /* the data after the ones: symbols decoded, too far from any label, trellis breaks */
    long   ndbits, odp, flags;          /* bits decoded; DC1 characters; HDLC flags */
    long   fcs_ok, fcs_bad;             /* HDLC frames with no bit unknown: FCS good, bad */
    long   unknown2, viol2, fcs2_ok, fcs2_bad;  /* the same, decoded again with the labels from the trellis */
    double w_s, w_rot, w_a, w_b, w_ai, w_bi, w_rms, w_R;   /* the warp fit (see warp_fit) */
    double w2_s, w2_a, w2_rms;          /* the same with b = 0 */
    int    trellis, trellis_votes;      /* labels placed from the trellis, and the votes behind them */
    double hyp_pct[NHYP];               /* each hypothesis: repeat sightings where the first was, percent */
    int    trellis_pairs, trellis_pairs_ok;  /* quarter turns between labels voted, and those by the rule */
} ana_t;

/* labels of n symbols of scrambled ones under hypothesis hyp for rate index
 * `rate`, from the far scrambler's state and the last 4800 bit/s state;
 * returns the rate index used (bits a symbol 2 + it). record: keep the
 * scrambler and encoders before each symbol. */
static int hyp_labels(int hyp, int rate, uint32_t scr, int abcd, int far_answer, long n, int *out, int record)
{
    int r = rate + (hyp == H_FEWER ? -1 : hyp == H_MORE ? 1 : 0), nb = 2 + r, b, dx, dy;
    v32_scr_t s;
    v32_enc_t e;
    long k;
    s.reg = scr;
    e.y = v32_abcd_label[abcd & 3]; e.st = 0;
    if (hyp == H_SHIFT1) v32_scramble(&s, far_answer, 1);
    for (k = 0; k <= n; k++) {
        int q = 0, l;
        if (record) { scr_at[k] = s.reg; enc_y[k] = e.y; enc_st[k] = e.st; }
        if (k == n) break;
        for (b = 0; b < nb; b++) q = (q << 1) | v32_scramble(&s, far_answer, 1);
        if (hyp == H_NODIFF) {
            int y12 = (q >> (nb - 2)) & 3;
            l = ((e.st & 1) << nb) | (y12 << (nb - 2)) | (q & ((1 << (nb - 2)) - 1));
            e.st = v32_trellis_next(e.st, y12);
        } else
            l = v32_encode(&e, r, q, &dx, &dy);
        if (hyp == H_REVERSED) {
            int rest = l & ((1 << (nb - 2)) - 1), rv = 0;
            for (b = 0; b < nb - 2; b++) rv |= ((rest >> b) & 1) << (nb - 3 - b);
            l = (l & ~((1 << (nb - 2)) - 1)) | rv;
        }
        out[k] = l;
    }
    return r;
}

static int cmp_dbl(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double dist(double ax, double ay, double bx, double by) { return hypot(ax - bx, ay - by); }

/* the k-th smallest of the labels' nearest-neighbour distances (those with sightings) */
static double nn_dist(const double *x, const double *y, const long *n, int nl, double frac)
{
    static double nn[MAXL];
    int l, m, c = 0;
    for (l = 0; l < nl; l++) {
        double best = 1e30;
        if (!n[l]) continue;
        for (m = 0; m < nl; m++) if (m != l && n[m] && dist(x[l], y[l], x[m], y[m]) < best) best = dist(x[l], y[l], x[m], y[m]);
        if (best < 1e30) nn[c++] = best;
    }
    if (!c) return 0;
    qsort(nn, (size_t)c, sizeof nn[0], cmp_dbl);
    return nn[(int)(frac * (c - 1))];
}

/* repeat sightings within rho of the first, in symbols 0..kend-1 */
static void repeats(const int *L, long kend, int nl, double rho, long *rep, long *agree)
{
    static double fx[MAXL], fy[MAXL];
    static char seen[MAXL];
    long k;
    memset(seen, 0, sizeof seen);
    *rep = *agree = 0;
    for (k = 0; k < kend; k++) {
        int l = L[k];
        if (l < 0 || l >= nl) continue;
        if (!seen[l]) { seen[l] = 1; fx[l] = pt_x[k]; fy[l] = pt_y[k]; continue; }
        (*rep)++;
        if (dist(fx[l], fy[l], pt_x[k], pt_y[k]) < rho) (*agree)++;
    }
}

/* where the ones end: the first K_WIN symbols with K_OFF labels away from their first sighting */
static long ones_end(const int *L, long n, double rho, long *isolated)
{
    static double fx[MAXL], fy[MAXL];
    static char seen[MAXL], off[MAXP], rep[MAXP];
    long k, kend = n;
    memset(seen, 0, sizeof seen);
    for (k = 0; k < n; k++) {
        int l = L[k];
        off[k] = 0; rep[k] = 0;
        if (!seen[l]) { seen[l] = 1; fx[l] = pt_x[k]; fy[l] = pt_y[k]; }
        else { rep[k] = 1; off[k] = dist(fx[l], fy[l], pt_x[k], pt_y[k]) >= rho; }
    }
    for (k = 0; k < n; k++) {
        long m;
        int c = 0;
        if (!off[k]) continue;
        for (m = k; m < n && m < k + K_WIN; m++) c += off[m];
        if (c >= K_OFF) {
            /* the first symbols that are not ones show only when a label repeats: the stretch ends after the
             * last repeat sighting that held */
            for (kend = k; kend > 0 && !(rep[kend - 1] && !off[kend - 1]); kend--) {}
            break;
        }
    }
    *isolated = 0;
    for (k = 0; k < kend; k++) *isolated += off[k];
    return kend;
}

/* ---- the lattice, for the report ---- */
static void to_steps(const lat_t *L, double x, double y, double *u, double *w)
{
    double mag = L->gr * L->gr + L->gi * L->gi;
    *u = (x * L->gr + y * L->gi) / mag; *w = (y * L->gr - x * L->gi) / mag;
}

static void snap(int fam, double u, double w, int *i, int *j)
{
    if (fam == 0) { *i = 2 * (int)floor(u / 2) + 1; *j = 2 * (int)floor(w / 2) + 1; return; }
    *i = (int)lrint(u); *j = (int)lrint(w);
    if (((*i + *j) & 1) != 0) return;
    if (fabs(u - *i) > fabs(w - *j)) *i += u > *i ? 1 : -1;
    else *j += w > *j ? 1 : -1;
}

/* family fam through the points sel[] of the map: step from the median
 * nearest neighbour, orientation from the neighbours' directions to the
 * fourth power, then snapped and fitted by least squares; residual rms (steps) */
static double lat_fit(const int *sel, int n, int fam, lat_t *L)
{
    static double nn[MAXL];
    double sr = 0, si = 0, d, a, g, res = 0;
    int p, q, c = 0, it;
    if (n < 4) return 1e30;
    for (p = 0; p < n; p++) {
        double best = 1e30, vx = 0, vy = 0;
        for (q = 0; q < n; q++) {
            double dd;
            if (q == p) continue;
            dd = dist(mx[sel[p]], my[sel[p]], mx[sel[q]], my[sel[q]]);
            if (dd < best) { best = dd; vx = mx[sel[q]] - mx[sel[p]]; vy = my[sel[q]] - my[sel[p]]; }
        }
        sr += cos(4 * atan2(vy, vx)); si += sin(4 * atan2(vy, vx));
        nn[c++] = best;
    }
    qsort(nn, (size_t)c, sizeof nn[0], cmp_dbl);
    d = nn[c / 2];
    a = (atan2(si, sr) - (fam ? PI : 0)) / 4;
    a = atan2(sin(4 * a), cos(4 * a)) / 4;
    g = fam ? d / sqrt(2.0) : d / 2;
    L->fam = fam; L->gr = g * cos(a); L->gi = g * sin(a);
    for (it = 0; it < 8; it++) {
        double nr = 0, ni = 0, den = 0;
        for (p = 0; p < n; p++) {
            double u, w;
            int i, j;
            to_steps(L, mx[sel[p]], my[sel[p]], &u, &w);
            snap(fam, u, w, &i, &j);
            nr += mx[sel[p]] * i + my[sel[p]] * j; ni += my[sel[p]] * i - mx[sel[p]] * j; den += (double)i * i + (double)j * j;
        }
        if (den <= 0) return 1e30;
        L->gr = nr / den; L->gi = ni / den;
    }
    for (p = 0; p < n; p++) {
        double u, w;
        int i, j;
        to_steps(L, mx[sel[p]], my[sel[p]], &u, &w);
        snap(fam, u, w, &i, &j);
        res += (u - i) * (u - i) + (w - j) * (w - j);
    }
    return sqrt(res / n);
}

static int sub_of(int l, int nb) { return l >> (nb - 2); }
static int same_rest(int a, int b, int nb) { return (a & ((1 << (nb - 2)) - 1)) == (b & ((1 << (nb - 2)) - 1)); }

/* the label nearest (x, y) among those mapped, and its distance */
static int nearest(int nl, double x, double y, double *d)
{
    int l, b = -1;
    *d = 1e30;
    for (l = 0; l < nl; l++) if (msrc[l] && dist(x, y, mx[l], my[l]) < *d) { *d = dist(x, y, mx[l], my[l]); b = l; }
    return b;
}

/* count non-overlapping occurrences of pat in s */
static long count_pat(const char *s, long n, const char *pat)
{
    long k, c = 0, m = (long)strlen(pat);
    for (k = 0; k + m <= n; k++) if (!memcmp(s + k, pat, (size_t)m)) { c++; k += m - 1; }
    return c;
}

/* the HDLC frames in s (octets LSB first, zeros after five ones removed,
 * FCS-16 per ISO/IEC 13239): those of 4 octets or more with no bit unknown
 * ('?'), counted by whether their FCS checks; frames with an unknown bit are
 * not counted */
static void hdlc_frames(const char *s, long n, long *ok, long *bad)
{
    static unsigned char oct[4096];
    long k, nbit = 0;
    int ones = 0, unknown = 0, in = 0;
    unsigned cur = 0;
    *ok = *bad = 0;
    for (k = 0; k < n; k++) {
        int b = s[k] == '1';
        if (s[k] == '?') unknown = 1;
        if (b) {
            ones++;
            if (ones > 6) { in = 0; nbit = 0; cur = 0; unknown = 0; }   /* abort */
            else if (nbit < (long)sizeof oct * 8) { cur |= 1u << (nbit & 7); if ((++nbit & 7) == 0) { oct[nbit / 8 - 1] = (unsigned char)cur; cur = 0; } }
            continue;
        }
        if (ones == 6) {
            /* a flag: the frame before it, less the flag's 0 and six ones taken in */
            long len = nbit - 7, i;
            if (in && !unknown && len >= 32 && len % 8 == 0) {
                unsigned c = 0xFFFF;
                for (i = 0; i < len / 8; i++) {
                    int j;
                    c ^= oct[i];
                    for (j = 0; j < 8; j++) c = c & 1 ? (c >> 1) ^ 0x8408 : c >> 1;
                }
                if (c == 0xF0B8) (*ok)++; else (*bad)++;
            }
            in = 1; nbit = 0; cur = 0; unknown = 0;
        } else if (ones != 5 && nbit < (long)sizeof oct * 8) {
            if ((++nbit & 7) == 0) { oct[nbit / 8 - 1] = (unsigned char)cur; cur = 0; }
        }
        ones = 0;
    }
}

static int quiet;                       /* the self-test: no lines */
#define SAY(...) do { if (!quiet) printf(__VA_ARGS__); } while (0)

/* ---- the warp: point = c0 Z + c1 Z (|Z|/R)^2 + c2 Z (|Z|/R)^4, Z = i + j j
 * the label's lattice site (steps), R the largest |Z| ---- */
static int nom_i[MAXL], nom_j[MAXL];    /* each label's site, steps */
static double wfx[MAXL], wfy[MAXL];     /* the fitted warp's point for it */
static double wc[6], wR;                /* the warp fitted (c0, c1, c2 as re, im pairs) and its R */
static int wfam;                        /* its lattice family */

/* M x = v, 6 unknowns (augmented in column 6), partial pivoting; 0: singular */
static int solve6(double M[6][7], double *x)
{
    int p, q, r, b;
    for (p = 0; p < 6; p++) {
        b = p;
        for (r = p + 1; r < 6; r++) if (fabs(M[r][p]) > fabs(M[b][p])) b = r;
        if (fabs(M[b][p]) < 1e-300) return 0;
        if (b != p) for (q = 0; q < 7; q++) { double t = M[p][q]; M[p][q] = M[b][q]; M[b][q] = t; }
        for (r = p + 1; r < 6; r++) {
            double f = M[r][p] / M[p][p];
            for (q = p; q < 7; q++) M[r][q] -= f * M[p][q];
        }
    }
    for (p = 5; p >= 0; p--) {
        double s = M[p][6];
        for (q = p + 1; q < 6; q++) s -= M[p][q] * x[q];
        x[p] = s / M[p][p];
    }
    return 1;
}

/* the warp at site (zr, zi) steps; c: c0, c1, c2 as re, im pairs */
static void warp_at(const double *c, double R, double zr, double zi, double *x, double *y)
{
    double a = (zr * zr + zi * zi) / (R * R), gr = c[0] + c[2] * a + c[4] * a * a, gi = c[1] + c[3] * a + c[5] * a * a;
    *x = gr * zr - gi * zi; *y = gr * zi + gi * zr;
}

/* the site (not snapped) whose warp is (x, y) */
static void unwarp(const double *c, double R, double x, double y, double *zr, double *zi)
{
    int it;
    double m = c[0] * c[0] + c[1] * c[1];
    *zr = (x * c[0] + y * c[1]) / m; *zi = (y * c[0] - x * c[1]) / m;
    for (it = 0; it < 30; it++) {
        double a = (*zr * *zr + *zi * *zi) / (R * R), gr = c[0] + c[2] * a + c[4] * a * a, gi = c[1] + c[3] * a + c[5] * a * a;
        double g2 = gr * gr + gi * gi;
        *zr = (x * gr + y * gi) / g2; *zi = (y * gr - x * gi) / g2;
    }
}

static void warp_fit(const char *name, const char *side, int nl, const lat_t *L, ana_t *A)
{
    double c[6], R = 1, res2 = 0, rmax = 0;
    int it, l, p, q, cnt = 0, m;
    c[0] = L->gr; c[1] = L->gi; c[2] = c[3] = c[4] = c[5] = 0;
    for (l = 0; l < nl; l++) if (mn[l]) { double u, w; to_steps(L, mx[l], my[l], &u, &w); if (hypot(u, w) > R) R = hypot(u, w); }
    for (l = 0; l < nl; l++) if (mn[l] && hypot(mx[l], my[l]) > rmax) rmax = hypot(mx[l], my[l]);
    /* grown outwards: the labels out to a radius that rises from half the largest, the r^4 term from the full radius on */
    for (it = 0; it < 18; it++) {
        double rl = rmax * (it < 10 ? 0.5 + 0.05 * it : 1.0) + 1e-9;
        double M[6][7];
        memset(M, 0, sizeof M);
        for (l = 0; l < nl; l++) {
            double zr, zi, a, rx[6], ry[6];
            int t;
            if (!mn[l] || hypot(mx[l], my[l]) > rl) continue;
            unwarp(c, R, mx[l], my[l], &zr, &zi);
            snap(L->fam, zr, zi, &nom_i[l], &nom_j[l]);
            a = ((double)nom_i[l] * nom_i[l] + (double)nom_j[l] * nom_j[l]) / (R * R);
            for (t = 0; t < 3; t++) {
                double f = t == 0 ? 1 : t == 1 ? a : a * a, bx = nom_i[l] * f, by = nom_j[l] * f;
                rx[2 * t] = bx; rx[2 * t + 1] = -by; ry[2 * t] = by; ry[2 * t + 1] = bx;
            }
            for (p = 0; p < 6; p++) {
                for (q = 0; q < 6; q++) M[p][q] += rx[p] * rx[q] + ry[p] * ry[q];
                M[p][6] += rx[p] * mx[l] + ry[p] * my[l];
            }
        }
        if (it < 10) { memset(M[4], 0, sizeof M[4]); memset(M[5], 0, sizeof M[5]); M[4][4] = M[5][5] = 1; for (p = 0; p < 4; p++) M[p][4] = M[p][5] = 0; }
        if (!solve6(M, c)) { SAY("%s: %s: warp: no fit\n", name, side); return; }
    }
    for (l = 0; l < nl; l++) {
        double e;
        if (!msrc[l]) continue;
        if (!mn[l]) {
            /* a label placed by a quarter turn only: its site the turned site */
            double zr, zi;
            unwarp(c, R, mx[l], my[l], &zr, &zi);
            snap(L->fam, zr, zi, &nom_i[l], &nom_j[l]);
        }
        warp_at(c, R, nom_i[l], nom_j[l], &wfx[l], &wfy[l]);
        if (!mn[l]) continue;
        e = dist(mx[l], my[l], wfx[l], wfy[l]);
        res2 += e * e; cnt++;
    }
    {
        /* labels on distinct sites */
        int d = 0;
        for (l = 0; l < nl; l++) {
            if (!msrc[l]) continue;
            for (m = 0; m < l; m++) if (msrc[m] && nom_i[m] == nom_i[l] && nom_j[m] == nom_j[l]) break;
            if (m == l) d++;
        }
        A->distinct = d;
    }
    {
        /* in units of Figure 2-1: point = s e^(j rot) Z (1 + a r^2 + b r^4), r = s |Z| the site's radius (units) */
        double s = hypot(c[0], c[1]), m2 = c[0] * c[0] + c[1] * c[1];
        double w1r = (c[2] * c[0] + c[3] * c[1]) / m2, w1i = (c[3] * c[0] - c[2] * c[1]) / m2;
        double w2r = (c[4] * c[0] + c[5] * c[1]) / m2, w2i = (c[5] * c[0] - c[4] * c[1]) / m2;
        double rr = R * s;
        A->w_s = s; A->w_rot = atan2(c[1], c[0]) * 180 / PI;
        A->w_a = w1r / (rr * rr); A->w_b = w2r / (rr * rr * rr * rr);
        A->w_ai = w1i / (rr * rr); A->w_bi = w2i / (rr * rr * rr * rr);
        A->w_rms = sqrt(res2 / cnt); A->w_R = rr;
        SAY("%s: %s: warp fitted to the %d labels sighted: point = s e^(j rot) Z (1 + a r^2 + b r^4), Z the site (i, j%s), "
            "r = s|Z| (units, up to %.3f): s = %.5f, rot %+.3f degrees, a = %+.6f (imaginary %+.6f), b = %+.8f (imaginary %+.8f); "
            "labels off it %.4f units (rms); %d labels on %d distinct sites\n", name, side, cnt,
            L->fam ? ", i + j odd" : ", both odd", rr, s, A->w_rot, A->w_a, A->w_ai, A->w_b, A->w_bi, A->w_rms,
            nl - A->left, A->distinct);
    }
    memcpy(wc, c, sizeof c); wR = R; wfam = L->fam;
    {
        /* the same sites, the r^4 term left out: does r^2 alone do? */
        double M[6][7], c2[6], e2 = 0, m2, w1r;
        int t, k2 = 0;
        memset(M, 0, sizeof M);
        for (l = 0; l < nl; l++) {
            double a, rx[6], ry[6];
            if (!mn[l]) continue;
            a = ((double)nom_i[l] * nom_i[l] + (double)nom_j[l] * nom_j[l]) / (R * R);
            for (t = 0; t < 3; t++) {
                double fct = t == 0 ? 1 : t == 1 ? a : a * a, bx = nom_i[l] * fct, by = nom_j[l] * fct;
                rx[2 * t] = bx; rx[2 * t + 1] = -by; ry[2 * t] = by; ry[2 * t + 1] = bx;
            }
            for (p = 0; p < 6; p++) {
                for (q = 0; q < 6; q++) M[p][q] += rx[p] * rx[q] + ry[p] * ry[q];
                M[p][6] += rx[p] * mx[l] + ry[p] * my[l];
            }
        }
        memset(M[4], 0, sizeof M[4]); memset(M[5], 0, sizeof M[5]); M[4][4] = M[5][5] = 1;
        for (p = 0; p < 4; p++) M[p][4] = M[p][5] = 0;
        if (solve6(M, c2)) {
            for (l = 0; l < nl; l++) {
                double x, y;
                if (!mn[l]) continue;
                warp_at(c2, R, nom_i[l], nom_j[l], &x, &y);
                e2 += pow(dist(mx[l], my[l], x, y), 2); k2++;
            }
            m2 = c2[0] * c2[0] + c2[1] * c2[1];
            w1r = (c2[2] * c2[0] + c2[3] * c2[1]) / m2;
            A->w2_s = hypot(c2[0], c2[1]); A->w2_a = w1r / (R * R * m2); A->w2_rms = sqrt(e2 / k2);
            SAY("%s: %s: with b = 0 on the same sites: s = %.5f, a = %+.6f, labels off it %.4f units (rms)\n", name, side,
                A->w2_s, A->w2_a, A->w2_rms);
        }
    }
    SAY("%s: %s: off the warp by radius (units: radius, rms units off, labels):", name, side);
    for (m = 0; m < 6; m++) {
        double lo = A->w_R * 1.05 * m / 6, hi = A->w_R * 1.05 * (m + 1) / 6, se = 0;
        int k = 0;
        for (l = 0; l < nl; l++) {
            double rr = hypot(mx[l], my[l]);
            if (!mn[l] || rr < lo || rr >= hi) continue;
            se += pow(dist(mx[l], my[l], wfx[l], wfy[l]), 2); k++;
        }
        if (k) SAY(" %.1f-%.1f %.4f (%d)", lo, hi, sqrt(se / k), k);
    }
    SAY("\n");
}

/* ---- decoding with the map ---- */
static char brk[MAXP], unk[MAXP];       /* a symbol: a trellis break; not decoded */
static short dlab[MAXP];                /* its label decoded, -1 none */
static unsigned char stb[MAXP];         /* the encoder states it may start from (a set) */
static double dpx[MAXP], dpy[MAXP];    /* its point, the carrier loop's phase taken out */
static double vx[MAXL], vy[MAXL], v1x[MAXL], v1y[MAXL];  /* votes from the data: sums, the first */
static int vn[MAXL], vbad[MAXL];
static double rfx[MAXL], rfy[MAXL];     /* decoded points, summed */
static long rfn[MAXL];

/* the 16 bits before p: two HDLC flags in a row (any rotation) */
static int flag_run(const char *p)
{
    static const char f[] = "0111111001111110";
    int i, r;
    for (i = 0; i < 16; i++) if (p[i] == '?') return 0;
    for (r = 0; r < 8; r++) if (!memcmp(p, f + r, 8) && !memcmp(p + 8, f + r, 8)) return 1;
    return 0;
}

/* symbols k0..k1-1 decoded with the map, the far scrambler and encoders taken
 * from the prediction at k0: nearest label (with a decision-directed carrier
 * loop), the trellis followed, Table 1 undone, the bits descrambled into
 * dbits. learn: a symbol near no label, inside a run of HDLC flags (the 16
 * bits before it two flags) with the encoders known, is taken to carry the
 * next 2 + rate bits of the run: its label follows from the scrambler, Table
 * 1 and Figure 1, and its point is a vote for that label. refine: the points
 * decoded with the trellis whole are summed per label. Returns the bits. */
static long decode(int rate, int nl, int far_answer, long k0, long k1, double rho, int learn, int refine)
{
    int nb = 2 + rate, yprev = enc_y[k0], st_set = 1 << enc_st[k0], b, l;
    double phi = 0, f = 0;
    v32_scr_t ds;
    long k, nd = 0;
    ds.reg = scr_at[k0];
    for (k = k0; k < k1; k++) {
        int ns = 0, s, single = st_set && !(st_set & (st_set - 1));
        double d, c = cos(phi), sn = sin(phi), x, y;
        x = pt_x[k] * c + pt_y[k] * sn; y = pt_y[k] * c - pt_x[k] * sn;
        l = nearest(nl, x, y, &d);
        brk[k] = 0; unk[k] = 0; dlab[k] = (short)(l >= 0 && d < rho ? l : -1); stb[k] = (unsigned char)st_set;
        dpx[k] = x; dpy[k] = y;
        if (l < 0 || d >= rho) {
            unk[k] = 1;
            if (learn && nd >= 16 && yprev >= 0 && single && flag_run(dbits + nd - 16)) {
                v32_scr_t t = ds;
                v32_enc_t e;
                int q = 0, dx, dy, st = 0, lp;
                while (!(st_set >> st & 1)) st++;
                for (b = 0; b < nb; b++) q = (q << 1) | v32_scramble(&t, far_answer, dbits[nd - 8 + b] - '0');
                e.y = yprev; e.st = st;
                lp = v32_encode(&e, rate, q, &dx, &dy);
                if (!vn[lp]) { v1x[lp] = x; v1y[lp] = y; }
                else if (dist(v1x[lp], v1y[lp], x, y) >= rho) vbad[lp] = 1;
                vx[lp] += x; vy[lp] += y; vn[lp]++;
                for (b = 0; b < nb && nd < (long)sizeof dbits; b++) dbits[nd] = dbits[nd - 8], nd++;
                ds = t; yprev = e.y; st_set = 1 << e.st;
                continue;
            }
            for (s = 0; s < 8; s++) if (st_set >> s & 1) for (b = 0; b < 4; b++) ns |= 1 << v32_trellis_next(s, b);
            for (b = 0; b < nb && nd < (long)sizeof dbits; b++) { dbits[nd++] = '?'; v32_descramble(&ds, far_answer, 0); }
            yprev = -1;
        } else {
            int q;
            double e = atan2(y * mx[l] - x * my[l], x * mx[l] + y * my[l]);
            phi += 0.05 * e + f; f += 0.0005 * e;
            for (s = 0; s < 8; s++)
                if ((st_set >> s & 1) && (s & 1) == (l >> nb)) ns |= 1 << v32_trellis_next(s, (l >> (nb - 2)) & 3);
            if (!ns) { brk[k] = 1; ns = 0xFF; }
            else if (refine && single) { rfx[l] += x; rfy[l] += y; rfn[l]++; }
            if (yprev < 0) yprev = (l >> (nb - 2)) & 3;     /* lost with a symbol not decoded: two bits guessed */
            q = v32_decode_bits(rate, l, &yprev);
            for (b = nb - 1; b >= 0 && nd < (long)sizeof dbits; b--) dbits[nd++] = (char)('0' + v32_descramble(&ds, far_answer, (q >> b) & 1));
        }
        st_set = ns;
    }
    return nd;
}

/* labels left without a point, from the symbols of the data the map could
 * not decode: where the encoder's state before such a symbol is one state
 * (Y0 its c), each Y1Y2 is followed through the next 12 symbols decoded; when
 * one Y1Y2 alone keeps the trellis whole, the symbol's subset Y0Y1Y2 is known,
 * and with it, at the site its point lies on (the warp undone), the label:
 * the subset and Q3..Qn of the one label left without a point that has that
 * subset (when one alone has). Votes that agree, two or more, place it, and
 * a quarter turn the rest of its orbit. Returns the labels placed. */
static int trellis_fill(int nl, int nb, long k0, long k1, double rho, const int *perm, int *votes_used, int *from_votes,
                        int *pairs, int *pairs_ok)
{
    static int vote_i[MAXL], vote_j[MAXL], vote_n[MAXL], vote_bad[MAXL];
    int l, placed = 0;
    long k;
    (void)rho;
    for (l = 0; l < nl; l++) { vote_n[l] = 0; vote_bad[l] = 0; }
    *votes_used = 0;
    for (k = k0; k < k1; k++) {
        int s, y12, alive = -1, nalive = 0, st, y0, sub, cand = -1, ncand = 0, si_, sj_;
        double zr, zi;
        if (!unk[k] || !stb[k] || (stb[k] & (stb[k] - 1))) continue;
        st = 0; while (!(stb[k] >> st & 1)) st++;
        y0 = st & 1;
        for (y12 = 0; y12 < 4; y12++) {
            int set = 1 << v32_trellis_next(st, y12), ok = 1;
            long m;
            for (m = k + 1; m < k1 && m <= k + 12 && ok; m++) {
                int ns = 0, l2 = dlab[m];
                if (l2 < 0) break;
                for (s = 0; s < 8; s++) if ((set >> s & 1) && (s & 1) == (l2 >> nb)) ns |= 1 << v32_trellis_next(s, (l2 >> (nb - 2)) & 3);
                if (!ns) ok = 0;
                set = ns;
            }
            if (ok) { alive = y12; nalive++; }
        }
        if (nalive != 1) continue;
        sub = (y0 << 2) | alive;
        for (l = 0; l < nl; l++) if (!msrc[l] && (l >> (nb - 2)) == sub) { cand = l; ncand++; }
        if (ncand != 1) continue;
        unwarp(wc, wR, dpx[k], dpy[k], &zr, &zi);
        snap(wfam, zr, zi, &si_, &sj_);
        if (!vote_n[cand]) { vote_i[cand] = si_; vote_j[cand] = sj_; }
        else if (vote_i[cand] != si_ || vote_j[cand] != sj_) vote_bad[cand] = 1;
        vote_n[cand]++;
    }
    for (l = 0; l < nl; l++) {
        if (msrc[l] || vote_n[l] < 2 || vote_bad[l]) continue;
        warp_at(wc, wR, vote_i[l], vote_j[l], &mx[l], &my[l]);
        nom_i[l] = vote_i[l]; nom_j[l] = vote_j[l]; wfx[l] = mx[l]; wfy[l] = my[l];
        mn[l] = 0; msrc[l] = 4; placed++; *votes_used += vote_n[l];
    }
    *from_votes = placed; *pairs = *pairs_ok = 0;
    for (l = 0; l < nl; l++) {
        int m;
        if (msrc[l] != 4) continue;
        for (m = 0; m < nl; m++)
            if (msrc[m] == 4 && nom_i[m] == -nom_j[l] && nom_j[m] == nom_i[l]) {
                (*pairs)++;
                if (same_rest(l, m, nb) && (m >> (nb - 2)) == perm[l >> (nb - 2)]) (*pairs_ok)++;
            }
    }
    if (placed) {
        /* the rest of their orbits by a quarter turn of the site */
        for (l = 0; l < nl; l++) {
            int t, c;
            if (msrc[l]) continue;
            for (t = 1; t < 4 && !msrc[l]; t++)
                for (c = 0; c < 8 && !msrc[l]; c++) {
                    int tt, y = c, m, i_, j_;
                    for (tt = 0; tt < t; tt++) y = perm[y];
                    m = (l & ((1 << (nb - 2)) - 1)) | (c << (nb - 2));
                    if (y != (l >> (nb - 2)) || msrc[m] != 4) continue;
                    i_ = nom_i[m]; j_ = nom_j[m];
                    for (tt = 0; tt < t; tt++) { int tmp = i_; i_ = -j_; j_ = tmp; }
                    nom_i[l] = i_; nom_j[l] = j_;
                    warp_at(wc, wR, i_, j_, &mx[l], &my[l]);
                    wfx[l] = mx[l]; wfy[l] = my[l]; mn[l] = 0; msrc[l] = 5; placed++;
                }
        }
    }
    return placed;
}

/* the quarter-turn rule from the labels placed by measurement (src 1 or 3):
 * turns counted, those keeping Q3..Qn; perm[] the subset rule; 1: one rule */
static int turn_rule(int nl, int nb, double rho, int src, int *perm, int *tot, int *kept)
{
    int l, ok = 1;
    *tot = *kept = 0;
    for (l = 0; l < nl; l++) {
        int m;
        double d;
        if (msrc[l] != src) continue;
        m = nearest(nl, -my[l], mx[l], &d);
        if (m < 0 || d >= rho || (msrc[m] != 1 && msrc[m] != 3)) continue;
        (*tot)++;
        if (!same_rest(l, m, nb)) continue;
        (*kept)++;
        if (perm[sub_of(l, nb)] < 0) perm[sub_of(l, nb)] = sub_of(m, nb);
        else if (perm[sub_of(l, nb)] != sub_of(m, nb)) ok = 0;
    }
    return ok;
}

/* labels with no point take a measured one (src 1 or 3) of the same Q3..Qn,
 * turned t quarters where the rule takes its subset to theirs */
static int turn_fill(int nl, int nb, const int *perm)
{
    int l, n = 0;
    for (l = 0; l < nl; l++) {
        int t, done = 0;
        if (msrc[l]) continue;
        for (t = 1; t < 4 && !done; t++) {
            int c;
            for (c = 0; c < 8 && !done; c++) {
                int tt, y = c, m;
                double x0, y0;
                for (tt = 0; tt < t; tt++) y = perm[y];
                m = (l & ((1 << (nb - 2)) - 1)) | (c << (nb - 2));
                if (y != sub_of(l, nb) || (msrc[m] != 1 && msrc[m] != 3)) continue;
                x0 = mx[m]; y0 = my[m];
                for (tt = 0; tt < t; tt++) { double tmp = x0; x0 = -y0; y0 = tmp; }
                mx[l] = x0; my[l] = y0; mn[l] = 0; msrc[l] = 2; n++; done = 1;
            }
        }
    }
    return n;
}

static const char *map_path;            /* -M: the map, CSV */
static FILE *bits_out;                  /* -d: data bits, '0' and '1' */
static const char *const src_name[6] = { "none", "ones", "turn", "flags", "trellis", "trellis+turn" };

/* the analysis of the npt points kept, at rate index `rate` */
static void analyse(const char *name, const char *side, int rate, uint32_t scr, int abcd, int far_answer, ana_t *A)
{
    int nb = 2 + rate, nl = 1 << (3 + rate), l, h, perm[8], i, it;
    long k, n0 = npt < 256 ? npt : 256;
    static double ox[MAXL], oy[MAXL];
    static long on[MAXL];
    memset(A, 0, sizeof *A);
    A->nl = nl; A->fam = -1;
    for (i = 0; i < 8; i++) perm[i] = -1;
    if (npt < 64) { SAY("%s: %s: %ld points after E, too few to analyse\n", name, side, npt); return; }
    hyp_labels(H_V32BIS, rate, scr, abcd, far_answer, npt, lab, 1);

    /* "where": from the labels of B1 */
    for (l = 0; l < nl; l++) { mx[l] = my[l] = 0; mn[l] = 0; msrc[l] = 0; }
    for (k = 0; k < n0; k++) { mx[lab[k]] += pt_x[k]; my[lab[k]] += pt_y[k]; mn[lab[k]]++; }
    for (l = 0; l < nl; l++) if (mn[l]) { mx[l] /= (double)mn[l]; my[l] /= (double)mn[l]; }
    A->dmin = nn_dist(mx, my, mn, nl, 0.05);
    A->rho = RHO * A->dmin;
    SAY("%s: %s: B1's labels: least distance between them %.4f units (5th percentile of nearest neighbours); "
        "\"where\" is within %.4f\n", name, side, A->dmin, A->rho);

    /* the ones, and each hypothesis scored inside them */
    A->kend = ones_end(lab, npt, A->rho, &A->isolated);
    SAY("%s: %s: the predicted labels hold for symbols 1..%ld (%.3f s; %ld sightings away before), then fail\n",
        name, side, A->kend, A->kend / 2400.0, A->isolated);
    for (h = 0; h < NHYP; h++) {
        long rep, agree;
        int rh = hyp_labels(h, rate, scr, abcd, far_answer, A->kend, labh, 0);
        if (rh < 1 || 1 << (3 + rh) > MAXL) continue;
        repeats(labh, A->kend, 1 << (3 + rh), A->rho, &rep, &agree);
        SAY("%s: %s: hypothesis %d (%s): %d labels; in symbols 1..%ld, %ld of %ld repeat sightings (%.2f%%) where the "
            "first was\n", name, side, h, hyp_name[h], 1 << (3 + rh), A->kend, agree, rep,
            rep ? 100.0 * (double)agree / (double)rep : 0.0);
        A->hyp_pct[h] = rep ? 100.0 * (double)agree / (double)rep : 0.0;
        if (h == H_V32BIS) { A->rep = rep; A->agree = agree; }
    }

    /* the map: each label's sightings in the ones, near the first */
    {
        static double fx[MAXL], fy[MAXL];
        double s2 = 0;
        long c = 0;
        memset(ox, 0, sizeof ox); memset(oy, 0, sizeof oy); memset(on, 0, sizeof on);
        for (k = 0; k < A->kend; k++) {
            l = lab[k];
            if (!on[l]) { fx[l] = pt_x[k]; fy[l] = pt_y[k]; }
            else if (dist(fx[l], fy[l], pt_x[k], pt_y[k]) >= A->rho) continue;
            ox[l] += pt_x[k]; oy[l] += pt_y[k]; on[l]++;
        }
        for (l = 0; l < nl; l++) {
            mx[l] = my[l] = 0; mn[l] = on[l];
            if (on[l]) { mx[l] = ox[l] / (double)on[l]; my[l] = oy[l] / (double)on[l]; msrc[l] = 1; A->seen++; }
        }
        for (k = 0; k < A->kend; k++) {
            l = lab[k];
            if (mn[l] > 1 && dist(mx[l], my[l], pt_x[k], pt_y[k]) < A->rho) { s2 += pow(dist(mx[l], my[l], pt_x[k], pt_y[k]), 2); c++; }
        }
        A->spread = c ? sqrt(s2 / (double)c) : 0;
        SAY("%s: %s: %d of %d labels shown in the ones; sightings %.4f units (rms) from their label's mean (%ld of them)\n",
            name, side, A->seen, nl, A->spread, c);
    }

    /* the quarter-turn rule from the labels shown */
    A->rot_cons = turn_rule(nl, nb, A->rho, 1, perm, &A->rot_tot, &A->rot_kept);
    for (i = 0; i < 8; i++) { if (perm[i] < 0) A->rot_cons = 0; A->rot_perm[i] = perm[i]; }
    SAY("%s: %s: of %d quarter turns (+90 degrees) of a label shown onto another, %d keep Q3..Qn; Y0Y1Y2 000..111 ->",
        name, side, A->rot_tot, A->rot_kept);
    for (i = 0; i < 8; i++) {
        if (perm[i] < 0) SAY(" ---");
        else SAY(" %d%d%d", perm[i] >> 2 & 1, perm[i] >> 1 & 1, perm[i] & 1);
    }
    SAY("%s\n", A->rot_cons ? "" : " (not one rule)");
    if (A->rot_cons && A->rot_kept == A->rot_tot) A->filled = turn_fill(nl, nb, perm);

    /* the data after the ones: where the trellis stops holding (8 breaks in 64 symbols) */
    decode(rate, nl, far_answer, A->kend, npt, A->rho, 0, 0);
    A->data_end = npt;
    for (k = A->kend; k < npt; k++) {
        long m;
        int c = 0;
        if (!brk[k]) continue;
        for (m = k; m < npt && m < k + 64; m++) c += brk[m];
        if (c >= 8) { A->data_end = k; break; }
    }
    /* labels from the data: votes from runs of HDLC flags, two or more that agree */
    for (it = 0; it < 4; it++) {
        int added = 0;
        memset(vn, 0, sizeof vn); memset(vbad, 0, sizeof vbad); memset(vx, 0, sizeof vx); memset(vy, 0, sizeof vy);
        decode(rate, nl, far_answer, A->kend, A->data_end, A->rho, 1, 0);
        for (l = 0; l < nl; l++)
            if ((msrc[l] == 0 || msrc[l] == 2) && vn[l] >= 2 && !vbad[l]) {
                if (msrc[l] == 2 && dist(mx[l], my[l], vx[l] / vn[l], vy[l] / vn[l]) >= A->rho) { A->learn_bad++; continue; }
                if (msrc[l] == 2) A->filled--;
                mx[l] = vx[l] / vn[l]; my[l] = vy[l] / vn[l]; msrc[l] = 3; A->learned++; added++;
            }
        if (A->rot_cons) A->filled += turn_fill(nl, nb, perm);
        if (!added) break;
    }
    for (l = 0; l < nl; l++) if (vbad[l]) A->learn_bad++;
    {
        /* the labels from the data under the quarter-turn rule of the ones */
        int p2[8], tot, kept, ok;
        for (i = 0; i < 8; i++) p2[i] = perm[i];
        ok = turn_rule(nl, nb, A->rho, 3, p2, &tot, &kept);
        for (i = 0; i < 8; i++) if (p2[i] != perm[i]) ok = 0;
        A->turn_ok_data = ok ? kept : 0;
        SAY("%s: %s: data symbols %ld..%ld (the trellis holds up to there): %d labels placed from runs of HDLC flags "
            "(%d with votes that disagree); of %d quarter turns of them onto another, %d keep Q3..Qn by the same rule%s; "
            "%d placed by a quarter turn\n", name, side, A->kend + 1, A->data_end, A->learned, A->learn_bad, tot, kept,
            ok ? "" : " (NOT the same rule)", A->filled);
    }
    for (l = 0; l < nl; l++) if (!msrc[l]) A->left++;

    /* the final decode: the data end where, in 64 symbols, half are near no
     * label or 8 break the trellis; its statistics; the points it decodes
     * added to the map */
    decode(rate, nl, far_answer, A->kend, A->data_end, A->rho, 0, 0);
    for (k = A->kend; k < A->data_end; k++) {
        long m;
        int cu = 0, cb = 0;
        for (m = k; m < A->data_end && m < k + 64; m++) { cu += unk[m]; cb += brk[m]; }
        if ((unk[k] || brk[k]) && (cu >= 32 || cb >= 8)) { A->data_end = k; break; }
    }
    memset(rfx, 0, sizeof rfx); memset(rfy, 0, sizeof rfy); memset(rfn, 0, sizeof rfn);
    A->ndbits = decode(rate, nl, far_answer, A->kend, A->data_end, A->rho, 0, 1);
    for (k = A->kend; k < A->data_end; k++) { A->unknown += unk[k]; A->viol += brk[k]; A->known += !unk[k]; }
    A->odp = count_pat(dbits, A->ndbits, "0100010001") + count_pat(dbits, A->ndbits, "0100010011");
    A->flags = count_pat(dbits, A->ndbits, "01111110");
    hdlc_frames(dbits, A->ndbits, &A->fcs_ok, &A->fcs_bad);
    if (A->data_end <= A->kend) SAY("%s: %s: no trellis-coded data after the ones (what follows is near no label, or breaks the trellis)\n", name, side);
    else SAY("%s: %s: data symbols %ld..%ld decoded with the map: %ld within %.4f of a label, %ld not; %ld trellis breaks; "
        "their %ld bits descrambled: %ld HDLC flags, %ld DC1 characters (random bits: %.1f, %.1f); HDLC frames with every bit "
        "known: %ld FCS good, %ld bad\n", name, side,
        A->kend + 1, A->data_end, A->known, A->rho, A->unknown, A->viol, A->ndbits, A->flags, A->odp,
        A->ndbits / 256.0, A->ndbits * 2.0 / 1024, A->fcs_ok, A->fcs_bad);
    if (bits_out && !quiet) {
        fprintf(bits_out, "%s%s %s -r, symbols %ld..%ld: ", ftell(bits_out) > 0 ? "\n" : "", name, side, A->kend + 1, A->data_end);
        fwrite(dbits, 1, (size_t)A->ndbits, bits_out);
    }
    for (l = 0; l < nl; l++) {
        if (!rfn[l] && !on[l]) continue;
        mx[l] = (ox[l] + rfx[l]) / (double)(on[l] + rfn[l]); my[l] = (oy[l] + rfy[l]) / (double)(on[l] + rfn[l]);
        mn[l] = on[l] + rfn[l];
    }
    SAY("%s: %s: %d of %d labels placed: %d from the ones, %d from flags, %d by a quarter turn; %d without a point\n", name,
        side, nl - A->left, nl, A->seen, A->learned, A->filled, A->left);

    if (v32_constel(rate)) {
        /* a rate with a table (the method's check): the map against it */
        for (l = 0; l < nl; l++) {
            int tx, ty;
            v32_point(rate, l, &tx, &ty);
            if (msrc[l] && dist(mx[l], my[l], tx, ty) < A->rho) A->table_same++;
        }
        SAY("%s: %s: %d of %d labels on the point of V.32bis's table for %d bit/s\n", name, side, A->table_same, nl, V32_BITRATE(rate));
    }
    {
        /* the lattice of the inner half (by radius) of the labels sighted, and how far each label is from it */
        static int sel[MAXL];
        static double rad[MAXL];
        lat_t L0, L1, L;
        double r0, r1, rmed, si2 = 0, so2 = 0;
        int n = 0, ns = 0, ni = 0, no = 0, m;
        for (l = 0; l < nl; l++) if (mn[l]) rad[n++] = hypot(mx[l], my[l]);
        qsort(rad, (size_t)n, sizeof rad[0], cmp_dbl);
        rmed = rad[n / 2];
        for (l = 0; l < nl; l++) if (mn[l] && hypot(mx[l], my[l]) <= rmed) sel[ns++] = l;
        r0 = lat_fit(sel, ns, 0, &L0); r1 = lat_fit(sel, ns, 1, &L1);
        L = r0 < r1 ? L0 : L1;
        A->fam = L.fam; A->s = hypot(L.gr, L.gi); A->rot = atan2(L.gi, L.gr) * 180 / PI;
        A->max_off = 0;
        for (l = 0; l < nl; l++) {
            double u, w, e;
            int i_, j_;
            if (!mn[l]) continue;
            to_steps(&L, mx[l], my[l], &u, &w);
            snap(L.fam, u, w, &i_, &j_);
            e = hypot(u - i_, w - j_);
            if (hypot(mx[l], my[l]) <= rmed) { si2 += e * e; ni++; } else { so2 += e * e; no++; }
            if (e > A->max_off) A->max_off = e;
        }
        A->inner_rms = ni ? sqrt(si2 / ni) : 0; A->outer_rms = no ? sqrt(so2 / no) : 0;
        SAY("%s: %s: lattice of the inner half (radius up to %.3f units, %d labels sighted): %s, s = %.4f units, rotation "
            "%+.2f degrees; labels sighted off it (steps, rms): inner %.4f, outer %.4f (%d), the most %.4f\n", name, side, rmed,
            ns, L.fam ? "s(i, j), i + j odd" : "s(odd, odd)", A->s, A->rot, A->inner_rms, A->outer_rms, no, A->max_off);
        SAY("%s: %s: off the lattice by radius (units: radius, mean steps off, labels):", name, side);
        for (m = 0; m < 6; m++) {
            double lo = rad[n - 1] * m / 6, hi = rad[n - 1] * (m + 1) / 6 + (m == 5 ? 1e-9 : 0), se = 0;
            int c = 0;
            for (l = 0; l < nl; l++) {
                double u, w, rr = hypot(mx[l], my[l]);
                int i_, j_;
                if (!mn[l] || rr < lo || rr >= hi) continue;
                to_steps(&L, mx[l], my[l], &u, &w);
                snap(L.fam, u, w, &i_, &j_);
                se += hypot(u - i_, w - j_); c++;
            }
            if (c) SAY(" %.1f-%.1f %.3f (%d)", lo, hi, se / c, c);
        }
        SAY("\n");
        warp_fit(name, side, nl, &L, A);
        if (A->left && A->rot_cons) {
            int fv, pr, pok;
            A->trellis = trellis_fill(nl, nb, A->kend, A->data_end, A->rho, perm, &A->trellis_votes, &fv, &pr, &pok);
            A->left = 0;
            for (l = 0; l < nl; l++) if (!msrc[l]) A->left++;
            A->trellis_pairs = pr; A->trellis_pairs_ok = pok;
            SAY("%s: %s: from the trellis (symbols of the data near no label, their subset fixed by the 12 after): %d labels "
                "placed, %d from %d votes (of the quarter turns between those, %d of %d by the rule of the ones), %d by a "
                "quarter turn; %d left without a point\n", name, side, A->trellis, fv, A->trellis_votes, pok, pr,
                A->trellis - fv, A->left);
            if (A->trellis) {
                /* the data again, those labels placed */
                long nd = decode(rate, nl, far_answer, A->kend, A->data_end, A->rho, 0, 0), u = 0, v = 0;
                for (k = A->kend; k < A->data_end; k++) { u += unk[k]; v += brk[k]; }
                hdlc_frames(dbits, nd, &A->fcs2_ok, &A->fcs2_bad);
                A->unknown2 = u; A->viol2 = v;
                SAY("%s: %s: data symbols %ld..%ld decoded again with them: %ld not near a label; %ld trellis breaks; HDLC frames with "
                    "every bit known: %ld FCS good, %ld bad\n", name, side, A->kend + 1, A->data_end, u, v, A->fcs2_ok, A->fcs2_bad);
                if (bits_out && !quiet) {
                    fprintf(bits_out, "\n%s %s -r, those labels placed, symbols %ld..%ld: ", name, side, A->kend + 1, A->data_end);
                    fwrite(dbits, 1, (size_t)nd, bits_out);
                }
            }
        }
    }
    {
        /* set partitioning: the least distance inside a subset Y0Y1Y2 against the least of all */
        double dm = 1e30, dsb = 1e30;
        int m;
        for (l = 0; l < nl; l++) {
            if (!msrc[l]) continue;
            for (m = l + 1; m < nl; m++) {
                double d;
                if (!msrc[m]) continue;
                d = dist(mx[l], my[l], mx[m], my[m]);
                if (d < dm) dm = d;
                if (sub_of(l, nb) == sub_of(m, nb) && d < dsb) dsb = d;
            }
        }
        A->dsub2 = dsb * dsb / (dm * dm);
        SAY("%s: %s: least distance %.4f units; inside a subset Y0Y1Y2 %.4f; squared ratio %.2f\n", name, side, dm, dsb, A->dsub2);
    }
    if (map_path && !quiet) {
        FILE *m = fopen(map_path, "w");
        if (!m) fprintf(stderr, "v32-scan: %s: cannot write\n", map_path);
        else {
            fprintf(m, "label,y0,y1y2,rest,x,y,placed,sightings,i,j,warp_x,warp_y\n");
            for (l = 0; l < nl; l++) {
                fprintf(m, "%d,%d,%d,%d,", l, l >> nb, (l >> (nb - 2)) & 3, l & ((1 << (nb - 2)) - 1));
                if (!msrc[l]) fprintf(m, ",,none,0,,,,\n");
                else fprintf(m, "%.4f,%.4f,%s,%ld,%d,%d,%.4f,%.4f\n", mx[l], my[l], src_name[msrc[l]], mn[l], nom_i[l], nom_j[l], wfx[l], wfy[l]);
            }
            fclose(m);
            SAY("%s: %s: map written to %s\n", name, side, map_path);
        }
    }
}

static int ana_rate = -1;               /* -r: the rate index the points after E are analysed at */
static ana_t last_ana;                  /* the last channel's analysis (the self-test reads it) */
/* -d: the data bits our receiver delivers (a rate it has), and those -r decodes */
static void put_bit(void *u, int b) { if (bits_out && ((const v32rx_t *)u)->mode == V32_RX_DATA) fputc('0' + b, bits_out); }

/* one channel through a receiver of role rx_answer (1: it receives a
 * caller's signal) */
static void scan(const int16_t *x, long n, int rx_answer, const char *name, const char *side, FILE *csv, long csv_max,
                 int pred_max, scan_t *res)
{
    static v32rx_t r;
    int training = 0, tone = 0, e_seen = 0, dumping = 0, pred_on = 0;
    long i, rev_seen = 0, k_csv = 0, last_k = 0;
    uint16_t lw = 0;
    v32_rxmode lm;
    v32_scr_t pscr = { 0 };
    v32_enc_t penc = { 0, 0 };
    int prate = 0, frozen = 0, ptab = 0;
    static int32_t fwr[V32_EQN], fwi[V32_EQN];
    int32_t ffreq = 0;
    memset(res, 0, sizeof *res);
    res->rate = -1;
    npt = 0;
    if (bits_out) fprintf(bits_out, "%s%s %s: ", ftell(bits_out) > 0 ? "\n" : "", name, side);
    v32rx_init(&r, rx_answer, put_bit, &r);
    lm = r.mode;
    for (i = 0; i < n; i++) {
        double t;
        uint32_t th0 = r.theta, ns0 = r.nsym;
        v32rx_tick(&r, x[i]);
        if (frozen && r.nsym != ns0) {
            /* -r: the equaliser and the carrier frequency as E left them */
            memcpy(r.wr, fwr, sizeof fwr); memcpy(r.wi, fwi, sizeof fwi);
            r.freq = ffreq; r.theta = th0 + (uint32_t)ffreq;
        }
        t = i / (double)FS;
        if (r.mode == V32_RX_TONE) {
            long rv = rx_answer ? r.rev_count : r.ac_rev;
            if (!tone && r.pure_run >= 64) { tone = 1; printf("%s: %s: 1800 Hz tone at %.3f s\n", name, side, t); }
            if (!rx_answer && !tone && r.ac_pure >= 64) { tone = 1; printf("%s: %s: AC (600 and 3000 Hz) at %.3f s\n", name, side, t); }
            if (rv != rev_seen) { rev_seen = rv; printf("%s: %s: phase reversal %ld at %.3f s\n", name, side, rv, t); }
            if (r.s_run >= 40) {
                training++;
                v32rx_set_mode(&r, V32_RX_S);
                lw = 0; tone = 0;
                printf("%s: %s: S at %.3f s (training %d)\n", name, side, t, training);
            }
        }
        if (r.mode != lm) {
            if (lm == V32_RX_S && r.mode == V32_RX_TRAIN) printf("%s: %s: S-bar at %.3f s\n", name, side, t);
            if (lm == V32_RX_TRAIN && r.mode == V32_RX_DD4)
                printf("%s: %s: TRN trained, 4-point decisions from %.3f s, error %d (4096 = one unit squared)\n", name, side, t, (int)r.mse);
            lm = r.mode;
        }
        if (r.mode == V32_RX_DD4 && r.rate_seen >= 2 && r.rate_word != lw && !e_seen) {
            lw = r.rate_word;
            word_line(name, side, word_name(rx_answer, training), t, lw);
            if (res->nwords < MAXW) { res->word[res->nwords] = lw; res->word_at[res->nwords] = i; res->nwords++; }
            if (!rx_answer && training == 1) {          /* as v32_call.c: the second S comes */
                v32rx_set_mode(&r, V32_RX_TONE); r.s_run = 0; lm = r.mode;
            }
        }
        if (r.e_word && !e_seen) {
            e_seen = 1;
            res->e_word = r.e_word; res->e_at = i; res->dscr = r.dscr.reg; res->abcd = r.abcd;
            word_line(name, side, "E", t, r.e_word);
            if (r.mode == V32_RX_DATA) {
                res->rate = r.rate;
                printf("%s: %s: E names %d bit/s\n", name, side, V32_BITRATE(r.rate));
                prate = r.rate; pred_on = pred_max > 0;
            } else
                printf("%s: %s: E names no rate we know (a cleardown, or a rate this receiver does not have)\n", name, side);
            if (ana_rate >= 1) {
                prate = ana_rate; pred_on = pred_max > 0;
                frozen = 1; ffreq = r.freq;
                memcpy(fwr, r.wr, sizeof fwr); memcpy(fwi, r.wi, sizeof fwi);
                printf("%s: %s: -r: equaliser and carrier frequency frozen from here, symbols predicted at %d bit/s\n", name, side,
                       V32_BITRATE(ana_rate));
            }
            pscr.reg = r.dscr.reg; penc.st = 0; penc.y = v32_abcd_label[r.abcd & 3];
            ptab = v32_constel(prate) != NULL;
            printf("%s: %s: descrambler at E's end 0x%06X, last 4800 bit/s state %c\n", name, side, (unsigned)r.dscr.reg, "ABCD"[r.abcd & 3]);
            dumping = 1; last_k = r.mode == V32_RX_DATA ? (long)r.ndata : (long)r.nsym;
        }
        if (dumping) {
            long k = r.mode == V32_RX_DATA ? (long)r.ndata : (long)r.nsym;
            if (k != last_k && k > last_k) {
                double zr = r.zr / (double)V32_UNIT, zi = r.zi / (double)V32_UNIT;
                int pl = -1, px = 0, py = 0;
                last_k = k;
                k_csv++;
                if (frozen && npt < MAXP && npt < csv_max) { pt_x[npt] = zr; pt_y[npt] = zi; npt++; }
                if (pred_on && k_csv <= pred_max) {
                    int q = 0, b;
                    for (b = 0; b < 2 + prate; b++) q = (q << 1) | v32_scramble(&pscr, !rx_answer, 1);
                    pl = v32_encode(&penc, prate, q, &px, &py);
                    px /= V32_PQ; py /= V32_PQ;     /* (Figure 2-1 units: V.32bis's rates, ptab) */
                    if (ptab) {
                        double e = hypot(zr - px, zi - py);
                        res->npred++;
                        if (e < NEAR_UNITS) { res->nnear++; if (e > res->max_err) res->max_err = e; }
                        if (nearest_label(prate, zr, zi) == pl) res->nlabel++;
                    }
                }
                if (csv && k_csv <= csv_max) {
                    fprintf(csv, "%s,%ld,%.5f,%.4f,%.4f,", side, k_csv, t, zr, zi);
                    if (pl >= 0 && ptab) fprintf(csv, "%d,%d,%d\n", pl, px, py);
                    else if (pl >= 0) fprintf(csv, "%d,,\n", pl);
                    else fprintf(csv, ",,\n");
                }
            }
        }
    }
    if (res->e_word)
        printf("%s: %s: %ld points after E%s\n", name, side, k_csv, csv ? " (see the CSV)" : "");
    if (res->npred)
        printf("%s: %s: of the first %ld predicted symbols (scrambled ones from E), %ld within %.1f units of the predicted point, "
               "%ld with the predicted label nearest\n", name, side, res->npred, res->nnear, NEAR_UNITS, res->nlabel);
    if (frozen) analyse(name, side, ana_rate, res->dscr, res->abcd, !rx_answer, &last_ana);
    if (!training && !res->e_word) printf("%s: %s: no V.32bis start-up heard\n", name, side);
}

static int scan_file(const char *name, int we_called, FILE *csv, long csv_max, int pred_max)
{
    scan_t res[2];
    /* heard: the far end's; sent: ours. A caller's signal goes to an answerer's receiver. */
    int far_rx_answer = !we_called ? 1 : 0;
    scan(ch[0], nch[0], far_rx_answer, name, "far", csv, csv_max, pred_max, &res[0]);
    if (nchan > 1) scan(ch[1], nch[1], !far_rx_answer, name, "ours", csv, csv_max, pred_max, &res[1]);
    return 0;
}

/* ---------------- the self-test ----------------
 * A simulated V.32bis call: the library's answerer (v32/) and the
 * independent calling peer (sim/v32call, from the Recommendation's tables),
 * each direction recorded as it left its transmitter, run through the scan.
 * The expected rate words are typed here from Table 5 (B4, B8 and the
 * synchronising bits, B5 4800, B6 9600, B9 7200, B10 12000, B12 14400),
 * not taken from v32_rate_word. */
static call_t K;
static double last_c_tx;
static double rec_peer(void *u, double rx)
{
    last_c_tx = v32call_tick(&((call_t *)u)->c, rx);
    return last_c_tx;
}

static int check_n, check_fail;
#define CHK(c, ...) do { check_n++; if (!(c)) { check_fail++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

/* -r on a synthetic V.32terbo-like signal: a made-up map of the shape the
 * captures showed (sites (i, j) with i + j odd; each subset Y0Y1Y2 one class
 * of (i, j) mod 4, as in 14400's table; a quarter turn moving the subset by
 * 14400's rule and keeping Q3..Qn; warped r(1 + a r^2)), sent through
 * V.32bis's scrambler, Table 1 and Figure 1 (300 symbols of ones, then HDLC
 * flags), with noise and a slow carrier drift. The analysis must find the
 * end of the ones, every label's point, the rule, the warp, and decode the
 * flags with the trellis whole. */
static uint32_t lcg = 12345u;
static double urand(void) { lcg = lcg * 1103515245u + 12345u; return (double)((lcg >> 8) & 0xFFFFFF) / 16777216.0; }
static double grand(void) { double u = urand() + 1e-12, v = urand(); return sqrt(-2 * log(u)) * cos(2 * PI * v); }

static void synth_check(int rate)
{
    static const int cls[8][2] = { {0,1}, {0,3}, {2,3}, {2,1}, {1,2}, {3,2}, {1,0}, {3,0} };  /* subset -> (i, j) mod 4 */
    static const int qturn[8] = { 7, 6, 4, 5, 3, 2, 0, 1 };  /* the subset a quarter turn on */
    static const int base[2] = { 0, 2 };                    /* one subset of each of its two cycles */
    static int ti[MAXL], tj[MAXL], ci[8192], cj[8192];
    static double tx[MAXL], ty[MAXL], cr[8192];
    const int nb = 2 + rate, nl = 1 << (3 + rate), per = nl / 8, K1 = 300;
    const double s = rate == 5 ? 0.64 : 0.45, a = 0.0021;
    const long N = rate == 5 ? 3000 : 4000;
    const uint32_t scr0 = 0x2FED9Au;
    const int abcd0 = 2;
    long k, t = 0, far = 0;
    int c, l, b, m, i, j, bad = 0;
    v32_scr_t scr;
    v32_enc_t e;
    ana_t A;
    for (c = 0; c < 2; c++) {
        /* the sites of the base subset's class nearest the centre, Q3..Qn in a shuffled order */
        int n = 0;
        for (i = -40; i <= 40; i++)
            for (j = -40; j <= 40; j++)
                if (((i % 4) + 4) % 4 == cls[base[c]][0] && ((j % 4) + 4) % 4 == cls[base[c]][1] && n < 8192) {
                    ci[n] = i; cj[n] = j; cr[n] = i * i + j * j + 1e-6 * atan2(j, i); n++;
                }
        for (m = 0; m < per; m++) {
            int bst = m;
            double tr;
            for (i = m + 1; i < n; i++) if (cr[i] < cr[bst]) bst = i;
            tr = cr[m]; cr[m] = cr[bst]; cr[bst] = tr;
            i = ci[m]; ci[m] = ci[bst]; ci[bst] = i;
            i = cj[m]; cj[m] = cj[bst]; cj[bst] = i;
        }
        for (m = per - 1; m > 0; m--) {
            int r = (int)(urand() * (m + 1));
            i = ci[m]; ci[m] = ci[r]; ci[r] = i;
            i = cj[m]; cj[m] = cj[r]; cj[r] = i;
        }
        for (m = 0; m < per; m++) {
            int sub = base[c], ii = ci[m], jj = cj[m], q;
            for (q = 0; q < 4; q++) {
                int tmp;
                l = (sub << (nb - 2)) | m;
                ti[l] = ii; tj[l] = jj;
                tmp = ii; ii = -jj; jj = tmp;
                sub = qturn[sub];
            }
        }
    }
    for (l = 0; l < nl; l++) {
        double r2 = s * s * ((double)ti[l] * ti[l] + (double)tj[l] * tj[l]);
        tx[l] = s * ti[l] * (1 + a * r2); ty[l] = s * tj[l] * (1 + a * r2);
    }
    scr.reg = scr0; e.y = v32_abcd_label[abcd0]; e.st = 0;
    for (k = 0; k < N; k++) {
        int q = 0, dx, dy;
        double th = 2e-5 * (double)k, x, y;
        for (b = 0; b < nb; b++) {
            int d = k < K1 ? 1 : "01111110"[t++ % 8] - '0';
            q = (q << 1) | v32_scramble(&scr, (int)far, d);
        }
        l = v32_encode(&e, rate, q, &dx, &dy);
        x = tx[l] + 0.03 * grand(); y = ty[l] + 0.03 * grand();
        pt_x[k] = x * cos(th) - y * sin(th); pt_y[k] = y * cos(th) + x * sin(th);
    }
    npt = N;
    analyse("selftest", "synthetic", rate, scr0, abcd0, (int)far, &A);
    CHK(A.rep > 20 && A.agree == A.rep, "synthetic %d: repeat sightings %ld of %ld where the first was, want all",
        V32_BITRATE(rate), A.agree, A.rep);
    CHK(A.hyp_pct[H_NODIFF] < 30 && A.hyp_pct[H_SHIFT1] < 30, "synthetic %d: wrong hypotheses at %.1f%% and %.1f%%, want < 30%%",
        V32_BITRATE(rate), A.hyp_pct[H_NODIFF], A.hyp_pct[H_SHIFT1]);
    CHK(A.kend >= K1 - 40 && A.kend <= K1, "synthetic %d: the ones end at %ld, want %d to %d", V32_BITRATE(rate), A.kend, K1 - 40, K1);
    CHK(A.rot_cons && !memcmp(A.rot_perm, qturn, sizeof qturn), "synthetic %d: quarter-turn rule not found", V32_BITRATE(rate));
    for (l = 0; l < nl; l++) if (!msrc[l] || dist(mx[l], my[l], tx[l], ty[l]) > 0.1) bad++;
    CHK(A.left == 0 && bad == 0, "synthetic %d: %d labels without a point, %d off theirs by more than 0.1", V32_BITRATE(rate), A.left, bad);
    CHK(fabs(A.w2_a - a) < 0.05 * a && fabs(A.w2_s - s) < 0.01 * s, "synthetic %d: warp a %.6f s %.4f, want %.6f %.4f",
        V32_BITRATE(rate), A.w2_a, A.w2_s, a, s);
    CHK(A.viol == 0 && A.unknown * 100 <= A.known && A.flags * 8 >= A.ndbits * 9 / 10,
        "synthetic %d: data: %ld trellis breaks, %ld of %ld not decoded, %ld flags in %ld bits", V32_BITRATE(rate), A.viol,
        A.unknown, A.known + A.unknown, A.flags, A.ndbits);
}

static int selftest(void)
{
    v32line_cfg lc;
    long n, end = -1;
    scan_t a, c;       /* the answerer's direction, the caller's */
    const uint16_t ALL = 0x0FF9, E14400 = 0xF999;
    line_defaults(&lc);
    call_init(&K, &lc, V32_RALL, V32_RALL, 3000, 3000);
    for (n = 0; n < MAXS && end < 0; n++) {
        int16_t tx = v32_tick(&K.m, K.a_rx);
        double cv;
        K.a_rx = v32line_tick(&K.line, tx, rec_peer, &K);
        cv = last_c_tx;
        ch[1][n] = tx;
        ch[0][n] = (int16_t)(cv > 32767 ? 32767 : cv < -32768 ? -32768 : lrint(cv));
        if (K.m.connected && !K.m.retraining && K.c.connected && K.c.state == VCS_DATA) end = n + 4 * FS;
    }
    CHK(end >= 0, "the simulated call did not connect");
    if (end < 0) return 1;
    nch[0] = nch[1] = end + 1; nchan = 2;
    /* heard: the caller's signal (we answered) */
    scan(ch[0], nch[0], 1, "selftest", "caller", NULL, 0, 100, &c);
    scan(ch[1], nch[1], 0, "selftest", "answerer", NULL, 0, 100, &a);
    CHK(a.nwords >= 2, "answerer: %d rate signals read, want R1 and R3", a.nwords);
    CHK(a.nwords >= 1 && a.word[0] == ALL, "answerer R1 0x%04X, want 0x%04X", a.nwords ? a.word[0] : 0, ALL);
    CHK(a.nwords >= 2 && a.word[1] == 0x0999, "answerer R3 0x%04X, want 0x0999", a.nwords > 1 ? a.word[1] : 0);
    CHK(a.e_word == E14400, "answerer E 0x%04X, want 0x%04X", a.e_word, E14400);
    CHK(c.nwords >= 1 && c.word[0] == ALL, "caller R2 0x%04X, want 0x%04X", c.nwords ? c.word[0] : 0, ALL);
    CHK(c.e_word == E14400, "caller E 0x%04X, want 0x%04X", c.e_word, E14400);
    CHK(a.rate == 4 && c.rate == 4, "agreed rate index %d / %d, want 4 (14400)", a.rate, c.rate);
    CHK(a.npred == 100 && c.npred == 100, "predicted symbols %ld / %ld, want 100", a.npred, c.npred);
    CHK(a.nnear >= 98 && c.nnear >= 98, "points within %.1f units of the transmitted: %ld / %ld of 100, want 98 or more",
        NEAR_UNITS, a.nnear, c.nnear);
    CHK(a.nlabel >= 98 && c.nlabel >= 98, "predicted label is the nearest: %ld / %ld of 100, want 98 or more", a.nlabel, c.nlabel);
    /* -r on the same call, at 14400 (the table we have): the map is the table, unwarped */
    ana_rate = 4; quiet = 1;
    scan(ch[0], nch[0], 1, "selftest", "caller -r 4", NULL, 1L << 30, 0, &c);
    ana_rate = -1;
    CHK(last_ana.rep > 100 && last_ana.agree == last_ana.rep, "-r 4: repeat sightings %ld of %ld where the first was, want all",
        last_ana.agree, last_ana.rep);
    CHK(last_ana.table_same == 128, "-r 4: %d of 128 labels on the table's point", last_ana.table_same);
    CHK(fabs(last_ana.w_a) < 5e-4 && fabs(last_ana.w_s - 1) < 0.01, "-r 4: warp a %.6f, s %.4f, want under 0.0005 and 1", last_ana.w_a,
        last_ana.w_s);
    synth_check(5);
    synth_check(6);
    quiet = 0;
    printf("v32-scan self-test: %d checks, %d failures\n", check_n, check_fail);
    return check_fail != 0;
}

int main(int argc, char **argv)
{
    int a = 1, alaw = 0, we_called = 0, wav = 0, pred = 128, rc = 0;
    long csv_max = 4096;
    const char *csv_path = NULL;
    FILE *csv = NULL;
    for (; a < argc && argv[a][0] == '-' && argv[a][1]; a++) {
        const char *o = argv[a];
        if (!strcmp(o, "-t")) return selftest();
        else if (!strcmp(o, "-a")) alaw = 1;
        else if (!strcmp(o, "-c")) we_called = 1;
        else if (!strcmp(o, "-w")) wav = 1;
        else if (!strcmp(o, "-b") && a + 1 < argc) pred = atoi(argv[++a]);
        else if (!strcmp(o, "-m") && a + 1 < argc) csv_max = atol(argv[++a]);
        else if (!strcmp(o, "-p") && a + 1 < argc) csv_path = argv[++a];
        else if (!strcmp(o, "-r") && a + 1 < argc) {
            ana_rate = atoi(argv[++a]);
            if (ana_rate < 1 || ana_rate > 6) { fprintf(stderr, "v32-scan: -r: a rate index 1 (7200) to 6 (19200)\n"); return 2; }
        }
        else if (!strcmp(o, "-M") && a + 1 < argc) map_path = argv[++a];
        else if (!strcmp(o, "-d") && a + 1 < argc) {
            bits_out = fopen(argv[++a], "w");
            if (!bits_out) { fprintf(stderr, "v32-scan: %s: cannot write\n", argv[a]); return 2; }
        }
        else { fprintf(stderr, "usage: v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] [-d FILE] [-r R [-M CSV]] FILE...   |   v32-scan -t\n"); return 2; }
    }
    if (a >= argc) { fprintf(stderr, "usage: v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] [-d FILE] [-r R [-M CSV]] FILE...   |   v32-scan -t\n"); return 2; }
    if (csv_path) {
        csv = fopen(csv_path, "w");
        if (!csv) { fprintf(stderr, "v32-scan: %s: cannot write\n", csv_path); return 2; }
        fprintf(csv, "side,k,t,re,im,pred_label,pred_re,pred_im\n");
    }
    for (; a < argc; a++) {
        long len = rec_read("v32-scan", argv[a], file, sizeof file - 64);
        if (len < 0) { fprintf(stderr, "v32-scan: %s: cannot read\n", argv[a]); rc = 2; continue; }
        if (wav ? load_wav(len, argv[a]) : load_rec(len, alaw)) { rc = 2; continue; }
        scan_file(argv[a], we_called, csv, csv_max, pred);
    }
    if (csv) fclose(csv);
    return rc;
}
