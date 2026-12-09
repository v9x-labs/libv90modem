/* hst-call-replay: the library's caller and its V.42 endpoint, open loop,
 * on the heard side of a recording of our own HST call through the XID
 * (#66): the calling modem as a host runs it (V.22bis and HST offered, the
 * endpoint linked with MNP on, the rates passed at CONNECTED and each
 * RATES, DATA_STOPPED / DATA_MOVING passed on), the endpoint echoing what
 * it reads, up to 600 octets. The recording does not answer what we send,
 * so it shows what our caller would send against the far end's real
 * signal up to the point where the far end would have reacted to us, not
 * a call. test/fixtures/replay-courier-ans.sh runs it.
 *
 *   hst-call-replay FILE
 *
 * FILE: a recording (tools/README.md, tools/rec.h), mu-law. Prints, with
 * the time in ms from the file's first sample:
 *   ms rates tx T rx R      each CONNECTED and RATES
 *   ms rx|tx N ok|bad: ..   each HDLC frame the endpoint took (rx, as the
 *                           modem delivered its bits) or sent (tx, when the
 *                           modem took the closing flag's last bit), its
 *                           length with FCS and its first 12 octets
 *   end E                   the modem's end code at the file's end
 * Exits 0, 2 on a file it cannot read. Host tool, not installed. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "v90modem.h"
#include "rec.h"

static uint8_t file[(8 << 20) + 64];

typedef struct {
    unsigned sr;
    int ones, inframe, nbit, nfr;
    unsigned cur;
    uint8_t fr[600];
    const char *tag;
} hdlc_t;

static long now;                               /* samples processed */
static hdlc_t RX = { .tag = "rx" }, TX = { .tag = "tx" };
static v90m_t *M;

static uint16_t fcs16(const uint8_t *p, int n)
{
    uint16_t f = 0xFFFF;
    int i, k;
    for (i = 0; i < n; i++) {
        f ^= p[i];
        for (k = 0; k < 8; k++) f = (f & 1) ? (f >> 1) ^ 0x8408 : f >> 1;
    }
    return f;
}

/* one bit of an HDLC stream, the first sent first; a frame printed at its
 * closing flag */
static void hdlc_bit(hdlc_t *h, int b)
{
    b &= 1;
    h->sr = (h->sr >> 1) | (unsigned)(b << 7);
    if ((h->sr & 0xFF) == 0x7E) {
        if (h->inframe && h->nfr >= 4) {
            int i;
            printf("%7ld %s %3d %s:", now / 8, h->tag, h->nfr, fcs16(h->fr, h->nfr) == 0xF0B8 ? "ok " : "bad");
            for (i = 0; i < h->nfr - 2 && i < 12; i++) printf(" %02x", h->fr[i]);
            printf("\n");
        }
        h->inframe = 1; h->nfr = 0; h->nbit = 0; h->cur = 0; h->ones = 0;
        return;
    }
    if (!h->inframe) return;
    if (b) {
        if (++h->ones > 6) { h->inframe = 0; return; }        /* an abort or idle ones */
    } else {
        if (h->ones == 5) { h->ones = 0; return; }             /* a stuffed zero */
        h->ones = 0;
    }
    h->cur |= (unsigned)b << h->nbit;
    if (++h->nbit == 8) {
        if (h->nfr < (int)sizeof h->fr) h->fr[h->nfr++] = (uint8_t)h->cur;
        h->nbit = 0; h->cur = 0;
    }
}

static void put(void *u, int b) { v90m_ec_rx_bit((v90m_ec_t *)u, b); hdlc_bit(&RX, b); }
static int get(void *u) { int b = v90m_ec_tx_bit((v90m_ec_t *)u); hdlc_bit(&TX, b); return b; }
static void on_event(void *u, v90m_event e)
{
    v90m_ec_t *ec = u;
    v90m_state st;
    v90m_get_state(M, &st);
    if (e == V90M_EV_CONNECTED) v90m_ec_reset(ec, NULL);
    if (e == V90M_EV_CONNECTED || e == V90M_EV_RATES) {
        v90m_ec_set_rates(ec, st.tx_bps, st.rx_bps);
        printf("%7ld rates tx %d rx %d\n", now / 8, (int)st.tx_bps, (int)st.rx_bps);
    }
    if (e == V90M_EV_DATA_STOPPED) v90m_ec_line_stopped(ec);
    if (e == V90M_EV_DATA_MOVING) v90m_ec_line_restored(ec);
}

int main(int argc, char **argv)
{
    rec_t r;
    long len, i, echoed = 0;
    v90m_cfg mc;
    v90m_ec_cfg ecfg;
    v90m_ec_t *ec;
    v90m_state st;
    int err;
    if (argc != 2) { fprintf(stderr, "usage: hst-call-replay FILE\n"); return 2; }
    len = rec_read("hst-call-replay", argv[1], file, sizeof file);
    if (len < 0) { fprintf(stderr, "hst-call-replay: cannot read %s\n", argv[1]); return 2; }
    rec_open(&r, file, len);
    v90m_ec_cfg_default(&ecfg, 1);
    ecfg.mnp.enable = 1;
    ec = v90m_ec_create(&ecfg, &err);
    if (!ec) { fprintf(stderr, "hst-call-replay: endpoint: error %d\n", err); return 2; }
    v90m_cfg_default(&mc);
    mc.role = V90M_ROLE_ORIGINATE;
    mc.modulations = V90M_MOD_V22 | V90M_MOD_HST;
    mc.getbit = get; mc.putbit = put; mc.on_event = on_event; mc.user = ec;
    M = v90m_create(&mc, &err);
    if (!M) { fprintf(stderr, "hst-call-replay: modem: error %d\n", err); return 2; }
    if (v90m_ec_link_hst(ec, M) != V90M_OK) { fprintf(stderr, "hst-call-replay: link refused\n"); return 2; }
    for (i = 0; i < r.n; i++) {
        uint8_t in = r.lin ? v90m_g711_encode(0, rec_heard_lin(&r, i)) : rec_heard_octet(&r, i), out;
        (void)v90m_process_g711(M, &in, &out, 1);
        now++;
        if (now % 80 == 0) {
            uint8_t o[256];
            size_t n;
            v90m_ec_tick(ec, 10);
            while ((n = v90m_ec_read(ec, o, sizeof o)) > 0)
                if (echoed < 600) { (void)v90m_ec_write(ec, o, n); echoed += (long)n; }
        }
    }
    v90m_get_state(M, &st);
    printf("end %d\n", (int)st.end);
    v90m_destroy(M);
    v90m_ec_destroy(ec);
    return 0;
}
