/* The link supervisor's rules for V.34 (0.9.0, #23 stage 3, #26): what the
 * engine (v34dx.c) does when its watches raise an alarm, when the far end
 * renegotiates, and when the line is good again for more. Until 0.8.0 they
 * were the engine's own (line E); they are the supervisor's now, unchanged,
 * each decision a note (supnote.h) that the API records as the supervisor's
 * (shadow 0). The engine carries them out (v34dxi.h): a renegotiation at the
 * same ceilings or lower or higher ones, a retrain, the end of the call.
 * See sup34.h. */
#include "sup34.h"
#include "v34dxi.h"

static void retrain(v34dx_t *p, int ours) { v34dx__retrain(p, ours); }
static void fail(v34dx_t *p, int err) { v34dx__fail(p, err); }
static void set_mp_limits(v34dx_t *p, int measure) { v34dx__set_mp_limits(p, measure); }
static void start_reneg_tx(v34dx_t *p) { v34dx__start_reneg_tx(p); }

/* our receive ceiling moved by our own hand (a drop, an up-step, a
 * restore): the grace runs from now (t_rate, units of 8192 samples) */
static void rate_moved(v34dx_t *p) { p->t_rate = (uint16_t)(p->now >> 13); }
/* units of 1.024 s since t_rate (16 bits: wraps after 18.6 h, when an
 * old move reads young once: one raise waits a grace more) */
static uint32_t rate_age(v34dx_t const *p) { return (uint16_t)((uint16_t)(p->now >> 13) - p->t_rate); }

/* may our ceiling go up again: an up-step or restore since our last drop
 * (the next one needs no grace), or the grace run since our ceiling last
 * moved (grace_run). A renegotiation for the frames does not restart it: slips some
 * seconds apart would hold the rate down for the rest of the call (0.8.0
 * review C1) */
static int grace_run(const v34dx_t *p)
{
    uint32_t units = rate_age(p);
    return units * 1024u >= 1000u * p->up_grace;
}
static int may_raise(const v34dx_t *p) { return (p->up_flags & DX_UP_LAST) || grace_run(p); }

/* A rate renegotiation's MP: our receive ceiling no higher than what our
 * receiver makes of the far end's own TRN and MP there (4-point, as Phase
 * 4's measure), when our receiver is on them by the end of our TRN (always
 * when the far end began it, as we answer its S-bar; when we did, on a short
 * round trip only). Only ever lowered here. A far end may renegotiate because its
 * receiver had trouble, and ours with it: a caller asked us down to 26400
 * while our receiver was at 28 dB, and sent B1 at the 28800 our MP still
 * offered from Phase 4, which nothing could decode (2026-11-28). */
void sup34_reneg_limits(v34dx_t *p)
{
    /* not in our renegotiation at the same ceilings (for the frames, or the
     * error watch's first answer): the receiver's smoothed error still holds
     * the slipped decoder's, and would lower the rate the slip never
     * touched; a line really worse shows as its B1 undecodable or the error
     * watch again, the drop (review: C1 / I2) */
    if (p->rxmode == RX_SEQ && !(p->up_flags & DX_RN_FRAMES) && !(p->up_flags2 & DX_RESYNC)) {
        int n = v34up_rate_n(v34up_snr_db10(p->up.rx.mse), p->cfg.sym_rate);
        if (n < p->line_n) {
            /* an up-step of ours that our own measure turns down: the line
             * was not as good as data mode said. A flap, as an up-step a drop
             * follows, when it gains nothing (a partial one is progress): the
             * grace doubles (to 60 s) and the next up-step waits
             * it out (line E review I2: it was asked again every few seconds) */
            if ((p->up_flags & DX_UP_LAST) && n <= p->rx_rate / 2400) {
                p->up_grace = (uint8_t)(p->up_grace >= 30 ? 60 : 2 * p->up_grace);
                p->up_flags = (uint8_t)(p->up_flags & ~DX_UP_LAST);
                supnote(&p->note, SUPR_UP_REFUSED, SUPA_NONE, CEV_RATE_UP, 0);
            }
            p->line_n = n;
        }
    }
    set_mp_limits(p, 0);
}

