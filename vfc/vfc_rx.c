/* v90d/vfc - the 3429-baud receiver (spec 7.7): modem/qamrx's T/3
 * equaliser with its carrier and timing loops, the S / S-bar detector of
 * V.34 (modem/v34train: V.FC's S and S-bar are V.34's), the 4-point
 * decisions of the start-up, and data mode's decoder: the 40-point slicer,
 * a Viterbi decoder on the 32-state trellis, the differential decoder, the
 * inverse shell mapper and the data descrambler. */
#include "vfc_priv.h"
#include "../modem/probe.h"

/* The receiver's frame: a training symbol j^q is (1 + j) QRX_REF j^q (the
 * 4-point grid modem/qamrx trains on), so a data point (x, y) is
 * (x + j y) VFC_U (1 + j) QRX_REF / VFC_ONE = (x + j y) (RX_UR + j RX_UI)
 * (spec 7.6; any j^m: the code is 90 degree invariant). */
#define RX_UR (2 * (VFC_U_RE - VFC_U_IM))       /* 386 */
#define RX_UI (2 * (VFC_U_RE + VFC_U_IM))       /* 1154 */
#define RX_U2 ((int64_t)RX_UR * RX_UR + (int64_t)RX_UI * RX_UI)
typedef char rx_ref_check[QRX_REF == 2 * VFC_ONE ? 1 : -1];
/* z conj(RX_U) / |RX_U|^2 in Q8 lattice units: (z conj(RX_U)) * RX_INV >> 32 */
#define RX_INV ((int64_t)((((int64_t)256 << 32) + RX_U2 / 2) / RX_U2))

void vfc_rx_init(vfc_rx_t *r, const v34_params_t *shell, int far_poly, v34_putbit_fn put, void *user)
{
    unsigned w, sp;
    qamrx_init(&r->q, 3429, 4, 7);             /* 1959.18 Hz = 4 / 7 of the symbol rate */
    sdet_init(&r->sd, 3429, 4, 7);
    r->shell = shell; r->put = put; r->user = user;
    v34_scr_init(&r->scr, far_poly);
    r->far_poly = (uint8_t)far_poly;
    for (w = 0; w < 32; w++)
        for (sp = 0; sp < 4; sp++) r->nxt[w][sp] = (uint8_t)vfc_trellis_next(w, sp & 1u, sp >> 1);
    r->sync_at = 0;
    vfc_rx_data_begin(r);
}

void vfc_rx_sync(vfc_rx_t *r, int sym_q1)
{
    /* sym_q1 / 2 symbols after the boundary is 7 sym_q1 / 6 samples; the
     * detector fired SDET_DELAY + 1 samples after it reached the input */
    int32_t d = (int32_t)(((int64_t)sym_q1 * 7 * 256) / 6) - (SDET_DELAY(&r->sd) + 1) * 256;
    qamrx_sync(&r->q, d);
}

