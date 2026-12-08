/* v90d/vfc - V.FC (Rockwell V.Fast Class) at 14400 bit/s, 3429 baud.
 *
 * Written from our own spec, "V.FC implementation spec for libv90modem"
 * (modem-research, vfc_impl_spec.md, issue #43; cited as "spec n.n"), and
 * its test vectors; V.34's shell mapper (V.34 9.4, ../v34) is reused as the
 * spec says. No other modem implementation was read: clean room, see
 * README.md.
 *
 * Integer only, no allocation, no globals: every object is a caller-owned
 * struct.
 *
 * UNITS
 *   A data point is a lattice point (x, y), x, y odd in -7..7 (spec 7.4).
 *   The modulator's symbols are complex Q11: a training symbol j^q is
 *   2048 * j^q; a data point is (x + j y) * VFC_U * j^rot (spec 7.6). The
 *   modulator's output is in the units of the spec's pulse (heard int16 on
 *   our bench), times the gain given at vfc_mod_init (4096 = 1.0: the level
 *   the Courier accepted in vfc_p9, -17.3 dBm0).
 *   Bits: first in time first.
 */
#ifndef V90D_VFC_H
#define V90D_VFC_H
#include <stdint.h>
#include "../v34/v34.h"

/* ---- rates (spec 5.1, 7.1) ------------------------------------------ */

#define VFC_FS          8000
#define VFC_BAUD_NUM    24000       /* symbol rate 24000 / 7 = 3428.571 baud: */
#define VFC_BAUD_DEN    7           /* symbol k at sample 7 k / 3 */
#define VFC_FRAME       8           /* symbols per mapping frame */
#define VFC_M           5           /* rings of the shell mapper at 14400 */

/* ---- scramblers (spec 0) -------------------------------------------- */

/* V.34's polynomials: GPA (answerer, tap 5), GPC (caller, tap 18): V34_GPA,
 * V34_GPC and v34_scr_t. The data-mode convention is V.34's own,
 * o[n] = d[n] ^ o[n-a] ^ o[n-23] (v34_scramble / v34_descramble). The
 * start-up convention (the ID PN, the 800-baud channels, training and
 * sequence 2) scrambles NOT d: */
static inline int vfc_scr_startup(v34_scr_t *s, int d) { return v34_scramble(s, !d); }
static inline int vfc_descr_startup(v34_scr_t *s, int b) { return !v34_descramble(s, b); }

/* ---- constellation, cosets and trellis (spec 7.4, 7.5) --------------- */

typedef struct { int8_t x, y; } vfc_pt_t;

/* the point of ring 0..4 in coset 0..7 (coset = r | s << 1 | p << 2) */
vfc_pt_t vfc_point(unsigned ring, unsigned coset);
/* the coset label of any odd lattice point */
unsigned vfc_coset(int x, int y);
/* the ring of a point of the 40-point set; -1 for a point outside it */
int      vfc_ring(int x, int y);

/* The 32-state trellis in observer form: state bit i - 1 is register wi
 * (i = 1..5). The symbol's Y0 is w1 (bit 0); given the symbol's s and p the
 * next state is
 *   w1' = w2 ^ s,  w2' = w3 ^ s ^ p ^ (Y0 & w1'),  w3' = w4 ^ Y0,
 *   w4' = w5 ^ p,  w5' = Y0,
 * which is spec 7.5's rule
 *   Y0[n] = s[n-1] ^ s[n-2] ^ p[n-2] ^ Y0[n-3] ^ p[n-4] ^ Y0[n-5] ^ (Y0[n-1] & Y0[n-2])
 * (all-zero history = state 0). */
static inline unsigned vfc_trellis_next(unsigned w, unsigned s, unsigned p)
{
    unsigned y0 = w & 1u, w1 = ((w >> 1) ^ s) & 1u;
    unsigned w2 = ((w >> 2) ^ s ^ p ^ (y0 & w1)) & 1u;
    unsigned w3 = ((w >> 3) ^ y0) & 1u, w4 = ((w >> 4) ^ p) & 1u;
    return w1 | w2 << 1 | w3 << 2 | w4 << 3 | y0 << 4;
}