/* the receiver's error has been above what the rate needs for a second */
/* one_step: when the measure leaves nothing, a step down, not a retrain (the B1 of a renegotiation
 * undecodable: the receiver's error may be a slip's, not the line's) */
static void rate_down(v34dx_t *p, int one_step, int rule)
{
    int cause = rule == SUPR_DROP ? CEV_OF(WHY_RX_ERRORS) : CEV_B1;
    /* (the error's mean, v34up_mse_mean: 0.8.0 F20) */
    int n = v34up_rate_n(v34up_snr_db10(v34up_mse_mean(&p->up)) - Q_MARGIN_DB10, p->cfg.sym_rate), cur = p->rx_rate / 2400;
    if (n >= cur) n = cur - 1;
    /* (one_step: the measure says nothing is left, the error a slip's, it
     * may be: a step under the B1 that failed, not a retrain) */
    if (one_step && n < (p->cfg.sym_rate == 2400 ? 1 : 2)) n = (cur < p->line_n ? cur : p->line_n) - 1;
    if (n < (p->cfg.sym_rate == 2400 ? 1 : 2)) { supnote(&p->note, rule, SUPA_RETRAIN, cause, 0); retrain(p, WHY_RX_ERRORS); return; }
    supnote(&p->note, rule, SUPA_RATE_DOWN, cause, n * 2400);
    /* an up-step of ours that a drop followed within the grace: the line
     * sits on the edge; wait twice as long before the next one (60 s at
     * most). t_rate is the up-step's or restore's */
    if ((p->up_flags & DX_UP_LAST) && !grace_run(p))
        p->up_grace = (uint8_t)(p->up_grace >= 30 ? 60 : 2 * p->up_grace);
    /* the rate this drop came from: up-steps go no higher (bits 4:7) */
    if (!(p->up_flags & DX_UP_DROPPED) || cur > (p->up_flags >> 4)) p->up_flags = (uint8_t)((cur > 15 ? 15 : cur) << 4);
    p->up_flags = (uint8_t)((p->up_flags & 0xF0u) | DX_UP_DROPPED);
    p->up_good = 0;
    p->line_n = n;
    set_mp_limits(p, 0);
    p->rate_drops++;
    rate_moved(p);
    start_reneg_tx(p);
}

/* In data mode, a symbol with no event: is the line good again for a
 * higher receive rate than a drop of ours left (v34dx.h, V34DX_UP_SYMS)? */
static void up_watch(v34dx_t *p)
{
    int cur = p->rx_rate / 2400, from = p->up_flags >> 4, n;
    int top = p->cfg.peer_1664 ? 14 : 12;
    if (!(p->up_flags & DX_UP_DROPPED) || p->clearing || p->far_clear) return;
    /* an up-step the far end did not take (its MP, or the renegotiation's
     * own measure): nothing more to ask for */
    if ((p->up_flags & DX_UP_LAST) && cur < p->line_n) {
        from = cur; p->up_flags = (uint8_t)((from << 4) | DX_UP_DROPPED);
    }
    if (p->cfg.max_rx_rate && from > p->cfg.max_rx_rate / 2400) from = p->cfg.max_rx_rate / 2400;
    if (from > top) from = top;
    /* the grace runs from our last drop (t_rate); an up-step since leaves the next to
     * the 5 s of good error alone */
    if (cur >= from || !may_raise(p)) {
        p->up_good = 0; return;
    }
    n = v34up_rate_n(v34up_snr_db10(p->up.rx.mse), p->cfg.sym_rate);   /* Phase 4's own rule */
    if (n <= cur) { p->up_good = 0; return; }
    if (++p->up_good < V34DX_UP_SYMS(p->cfg.sym_rate)) return;
    p->up_good = 0;
    p->line_n = n > from ? from : n;
    p->up_flags = (uint8_t)((from << 4) | DX_UP_DROPPED | DX_UP_LAST);
    supnote(&p->note, SUPR_UP_STEP, SUPA_RATE_UP, CEV_RATE_UP, p->line_n * 2400);
    rate_moved(p);
    set_mp_limits(p, 0);
    start_reneg_tx(p);
}

