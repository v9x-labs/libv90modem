/* v90d/vfc - V.FC's answerer at 14400 bit/s (spec 1-7): from the caller's
 * 800 Hz, heard under our answer tone, to data mode both ways.
 *
 *   VFCA_ANS   our answer tone (V.8's, carried on) and the PN with the
 *              "ROCK" ID under it, while the caller's 800 Hz lasts and
 *              116 ms after (spec 2, 3.1)
 *   VFCA_S800  the 800-baud start-up: silence, marker, probe, the 2400 Hz
 *              channel with the message, idle and the frames A0-A6; the
 *              caller's 1025 Hz onset sets A0 (spec 3, 4)
 *   VFCA_T1    our training 1 (GPA), ones then zeros, cut 20.7 ms after the
 *              caller's S is heard (spec 5)
 *   VFCA_WAIT  silent while the caller trains; our receiver trains on its
 *              training 1 (GPC, known symbol by symbol)
 *   VFCA_SEQ2  our sequence 2, R and E (spec 6), from the caller's ones ->
 *              zeros switch + 24.3 ms; the receiver follows the caller's
 *              sequence 2 on 4-point decisions and finds its R and E
 *   VFCA_DATA  14400 bit/s both ways (spec 7): ours from our symbol 2267,
 *              the caller's from the symbol after its E
 *
 * STUB: the 800-baud parts (the PN and ID under the answer tone, the
 * start-up after it, the frames, and the decoding of the caller's C
 * frames) are not built: vfc_s800_* below send nothing. Spec 2-4 give
 * their rules, marked "live test pending" by vfc-id; until they are built
 * a real caller hears no ID and so never sends its 800 Hz, and this
 * answerer is reached only by a caller that sends it anyway (our tests,
 * the replay of a recorded call). Every other part follows the spec.
 *
 * Integer only, no allocation. One sample in, one out. */
#ifndef V90D_VFC_ANS_H
#define V90D_VFC_ANS_H
#include <stdint.h>
#include "vfc.h"
#include "../modem/ansam.h"
#include "../modem/tonedet.h"
#include "../modem/ec.h"

/* ---- STUB: the 800-baud start-up (spec 2, 3, 4) ---------------------- */
#define VFC_S800_STUB 1             /* 1 while the functions below are stubs */
typedef struct { uint32_t n; } vfc_s800_t;
/* the PN and the ID frames under the answer tone, from its onset (spec 2) */
void    vfc_s800_id_init(vfc_s800_t *s);
int16_t vfc_s800_id_tx(vfc_s800_t *s);              /* STUB: 0 */
/* after the answer tone: silence, marker, probe, gap, the 800-baud channel
 * (alternation, message, idle), then from vfc_s800_frames on the frames
 * A0-A6 (spec 3.2-3.5, 4.2) */
void    vfc_s800_start(vfc_s800_t *s);
void    vfc_s800_frames(vfc_s800_t *s);
int16_t vfc_s800_tx(vfc_s800_t *s);                 /* STUB: 0 */
/* the caller's 1025 Hz channel heard: its C frames, which A0, A1, A3, A4
 * and A6 echo (spec 4.2) */
void    vfc_s800_rx(vfc_s800_t *s, int16_t rx);     /* STUB: nothing decoded */

/* ---- the answerer ---------------------------------------------------- */
enum { VFCA_ANS, VFCA_S800, VFCA_T1, VFCA_WAIT, VFCA_SEQ2, VFCA_DATA, VFCA_FAILED };
enum { VFCA_OK = 0, VFCA_ERR_800,       /* the 800 Hz did not end within VFCA_800_MAX_MS */
       VFCA_ERR_ONSET,                  /* no 1025 Hz channel within 3.47 s (spec 9) */
       VFCA_ERR_NO_S,                   /* no caller S over our zeros (0.96 s, spec 9) */
       VFCA_ERR_NO_SBAR,                /* the caller's S heard but not its S-bar */
       VFCA_ERR_NO_E,                   /* the caller's E not found in its sequence 2 */
       VFCA_ERR_BAD_E,                  /* its E names a rate other than 14400 */
       VFCA_ERR_LOST };                 /* data mode: its carrier gone for 1 s */

