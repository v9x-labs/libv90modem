/* v90d/vfc - the data mode's codes: constellation and cosets (spec 7.4),
 * the shell mapper's tables (7.3), and the encoder (7.1, 7.2, 7.5). */
#include "vfc_priv.h"

static int fdiv4(int v) { return v >= 0 ? v / 4 : -((3 - v) / 4); }    /* floor(v / 4) */

unsigned vfc_coset(int x, int y)
{
    unsigned r = ((unsigned)x & 3u) == 3u, s = ((unsigned)y & 3u) == 3u;
    unsigned p = (unsigned)(fdiv4(x) + fdiv4(y)) & 1u;
    return r | s << 1 | p << 2;
}

vfc_pt_t vfc_point(unsigned ring, unsigned coset)
{
    vfc_pt_t out = { 0, 0 };
    if (ring < VFC_M) { out.x = vfc_pts[ring][coset & 7u][0]; out.y = vfc_pts[ring][coset & 7u][1]; }
    return out;
}

int vfc_ring(int x, int y)
{
    unsigned v;
    if (x < -7 || x > 7 || y < -7 || y > 7 || !(x & 1) || !(y & 1)) return -1;
    v = vfc_grid[(x + 7) / 2][(y + 7) / 2];
    return v == 0xFF ? -1 : (int)(v >> 3);
}

void vfc_shell_init(v34_params_t *p) { v34_shell_tables(p, VFC_M); }

void vfc_enc_init(vfc_enc_t *e, const v34_params_t *shell, int poly, v34_getbit_fn get, void *user)
{
    e->shell = shell; e->get = get; e->user = user;
    v34_scr_init(&e->scr, poly);
    e->v = 0; e->w = 0; e->f5 = 0; e->pos = VFC_FRAME;
}

/* one mapping frame: its bits in time order (spec 7.1: symbol i's lo, its
 * hi, then its shell bits; the shell bits are R0 from the LSB up), through
 * the scrambler, the shell mapper, the differential code and the trellis
 * (the transmitter of spec 7.5, steps 1 to 7) */
static void enc_frame(vfc_enc_t *e)
{
    unsigned k = vfc_frame_k(e->f5), i, j, nsh = 0;
    uint8_t lohi[VFC_FRAME], ring[VFC_FRAME];
    uint32_t r0 = 0;
    for (i = 0; i < VFC_FRAME; i++) {
        unsigned lo = (unsigned)v34_scramble(&e->scr, e->get(e->user));
        unsigned hi = (unsigned)v34_scramble(&e->scr, e->get(e->user));
        lohi[i] = (uint8_t)(lo | hi << 1);
        for (j = vfc_shell_bits(i, k); j > 0; j--, nsh++)
            r0 |= (uint32_t)v34_scramble(&e->scr, e->get(e->user)) << nsh;
    }
    v34_shell_map(e->shell, r0, ring);
    for (i = 0; i < VFC_FRAME; i++) {
        unsigned v = (e->v + 2u * (lohi[i] >> 1) + (lohi[i] & 1u)) & 3u;
        unsigned y0 = e->w & 1u, p = v & 1u, s = (v >> 1) ^ (p & y0), r = s ^ y0;
        e->pt[i] = vfc_point(ring[i], r | s << 1 | p << 2);
        e->v = (uint8_t)v;
        e->w = (uint8_t)vfc_trellis_next(e->w, s, p);
    }
    e->f5 = (uint8_t)(e->f5 == 4 ? 0 : e->f5 + 1);
    e->pos = 0;
}

vfc_pt_t vfc_enc_symbol(vfc_enc_t *e)
{
    if (e->pos >= VFC_FRAME) enc_frame(e);
    return e->pt[e->pos++];
}