/* The far end's S in data mode (s_heard): the far end renegotiating after
 * a drop of ours: often the same
 * event, a bearer's shift its frame watch caught some seconds after
 * our error watch dropped (0.7.7 retrained there, back to Phase 4's
 * rate): the ceiling the drop came from, which reneg_limits caps by
 * what our receiver makes of the far end's TRN (always measured when
 * the far end began it). As an up-step: one our measure turns down, or
 * a drop soon after, doubles the grace (as 0.7.8; the controller's
 * ruling, line E: 0.8.0 not worse than 0.7.8) */
void sup34_far_reneg(v34dx_t *p)
{
    if (p->state == DX_DATA && (p->up_flags & DX_UP_DROPPED) && (p->up_flags >> 4) > p->line_n) {
        p->line_n = p->up_flags >> 4; set_mp_limits(p, 0);
        p->up_flags |= DX_UP_LAST; rate_moved(p);
        supnote(&p->note, SUPR_FAR_RESTORE, SUPA_RATE_UP, CEV_FAR, p->line_n * 2400);
    }
}

/* Out of step with the far end's frames (0.7.7's watch, V34UP_FRAMES), or
 * an error a slip brought (V34UP_SLOW with v34_rx_frames_suspect): a
 * renegotiation of ours at the same ceilings (11.6), whose B1 starts the
 * decoder in step again (0.7.7 retrained, 11.5: several seconds without
 * data where this costs about half of one). Nothing the decoder makes
 * until that B1 is delivered (DX_HOLD). And, as a retrain's Phase 4 would,
 * our ceiling back towards the rate a drop of ours came from: one step
 * (0.8.0 review I2: nothing measures it here unless the round trip is
 * short; the far end's renegotiation, which is measured, may restore it
 * whole, s_heard), and as an up-step would, only once the grace since our
 * ceiling last moved has run, or after an up-step or restore since the
 * drop (may_raise; review C1: the grace from t_rate, not from the last
 * renegotiation, which every slip would restart). A restore counts as an
 * up-step: a drop within the grace after it doubles the grace. */
static void frames_reneg(v34dx_t *p, int resync)
{
    if ((p->up_flags & DX_UP_DROPPED) && (p->up_flags >> 4) > p->line_n && may_raise(p)) {
        p->line_n++; set_mp_limits(p, 0);
        p->up_flags |= DX_UP_LAST; rate_moved(p);
    }
    if (resync) p->up_flags2 = (uint8_t)((p->up_flags2 & 0x3Cu) | DX_RESYNC);
    else { p->up_flags |= DX_RN_FRAMES; p->up_flags2 = 0; }
    p->up_flags |= DX_HOLD; v34up_hold(&p->up);
    start_reneg_tx(p);
}

/* The error watch's rules for a resync of ours, as they stand: after data
 * mode came back from a resync of ours, an alarm within DX_RESYNC_MS says
 * it did not help (a relapse); within DX_RS_GAP_MS, DX_RS_RUN times
 * running, alarms that keep coming back. Either is a worse line: 1, the
 * drop. Otherwise (after a start-up, a retrain, a renegotiation for the
 * frames or a far one, or long after a resync) 0: the resync first, what a
 * slip needs (the drop would be read off a slipped decoder). run and byp:
 * up_flags2's bits for the resync if one begins (byp: the slips' bypasses
 * in a row, below; a resync left quiet for DX_RESYNC_MS starts it afresh;
 * bypl: the same bits as F19 counts them for runs of no slip's, afresh only
 * when the streak of alarms ends) */
