/* v90d/vfc: the answerer's receiver on recorded calls (V90DLIN1: an 8-byte
 * header, then blocks of 80 heard int16 LE samples and 80 sent mu-law
 * octets): a USR Courier calling, answered by the bench (spec 11). The
 * heard side runs through vfc_ans from the caller's 800 Hz on, the
 * recording's own answerer having sent what the caller replied to; our
 * transmit side runs too, but nothing hears it. The receiver must find the
 * caller's data: V.42's ODP (DC1 with even parity, DC1 with odd parity) as
 * 8N1 after its E (spec 7.7). Our start-up's receive side runs on it too:
 * the caller's 1025 Hz onset and its frames C0-C4, printed (the call log's
 * lines). The recordings are kept out of the tree: VFC_CAPS names their
 * directory; a missing one is skipped.
 *
 * Also our 800-baud synthesis (vfc_s800.h) against the spec's reference
 * waveforms (spec 11: vfc_ref_id.raw, the answer tone with the ID from its
 * onset; vfc_ref_ans800.raw, the start-up with n_idle 264), from VFC_REF's
 * directory; missing ones are skipped. */
#include "test.h"
#include "vfc_ans.h"

typedef struct { uint8_t *b; uint32_t n, max; } sink_t;
static void put_bit(void *u, int bit) { sink_t *s = u; if (s->n < s->max) s->b[s->n] = (uint8_t)bit; s->n++; }
static int get_one(void *u) { (void)u; return 1; }

static int16_t *load(const char *dir, const char *name, int *n)
{
    char path[1024];
    FILE *f;
    long len;
    uint8_t *raw;
    int16_t *x;
    int i, nb;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "rb"))) return NULL;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    raw = malloc((size_t)len);
    if (!raw || fread(raw, 1, (size_t)len, f) != (size_t)len || len < 8 || memcmp(raw, "V90DLIN1", 8)) { fclose(f); free(raw); return NULL; }
    fclose(f);
    nb = (int)((len - 8) / 240);
    x = malloc((size_t)nb * 80 * sizeof *x);
    for (i = 0; i < nb * 80; i++) {
        const uint8_t *p = raw + 8 + 240 * (i / 80) + 2 * (i % 80);
        x[i] = (int16_t)(p[0] | p[1] << 8);
    }
    free(raw);
    *n = nb * 80;
    return x;
}

static void print_bits(uint32_t b) { int i; for (i = 0; i < 25; i++) putchar('0' + (int)((b >> i) & 1u)); }

/* the caller's frames as decoded, and what became of them */
static void print_frames(const vfc_ans_t *v)
{
    static const int a_of_c[5] = { 0, -1, 3, 4, 6 };
    int i;
    printf("  1025 Hz onset at start-up sample %d, A0 at %d (n_idle %d), training 1 at %d; frames with another step %d\n",
           (int)v->onset_at, (int)vfc_a8_a0(&v->a8), (int)v->a8.n_idle, (int)v->t1_at, v->cf_other);
    for (i = 0; i < 5; i++) {
        printf("  C%d ", i); print_bits(v->cf[i]); printf(" x%d", v->cf_n[i]);
        if (a_of_c[i] >= 0) printf(" -> A%d %s", a_of_c[i], (v->a_echo >> a_of_c[i]) & 1u ? "echoed" : "fixed");
        printf("\n");
    }
}

static int16_t *load_raw(const char *dir, const char *name, int *n)
{
    char path[1024];
    FILE *f;
    long len;
    uint8_t *raw;
    int16_t *x;
    int i;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!(f = fopen(path, "rb"))) return NULL;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    raw = malloc((size_t)len);
    if (!raw || fread(raw, 1, (size_t)len, f) != (size_t)len) { fclose(f); free(raw); return NULL; }
    fclose(f);
    x = malloc((size_t)(len / 2) * sizeof *x);
    for (i = 0; i < len / 2; i++) x[i] = (int16_t)(raw[2 * i] | raw[2 * i + 1] << 8);
    free(raw);
    *n = (int)(len / 2);
    return x;
}

/* signal to error, dB, of ours against the reference */
static double snr_db(const double *ours, const int16_t *ref, int n)
{
    double e = 0, p = 0;
    int i;
    for (i = 0; i < n; i++) { e += (ours[i] - ref[i]) * (ours[i] - ref[i]); p += (double)ref[i] * ref[i]; }
    return 10 * log10(p / (e > 0 ? e : 1e-9));
}

