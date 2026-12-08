/* v90d/vfc: the data mode's codes against the spec (vfc_impl_spec.md 7.1 to
 * 7.5) and its test vectors (vfc_tv14400.txt parts A and B, and the 6840
 * points of vfc_p9, vfc_data14400_p9.txt), bit for bit. */
#include "test.h"
#include "tv.h"
#include "vfc_priv.h"

/* spec 7.4 read again, the slow way: the ring's two first-quadrant points
 * and their rotations; floor division and a non-negative mod */
static int fl4(int v) { int q = v / 4; return (v % 4 != 0 && v < 0) ? q - 1 : q; }
static int md4(int v) { return ((v % 4) + 4) % 4; }
static unsigned spec_coset(int x, int y)
{
    return (unsigned)((md4(x) == 3) | (md4(y) == 3) << 1 | ((fl4(x) + fl4(y)) & 1) << 2);
}
static const int reps[5][2][2] = { { { 1, 1 }, { 3, 1 } }, { { 1, 3 }, { 3, 3 } }, { { 5, 1 }, { 5, 3 } },
                                   { { 1, 5 }, { 3, 5 } }, { { 1, 7 }, { 3, 7 } } };

static void test_constellation(void)
{
    int ring, i, rot, x, y, seen[8], n40 = 0;
    printf("constellation, cosets\n");
    for (ring = 0; ring < 5; ring++) {
        memset(seen, 0, sizeof seen);
        for (i = 0; i < 2; i++) {
            x = reps[ring][i][0]; y = reps[ring][i][1];
            for (rot = 0; rot < 4; rot++) {
                unsigned c = spec_coset(x, y);
                vfc_pt_t p = vfc_point((unsigned)ring, c);
                int t;
                seen[c]++;
                CHECK_EQ_I(vfc_coset(x, y), c);
                CHECK(p.x == x && p.y == y);
                CHECK_EQ_I(vfc_ring(x, y), ring);
                t = x; x = -y; y = t;
            }
        }
        for (i = 0; i < 8; i++) CHECK_EQ_I(seen[i], 1);    /* one point of each coset a ring */
    }
    for (x = -7; x <= 7; x += 2)
        for (y = -7; y <= 7; y += 2) {
            n40 += vfc_ring(x, y) >= 0;
            CHECK_EQ_I(vfc_coset(x, y), spec_coset(x, y));
        }
    CHECK_EQ_I(n40, 40);
    CHECK_EQ_I(vfc_ring(7, 1), -1);      /* spec 7.4: no (7, 1) */
    CHECK_EQ_I(vfc_ring(5, 5), -1);
    CHECK_EQ_I(vfc_ring(2, 1), -1);
}

/* spec 7.5's rule against the observer form, over random labels */
static void test_trellis(void)
{
    unsigned hs[8] = { 0 }, hp[8] = { 0 }, hy[8] = { 0 }, w = 0, n, lfsr = 0xACE1u, bad = 0;
    printf("trellis: the observer form is the spec's rule\n");
    for (n = 0; n < 100000; n++) {
        unsigned y0 = hs[1] ^ hs[2] ^ hp[2] ^ hy[3] ^ hp[4] ^ hy[5] ^ (hy[1] & hy[2]), s, p, i;
        bad += (w & 1u) != y0;
        lfsr = (lfsr >> 1) ^ (-(lfsr & 1u) & 0xB400u);
        s = lfsr & 1u; p = (lfsr >> 1) & 1u;
        w = vfc_trellis_next(w, s, p);
        for (i = 7; i > 1; i--) { hs[i] = hs[i - 1]; hp[i] = hp[i - 1]; hy[i] = hy[i - 1]; }
        hs[1] = s; hp[1] = p; hy[1] = y0;
    }
    CHECK_EQ_I(bad, 0);
}

/* part A: R0 -> rings, and back */
static void test_shell(const v34_params_t *sh)
{
    FILE *f = tv_open("vfc_tv14400.txt");
    char line[1024];
    int n = 0;
    printf("shell mapper, part A\n");
    while (tv_line(f, line, sizeof line)) {
        unsigned k, m[8], i;
        unsigned long r0;
        uint8_t ring[8];
        if (sscanf(line, "K=%u R0=%lu -> %u %u %u %u %u %u %u %u", &k, &r0, &m[0], &m[1], &m[2], &m[3], &m[4], &m[5], &m[6], &m[7]) != 10) continue;
        CHECK(r0 < (1ul << k));
        v34_shell_map(sh, (uint32_t)r0, ring);
        for (i = 0; i < 8; i++) CHECK_EQ_I(ring[i], m[i]);
        CHECK_EQ_I(v34_shell_unmap(sh, ring), r0);
        n++;
    }
    fclose(f);
    CHECK_EQ_I(n, 24);
    CHECK_EQ_I(sh->z8[33], 390625u);    /* 5^8 ring octets: the codewords R0 < z8[33] */
}

