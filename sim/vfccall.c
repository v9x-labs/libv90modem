/* sim/vfccall: a V.FC caller for the tests (sim/vfccall.h) */
#include <math.h>
#include <string.h>
#include "vfccall.h"

#define FS        8000
#define TWO_PI    6.283185307179586
#define TONE_HEAR 4000          /* the answer tone heard this long: our 800 Hz */
#define C_800_LEN 2416          /* 302 ms */
#define C_CH_GAP  3600          /* 450 ms, then the 1025 Hz channel's place (a 1425 Hz tone) */
#define C_CH_LEN  7600
#define RX_PRE    (VFC_S1_LEN + VFC_SBAR_LEN)
#define RX_SWITCH (8628 - RX_PRE)

void vfccall_init(vfccall_t *c, v34_getbit_fn get, v34_putbit_fn put, void *user)
{
    memset(c, 0, sizeof *c);
    vfc_shell_init(&c->sh);
    c->s2.ones1 = 34; c->s2.ones2 = 404; c->s2.r = VFC_RATE_14400; c->s2.e = VFC_E_14400; c->s2.r_reps = 8; c->s2.e_reps = 4;
    c->our2.ones1 = 506; c->our2.ones2 = 36; c->our2.r = VFC_RATE_14400; c->our2.e = VFC_E_14400; c->our2.r_reps = 36; c->our2.e_reps = 4;
    vfc_rx_init(&c->rx, &c->sh, V34_GPA, put, user);
    c->get = get; c->user = user;
}

/* the answerer's sequence 2: the two bits of its symbol k (ones before the differential segment) */
static unsigned seq2_d(const vfc_seq2_t *s, int k)
{
    int pre = (int)vfc_trn_pre(VFC_S2_LEN);
    if (k < pre) return 3;
    return (unsigned)vfc_seq2_bit(s, (uint32_t)(2 * (k - pre))) | (unsigned)vfc_seq2_bit(s, (uint32_t)(2 * (k - pre) + 1)) << 1;
}

static void receive(vfccall_t *c, int16_t x)
{
    int32_t k;
    if (c->rx_stage == 0 || c->rx_stage == 2) {
        if (c->rx_stage == 2) {
            /* our sequence 2's S after our silence: cut its zeros */
            c->e_acc += (int32_t)x * x;
            if (++c->e_n == 40) {
                if (c->stage == 2 && c->e_acc > 78000LL * 40) {
                    c->stage = 3; vfc_mod_init(&c->mod, 4096); vfc_trn_init(&c->trn, V34_GPC, VFC_S2_LEN); c->sym = 0;
                }
                c->e_acc = 0; c->e_n = 0;
            }
            if (c->stage < 3) return;
        }
        if (vfc_rx_sdet(&c->rx, x)) {
            int i;
            vfc_rx_sync(&c->rx, 2 * VFC_SBAR_LEN + 1);
            if (c->rx_stage == 0) { vfc_trn_init(&c->known, V34_GPA, VFC_S1_LEN); for (i = 0; i < RX_PRE; i++) vfc_trn_next(&c->known, 3); }
            else { vfc_trn_init(&c->known, V34_GPA, VFC_S2_LEN); for (i = 0; i < VFC_S2_LEN + VFC_SBAR_LEN; i++) vfc_trn_next(&c->known, 3); }
            c->rx_stage++;
        }
        (void)vfc_rx_tick(&c->rx, x);
        return;
    }
    if (!vfc_rx_tick(&c->rx, x)) return;
    k = c->rx.q.nsym - 1;
    if (c->rx_stage == 1) {
        unsigned q = vfc_trn_next(&c->known, (unsigned)(k + RX_PRE) < 8628u ? 3u : 0u);
        vfc_rx_known(&c->rx, q, QRX_EQ | QRX_CARRIER | (k > 300 ? QRX_TIMING : 0), k < 600 ? 10 : 11);
        /* its training 1: 25 ms after our switch reaches it (spec 5.3) */
        if (k == RX_SWITCH + 74) { c->stage = 1; vfc_mod_init(&c->mod, 4096); vfc_trn_init(&c->trn, V34_GPC, VFC_S1_LEN); c->sym = 0; }
        if (k == RX_SWITCH + 200) { c->rx_stage = 2; sdet_init(&c->rx.sd, 3429, 4, 7); }
    } else if (c->rx_stage == 3) {
        int kk = k + VFC_S2_LEN + VFC_SBAR_LEN;
        if (kk < 2267) {
            vfc_rx_known(&c->rx, vfc_trn_next(&c->known, seq2_d(&c->our2, kk)), QRX_EQ | QRX_CARRIER | (k > 300 ? QRX_TIMING : 0), k < 600 ? 10 : 11);
            if (kk == 2266) { vfc_rx_data_begin(&c->rx); c->rx_stage = 4; }
        }
    } else {
        vfc_rx_data(&c->rx, QRX_EQ | QRX_CARRIER | QRX_TIMING, 12);
    }
}

static int16_t tone(vfccall_t *c, double hz, double amp)
{
    int16_t y = (int16_t)lrint(amp * sin(c->ph * (TWO_PI / 4294967296.0)));
    c->ph += (uint32_t)(hz / FS * 4294967296.0);
    return y;
}

int16_t vfccall_tick(vfccall_t *c, int16_t x)
{
    int16_t y = 0;
    c->n++;
    receive(c, x);
    switch (c->stage) {
    case 0:
        if (c->tone >= 0) {
            /* the answer tone: 5 ms blocks above -40 dBm0 or so */
            c->t_acc += (int32_t)x * x;
            if (++c->t_n == 40) {
                c->tone = c->t_acc > 100000LL * 40 ? c->tone + 40 : 0;
                c->t_acc = 0; c->t_n = 0;
                if (c->tone >= TONE_HEAR) { c->tone = -1; c->n0 = c->n; }
            }
            break;
        } else {
            int32_t t = c->n - c->n0;
            if (t < C_800_LEN) y = tone(c, 800, 6000);
            else if (t >= C_800_LEN + C_CH_GAP && t < C_800_LEN + C_CH_GAP + C_CH_LEN) y = tone(c, 1425, 5000);
        }
        break;
    case 1: case 2:
        while (vfc_mod_want(&c->mod)) {
            vfc_mod_push_q(&c->mod, vfc_trn_next(&c->trn, c->sym < 8628 ? 3u : 0u));
            if (++c->sym == 8628) c->stage = 2;
        }
        y = vfc_mod_out(&c->mod);
        break;
    case 3:
        while (vfc_mod_want(&c->mod)) {
            if (c->sym >= 1991) { c->stage = 4; vfc_enc_init(&c->enc, &c->sh, V34_GPC, c->get, c->user); break; }
            vfc_mod_push_q(&c->mod, vfc_trn_next(&c->trn, seq2_d(&c->s2, (int)c->sym)));
            c->sym++;
        }
        if (c->stage == 3) { y = vfc_mod_out(&c->mod); break; }
        /* fall through: data from this very symbol (one not pushed would go out as a zero) */
    default:
        while (vfc_mod_want(&c->mod)) vfc_mod_push_pt(&c->mod, vfc_enc_symbol(&c->enc), (c->trn.q + 2u) & 3u);
        y = vfc_mod_out(&c->mod);
        break;
    }
    return y;
}
