/* The link supervisor's rules for the V.92 digital modem's PCM upstream
 * (0.9.0, #31; v92/v92_p34d.c, the engine): the rate raised again after a
 * drop of ours, with V90M_OPT_V92_RATE_UP (v92d_cfg.rate_up). Without it
 * nothing here runs and the engine is as it was.
 *
 * 0.8.0's drops (T21.10, F5: v92_p34d.c rate_drop) take the upstream down
 * a step of 4000 bit/s within half a second of the line getting worse,
 * and its design takes the noise of the last half second of data mode, so
 * a burst can cost more than a step. Nothing brought the rate back: a
 * burst of 0.8 s, 5 dB over the line's noise, cost 4000 to 5333 bit/s for
 * the rest of the call (test_answer_v92 noise_burst: 32000 to 28000 or
 * 26666 for the 57 s that were left).
 *
 * The measure: the decisions' error of data mode (the engine's dn_noise,
 * the last half second, back on the line's scale) against the noise the
 * start-up's TRN1d measured (v92d_t.noise), which its design took for the
 * rate the call trained to. On the simulator's steady lines the two agree
 * within 0.4 dB at any rate (RMS 40 and 60: 2100 and 4400 against 1928 and
 * 4337); in a burst of +5 dB dn_noise is 3 dB over it within the half
 * second, and back within 0.1 dB a second after the burst. (A clean line,
 * test/api/test_slips.c over the packet bearer: TRN1d measures 0 and data
 * mode 24 to 39, the codec's own steps; SUP92_ROOM_FLOOR stands in for
 * the start-up's noise under it.) So: once
 * dn_noise has been within SUP92_ROOM (5/4, 1 dB) of the start-up's noise
 * at every check (one a 1.024 s) for SUP92_GRACE_S since our last move of
 * the rate (doubled per drop cause, below), a renegotiation of ours whose
 * design has the rate before our drops as its ceiling and
 * the start-up's noise, as the caller's renegotiations have (v92_p34d.c
 * design_start, RENEG_UP; dn_noise carries the residual interference the
 * design adds again by itself, and designed on it RMS 80's 32000 came
 * back as 30666). A line that has really got worse reads over the
 * start-up's noise and is not raised at all. The room has to hold for the
 * whole grace, not only be there at its end: bursts that come back before
 * the grace has run (every 7 s; every 20 s once the grace has doubled)
 * leave the call at the rate the drop chose, as before, which rides them
 * out; raised, each would cost a drop and a raise.
 *
 * Memory, per drop cause (SUP92_C_*: which of the engine's three watches
 * asked for it): a drop of ours within SUP92_JUDGE_S of a raise doubles
 * the grace of the drop's cause, and a raise its own design turns down (no
 * higher than the rate it left) that of the cause it was raising from (to
 * SUP92_GRACE_MAX_S, 16 min, #23's longest hold-off); a raise that held
 * for SUP92_JUDGE_S halves it again. A raise that comes back short of the
 * rate dropped from by a drop's step (4000) or more doubles it too, and is
 * tried once more after it (a renegotiation's design comes out a step
 * either side of the start-up's on the same line: RMS 80 gives 30666 or
 * 32000, by when it is asked for); short by less, it is left there: the
 * second renegotiation for 1333 bit/s cost RMS 80 7 % of its bits over
 * 50 s, and over the bearer's audiocodes profile one that met a jitter
 * spike stalled the data for 20 s. One turned down (no higher than the
 * rate it left) leaves nothing more to ask for (the design has measured
 * the line): only another drop of ours starts the watch again. A retrain
 * starts the engine afresh, its memory with it.
 *
 * Each drop and raise is a note in the engine's own (supnote.h), which
 * the API records (v90m_get_decision): the drop's watch (SUPR_V92_*), the
 * raise (SUPR_UP_STEP), a raise turned down (SUPR_UP_REFUSED). */
#ifndef V90D_MODEM_SUP92_H
#define V90D_MODEM_SUP92_H
#include "../v92/v92_p34d.h"

/* the clock: units of 8192 samples (1.024 s), 16 bits (v92_p34d.c's
 * per-second check, which runs these, is on the same grid) */
#define SUP92_GRACE_S     10        /* room this long, since our last move of the rate (a drop or a
                                       raise), before a raise */
#define SUP92_GRACE_MAX_S 960       /* ... doubled per cause at most to this (16 min) */
#define SUP92_JUDGE_S     30        /* a drop of ours this soon after a raise: the raise did not hold */
#define SUP92_ROOM_NUM    5         /* room: dn_noise * SUP92_ROOM_DEN <= noise * SUP92_ROOM_NUM */
#define SUP92_ROOM_DEN    4
#define SUP92_ROOM_FLOOR  256       /* ... the start-up's noise taken as this at least (RMS 16 on the
                                       line's scale): on a clean line TRN1d measures 0, and data mode
                                       the codec's own steps (RMS 5) */

/* the drop's cause (v92d_t.up_cause; an index of up_dbl) */
enum { SUP92_C_OFF = 0, SUP92_C_MILD, SUP92_C_FRAMES };
/* v92d_t.up_fl */
#define SUP92_F_RAISING 1u          /* a raise's renegotiation not yet back in data mode */
#define SUP92_F_JUDGE   2u          /* a raise in data mode whose SUP92_JUDGE_S has not run */

/* (the engine's, for these rules: v92_p34d.c) data mode's noise on the
 * line's scale (0 before a window of it), and a renegotiation of ours to
 * raise the rate (RENEG_UP) */
uint32_t v92d__dn_noise(const v92d_t *p);
void     v92d__raise(v92d_t *p);

/* our drop, cause c (SUP92_C_*), before it is carried out; retrain: the
 * drop is from the lowest rate (a retrain, not a renegotiation) */
void sup92d_drop(v92d_t *p, int c, int retrain);
/* once each 8192 samples of data mode (no other renegotiation begun) */
void sup92d_second(v92d_t *p);
/* data mode again after a renegotiation (the new rate in up_rate) */
void sup92d_data_again(v92d_t *p);

#endif