/* (1 + j) QRX_REF j^q */
static void ref4(unsigned q, int32_t *dr, int32_t *di)
{
    static const int8_t s[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
    *dr = s[q & 3u][0] * QRX_REF; *di = s[q & 3u][1] * QRX_REF;
}

void vfc_rx_known(vfc_rx_t *r, unsigned q, int flags, int mu_shift)
{
    int32_t dr, di;
    ref4(q, &dr, &di);
    qamrx_update(&r->q, dr, di, flags, mu_shift);
}

unsigned vfc_rx_dec4(vfc_rx_t *r, int flags, int mu_shift)
{
    unsigned q = r->q.zr >= 0 ? (r->q.zi >= 0 ? 0u : 3u) : (r->q.zi >= 0 ? 1u : 2u);
    vfc_rx_known(r, q, flags, mu_shift);
    return q;
}

void vfc_rx_data_begin(vfc_rx_t *r)
{
    unsigned i;
    for (i = 0; i < 32; i++) r->pm[i] = 0;     /* the far encoder's start state: any */
    r->head = 0; r->nin = 0;
    r->v = 0; r->have_v = 0; r->f5 = 0; r->pos = 0;
    r->wh = 0; r->wn = 0; r->viol = 0;
    r->err_avg = 0; r->sig_avg = 0; r->err_m = -1;
    r->frames = 0; r->shell_bad = 0; r->bits = 0;
    r->mute = 2 + 23;
    vfc_tdem_init(&r->cd, r->far_poly, 0);
    r->cd_n = 0; r->cd_left = 0; r->cd_x = 0; r->cd_y = 0; r->cd_win = 0;
}

/* one line bit through the descrambler to the user: ones, the idle line,
 * until the descrambler's output can be trusted */
static void out(vfc_rx_t *r, unsigned bit)
{
    int b = v34_descramble(&r->scr, (int)bit);
    if (r->mute) { r->mute--; b = 1; }
    r->put(r->user, b);
}

/* the nearest of the 40 points to (X, Y) (Q8 lattice units): its label
 * ring << 3 | coset */
static unsigned nearest40(int32_t X, int32_t Y)
{
    int32_t x = X >> 8, y = Y >> 8;
    /* the odd value nearest, within -7..7, each way */
    x = (x & ~1) + 1; y = (y & ~1) + 1;
    if (x > 7) x = 7;
    if (x < -7) x = -7;
    if (y > 7) y = 7;
    if (y < -7) y = -7;
    {
        unsigned v = vfc_grid[(x + 7) / 2][(y + 7) / 2];
        if (v != 0xFF) return v;
    }
    /* a corner cell outside the set: the nearest of the points around it */
    {
        unsigned best = 0, ring, c;
        uint32_t bd = UINT32_MAX;
        for (ring = 0; ring < VFC_M; ring++)
            for (c = 0; c < 8; c++) {
                int32_t dx = X - vfc_pts[ring][c][0] * 256, dy = Y - vfc_pts[ring][c][1] * 256;
                uint32_t d = (uint32_t)(dx * dx + dy * dy);
                if (d < bd) { bd = d; best = ring << 3 | c; }
            }
        return best;
    }
}

/* one decided point into the back end: V's difference gives the two
 * trellis bits; a frame's rings the shell bits; all through the descrambler
 * in the order of spec 7.1 */
static void decided(vfc_rx_t *r, unsigned lab)
{
    unsigned v = vfc_coset_v(lab & 7u), d = r->have_v ? (v - r->v) & 3u : 0u;
    r->v = (uint8_t)v; r->have_v = 1;
    r->ring[r->pos] = (uint8_t)(lab >> 3);
    r->lohi[r->pos] = (uint8_t)d;
    if (++r->pos < VFC_FRAME) return;
    {
        unsigned k = vfc_frame_k(r->f5), i, j, sh = 0;
        uint32_t r0 = v34_shell_unmap(r->shell, r->ring);
        if (r0 >> k) r->shell_bad++;
        for (i = 0; i < VFC_FRAME; i++) {
            out(r, r->lohi[i] & 1u);
            out(r, r->lohi[i] >> 1u);
            for (j = vfc_shell_bits(i, k); j > 0; j--, sh++) out(r, (r0 >> sh) & 1u);
        }
        r->bits += 16u + k;
        r->frames++;
        r->f5 = (uint8_t)(r->f5 == 4 ? 0 : r->f5 + 1);
        r->pos = 0;
    }
}

void vfc_rx_put_point(vfc_rx_t *r, int32_t X, int32_t Y)
{
    uint32_t bm[8], nm[32], best_m = UINT32_MAX;
    uint8_t bl[8], *prev = r->vprev[r->head], *lab = r->vlab[r->head];
    unsigned c, ring, w, sp, best = 0;
    /* each coset's nearest point and its distance, Q8 units^2 >> 8 */
    for (c = 0; c < 8; c++) { bm[c] = UINT32_MAX; bl[c] = 0; }
    for (ring = 0; ring < VFC_M; ring++)
        for (c = 0; c < 8; c++) {
            int32_t dx = X - vfc_pts[ring][c][0] * 256, dy = Y - vfc_pts[ring][c][1] * 256;
            uint32_t d;
            if (dx > 4096) dx = 4096;
            if (dx < -4096) dx = -4096;
            if (dy > 4096) dy = 4096;
            if (dy < -4096) dy = -4096;
            d = (uint32_t)(dx * dx + dy * dy) >> 8;
            if (d < bm[c]) { bm[c] = d; bl[c] = (uint8_t)(ring << 3 | c); }
        }
    /* the lock check: the hard decision against the trellis rule */
    {
        /* the state is driven by the observed Y0 (it is the register w1
         * holds), so it follows the received sequence within five symbols
         * whatever it started from */
        unsigned h = nearest40(X, Y), hc = h & 7u, hs = (hc >> 1) & 1u, hp = hc >> 2, hy = (hc ^ (hc >> 1)) & 1u;
        if (r->wn < VFC_LOCK_SYMS) r->wn++;
        else if (hy != (r->wh & 1u)) {
            r->viol++;
            /* the cleardown's watch (vfc_rx_data), armed afresh when idle */
            if (!r->cd_left) r->cd_n = 0;
            r->cd_left = VFC_CD_SYMS;
        }
        r->wh = r->nxt[(r->wh & ~1u) | hy][hs | hp << 1];
    }
    /* add, compare, select: from each state, its four branches (s, p; Y0 is
     * the state's w1, r = s ^ Y0) */
    for (w = 0; w < 32; w++) nm[w] = UINT32_MAX;
    for (w = 0; w < 32; w++) {
        uint32_t m0 = r->pm[w];
        unsigned y0 = w & 1u;
        for (sp = 0; sp < 4; sp++) {
            unsigned s = sp & 1u, p = sp >> 1, cc = (s ^ y0) | s << 1 | p << 2, ns = r->nxt[w][sp];
            uint32_t m = m0 + bm[cc];
            if (m < nm[ns]) { nm[ns] = m; prev[ns] = (uint8_t)w; lab[ns] = bl[cc]; }
        }
    }
    for (w = 0; w < 32; w++) if (nm[w] < best_m) { best_m = nm[w]; best = w; }
    for (w = 0; w < 32; w++) r->pm[w] = nm[w] - best_m;    /* every state is reached */
    {
        int32_t e = (int32_t)(best_m > 0x7FFFFF ? 0x7FFFFF : best_m);
        r->err_avg += (e - r->err_avg) / 64;
        r->err_m = r->err_m < 0 ? e * 16 : r->err_m + (e * 16 - r->err_m) / 1024;
    }
    {
        int32_t xs = X > 16384 ? 16384 : X < -16384 ? -16384 : X, ys = Y > 16384 ? 16384 : Y < -16384 ? -16384 : Y;
        r->sig_avg += ((xs * xs + ys * ys) >> 8) / 64 - r->sig_avg / 64;
    }
    /* trace back to the oldest step held and decide it */
    if (r->nin < VFC_VIT_DEPTH) r->nin++;
    if (r->nin == VFC_VIT_DEPTH) {
        unsigned i, slot = r->head, st = best;
        for (i = 0; i < VFC_VIT_DEPTH - 1; i++) {
            st = r->vprev[slot][st];
            slot = slot == 0 ? VFC_VIT_DEPTH - 1 : slot - 1;
        }
        decided(r, r->vlab[slot][st]);
    }
    r->head = (uint8_t)(r->head + 1 == VFC_VIT_DEPTH ? 0 : r->head + 1);
}

/* The far modem's cleardown (vfc_rx_data). A violation (vfc_rx_put_point)
 * arms the watch for VFC_CD_SYMS symbols (data mode breaks none in lock; the cleardown's
 * 4-point symbols some 30 in every 68 a Courier's). Each symbol's phase
 * step from the last, the nearest quarter turn, whatever the loops make of
 * the 4 points, goes through the training's differential decoder and the
 * far start-up descrambler; the last VFC_CD_REPS * 16 bits compared at
 * either bit alignment. Freshly armed, the first step and the 23 bits the
 * descrambler needs are not yet right */
#define CD_BITS (16 * VFC_CD_REPS)
#define CD_MIN  (2 + 23 + CD_BITS + 1)
static int cleardown_heard(vfc_rx_t *r, int32_t X, int32_t Y)
{
    const uint64_t want = (uint64_t)VFC_RATE_NONE * 0x000100010001ull, mask = (1ull << CD_BITS) - 1u;
    int64_t pr, pi, apr, api;
    unsigned k, b;
    r->cd_left--;
    pr = (int64_t)X * r->cd_x + (int64_t)Y * r->cd_y;
    pi = (int64_t)Y * r->cd_x - (int64_t)X * r->cd_y;
    r->cd_x = X; r->cd_y = Y;
    apr = pr < 0 ? -pr : pr; api = pi < 0 ? -pi : pi;
    k = apr >= api ? (pr >= 0 ? 0u : 2u) : (pi >= 0 ? 1u : 3u);
    b = vfc_tdem_put(&r->cd, (r->cd.q + k) & 3u);
    r->cd_win = r->cd_win >> 2 | (uint64_t)(b & 1u) << 62 | (uint64_t)(b >> 1) << 63;
    if (r->cd_n < CD_MIN) { r->cd_n = (uint8_t)(r->cd_n + 2); return 0; }
    return (r->cd_win >> (64 - CD_BITS)) == want || ((r->cd_win >> (63 - CD_BITS)) & mask) == want;
}

int vfc_rx_data(vfc_rx_t *r, int flags, int mu_shift)
{
    int32_t zr = r->q.zr, zi = r->q.zi, X, Y, dr, di;
    int64_t a = (int64_t)zr * RX_UR + (int64_t)zi * RX_UI, b = (int64_t)zi * RX_UR - (int64_t)zr * RX_UI;
    unsigned h;
    int x, y;
    X = (int32_t)((a * RX_INV) >> 32); Y = (int32_t)((b * RX_INV) >> 32);
    /* the equaliser and the loops from the tentative decision */
    h = nearest40(X, Y);
    x = vfc_pts[h >> 3][h & 7u][0]; y = vfc_pts[h >> 3][h & 7u][1];
    dr = x * RX_UR - y * RX_UI; di = x * RX_UI + y * RX_UR;
    qamrx_update(&r->q, dr, di, flags | QRX_DENSE, mu_shift);
    vfc_rx_put_point(r, X, Y);
    return r->cd_left && cleardown_heard(r, X, Y);
}

void vfc_rx_flush(vfc_rx_t *r)
{
    /* the decisions still held, oldest first, along the best path */
    uint8_t path[VFC_VIT_DEPTH];
    unsigned i, n = r->nin < VFC_VIT_DEPTH ? r->nin : VFC_VIT_DEPTH - 1, best = 0, slot, st;
    uint32_t bm = UINT32_MAX;
    if (n == 0) return;
    for (i = 0; i < 32; i++) if (r->pm[i] < bm) { bm = r->pm[i]; best = i; }
    slot = r->head == 0 ? VFC_VIT_DEPTH - 1 : r->head - 1u; st = best;
    for (i = 0; i < n; i++) {
        path[n - 1 - i] = r->vlab[slot][st];
        st = r->vprev[slot][st];
        slot = slot == 0 ? VFC_VIT_DEPTH - 1 : slot - 1;
    }
    for (i = 0; i < n; i++) decided(r, path[i]);
    r->nin = 0;
}

int vfc_rx_snr_db10(const vfc_rx_t *r) { return probe_db10(65536, r->q.mse > 0 ? r->q.mse : 1); }

int vfc_rx_data_snr_db10(const vfc_rx_t *r)
{
    return probe_db10(r->sig_avg > 0 ? r->sig_avg : 1, r->err_avg > 0 ? r->err_avg : 1);
}

int vfc_rx_mean_snr_db10(const vfc_rx_t *r)
{
    return probe_db10((int64_t)(r->sig_avg > 0 ? r->sig_avg : 1) * 16, r->err_m > 0 ? r->err_m : 1);
}
