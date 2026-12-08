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
    {
        /* no call yet: nothing valid */
        v90m_vfc f;
        v90m_t *m0;
        v90m_cfg_default(&c);
        c.modulations |= V90M_MOD_VFC;
        m0 = v90m_create(&c, &err);
        CHECK(m0 != NULL);
        if (m0) {
            CHECK_EQ_I(v90m_get_vfc(m0, &f, sizeof f), (int)sizeof f);
            CHECK_EQ_I(f.valid, 0); CHECK_EQ_I(f.idle_bits, -1); CHECK_EQ_I(f.onset_ms, -1); CHECK_EQ_I(f.c[0], 0);
            v90m_destroy(m0);
        }
    }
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

static void print_bits(uint32_t b) { int i; for (i = 0; i < 25; i++) putchar('0' + (int)((b >> i) & 1u)); }

/* v90m_get_vfc: the caller's frames, ours, as a call log would print them */
static void check_frames(void)
{
    static const int a_of_c[5] = { 0, -1, 3, 4, 6 };
    v90m_vfc f;
    v90m_status st;
    int i;
    CHECK_EQ_I(v90m_get_vfc(an, &f, sizeof f), (int)sizeof f);
    CHECK_EQ_I(f.size, sizeof f);
    printf("  V.FC frames: onset %d ms, idle %d bits, echoed %02X, other %d\n", f.onset_ms, f.idle_bits, (unsigned)f.a_echoed, f.c_other);
    for (i = 0; i < 5; i++) {
        printf("    C%d ", i); print_bits(f.c[i]); printf(" x%d\n", f.c_copies[i]);
        CHECK_EQ_I(f.c[i], cl.c_cf[i]);
        CHECK(f.c_copies[i] >= 3);
        if (a_of_c[i] >= 0) CHECK_EQ_I(f.a[a_of_c[i]], cl.c_cf[i]);
    }
    for (i = 0; i < 7; i++) { printf("    A%d ", i); print_bits(f.a[i]); printf("\n"); }
    CHECK_EQ_I(f.valid, 1);
    CHECK_EQ_I(f.a_echoed, 0x59);
    CHECK_EQ_I(f.c_other, 0);
    CHECK(f.onset_ms > 300 && f.onset_ms < 700);
    CHECK(f.idle_bits >= 0 && f.idle_bits % 2 == 0);
    /* v90m_status.vfc: the same */
    CHECK_EQ_I(v90m_get_status(an, &st, sizeof st), (int)sizeof st);
    CHECK(memcmp(&st.vfc, &f, sizeof f) == 0);
    /* a short size: the prefix; NULLs refused */
    memset(&f, 0xAA, sizeof f);
    CHECK_EQ_I(v90m_get_vfc(an, &f, sizeof f.size + sizeof f.valid), (int)sizeof f);
    CHECK_EQ_I(f.size, sizeof f.size + sizeof f.valid); CHECK_EQ_I(f.valid, 1);
    CHECK_EQ_I(f.c[0], 0xAAAAAAAAu);
    CHECK_EQ_I(v90m_get_vfc(NULL, &f, sizeof f), V90M_EINVAL);
    CHECK_EQ_I(v90m_get_vfc(an, NULL, sizeof f), V90M_EINVAL);
    CHECK_EQ_I(v90m_get_vfc(an, &f, sizeof f.size - 1), V90M_EINVAL);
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
    check_frames();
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
    {
        /* kept after the end */
        v90m_vfc f;
        (void)v90m_get_vfc(an, &f, sizeof f);
        CHECK_EQ_I(f.valid, 1); CHECK_EQ_I(f.a_echoed, 0x59);
    }
    v90m_destroy(an);
    v90m_async_destroy(an_a); v90m_async_destroy(cl_a);
}

int main(void)
{
    test_cfg();
    test_call();
    T_REPORT("test_vfc_api");
}
