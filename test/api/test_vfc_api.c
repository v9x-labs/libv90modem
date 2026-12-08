/* V.FC through the public API (V90M_MOD_VFC, issue #43, experimental):
 * the numbers and the configuration rules (answering only, not in the
 * defaults), then our answerer against sim/vfccall (a V.FC caller, 4-wire,
 * one sample each way): V90M_CONN_VFC at 14400 both ways, a line of text
 * each way read back whole, the phase names on the way, and the caller's
 * loss (VFCA_ERR_LOST). Linked with the
 * development archive (sim/vfccall). */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include "v90modem.h"
#include "test.h"
#include "../../sim/vfccall.h"

static v90m_t *an; static v90m_async_t *an_a, *cl_a;
static vfccall_t cl;
static int16_t a_rx;
static int connects, gone, mute;
static void on_event(void *u, v90m_event ev) { (void)u; if (ev == V90M_EV_CONNECTED) connects++; if (ev == V90M_EV_ENDED) gone++; }

static void step(void)
{
    int16_t a_tx;
    v90m_process_linear(an, &a_rx, &a_tx, 1);
    a_rx = mute ? 0 : vfccall_tick(&cl, a_tx);
}

static void test_cfg(void)
{
    v90m_cfg c;
    v90m_t *m;
    int err;
    printf("the numbers and the rules\n");
    CHECK_EQ_I(V90M_MOD_VFC, 0x4000);
    CHECK_EQ_I(V90M_CONN_VFC, V90M_CONN_V23 + 1);
    CHECK(strcmp(v90m_conn_name(V90M_CONN_VFC), "V.FC") == 0);
    CHECK(strcmp(v90m_conn_name((v90m_conn)(V90M_CONN_VFC + 1)), "?") == 0);
    /* off by default, either role */
    v90m_cfg_default(&c);
    CHECK(!(c.modulations & V90M_MOD_VFC));
    c.role = V90M_ROLE_ORIGINATE; v90m_cfg_default(&c);
    CHECK(!(c.modulations & V90M_MOD_VFC));
    /* answering: with the defaults, or alone */
    v90m_cfg_default(&c); c.modulations |= V90M_MOD_VFC;
    err = 99; m = v90m_create(&c, &err); CHECK(m != NULL); CHECK_EQ_I(err, V90M_OK);
    c.modulations = V90M_MOD_VFC;
    CHECK_EQ_I(v90m_reset(m, &c), V90M_OK);
    v90m_destroy(m);
    /* calling: not supported */
    v90m_cfg_default(&c); c.role = V90M_ROLE_ORIGINATE; c.modulations |= V90M_MOD_VFC;
    err = 99; m = v90m_create(&c, &err); CHECK(m == NULL); CHECK_EQ_I(err, V90M_ENOTSUP);
    c.modulations = V90M_MOD_VFC;
    err = 99; m = v90m_create(&c, &err); CHECK(m == NULL); CHECK_EQ_I(err, V90M_ENOTSUP);
}

static void test_call(void)
{
    static const char to_an[] = "V.FC, caller to answerer: 0123456789 ABCDEFGHIJKLMNOPQRSTUVWXYZ\r\n";
    static const char to_cl[] = "V.FC, answerer to caller: abcdefghijklmnopqrstuvwxyz 9876543210\r\n";
    v90m_cfg c;
    v90m_state s;
    v90m_diag d;
    char ga[128], gc[128];
    size_t na = 0, nc = 0;
    long k, at = -1;
    int err, saw_tone = 0, saw_train = 0;
    printf("a V.FC caller\n");
    an_a = v90m_async_create(&err); cl_a = v90m_async_create(&err);
    v90m_cfg_default(&c);
    c.modulations |= V90M_MOD_VFC;
    c.getbit = v90m_async_getbit; c.putbit = v90m_async_putbit; c.user = an_a; c.on_event = on_event;
    an = v90m_create(&c, &err);
    CHECK(an != NULL);
    if (!an) return;
    vfccall_init(&cl, v90m_async_getbit, v90m_async_putbit, cl_a);
    for (k = 0; k < 8000L * 20; k++) {
        step();
        v90m_get_state(an, &s);
        v90m_get_diag(an, &d);
        saw_tone |= d.selected == V90M_CONN_VFC && d.phase == V90M_PHASE_TONE;
        saw_train |= d.selected == V90M_CONN_VFC && d.phase == V90M_PHASE_TRAIN;
        if (s.moving && vfccall_data(&cl)) { at = k; break; }
    }
    v90m_get_diag(an, &d);
    printf("  moving at %.2f s: %s, %d / %d bit/s; diag: %s, %s, error %s\n", at / 8000.0, v90m_conn_name(s.modulation),
           (int)s.tx_bps, (int)s.rx_bps, v90m_conn_name(d.selected), v90m_phase_name(d.phase), v90m_err_name(d.error));
    CHECK(at > 0);
    CHECK_EQ_I(s.modulation, V90M_CONN_VFC);
    CHECK_EQ_I(d.selected, V90M_CONN_VFC); CHECK_EQ_I(d.phase, V90M_PHASE_DATA); CHECK_EQ_I(d.error, 0);
    CHECK_EQ_I(s.tx_bps, 14400); CHECK_EQ_I(s.rx_bps, 14400);
    CHECK_EQ_I(saw_tone, 1); CHECK_EQ_I(saw_train, 1);
    CHECK_EQ_I(connects, 1);
    /* a line each way */
    CHECK_EQ_I((int)v90m_async_write(cl_a, (const uint8_t *)to_an, strlen(to_an)), (int)strlen(to_an));
    CHECK_EQ_I((int)v90m_async_write(an_a, (const uint8_t *)to_cl, strlen(to_cl)), (int)strlen(to_cl));
    for (k = 0; k < 8000 && (na < strlen(to_an) || nc < strlen(to_cl)); k++) {
        step();
        na += v90m_async_read(an_a, (uint8_t *)ga + na, sizeof ga - 1 - na);
        nc += v90m_async_read(cl_a, (uint8_t *)gc + nc, sizeof gc - 1 - nc);
    }
    ga[na] = 0; gc[nc] = 0;
    printf("  the answerer read %d octets, the caller %d\n", (int)na, (int)nc);
    CHECK(strcmp(ga, to_an) == 0); CHECK(strcmp(gc, to_cl) == 0);
    /* the caller gone: lost after 1 s, its cause named */
    mute = 1;
    for (k = 0; k < 8000L * 3 && !gone; k++) step();
    v90m_get_diag(an, &d);
    printf("  the caller gone: ended after %.2f s, %s, %s, data reached %d\n", k / 8000.0, v90m_err_name(d.error),
           v90m_conn_name(d.selected), d.data_reached);
    CHECK_EQ_I(gone, 1);
    CHECK(strcmp(v90m_err_name(d.error), "VFCA_ERR_LOST") == 0);
    CHECK_EQ_I(d.selected, V90M_CONN_VFC); CHECK_EQ_I(d.data_reached, 1);
    v90m_destroy(an);
    v90m_async_destroy(an_a); v90m_async_destroy(cl_a);
}

int main(void)
{
    test_cfg();
    test_call();
    T_REPORT("test_vfc_api");
}
