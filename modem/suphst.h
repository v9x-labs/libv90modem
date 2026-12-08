/* The link supervisor's rules for HST (0.9.0, #23 stage 6, #51): see
 * suphst.c. Asked by the answering engine (ans_hst.c): the level and the
 * forward channel's ceiling at the start of a call, and, holding the back
 * channel (we receive the forward one), every sample of a connected call
 * with no change pending. The engine keeps the mechanics (the requests,
 * the far end's changes, the reversals, the watchdogs) and writes each
 * decision's note (hst_t.note, supnote.h). The rules' state is in hst_t
 * (hst.h: since_down, up_*, fe_*, fl_*, cy_*, hold_t). */
#ifndef V90D_MODEM_SUPHST_H
#define V90D_MODEM_SUPHST_H
#include <stdint.h>
#include "hst.h"

/* a decision: 0 nothing; SUPHST_END the call ends (ANS_END_RETRAIN_FAILED);
 * else a request, SUPHST_ORDER(d) its 0x2R or 0x3R and SUPHST_WHY(d) why
 * (WHY_* of callev.h) */
#define SUPHST_END        (-1)
#define SUPHST_ASK(order, why) ((int)(order) | ((int)(why) << 8))
#define SUPHST_ORDER(d)   ((d) & 0xFF)
#define SUPHST_WHY(d)     ((d) >> 8)

/* our HST level from the configured one (V90M_OPT_HST_FULL_LEVEL: full) */
int     suphst_level(int level, int full);
/* our forward channel's ceiling, a code (V90M_OPT_HST_FWD_FULL: 14400) */
uint8_t suphst_fwd_cap(int full);

/* the rules' state at a call's start in HST (ans_start_hst, _xid) */
void    suphst_start(hst_t *h);
/* the upshift's and the frame errors' windows afresh (a request, a change
 * followed or not made) */
void    suphst_win_reset(hst_t *h);
/* a switch of role: what either role's rules left is stale */
void    suphst_role(hst_t *h);
/* holding back, each sample, before anything else of the engine's */
void    suphst_clock(hst_t *h);
/* holding back, a retrain at r failed (given up, untaken, or its data
 * lost on probation) */
int     suphst_failed(hst_t *h, int r);
/* holding back, each sample with no change pending: st the forward
 * receiver's state (HST_FRX_*), d the endpoint's frame errors since the
 * last sample */
int     suphst_back(hst_t *h, int st, int d);

/* (#51, V90M_OPT_HST_ADAPT) holding forward, each sample with no reversal
 * under way, when hst_t.ad: our ceiling (link.cap_fwd_code) from the
 * endpoint's LT counts (link.tx_lt, tx_retx; hst.h HST_AD_*). 0 nothing;
 * SUPHST_LIFT the ceiling lifted to 14400; SUPHST_FALL put back at 9600 */
#define SUPHST_LIFT 1
#define SUPHST_FALL 2
int     suphst_fwd(hst_t *h);

/* (#51, V90M_OPT_HST_ADAPT) our level db dB under the configured level
 * (3, 6 or 9; 6 is suphst_level's) */
int     suphst_level_db(int level, int db);
/* ... holding forward (ans_hst.c level_watch), each sample of a
 * connected call with no change under way, when hst_t.lv: our level
 * from the share of our LTs sent again (hst.h HST_LV_*). 0 nothing;
 * SUPHST_QUIETER or SUPHST_LOUDER hst_t.lv_db moved a step */
#define SUPHST_QUIETER 1
#define SUPHST_LOUDER  2
int     suphst_lvl(hst_t *h);

#endif
