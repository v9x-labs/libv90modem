/* v32-scan: the V.32bis start-up on each side of a recorded call, read
 * with the library's own receiver, for V.32terbo's bench evidence (issue
 * #42, gaps G1 to G4: the rate words, then the points of the data).
 *
 *   v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] FILE...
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
    int prate = 0;
    memset(res, 0, sizeof *res);
    res->rate = -1;
    v32rx_init(&r, rx_answer, NULL, NULL);
    lm = r.mode;
    for (i = 0; i < n; i++) {
        double t;
        v32rx_tick(&r, x[i]);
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
                pscr.reg = r.dscr.reg; penc.st = 0; penc.y = v32_abcd_label[r.abcd & 3]; prate = r.rate; pred_on = pred_max > 0;
            } else
                printf("%s: %s: E names no rate we know (a cleardown, or a rate this receiver does not have)\n", name, side);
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
                if (pred_on && k_csv <= pred_max) {
                    int q = 0, b;
                    for (b = 0; b < 2 + prate; b++) q = (q << 1) | v32_scramble(&pscr, !rx_answer, 1);
                    pl = v32_encode(&penc, prate, q, &px, &py);
                    res->npred++;
                    {
                        double e = hypot(zr - px, zi - py);
                        if (e < NEAR_UNITS) { res->nnear++; if (e > res->max_err) res->max_err = e; }
                        if (nearest_label(prate, zr, zi) == pl) res->nlabel++;
                    }
                }
                if (csv && k_csv <= csv_max) {
                    fprintf(csv, "%s,%ld,%.5f,%.4f,%.4f,", side, k_csv, t, zr, zi);
                    if (pl >= 0) fprintf(csv, "%d,%d,%d\n", pl, px, py); else fprintf(csv, ",,\n");
                }
            }
        }
    }
    if (res->e_word)
        printf("%s: %s: %ld points after E%s\n", name, side, k_csv, csv ? " (see the CSV)" : "");
    if (res->npred)
        printf("%s: %s: of the first %ld predicted symbols (scrambled ones from E), %ld within %.1f units of the predicted point, "
               "%ld with the predicted label nearest\n", name, side, res->npred, res->nnear, NEAR_UNITS, res->nlabel);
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
        else { fprintf(stderr, "usage: v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] FILE...   |   v32-scan -t\n"); return 2; }
    }
    if (a >= argc) { fprintf(stderr, "usage: v32-scan [-a] [-c] [-w] [-b N] [-m N] [-p CSV] FILE...   |   v32-scan -t\n"); return 2; }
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