static void references(const char *dir)
{
    static double ours[40000];
    static vfc_id_t id;
    static vfc_a8_t a8;
    int n, i;
    int16_t *r;
    printf("the reference waveforms in %s\n", dir);
    if ((r = load_raw(dir, "vfc_ref_id.raw", &n)) && n <= 40000) {
        /* the answer tone in it: 2100 Hz, amplitude 6891.75, cosine phase 0
         * at the onset, reversed every 450 ms (fitted, our own model) */
        vfc_id_init(&id);
        for (i = 0; i < n; i++) {
            double ans = 6891.75 * cos(6.283185307179586 * 2100 * i / 8000.0) * ((i / 3600) & 1 ? -1 : 1);
            ours[i] = vfc_id_tx(&id) / 2.0 + ans;
        }
        printf("  vfc_ref_id.raw: %d samples, ours with the tone %.1f dB under it\n", n, snr_db(ours, r, n));
        CHECK(snr_db(ours, r, n) > 55);
        free(r);
    } else printf("  vfc_ref_id.raw: not found, skipped\n");
    if ((r = load_raw(dir, "vfc_ref_ans800.raw", &n)) && n <= 40000) {
        vfc_a8_init(&a8);
        for (i = 0; i < n; i++) ours[i] = vfc_a8_tx(&a8) / 2.0;
        printf("  vfc_ref_ans800.raw: %d samples, ours %.1f dB under it; A0 at %d\n", n, snr_db(ours, r, n), (int)vfc_a8_a0(&a8));
        CHECK(snr_db(ours, r, n) > 55);
        CHECK_EQ_I(vfc_a8_a0(&a8), 6453);
        free(r);
    } else printf("  vfc_ref_ans800.raw: not found, skipped\n");
}

static void replay(const char *dir, const char *name, int min_odp)
{
    static vfc_ans_t v;
    static uint8_t bits[2000000];
    sink_t s = { bits, 0, sizeof bits };
    ansam_t ans;
    int n, i, started = 0, at800 = -1, odp = 0, chars = 0, data_at = -1, snap_snr = 0;
    uint32_t snap_viol = 0, snap_bad = 0, snap_frames = 0;
    uint32_t j;
    int16_t *x = load(dir, name, &n);
    printf("%s\n", name);
    if (!x) { printf("  not found in %s: skipped\n", dir); return; }
    vfc_ans_init(&v, 4096, get_one, put_bit, &s);
    ansam_init(&ans, 8000, 4000, 1);
    for (i = 0; i < n; i++) {
        if (!started) {
            if (vfc_ans_watch(&v, x[i])) { vfc_ans_start(&v, &ans); started = 1; at800 = i; }
            continue;
        }
        (void)vfc_ans_tick(&v, x[i]);
        if (data_at < 0 && vfc_ans_data(&v)) data_at = i;
        if (i == n - 8000) {
            /* a second before the recording ends (its caller hangs up there) */
            snap_viol = v.rx.viol; snap_bad = v.rx.shell_bad; snap_snr = vfc_ans_snr_db10(&v); snap_frames = v.rx.frames;
        }
    }
    printf("  800 Hz at %.3f s; state %d err %d; caller R %04X E %04X; known-symbol misses %u\n",
           at800 / 8000.0, v.state, v.err, (unsigned)v.r_far, (unsigned)v.e_far, (unsigned)v.known_bad);
    print_frames(&v);
    CHECK(started);
    CHECK(v.onset_at >= 0);
    CHECK_EQ_I(v.a_echo, 0x59);
    for (j = 0; j < 5; j++) CHECK(v.cf_n[j] >= 4);
    CHECK_EQ_I(v.state, VFCA_DATA);
    CHECK_EQ_I(v.e_far, VFC_E_14400);
    CHECK(data_at > 0);
    /* 8N1, idle mark: the characters, and ODP's pairs */
    for (j = 0; j + 10 <= s.n && j < s.max - 10; ) {
        unsigned c = 0, k;
        if (bits[j]) { j++; continue; }
        for (k = 0; k < 8; k++) c |= (unsigned)bits[j + 1 + k] << k;
        if (bits[j + 9]) { chars++; if (c == 0x11 || c == 0x91) odp++; j += 10; }
        else j++;
    }
    printf("  data from %.3f s: %u bits, %d characters, %d of them ODP\n", data_at / 8000.0, (unsigned)s.n, chars, odp);
    printf("  a second before the end: %u frames, %u shell errors, %u trellis violations, %.1f dB\n",
           (unsigned)snap_frames, (unsigned)snap_bad, (unsigned)snap_viol, snap_snr / 10.0);
    CHECK(odp >= min_odp);
    CHECK_EQ_I(snap_bad, 0);
    CHECK_EQ_I(snap_viol, 0);
    CHECK(snap_snr >= 200);
    CHECK(snap_frames > 10000);
    free(x);
}

int main(void)
{
    const char *dir = getenv("VFC_CAPS"), *ref = getenv("VFC_REF");
    if (!dir) dir = "../test/fixtures/extra";
    references(ref ? ref : dir);
    replay(dir, "vfc-p8-call1-2026-12-08.cap", 500);
    replay(dir, "vfc-p9-call1-2026-12-08.cap", 500);
    /* our synthesised start-up live (spec 0): its caller's C2 is not spec
     * 10's (frame bits 19 and 35) */
    replay(dir, "vfc-p10-call1-2026-12-08.cap", 500);
    T_REPORT("vfc test_replay");
}