static int rs_worse(const v34dx_t *p, unsigned *run, unsigned *byp, unsigned *bypl, int *relapse)
{
    int entry = (p->up_flags2 & DX_RS_ENTRY) != 0;
    int near = entry && (int64_t)p->t < MS(DX_RS_GAP_MS);
    *relapse = entry && (int64_t)p->t < MS(DX_RESYNC_MS);
    *run = near ? ((p->up_flags2 >> 2) & 3u) + 1u : 0u;
    if (*run > 3u) *run = 3u;               /* (two bits) */
    *byp = *relapse ? (p->up_flags2 >> 4) & 3u : 0u;
    *bypl = near ? (p->up_flags2 >> 4) & 3u : 0u;
    return *relapse || *run >= DX_RS_RUN;
}

static void rs_go(v34dx_t *p, unsigned run, unsigned byp)
{
    p->up_spare = 0;
    p->up_flags2 = (uint8_t)((run << 2) | (byp << 4));
    frames_reneg(p, 1);
}

/* symbols of ms at our receive symbol rate */
static int32_t rs_syms(const v34dx_t *p, int32_t ms) { return (int32_t)((int64_t)ms * p->cfg.sym_rate / 1000); }

/* Where the rules drop, a slip's run gets the resync instead (a bypass):
 * DX_RS_RUN in a row at most (each after a resync that relapsed), and
 * DX_BYP_BURST, one more back every DX_BYP_EVERY_MS (a backstop) */
static int rs_bypass(v34dx_t *p, unsigned byp)
{
    return byp < DX_RS_RUN && v34up_budget(p->now, &p->byp_at, &p->byp_used, (uint32_t)MS(DX_BYP_EVERY_MS), DX_BYP_BURST);
}

/* Is the error watch's run (v34up_t.run, its bad symbols) a slip's? A
 * receiver the bearer slipped (160 samples are 68 4/7 symbols at 3429: out
 * of lock, unseen by the frame watch; 0.8.0 F19 review) and one a burst of
 * noise threw off look alike: the same unbroken run, an error 2 to 3 times
 * the limit that stays until a resync (measured: 1 s bursts 15 dB down and
 * 20 ms late packets, both at 31200), so neither the run's length nor its
 * level tells them apart. What does: a late or lost packet is played as
 * fill, so a slip's run begins at a hole in the signal (v34up_t.since_hole,
 * hole_len: the hole's start within DX_HOLE_SLACK after, DX_HOLE_LEAD
 * before, the run's first bad symbol), and a burst's does not, nor one
 * with a hole somewhere inside it (0.8.0 follow-up review: taken for slips
 * on length alone, 1 s bursts every 3 to 5 s were resynced for ever at a
 * rate they garble). Or the host reported a slip that this run followed
 * (DX_SLIP_ON) and it has lasted DX_SLIP_HOST_MS from it. The limit, by
 * design (an owner's decision, 0.8.0 follow-up's default ruling): a burst
 * that a hole of fill happens to open, every 4 to 5 s, is a slip every 4
 * to 5 s as far as anything here can tell, and is resynced at its rate as
 * a slip is, up to the budget (DX_BYP_*: 15 a minute); past the budget,
 * or closer together, it drops */
static int rs_slip(const v34dx_t *p)
{
    int32_t run = p->up.run;
    int32_t lead = run - p->up.since_hole - p->up.hole_len;   /* (its first bad symbol to the hole's start) */
    if (run >= V34UP_BAD_SYMS / 2 && p->up.since_hole < V34UP_NO_HOLE && lead >= -DX_HOLE_SLACK && lead <= DX_HOLE_LEAD) return 1;
    return (p->up_spare & DX_SLIP_ON) && (int32_t)(p->now - p->slip_at) >= 0
        && run >= rs_syms(p, DX_SLIP_HOST_MS)
        && run <= (int32_t)((int64_t)(int32_t)(p->now - p->slip_at) * p->cfg.sym_rate / 8000) + DX_HOLE_SLACK;
}