/* the differential value V of a coset label (spec 7.5):
 * V = 2 (s ^ (p & Y0)) + p, Y0 = r ^ s; a 90 degree rotation adds 1 */
static inline unsigned vfc_coset_v(unsigned c)
{
    unsigned r = c & 1u, s = (c >> 1) & 1u, p = (c >> 2) & 1u;
    return 2u * (s ^ (p & (r ^ s))) + p;
}

/* ---- the shell mapper, M = 5 (spec 7.3) ------------------------------ */

/* V.34's mapper (v34_shell_map, v34_shell_unmap) with the tables of five
 * rings: only g2, g4, z8 and map.M are set */
void vfc_shell_init(v34_params_t *p);

/* bits of a mapping frame: K = 17 when f mod 5 is 0 or 4, else 18; and the
 * shell bits after symbol i's two trellis bits (spec 7.1) */
static inline unsigned vfc_frame_k(unsigned f5) { return (f5 == 0 || f5 == 4) ? 17u : 18u; }
static inline unsigned vfc_shell_bits(unsigned i, unsigned k)
{
    return i < 2 ? 3u : i < 7 ? 2u : k - 16u;
}

/* ---- data-mode encoder (spec 7.1 to 7.5) ----------------------------- */

typedef struct {
    const v34_params_t *shell;
    v34_getbit_fn get;
    void     *user;
    v34_scr_t scr;
    uint8_t   v;            /* the differential value V of the last symbol */
    uint8_t   w;            /* trellis state (vfc_trellis_next) */
    uint8_t   f5;           /* the next mapping frame's number mod 5 */
    uint8_t   pos;          /* next symbol of pt[]; VFC_FRAME: none buffered */
    vfc_pt_t  pt[VFC_FRAME];
} vfc_enc_t;

/* poly: the transmitter's scrambler (V34_GPA answering). Everything starts
 * at zero: frame 0 (K = 17), V = 0, the trellis and the scrambler (spec
 * 7.2: any start state). shell (vfc_shell_init) must outlive enc. */
void     vfc_enc_init(vfc_enc_t *e, const v34_params_t *shell, int poly, v34_getbit_fn get, void *user);
/* the next data point; get() is called for a mapping frame's 33 or 34 bits
 * at its first symbol */
vfc_pt_t vfc_enc_symbol(vfc_enc_t *e);

/* ---- the 3429-baud modulator (spec 5.1, 7.6) ------------------------- */

/* a data point's lattice unit, 0.210 exp(j 26.5 deg), Q11 */
#define VFC_U_RE 385
#define VFC_U_IM 192
#define VFC_ONE  2048       /* a training symbol's magnitude, Q11 */
#define VFC_MOD_HIST 32     /* symbols kept (>= VFC_PB_TAPS, a power of 2) */
#define VFC_MOD_LEAD 20     /* samples from the first output to symbol 0's centre */

typedef struct {
    int16_t  a[VFC_MOD_HIST][2];    /* symbols, Q11, by index & (VFC_MOD_HIST - 1) */
    uint32_t nsym;          /* symbols pushed */
    uint32_t khi;           /* the newest symbol the next sample uses: floor(3 n / 7) */
    uint8_t  ph;            /* the next sample's n mod 49 */
    uint8_t  r7;            /* ... and 3 n mod 7 */
    int16_t  gain;          /* Q12 */
} vfc_mod_t;

/* the modulator from sample 0, symbol 0's centre at sample VFC_MOD_LEAD;
 * gain Q12 (4096: the spec's level) */
void    vfc_mod_init(vfc_mod_t *m, int gain_q12);
/* 1: the next sample needs a symbol not yet pushed. A symbol not pushed
 * when its sample comes is zero (a segment's end rings out). */
static inline int vfc_mod_want(const vfc_mod_t *m) { return m->khi >= m->nsym; }
void    vfc_mod_push(vfc_mod_t *m, int re_q11, int im_q11);
void    vfc_mod_push_q(vfc_mod_t *m, unsigned q);            /* j^q */
void    vfc_mod_push_pt(vfc_mod_t *m, vfc_pt_t p, unsigned rot);  /* (x + j y) VFC_U j^rot */
int16_t vfc_mod_out(vfc_mod_t *m);

#endif
