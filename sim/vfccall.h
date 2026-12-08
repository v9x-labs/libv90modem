/* sim/vfccall: a V.FC caller at 14400 bit/s for the tests (issue #43),
 * built from vfc/'s blocks and the spec's caller side (vfc_impl_spec.md 10):
 *
 *   its 800 Hz for 302 ms at the answer tone's onset + 1.4425 s (spec 10
 *   row 2); 575 ms after it, its 1025 Hz channel (the answerer's
 *   modulator with the caller's pulse, vfccall_tabs.c; GPC): 85 symbols of
 *   alternation, 203 ones (where a real caller sends a message), then
 *   frames: C0 until our A0 is heard and 65 ms more, C1, C2, C3 x 4, C4
 *   until two copies of our echo of it are heard, then silence (spec 10
 *   rows 4-5; no marker, no probe: our answerer does not listen for them);
 *   its training 1 (GPC) 25 ms after our ones -> zeros switch reaches it,
 *   its zeros cut when our sequence 2 arrives, its sequence 2 (as in
 *   vfc-p7: 34 ones, the message, 404 ones, 01010101, R x 8, E x 4) and its
 *   data. It decodes our A frames on 2400 Hz (vfc_f8rx) and keeps them.
 *
 * Its receiver trains on our training 1 and again on our sequence 2, every
 * symbol of which it knows, and decodes our data from our symbol 2267.
 * Not a model of a real modem's timing beyond what the spec gives. */
#ifndef V90D_SIM_VFCCALL_H
#define V90D_SIM_VFCCALL_H
#include <stdint.h>
#include "../vfc/vfc.h"
#include "../vfc/vfc_s800.h"

#define VFCCALL_HEARD 32

typedef struct {
    int32_t    n;
    int32_t    tone;            /* samples of answer tone heard (-1: our 800 Hz due, at n0) */
    int32_t    n0;              /* our 800 Hz's first sample */
    int64_t    t_acc; int t_n;
    uint32_t   ph;
    /* its 1025 Hz channel */
    uint32_t   c_cf[5];         /* C0-C4, bits 15-39 (set after vfccall_init to change them) */
    uint32_t   ch_ph;
    int32_t    ch_n;            /* the channel's samples, from symbol 0's centre */
    int32_t    ch_k;            /* symbols pushed */
    uint8_t    ch_q[8], ch_qq;
    v34_scr_t  ch_scr;
    uint32_t   ch_bit;          /* data bits after the alternation */
    int        ch_frame;        /* the frame being sent (0-4), the copy, its bit */
    int        ch_copy, ch_fbit;
    int        ch_end;          /* 1: no more symbols */
    int32_t    a0_heard;        /* our A0 heard (its first copy's end), -1 not yet */
    int        a6_heard;        /* copies of its C4 heard back */
    vfc_f8rx_t f8;              /* our frames */
    uint32_t   heard[VFCCALL_HEARD];    /* ... as decoded, in order */
    int        n_heard;
    int        stage;           /* 0 tones, 1 training 1, 2 zeros, 3 sequence 2, 4 data */
    v34_params_t sh;
    vfc_mod_t  mod;
    vfc_trn_t  trn;
    vfc_seq2_t s2, our2;
    vfc_enc_t  enc;
    uint32_t   sym;
    vfc_rx_t   rx;
    vfc_trn_t  known;
    int        rx_stage;        /* 0 wait our training 1, 1 train on it, 2 wait our seq 2, 3 train on it, 4 data */
    int64_t    e_acc; int e_n;
    v34_getbit_fn get;
    void      *user;
} vfccall_t;

/* its 1025 Hz channel's pulse at baseband, m = -30..30, Q1 (vfccall_tabs.c) */
extern const int16_t vfccall_c8_g[61][2];

/* get: its data to send; put: ours as decoded (user for both) */
void    vfccall_init(vfccall_t *c, v34_getbit_fn get, v34_putbit_fn put, void *user);
int16_t vfccall_tick(vfccall_t *c, int16_t rx);
/* 1 once it decodes our data (its sequence 2 sent, ours received) */
static inline int vfccall_data(const vfccall_t *c) { return c->stage == 4 && c->rx_stage == 4; }

#endif
