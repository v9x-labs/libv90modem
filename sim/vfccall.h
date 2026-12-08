/* sim/vfccall: a V.FC caller at 14400 bit/s for the tests (issue #43),
 * built from vfc/'s blocks and the spec's caller side (vfc_impl_spec.md 10):
 *
 *   the answer tone heard for 500 ms: its 800 Hz for 302 ms; 450 ms later,
 *   in place of its 800-baud start-up (a stub on our side too), a 1425 Hz
 *   tone for 950 ms, what our onset detector listens for; its training 1
 *   (GPC) 25 ms after our ones -> zeros switch reaches it, its zeros cut
 *   when our sequence 2 arrives, its sequence 2 (as in vfc-p7: 34 ones, the
 *   message, 404 ones, 01010101, R x 8, E x 4) and its data.
 *
 * Its receiver trains on our training 1 and again on our sequence 2, every
 * symbol of which it knows, and decodes our data from our symbol 2267.
 * Not a model of a real modem's timing beyond what the spec gives. */
#ifndef V90D_SIM_VFCCALL_H
#define V90D_SIM_VFCCALL_H
#include <stdint.h>
#include "../vfc/vfc.h"

typedef struct {
    int32_t    n;
    int32_t    tone;            /* samples of answer tone heard (-1: our 800 Hz begun, at n0) */
    int32_t    n0;
    int64_t    t_acc; int t_n;
    uint32_t   ph;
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

/* get: its data to send; put: ours as decoded (user for both) */
void    vfccall_init(vfccall_t *c, v34_getbit_fn get, v34_putbit_fn put, void *user);
int16_t vfccall_tick(vfccall_t *c, int16_t rx);
/* 1 once it decodes our data (its sequence 2 sent, ours received) */
static inline int vfccall_data(const vfccall_t *c) { return c->stage == 4 && c->rx_stage == 4; }

#endif