/* part B: the transmitter on 336 bits from the all-zero state */
static uint8_t b1[400], b2[400];
static int scr_n;
static v34_scr_t *scr_seen;
static int get_b1(void *u)
{
    tv_src_t *s = u;
    /* the bit before this one has been scrambled: check it (part B2) */
    if (s->i > 0 && s->i <= 336) CHECK_EQ_I((scr_seen->sr & 1u), b2[s->i - 1]);
    scr_n++;
    return tv_get(u);
}

static void test_enc_partb(const v34_params_t *sh)
{
    FILE *f = tv_open("vfc_tv14400.txt");
    char line[1024];
    vfc_enc_t e;
    tv_src_t src;
    int n1 = tv_bits("B1", b1, 400), n2 = tv_bits("B2", b2, 400), nsym = 0;
    unsigned prev_v = 0;
    printf("encoder, part B (80 symbols)\n");
    CHECK_EQ_I(n1, 336); CHECK_EQ_I(n2, 336);
    src.b = b1; src.n = n1; src.i = 0; scr_n = 0;
    vfc_enc_init(&e, sh, V34_GPA, get_b1, &src);
    scr_seen = &e.scr;
    while (tv_line(f, line, sizeof line)) {
        int sym, fr, i, v, y0, r, s, p, ring, x, y;
        char lohi[3];
        vfc_pt_t pt;
        unsigned c;
        if (sscanf(line, " %d %d %d %2s V=%d Y0=%d r=%d s=%d p=%d ring %d (%d, %d)", &sym, &fr, &i, lohi, &v, &y0, &r, &s, &p, &ring, &x, &y) != 12) continue;
        CHECK_EQ_I(sym, nsym);
        pt = vfc_enc_symbol(&e);
        CHECK(pt.x == x && pt.y == y);
        c = vfc_coset(pt.x, pt.y);
        CHECK_EQ_I(vfc_coset_v(c), v);
        CHECK_EQ_I(c & 1u, r); CHECK_EQ_I((c >> 1) & 1u, s); CHECK_EQ_I(c >> 2, p);
        CHECK_EQ_I(r ^ s, y0);
        CHECK_EQ_I(vfc_ring(pt.x, pt.y), ring);
        /* lo hi: the V step (spec 7.5 step 1) */
        CHECK_EQ_I((unsigned)(v - (int)prev_v) & 3u, (unsigned)((lohi[0] - '0') + 2 * (lohi[1] - '0')));
        prev_v = (unsigned)v;
        nsym++;
    }
    fclose(f);
    CHECK_EQ_I(nsym, 80);
    CHECK_EQ_I(scr_n, 336);
    CHECK_EQ_I(e.scr.sr & 1u, b2[335]);
}

/* vfc_p9: 28728 bits, GPA for bits 0-14363 then GPC, the register carried
 * over; 1000 ones, 30 lines, ones, in each half (the file's header) */
#define P9_BITS 28728
#define P9_HALF 14364
static uint8_t p9b[P9_BITS];
static vfc_enc_t *p9e;
static int get_p9(void *u)
{
    tv_src_t *s = u;
    if (s->i == P9_HALF) p9e->scr.tap = 18;     /* GPC from this bit on, the register kept */
    return tv_get(u);
}

static void test_enc_p9(const v34_params_t *sh)
{
    static vfc_pt_t want[7000];
    static vfc_enc_t e;
    int nw = tv_points("vfc_data14400_p9.txt", want, 7000), n = 0, h, i, diff = 0;
    tv_src_t src;
    printf("encoder, vfc_p9's data (%d points)\n", nw);
    CHECK_EQ_I(nw, 6840);
    for (h = 0; h < 2; h++) {
        int end = (h + 1) * P9_HALF;
        n = h * P9_HALF;
        for (i = 0; i < 1000; i++) p9b[n++] = 1;
        for (i = 0; i < 30; i++)
            n = tv_async(p9b, n, h ? "VFC-TEST GPC 0123456789 libv90modem\r\n" : "VFC-TEST GPA 0123456789 libv90modem\r\n");
        while (n < end) p9b[n++] = 1;
    }
    src.b = p9b; src.n = P9_BITS; src.i = 0;
    vfc_enc_init(&e, sh, V34_GPA, get_p9, &src);
    p9e = &e;
    for (i = 0; i < nw; i++) {
        vfc_pt_t p = vfc_enc_symbol(&e);
        diff += p.x != want[i].x || p.y != want[i].y;
    }
    CHECK_EQ_I(diff, 0);
    CHECK_EQ_I(src.i, P9_BITS);
}

int main(void)
{
    static v34_params_t sh;
    vfc_shell_init(&sh);
    test_constellation();
    test_trellis();
    test_shell(&sh);
    test_enc_partb(&sh);
    test_enc_p9(&sh);
    T_REPORT("vfc test_code");
}