/* The error watch's alarm (V34UP_SLOW, the frames not suspect; inrow: its
 * bad symbols in a row). The resync; where the rules drop, the resync all
 * the same for a slip's run (rs_slip, rs_bypass: the count starts afresh
 * after a resync that held, under a budget in time). A run of no slip's
 * but one unbroken (inrow half the watch's count or more) keeps F19's
 * rule: DX_RS_RUN such resyncs in a streak of alarms, never started afresh
 * within it, then the drop; a line that keeps making long bad runs steps
 * down, and retrains below the lowest rate */
static void resync_rule(v34dx_t *p, int32_t inrow)
{
    unsigned run, byp, bypl; int relapse;
    int rx = CEV_OF(WHY_RX_ERRORS);
    if (!rs_worse(p, &run, &byp, &bypl, &relapse)) { supnote(&p->note, SUPR_RESYNC, SUPA_RENEG_SAME, rx, 0); rs_go(p, run, bypl); }
    else if (rs_slip(p) && rs_bypass(p, byp)) { supnote(&p->note, SUPR_RESYNC_BYPASS, SUPA_RENEG_SAME, rx, 0); rs_go(p, run, byp + 1); }
    else if (!rs_slip(p) && inrow >= V34UP_BAD_SYMS / 2 && bypl < DX_RS_RUN) {
        supnote(&p->note, SUPR_RESYNC_F19, SUPA_RENEG_SAME, rx, 0); rs_go(p, run, bypl + 1);    /* (F19's rule) */
    }
    else { p->up_spare = 0; rate_down(p, 0, SUPR_DROP); }
}

/* On each data symbol with nothing from the watches: the host's slip
 * report (DX_SLIP_ON, v34dx_slip). A run that follows it and lasts
 * DX_SLIP_HOST_MS unbroken (rs_slip) brings, sooner, the resync the
 * alarm would: never after a relapse (the watch's own verdict is due),
 * never a bypass the rules would not give a slip, and DX_HOST_BURST at
 * most, one more back every DX_HOST_EVERY_MS. A report whose run does not
 * come within DX_SLIP_WAIT_MS lapses: a false one costs nothing */
static void rs_tick(v34dx_t *p)
{
    int32_t d;
    if (!(p->up_spare & DX_SLIP_ON)) return;
    if (p->state != DX_DATA || p->in_reneg || p->clearing || p->far_clear) { p->up_spare = 0; return; }
    d = (int32_t)(p->now - p->slip_at);
    if (d < 0) return;
    if (rs_slip(p)) {
        unsigned run, byp, bypl; int relapse, worse = rs_worse(p, &run, &byp, &bypl, &relapse);
        p->up_spare = 0;
        if (relapse || !v34up_budget(p->now, &p->host_at, &p->host_used, (uint32_t)MS(DX_HOST_EVERY_MS), DX_HOST_BURST)) {
            supnote(&p->note, SUPR_HOST_SLIP_REFUSED, SUPA_NONE, CEV_FRAMES, 0);
            return;
        }
        if (!worse) { supnote(&p->note, SUPR_HOST_SLIP, SUPA_RENEG_SAME, CEV_FRAMES, 0); rs_go(p, run, bypl); }
        else if (rs_bypass(p, byp)) { supnote(&p->note, SUPR_HOST_SLIP_BYPASS, SUPA_RENEG_SAME, CEV_FRAMES, 0); rs_go(p, run, byp + 1); }
        else supnote(&p->note, SUPR_HOST_SLIP_REFUSED, SUPA_NONE, CEV_FRAMES, 0);
    } else if (d > MS(DX_SLIP_WAIT_MS + DX_SLIP_HOST_MS)) p->up_spare = 0;
}

int v34dx_slip(v34dx_t *p, int32_t rel)
{
    if (p->state != DX_DATA || p->in_reneg || p->clearing || p->far_clear || !p->up.rx_ready) return -1;
    /* (reported after it: at_sample in the past, rs_slip's run measured from it) */
    p->slip_at = p->now + (uint32_t)rel;
    p->up_spare = DX_SLIP_ON;
    return 0;
}


