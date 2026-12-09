/* The link supervisor's rules for the V.92 digital modem's PCM upstream:
 * the rate raised again after a drop of ours (0.9.0, #31). See sup92.h. */
#include "sup92.h"

static uint16_t sec_now(const v92d_t *p) { return (uint16_t)(p->now >> 13); }
static unsigned age(const v92d_t *p, uint16_t at) { return (uint16_t)(sec_now(p) - at); }
static unsigned grace_s(const v92d_t *p, int c)
{
    unsigned g = (unsigned)SUP92_GRACE_S << p->up_dbl[c];
    return g > SUP92_GRACE_MAX_S ? SUP92_GRACE_MAX_S : g;
}
/* one doubling more of cause c's grace, as far as SUP92_GRACE_MAX_S */
static void longer(v92d_t *p, int c)
{
    if (grace_s(p, c) < SUP92_GRACE_MAX_S) p->up_dbl[c]++;
}
typedef char sup92_check[(SUP92_GRACE_S << 7) >= SUP92_GRACE_MAX_S && SUP92_GRACE_MAX_S < 0x8000
                         && SUP92_C_FRAMES == 2 && SUPR_V92_MILD == SUPR_V92_OFF + SUP92_C_MILD
                         && SUPR_V92_FRAMES == SUPR_V92_OFF + SUP92_C_FRAMES ? 1 : -1];

void sup92d_drop(v92d_t *p, int c, int retrain)
{
    supnote(&p->note, SUPR_V92_OFF + c, retrain ? SUPA_RETRAIN : SUPA_RATE_DOWN, CEV_OF(WHY_RX_ERRORS),
            retrain ? 0 : p->up_rate - 4000);
    /* a raise this soon before: it did not hold, and this cause waits longer */
    if ((p->up_fl & SUP92_F_JUDGE) && age(p, p->up_raise_at) < SUP92_JUDGE_S) longer(p, c);
    p->up_fl = 0;
    if (p->up_rate > p->up_from) p->up_from = (uint16_t)p->up_rate;
    p->up_cause = (uint8_t)c;
    p->up_at = sec_now(p);
}

void sup92d_second(v92d_t *p)
{
    uint32_t dn, ref;
    /* a raise that has held its time: its cause waits less again */
    if ((p->up_fl & SUP92_F_JUDGE) && age(p, p->up_raise_at) >= SUP92_JUDGE_S) {
        p->up_fl = (uint8_t)(p->up_fl & ~SUP92_F_JUDGE);
        if (p->up_dbl[p->up_cause]) p->up_dbl[p->up_cause]--;
    }
    if (!p->up_from) return;
    /* back where it was (a renegotiation of the caller's designed it so) */
    if (p->up_rate >= p->up_from) { p->up_from = 0; return; }
    /* the room, held since up_at (our last move, or the last check without it) */
    dn = v92d__dn_noise(p);
    ref = p->noise > SUP92_ROOM_FLOOR ? p->noise : SUP92_ROOM_FLOOR;
    if (!dn || (uint64_t)dn * SUP92_ROOM_DEN > (uint64_t)ref * SUP92_ROOM_NUM) { p->up_at = sec_now(p); return; }
    if (age(p, p->up_at) < grace_s(p, p->up_cause)) return;
    p->up_was = (uint16_t)p->up_rate;
    p->up_fl = SUP92_F_RAISING;
    supnote(&p->note, SUPR_UP_STEP, SUPA_RATE_UP, CEV_RATE_UP, p->up_from);
    v92d__raise(p);
}

void sup92d_data_again(v92d_t *p)
{
    if (!(p->up_fl & SUP92_F_RAISING)) return;
    p->up_fl = 0;
    p->up_at = sec_now(p);
    if (p->up_rate <= p->up_was) {
        /* the design, on the line it has measured, gives no more */
        supnote(&p->note, SUPR_UP_REFUSED, SUPA_NONE, CEV_RATE_UP, 0);
        longer(p, p->up_cause);
        p->up_from = 0;
        return;
    }
    p->up_fl = SUP92_F_JUDGE;
    p->up_raise_at = sec_now(p);
    /* short of the rate dropped from by a drop's step or more: once more
     * after a longer wait (a renegotiation's design comes out a step either
     * side of the start-up's on the same line), until one is turned down.
     * Short by less, as far as it goes: a renegotiation costs 2 to 5 s of
     * data, which 1333 bit/s more takes minutes to pay back, and over a
     * packet bearer one that meets a jitter spike can stall for longer
     * (bearer A/B, audiocodes) */
    if (p->up_rate + 4000 <= p->up_from) longer(p, p->up_cause);
    else p->up_from = 0;
}
