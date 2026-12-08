/* v90d/vfc: the answerer (vfc_ans) in a whole call over sim/v32line, both
 * directions to data mode, against sim/vfccall (the test caller: its 800 Hz
 * under our answer tone, a 1425 Hz tone in place of its 800-baud start-up,
 * then its training 1, sequence 2 and data). Data both ways is checked bit
 * for bit. */
#include "test.h"
#include "vfc_ans.h"
#include "v32line.h"
#include "vfccall.h"

#define FS 8000
#define NBITS 60000

/* the data both ways: an LCG's bits, and a sink */
typedef struct { uint32_t s; uint32_t n; } src_t;
static int src_bit(void *u) { src_t *g = u; g->s = g->s * 1103515245u + 12345u; g->n++; return (int)(g->s >> 30 & 1u); }
typedef struct { uint8_t *b; uint32_t n, max; } sink_t;
static void sink_bit(void *u, int bit) { sink_t *s = u; if (s->n < s->max) s->b[s->n] = (uint8_t)bit; s->n++; }
/* each end's: one user pointer for both */
typedef struct { src_t g; sink_t s; } io_t;
static int io_get(void *u) { return src_bit(&((io_t *)u)->g); }
static void io_put(void *u, int bit) { sink_bit(&((io_t *)u)->s, bit); }

static double caller_tick(void *u, double rxd)
{
    long q = lrint(rxd);
    return vfccall_tick(u, (int16_t)(q > 32767 ? 32767 : q < -32768 ? -32768 : q));
}

static int compare(const uint8_t *got, uint32_t n_got, uint32_t seed, uint32_t n, int *checked)
{
    src_t g = { seed, 0 };
    uint32_t i;
    int bad = 0;
    *checked = 0;
    for (i = 0; i < n && i < n_got; i++) {
        int b = src_bit(&g);
        if (i >= 25) { bad += got[i] != b; (*checked)++; }
    }
    return bad;
}

/* echo_db: our hybrid's echo; c_echo_db the caller's (sim/vfccall has no canceller) */
typedef struct { const char *name; double echo_db, c_echo_db, noise, foff, ppm; int mulaw, delay; } call_case;

static void test_call(const call_case *cc)
{
    static vfccall_t c;
    static vfc_ans_t v;
    static v32line_t line;
    static uint8_t got_a[NBITS + 100], got_c[NBITS + 100];
    static io_t io, cio;
    v32line_cfg cfg;
    ansam_t ans;
    int16_t a_tx = 0;
    int32_t n, data_n = -1, end = 40 * FS;
    int started = 0, bad_a, bad_c, chk_a, chk_c;
    printf("call %s: echo %.0f / %.0f dB, noise %.0f dBm0, %.1f Hz, %.0f ppm, %s, delay %d\n",
           cc->name, cc->echo_db, cc->c_echo_db, cc->noise, cc->foff, cc->ppm, cc->mulaw ? "mu-law" : "linear", cc->delay);
    cio.g.s = 0xCA11u; cio.g.n = 0; cio.s.b = got_c; cio.s.n = 0; cio.s.max = NBITS;
    vfccall_init(&c, io_get, io_put, &cio);
    io.g.s = 0x5EED1u; io.g.n = 0; io.s.b = got_a; io.s.n = 0; io.s.max = NBITS;
    vfc_ans_init(&v, 4096, io_get, io_put, &io);
    memset(&cfg, 0, sizeof cfg);
    cfg.loss_db = 6; cfg.delay = cc->delay; cfg.mulaw = cc->mulaw;
    cfg.near_db = cc->echo_db; cfg.c_near_db = cc->c_echo_db; cfg.far_db = cfg.c_far_db = 300;
    cfg.noise_a_dbm0 = cfg.noise_c_dbm0 = cc->noise;
    cfg.freq_offset = cc->foff; cfg.ppm = cc->ppm; cfg.seed = 3;
    v32line_init(&line, &cfg);
    ansam_init(&ans, FS, 4000, 1);
    ansam_plain(&ans);
    for (n = 0; n < end; n++) {
        int16_t a_rx = v32line_tick(&line, a_tx, caller_tick, &c);
        if (!started) {
            ansam_run(&ans, &a_tx, 1);
            if (vfc_ans_watch(&v, a_rx)) { vfc_ans_start(&v, &ans); started = 1; }
            continue;
        }
        a_tx = vfc_ans_tick(&v, a_rx);
        if (data_n < 0 && vfc_ans_data(&v)) { data_n = n; end = n + 6 * FS; }
        if (v.state == VFCA_FAILED) break;
    }
    printf("  answerer: state %d err %d, caller's R %04X E %04X, data at %.2f s, %.1f dB; %u shell errors, %u trellis violations\n",
           v.state, v.err, (unsigned)v.r_far, (unsigned)v.e_far, data_n / (double)FS, vfc_ans_snr_db10(&v) / 10.0,
           (unsigned)v.rx.shell_bad, (unsigned)v.rx.viol);
    CHECK_EQ_I(v.state, VFCA_DATA);
    CHECK(data_n > 0);
    bad_a = compare(got_a, io.s.n, 0xCA11u, NBITS, &chk_a);
    /* our data: the source the answerer read, seeded 0x5EED1 */
    bad_c = compare(got_c, cio.s.n, 0x5EED1u, NBITS, &chk_c);
    printf("  caller -> answerer: %d of %d bits wrong; answerer -> caller: %d of %d bits wrong\n", bad_a, chk_a, bad_c, chk_c);
    CHECK(chk_a > 40000); CHECK(chk_c > 40000);
    CHECK_EQ_I(bad_a, 0); CHECK_EQ_I(bad_c, 0);
    CHECK_EQ_I(v.rx.shell_bad, 0);
}

int main(void)
{
    static const call_case calls[] = {
        { "clean",   300, 300, -70, 0.0,   0, 0,  40 },
        { "a line",   25,  25, -50, 2.0, -20, 1, 120 },
        /* an echo only 12 dB down: our canceller (vfc_ans_t.ec) */
        { "echo",     12,  25, -50, 0.0,   0, 1, 120 },
    };
    unsigned i;
    for (i = 0; i < sizeof calls / sizeof calls[0]; i++) test_call(&calls[i]);
    T_REPORT("vfc test_ans");
}