/* A data-mode symbol's event from the watches (v34up_data: V34UP_*),
 * inrow the error watch's bad symbols in a row before it. sup34_data
 * (sup34.h) calls this for every event but V34UP_NONE with nothing
 * waiting */
void sup34_rules(v34dx_t *p, int ev, int32_t inrow)
{
    switch (ev) {
    /* B1 that cannot be decoded: in a renegotiation the call was up (the
     * far end goes on in data mode, and hung up only once our carrier
     * stopped) */
    case V34UP_B1_BAD:
        /* the B1 of a renegotiation undecodable: a worse line, or a slip
         * in it. Our own renegotiation (not an up-step's, nor the far
         * end's: a retrain, as before): the drop now, a step under the
         * B1 that failed, which renegotiates again; the B1 it brings
         * awaited (DX_HOLD, v34up_hold: the old B1 is not read again). A
         * retrain, as before, was the far more fragile answer on a
         * slipping bearer (0.8.0 line E with PR #22); rate_down retrains
         * when there is no lower rate */
        if (p->in_reneg && !(p->stop_note & DX_NOTE_FAR) && (!(p->up_flags & DX_UP_LAST) || (p->up_flags & DX_RN_FRAMES) || (p->up_flags2 & DX_RESYNC))) {
            /* (in_reneg 0 first: the drop is a renegotiation of its own,
             * begun afresh, neg_reset) */
            p->in_reneg = 0; p->up_flags2 = 0; rate_down(p, 1, SUPR_B1_OURS_STEP); p->up_flags |= DX_HOLD; v34up_hold(&p->up);
        }
        else if (p->in_reneg) {     /* (the far end's, or our up-step's) */
            supnote(&p->note, SUPR_B1_FAR_RETRAIN, SUPA_RETRAIN, CEV_B1, 0); retrain(p, WHY_RX_ERRORS);
        }
        else { supnote(&p->note, SUPR_B1_FAIL, SUPA_GIVE_UP, CEV_B1, 0); fail(p, DX_ERR_B1); }
        break;
    case V34UP_DEAD:   supnote(&p->note, SUPR_DEAD, SUPA_RETRAIN, CEV_OF(WHY_RX_LOST), 0); retrain(p, WHY_RX_LOST); break;
    /* the error watch: the error above what the rate needs for a
     * second. A slip of the bearer does that too: the decoder out of
     * step with the far encoder's frames makes wrong decisions about a
     * second before the frame watch can tell (it needs two windows,
     * some 2.6 s), and a drop read off it, slips some seconds apart,
     * held the rate down for good (0.8.0 review C1; a whole-frame slip
     * may not show in the frame watch at all). So the alarm is answered
     * first by a renegotiation at the same ceilings, as for the frames
     * (its B1 puts a slipped decoder back in step), and the drop comes
     * when that did not help (below). A frame watch that already
     * counted a window out of step says slip whenever. Cost on a line
     * that got worse: one renegotiation, the drop some 2 s later */
    case V34UP_SLOW:
        if (v34_rx_frames_suspect(&p->up.vrx)) { supnote(&p->note, SUPR_SLOW_FRAMES, SUPA_RENEG_SAME, CEV_FRAMES, 0); frames_reneg(p, 0); }
        else resync_rule(p, inrow);
        break;
    case V34UP_LOST:   supnote(&p->note, SUPR_LOST, SUPA_GIVE_UP, CEV_OF(WHY_RX_LOST), 0); fail(p, DX_ERR_CARRIER); break;
    /* out of step with the far end's frames (0.7.7's watch) */
    case V34UP_FRAMES: supnote(&p->note, SUPR_FRAMES, SUPA_RENEG_SAME, CEV_FRAMES, 0); frames_reneg(p, 0); break;
    /* nothing wrong: is the line good again for more? (0.8.0) */
    case V34UP_NONE:
        rs_tick(p);
        if (p->state == DX_DATA && !p->in_reneg) up_watch(p);
        break;
    default: break;
    }
}
