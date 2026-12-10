/* (0.8.12, #88) V.92's answerer when the caller's Ja enables only PCM
 * upstream rates its design cannot carry, through the public API: our
 * answerer against a simulated V.92 caller (sim/v92call) on its default
 * line (sim/v92call's defaults, echo 0.1). Ja pinned to one rate:
 *   - 32000 (bit 6): carried on LC, V.92 data at that rate and no record
 *     (with and without V90M_OPT_V92_UP_LC: a design on LC is the same);
 *   - 44000 and 48000: moduli up to 2 LC reach neither within the power
 *     limit on this line, and with
 *     V90M_OPT_V92_UP_LC they are not tried: either way one decision record,
 *     rule v92_no_rate, action retrain, cause ours (V.92 Table 30: CPd
 *     names an enabled rate or none), and the call goes on as V.90, its
 *     upstream V.34 (bit 70 of INFO1d), data in both directions. (Unreleased)
 *     The record, made in the start-up: its ms the call's time (3 s or more,
 *     before data mode), modulation and conn V.92, tx_bps 0 or the call's
 *     downstream, rx_bps 0, snr the PCM upstream training's (20 to 60 dB),
 *     avg, margin and fit none;
 *   - V90M_OPT_V92_UP_LC passes the configuration's check in .options, and
 *     the rule's name is v92_no_rate.
 * The event only with V90M_OPT_DECISION_EVENTS (on here). Printed per case:
 * the connection, the rates, the records. Linked with the development
 * archive (sim/v92call). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "v90modem.h"
#include "test.h"
#include "v92call.h"

typedef struct {
    v90m_t *m; v90m_async_t *a;
    long ev_dec;
} end_t;
static int end_get(void *u) { return v90m_async_getbit(((end_t *)u)->a); }
static void end_put(void *u, int b) { v90m_async_putbit(((end_t *)u)->a, b); }
static void end_event(void *u, v90m_event ev) { if (ev == V90M_EV_DECISION) ((end_t *)u)->ev_dec++; }

/* one call; rates: the caller's Ja (0: all); opt: our extra options */
static void call(uint32_t rates, uint32_t opt, int want_v92_bps)
{
    static end_t e;
    static v92call_t p;
    v92call_cfg cc;
    v90m_cfg c;
    v90m_state s;
    v90m_decision d;
    uint8_t rx, tx = 0xFF;
    long k, data_at = -1;
    int err, nrec = 0, norate = 0, bad = 0;
    memset(&e, 0, sizeof e);
    e.a = v90m_async_create(&err);
    v90m_cfg_default(&c);
    c.role = V90M_ROLE_ANSWER;
    c.modulations = V90M_MOD_V34 | V90M_MOD_V90 | V90M_MOD_V92;
    c.options = V90M_OPT_DECISION_EVENTS | opt;
    c.getbit = end_get; c.putbit = end_put; c.user = &e; c.on_event = end_event;
    e.m = v90m_create(&c, &err);
    CHECK(e.m != NULL);
    if (!e.m) return;
    memset(&cc, 0, sizeof cc);
    cc.v92 = 1; cc.pcm_up = 1; cc.up_rates = rates;
    cc.echo_gain = 0.1; cc.echo_delay = 21;
    cc.getbit = end_get; cc.putbit = end_put; cc.user = &e;
    v92call_init(&p, &cc);
    for (k = 0; k < 8000L * 40; k++) {
        rx = v92call_tick(&p, tx);
        v90m_process_g711(e.m, &rx, &tx, 1);
        v90m_get_state(e.m, &s);
        if (s.moving && data_at < 0) data_at = k;
        if (data_at >= 0 && k > data_at + 8000L * 3) break;
    }
    printf("  Ja %05x%s: ", (unsigned)rates, opt & V90M_OPT_V92_UP_LC ? ", V90M_OPT_V92_UP_LC" : "");
    v90m_get_state(e.m, &s);
    printf("%s, %d bit/s down, %d up, data at %.2f s\n", v90m_conn_name(s.modulation), s.tx_bps, s.rx_bps, data_at / 8000.0);
    while (v90m_get_decision(e.m, &d, sizeof d) > 0) {
        printf("    record %u: %s, %s (%s)", (unsigned)d.seq, v90m_rule_name(d.rule), v90m_action_name(d.action),
               v90m_cause_name(d.cause));
        nrec++;
        if (d.rule == V90M_RULE_V92_NO_RATE) {
            norate++;
            if (d.action != V90M_ACT_RETRAIN || d.cause != V90M_CAUSE_OURS || d.shadow) bad++;
            /* (Unreleased) made in the start-up: the call's time (before the
             * retrain's data mode, 3 s or more into the call), V.92, the
             * downstream the caller chose if its CPu came (0 before) and no
             * upstream, the training's SNR; the other figures none (data
             * mode's) */
            printf(" at %u ms in %s (%s), %d/%d bit/s, snr %d.%d dB",
                   (unsigned)d.ms, v90m_conn_name(d.modulation), v90m_conn_name(d.conn), d.tx_bps, d.rx_bps,
                   d.snr_db10 / 10, d.snr_db10 % 10);
            if (d.ms < 3000 || d.ms >= (uint32_t)(data_at / 8) || d.modulation != V90M_CONN_V92 || d.conn != V90M_CONN_V92
                || (d.tx_bps != 0 && d.tx_bps != s.tx_bps) || d.rx_bps != 0 || d.snr_db10 < 200 || d.snr_db10 > 600
                || d.avg_db10 != V90M_NA || d.margin_db10 != V90M_NA || d.fit_bps != V90M_NA) bad++;
        }
        printf("\n");
    }
    CHECK(data_at >= 0);
    CHECK_EQ_I(bad, 0);
    CHECK_EQ_I(e.ev_dec, nrec);
    if (want_v92_bps) {
        CHECK_EQ_I(s.modulation, V90M_CONN_V92);
        CHECK_EQ_I(s.rx_bps, want_v92_bps);
        CHECK_EQ_I(norate, 0);
    } else {
        CHECK_EQ_I(s.modulation, V90M_CONN_V90);
        CHECK(s.rx_bps >= 24000 && s.rx_bps <= 33600);
        CHECK_EQ_I(norate, 1);
    }
    v90m_destroy(e.m); v90m_async_destroy(e.a);
}

int main(void)
{
    v90m_cfg c;
    int err;
    v90m_t *m;
    call(1u << 6, 0, 32000);
    call(1u << 6, V90M_OPT_V92_UP_LC, 32000);
    call(1u << 15, 0, 0);
    call(1u << 18, 0, 0);
    call(1u << 15, V90M_OPT_V92_UP_LC, 0);
    /* the option in .options passes the configuration's check */
    v90m_cfg_default(&c);
    c.role = V90M_ROLE_ANSWER; c.modulations = V90M_MOD_V90 | V90M_MOD_V92; c.options = V90M_OPT_V92_UP_LC;
    m = v90m_create(&c, &err);
    CHECK(m != NULL);
    if (m) v90m_destroy(m);
    CHECK(strcmp(v90m_rule_name(V90M_RULE_V92_NO_RATE), "v92_no_rate") == 0);
    T_REPORT("test_v92_norate");
}