#define VFCA_800_MAX_MS 2000

/* a block tone detector: the share of each block's power at one frequency */
typedef struct {
    uint32_t ph, dph;
    int32_t  re, im;
    int64_t  pw;
    uint16_t n, len;
    uint8_t  run, need, share4;     /* blocks on in a row; needed; on: share >= share4 / 4 */
    uint8_t  on;
} vfc_tone_t;

typedef struct {
    uint8_t  state, err;
    uint8_t  heard800, onset, s_heard, synced;    /* onset: 1 heard, 2 A0 sent */
    int32_t  t;                     /* samples in this state */
    int32_t  t_end;                 /* the state's next event, samples into it (-1 none) */
    int16_t  gain;                  /* our transmit level, Q12 of the spec's */
    ansam_t  ans;
    vfc_s800_t s800;
    vfc_tone_t t800, t1425;
    /* training 1, sequence 2 and data mode */
    vfc_mod_t mod;
    vfc_trn_t trn;
    vfc_seq2_t seq2;
    vfc_enc_t enc;
    uint32_t sym;                   /* our symbols in this segment */
    uint32_t zeros;                 /* our training 1's zero symbols */
    /* the caller's S over our training: 5 ms blocks against our echo;
     * in data mode the same fields watch its carrier (20 ms blocks) */
    int64_t  e_acc, e_base;
    uint16_t e_n, e_blocks;
    uint8_t  e_run;                 /* blocks over the threshold in a row */
    /* our near echo (within EC_NTAP samples, 12 ms), learned on our
     * training 1 while the caller is silent, then frozen; a far echo
     * (a longer round trip) is not cancelled */
    ec_t     ec;
    int16_t  last_tx;
    /* the receiver */
    v34_params_t shell;
    vfc_rx_t rx;
    vfc_trn_t known;                /* the caller's training 1, symbol by symbol */
    vfc_tdem_t tdem;
    uint64_t win;                   /* its sequence 2's bits, the newest in bit 0 */
    uint32_t nbits;                 /* ... how many */
    uint16_t r_far, e_far;          /* its R and E (0 none yet) */
    int32_t  rx_data_at;            /* the receiver's first data symbol; -1 not yet */
    uint32_t known_bad;             /* known symbols whose 4-point decision differed (lock) */
    v34_getbit_fn get;
    v34_putbit_fn put;
    void    *user;
} vfc_ans_t;

/* the engine, idle; gain_q12: 4096 sends the spec's -17.3 dBm0 */
void    vfc_ans_init(vfc_ans_t *v, int gain_q12, v34_getbit_fn get, v34_putbit_fn put, void *user);
/* the 800 Hz watch while V.8's answer tone runs (spec 3.1): 1 once it
 * has been heard (then vfc_ans_start, with the tone's state) */
void    vfc_ans_watch_init(vfc_ans_t *v);
int     vfc_ans_watch(vfc_ans_t *v, int16_t rx);
/* VFCA_ANS from now: the answer tone carried on from ans (its phase and
 * reversals), the 800 Hz heard */
void    vfc_ans_start(vfc_ans_t *v, const ansam_t *ans);
int16_t vfc_ans_tick(vfc_ans_t *v, int16_t rx);
/* 1 in data mode both ways */
static inline int vfc_ans_data(const vfc_ans_t *v) { return v->state == VFCA_DATA && v->rx_data_at >= 0; }
/* data mode's SNR (vfc_rx_data_snr_db10), dB x 10; the training's before */
int     vfc_ans_snr_db10(const vfc_ans_t *v);

#endif
