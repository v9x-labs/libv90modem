/* The link supervisor's rules for V.34 (0.9.0, #23 stage 3, #26): see
 * sup34.c. Called by the engine (v34dx.c); each decision is a note in
 * v34dx_t.note (supnote.h), the rule and the rung it took. */
#ifndef V90D_MODEM_SUP34_H
#define V90D_MODEM_SUP34_H
#include "v34dx.h"

/* a data-mode symbol's event from the watches (V34UP_*); inrow: the error
 * watch's bad symbols in a row before it */
void sup34_rules(v34dx_t *p, int ev, int32_t inrow);
/* the same, at the cost of a test where nothing is to be judged: no event,
 * no host's slip report waiting, no drop of ours to raise back from */
static inline void sup34_data(v34dx_t *p, int ev, int32_t inrow)
{
    if (ev != V34UP_NONE || (p->up_spare & DX_SLIP_ON) || (p->up_flags & DX_UP_DROPPED)) sup34_rules(p, ev, inrow);
}
/* a renegotiation's MP, our receive ceiling (the end of our TRN) */
void sup34_reneg_limits(v34dx_t *p);
/* the far end's S in data mode */
void sup34_far_reneg(v34dx_t *p);

#endif
