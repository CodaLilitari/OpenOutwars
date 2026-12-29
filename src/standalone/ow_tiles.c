/* OpenOutwars: the original's software renderer. See ow_tiles.h for its
 * routines; src/hook/render.c has them transcribed one by one.
 *
 * All sums go round at 32 bits, as they do there, and what is no whole number
 * is calculated with 53 bits and kept with 24 (the program sets its processor
 * to that). */
#include "standalone/ow_tiles.h"

#include <math.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

enum {
    ACROSS = 84, DOWN = 64, TILES = ACROSS * DOWN, /* 80 by 60, and two more on each side */
    DOTS = 8,
    MASKS = 0x8000,
    LISTS = 0x1000 /* in a list of 256 colours each: how far the plain one is from where a sum of 4096 leads */
};

#define ALL 0xFFFFFFFFu

/* Eight rows of dots are two words, and the lowest bit is the dot at the left */
typedef struct tile {
    uint32_t        uv[2];     /* +0x00: in the texture, at its upper left corner */
    uint32_t        open[2];   /* +0x08: the dots that nobody has yet */
    uint32_t        inside[2]; /* +0x10: those on the right side of all edges so far */
    uint32_t        now[2];    /* +0x18: those that are to be drawn */
    uint32_t        stamp;     /* +0x20: whose uv and list it has */
    uint32_t        shade[2];  /* +0x28: those behind a shadow */
    const uint16_t *list;      /* +0x38: its colours */
} tile;

/* The tiles of a row that a polygon's edges touch, at the left and at the right */
typedef struct tile_row {
    int32_t  end[2];
    uint32_t stamp[2];
} tile_row;

typedef struct edge {
    uint32_t octant, slope;
    int      reverse;
    int32_t  x, y, end_x, end_y, end;
    int32_t  minor[3], major[3]; /* a step: in tiles, across and down */
    uint32_t sum, more;
} edge;

struct ow_tiles {
    tile            tiles[TILES];
    tile_row        rows[DOWN];
    uint8_t         in_view[TILES];
    uint32_t        masks[MASKS][2];
    tile           *queue[TILES], *behind[TILES];
    int32_t         queued, behinds;
    int32_t         view[4];      /* the tiles that may change: the first and the last row, and column */
    int32_t         dots[4];      /* and the dots: left, right, top, bottom */
    uint32_t        stamp;
    int32_t         top, bottom;  /* the rows that the edges have touched */
    int             touched;
    uint16_t       *picture;
    int32_t         pitch, height;
    int             reduction;
    int32_t         extra_column; /* slot 2 has one column of tiles with surface offset zero */
    const ow_tiles_texture *textures;
    int32_t         texture_count;
    const ow_tiles_lamp *lamps;
    int32_t         lamp_count;
    /* the texture in use */
    const uint8_t  *texture;
    const uint16_t *plain;
    uint32_t        u_mask, v_mask, shift;
    int             keyed;
};

/* ---- numbers -------------------------------------------------------------- */

static int32_t tl_sar(uint32_t v, uint32_t by)
{
    return (int32_t)((v & 0x80000000u) != 0u && by != 0u ? v >> by | ALL << (32u - by) : v >> by);
}

/* FISTP: to the nearest whole number, or to the even one of two */
static uint32_t tl_round(double v)
{
    return v >= -2147483648.5 && v < 2147483647.5 ? (uint32_t)(int32_t)lrint(v) : 0x80000000u;
}

/* ---- the masks of the edges ----------------------------------------------- */

typedef struct mask { uint8_t row[DOTS]; } mask;

static mask tl_mirrored(mask m) /* left and right */
{
    int r, c;
    mask out;
    memset(&out, 0, sizeof out);
    for (r = 0; r < DOTS; r++)
        for (c = 0; c < DOTS; c++) out.row[r] |= (uint8_t)((m.row[r] >> c & 1) << (7 - c));
    return out;
}

static mask tl_turned(mask m, int from_below) /* its rows are columns */
{
    int r, c;
    mask out;
    memset(&out, 0, sizeof out);
    for (r = 0; r < DOTS; r++)
        for (c = 0; c < DOTS; c++) out.row[c] |= (uint8_t)((m.row[from_below ? 7 - r : r] >> c & 1) << r);
    return out;
}

static mask tl_other(mask m) /* the other dots */
{
    int r;
    for (r = 0; r < DOTS; r++) m.row[r] = (uint8_t)~m.row[r];
    return m;
}

static void tl_keep_mask(uint32_t out[2], mask m)
{
    int h, r;
    for (h = 0; h < 2; h++)
        for (out[h] = 0u, r = 0; r < 4; r++) out[h] |= (uint32_t)m.row[h * 4 + r] << (r * 8);
}

/* 0x4FE2E0: which dots of a tile lie under an edge, for 64 slopes up to 45
 * degrees and 64 heights at its right side, and the same for all directions */
static void tl_make_masks(uint32_t masks[MASKS][2])
{
    uint32_t height, slope;
    int r, c;
    for (height = 0u; height < 64u; height++)
        for (slope = 0u; slope < 64u; slope++) {
            const double at = height * 0.25, less = slope * 0.01562255859375;
            const uint32_t i = slope << 6 | height;
            mask m;
            memset(&m, 0, sizeof m);
            for (c = 0; c < DOTS; c++) { /* in quarters of a dot */
                const int edge = (int)((at - (7.5 - c) * less) * 4.0 + 0.49999);
                for (r = 0; r < DOTS; r++)
                    if (r * 4 + 2 > edge) m.row[r] |= (uint8_t)(1 << c);
            }
            tl_keep_mask(masks[i], m);
            tl_keep_mask(masks[0x1000u | i], tl_other(tl_mirrored(m)));
            tl_keep_mask(masks[0x2000u | i], tl_mirrored(m));
            tl_keep_mask(masks[0x3000u | i], tl_other(m));
            tl_keep_mask(masks[0x4000u | i], tl_other(tl_turned(m, 0)));
            tl_keep_mask(masks[0x5000u | i], tl_mirrored(tl_turned(m, 0)));
            tl_keep_mask(masks[0x6000u | i], tl_other(tl_turned(m, 1)));
            tl_keep_mask(masks[0x7000u | i], tl_turned(m, 0));
        }
}

/* ---- the edges ------------------------------------------------------------ */

/* 0x4FB868 */
static uint32_t tl_ratio(uint32_t n, uint32_t d, int vertical)
{
    int32_t shifted;
    if (d == 0u || d == n) return (d == 0u ? vertical : !vertical) ? 0xFFFFu : 0u;
    shifted = (int32_t)(n << 16);
    return shifted == INT32_MIN && d == ALL ? 0u : (uint32_t)(shifted / (int32_t)d);
}

/* 0x4FB8B4 */
static void tl_edge(edge *e, const int32_t p0[2], const int32_t p1[2])
{
    const uint32_t dx = (uint32_t)p1[0] - (uint32_t)p0[0], dy = (uint32_t)p1[1] - (uint32_t)p0[1];
    const uint32_t ax = (int32_t)dx < 0 ? 0u - dx : dx, ay = (int32_t)dy < 0 ? 0u - dy : dy;
    const uint32_t octant = (dx >> 15 & 1u) | (dy >> 14 & 2u) | ((ax - ay) >> 13 & 4u);
    const int vertical = (octant & 4u) != 0u, reverse = (octant & 2u) != 0u, left = (int)(octant & 1u) != reverse;
    const int32_t *a = reverse ? p1 : p0, *b = reverse ? p0 : p1;
    const uint32_t fx = (uint32_t)a[0] & 255u, fy = (uint32_t)a[1] & 255u;
    const int32_t aside[3] = {left ? -1 : 1, 1, 0}, down[3] = {ACROSS, 0, 1};
    e->octant  = octant;
    e->slope   = tl_ratio(vertical ? ax : ay, vertical ? ay : ax, vertical);
    e->reverse = reverse;
    e->x       = tl_sar((uint32_t)a[0], 8u);
    e->y       = tl_sar((uint32_t)a[1], 8u);
    e->end_x   = tl_sar((uint32_t)b[0], 8u);
    e->end_y   = tl_sar((uint32_t)b[1], 8u);
    e->end     = e->end_y * ACROSS + e->end_x;
    memcpy(e->major, vertical ? down : aside, sizeof e->major);
    memcpy(e->minor, vertical ? aside : down, sizeof e->minor);
    /* On a boundary the next one is 256 away. */
    e->sum = vertical ? (256u - fy) * e->slope + ((left ? 256u - fx : fx) << 16)
                      : (left ? fx : 256u - fx) * e->slope + (fy << 16);
    e->more = e->slope << 8;
}

/* 0x510790: goes along it from tile to tile */
static void tl_scan(ow_tiles *t, edge *e)
{
    const uint32_t base = (e->octant << 12 & 0x7000u) | (e->slope >> 4 & 0xFC0u);
    const int32_t width = 1 + abs(e->end_x - e->x);
    int32_t at = e->y * ACROSS + e->x, y = e->y, n = 0;
    for (;;) {
        const int side = !e->reverse;
        const int32_t *step;
        int over;
        if (((e->end_y - y) | (width - n)) < 0) break;
        if (y < 0 || y >= DOWN || at < 0 || at >= TILES) break; /* not in the original, whose corners are always in the picture */
        if (y < t->top) t->top = y;
        if (y > t->bottom) t->bottom = y;
        if (t->in_view[at]) {
            const uint32_t *m = t->masks[(base | (uint32_t)tl_sar(e->sum, 19u)) & (MASKS - 1u)];
            t->tiles[at].inside[0] &= m[0];
            t->tiles[at].inside[1] &= m[1];
            t->touched = 1;
        }
        if (t->rows[y].stamp[side] != t->stamp || (side ? at > t->rows[y].end[side] : at < t->rows[y].end[side])) {
            t->rows[y].stamp[side] = t->stamp;
            t->rows[y].end[side]   = at;
        }
        if (at == e->end) break;
        over   = (int32_t)e->sum > 0x1000000;
        e->sum = over ? e->sum - 0x1000000u : e->sum + e->more;
        step   = over ? e->minor : e->major;
        at += step[0];
        n += step[1];
        y += step[2];
    }
    if (t->top < t->view[0]) t->top = t->view[0];
    if (t->bottom > t->view[1]) t->bottom = t->view[1];
}

/* All edges, before anything is drawn. Returns whether they touch the view. */
static int tl_edges(ow_tiles *t, const int32_t corners[][2], int32_t count)
{
    edge edges[OW_POLY_CORNERS];
    int32_t i;
    t->top     = 1000;
    t->bottom  = 0;
    t->touched = 0;
    for (i = 0; i < count; i++) tl_edge(&edges[i], corners[i], corners[(i + 1) % count]);
    for (i = 0; i < count; i++) tl_scan(t, &edges[i]);
    return t->touched;
}

/* The tiles of a row that lie between the edges and in the view. Returns 0
 * when an edge is missing on one side. Then the whole row forgets the others. */
static int tl_row(ow_tiles *t, int32_t y, int shades, int32_t *first, int32_t *last)
{
    tile_row *r = &t->rows[y];
    const int32_t left = y * ACROSS + t->view[2], right = y * ACROSS + t->view[3];
    int32_t i;
    if (r->stamp[0] == t->stamp && r->stamp[1] == t->stamp) {
        if (r->end[1] > right) r->end[1] = right;
        if (r->end[0] < left) r->end[0] = left;
        *first = r->end[0];
        *last  = r->end[1];
        return 1;
    }
    for (i = left; i <= right; i++) {
        t->tiles[i].inside[0] = t->tiles[i].inside[1] = ALL;
        if (shades) t->tiles[i].shade[0] = t->tiles[i].shade[1] = 0u;
    }
    return 0;
}

/* ---- the dots ------------------------------------------------------------- */

/* Where the tile is in the picture */
static uint16_t *tl_dots(const ow_tiles *t, const tile *one)
{
    const int32_t at = (int32_t)(one - t->tiles);
    if (at % ACROSS == t->extra_column) return t->picture;
    return t->picture + (ptrdiff_t)(at / ACROSS - 2) * DOTS * t->pitch + (at % ACROSS - 2) * DOTS;
}

/* How the texture goes on in a tile, from its corners to the next ones: from
 * dot to dot and from row to row */
typedef struct across {
    uint32_t at[2], right[2], down[2];
} across;

static across tl_across(const tile *one)
{
    across a;
    int k;
    for (k = 0; k < 2; k++) {
        a.at[k]    = one->uv[k];
        a.right[k] = (uint32_t)tl_sar(one[1].uv[k] - one->uv[k], 3u);
        a.down[k]  = (uint32_t)tl_sar(one[ACROSS].uv[k] - one->uv[k], 3u);
    }
    return a;
}

/* 0x4FC048: one colour. The dots are taken already. */
static void tl_one_colour(ow_tiles *t, uint16_t colour)
{
    int32_t i;
    int r, c;
    for (i = 0; i < t->queued; i++) {
        const tile *one = t->queue[i];
        uint16_t *dots  = tl_dots(t, one);
        for (r = 0; r < DOTS; r++, dots += t->pitch) {
            const uint32_t bits = one->now[r / 4] >> (r % 4 * 8);
            for (c = 0; c < DOTS; c++)
                if (bits >> c & 1u) dots[c] = colour;
        }
    }
}

/* 0x511980: a texture. A hole leaves the dot free, and sometimes the one
 * beside it with it: the original takes them in pairs. */
static void tl_texture(ow_tiles *t)
{
    int32_t i;
    int h, r, c;
    for (i = 0; i < t->queued; i++) {
        tile *one      = t->queue[i];
        uint16_t *dots = tl_dots(t, one);
        across a       = tl_across(one);
        for (h = 0; h < 2; h++) {
            uint32_t keep = ~one->inside[h];
            for (r = 0; r < 4; r++, dots += t->pitch) {
                const uint32_t bits = one->now[h] >> (r * 8) & 255u;
                uint32_t u = a.at[0], v = a.at[1];
                for (c = 0; bits != 0u && c < DOTS; c++, u += a.right[0], v += a.right[1]) {
                    uint32_t colour;
                    if ((bits >> c & 1u) == 0u) continue;
                    colour = t->texture[((u & t->u_mask) >> 12) + ((v & t->v_mask) >> 12)];
                    if (t->keyed && colour == 255u) {
                        const uint32_t pair = 3u << (c & ~1);
                        keep |= ((bits & pair) != pair && (c & 1) != 0 ? pair : 1u << c) << (r * 8);
                    } else {
                        dots[c] = one->list[colour];
                    }
                }
                /* 0x510E65, 0x511079, 0x511100. A full even row without
                 * colour keys is also written to the next line. Partial
                 * coverage and keyed textures still sample each row. */
                if (t->reduction && !t->keyed && !(r & 1) && bits == 255u && t->pitch >= DOTS &&
                    dots - t->picture < (ptrdiff_t)t->pitch * (t->height - 1)) {
                    memcpy(dots + t->pitch, dots, DOTS * sizeof *dots);
                    dots += t->pitch;
                    r++;
                    a.at[0] += a.down[0];
                    a.at[1] += a.down[1];
                }
                a.at[0] += a.down[0];
                a.at[1] += a.down[1];
            }
            one->open[h] &= keep;
        }
        one->inside[0] = one->inside[1] = ALL;
    }
}

/* 0x4FD83C: what is behind a shadow gets half of its brightness. Whoever is
 * there as well without one is drawn after this and ends the matter. */
static void tl_behind(ow_tiles *t)
{
    int32_t i;
    int h, r, c;
    for (i = 0; i < t->behinds; i++) {
        tile *one       = t->behind[i];
        uint16_t *dots  = tl_dots(t, one);
        across a        = tl_across(one);
        const int later = (one->now[0] | one->now[1]) != 0u;
        for (h = 0; h < 2; h++) {
            const uint32_t bits = one->open[h] & one->inside[h] & one->shade[h];
            uint32_t keep = ~one->inside[h];
            if (bits == 0u) { /* four rows at once, which is not the same as one after the other */
                a.at[0] += (uint32_t)tl_sar(one[ACROSS].uv[0] - one->uv[0], 1u);
                a.at[1] += (uint32_t)tl_sar(one[ACROSS].uv[1] - one->uv[1], 1u);
                dots += (ptrdiff_t)4 * t->pitch;
            }
            for (r = 0; bits != 0u && r < 4; r++, dots += t->pitch) {
                uint32_t u = a.at[0], v = a.at[1];
                for (c = 0; c < DOTS; c++, u += a.right[0], v += a.right[1]) {
                    uint32_t colour;
                    if ((bits >> (r * 8 + c) & 1u) == 0u) continue;
                    colour = t->texture[((u & t->u_mask) | (v & t->v_mask)) >> 12];
                    if (colour == 255u)
                        keep |= 1u << (r * 8 + c);
                    else
                        dots[c] = (uint16_t)((one->list[colour] & 0xF7DEu) >> 1);
                }
                a.at[0] += a.down[0];
                a.at[1] += a.down[1];
            }
            if (later) {
                one->inside[h] &= ~keep;
            } else {
                one->inside[h] = ALL;
                one->open[h] &= keep;
            }
            one->shade[h] &= keep;
        }
    }
}

/* 0x4FDCA4: a shadow itself has no colour. It only marks the dots. */
static void tl_shade(ow_tiles *t)
{
    int32_t i;
    int h, r, c;
    for (i = 0; i < t->queued; i++) {
        tile *one = t->queue[i];
        across a  = tl_across(one);
        for (h = 0; h < 2; h++) {
            const uint32_t bits = one->now[h];
            uint32_t keep = ~one->inside[h];
            if (bits == 0u) {
                a.at[0] += (uint32_t)tl_sar(one[ACROSS].uv[0] - one->uv[0], 1u);
                a.at[1] += (uint32_t)tl_sar(one[ACROSS].uv[1] - one->uv[1], 1u);
            }
            for (r = 0; bits != 0u && r < 4; r++) {
                uint32_t u = a.at[0], v = a.at[1];
                for (c = 0; c < DOTS; c++, u += a.right[0], v += a.right[1])
                    if ((bits >> (r * 8 + c) & 1u) != 0u &&
                        t->texture[((u & t->u_mask) + (v & t->v_mask)) >> 12] == 255u)
                        keep |= 1u << (r * 8 + c);
                a.at[0] += a.down[0];
                a.at[1] += a.down[1];
            }
            one->inside[h] = ALL;
            one->shade[h] |= ~keep;
        }
    }
}

/* ---- a polygon ------------------------------------------------------------ */

static int tl_use_texture(ow_tiles *t, int32_t number)
{
    const ow_tiles_texture *x;
    uint32_t width;
    if (number < 0 || number >= t->texture_count) return 0;
    x = &t->textures[number];
    if (x->dots == NULL || x->plain == NULL || x->height == 0u) return 0;
    t->texture = x->dots;
    t->plain   = x->plain;
    t->shift   = x->width != 0u ? 3u : 8u;
    for (width = x->width >> 4; width != 0u; width >>= 1) t->shift++;
    t->u_mask = (x->width - 1u) << 12;
    t->v_mask = (x->height - 1u) << (t->shift + 12u);
    return 1;
}

/* 0x4FBDE4: without a texture. The dots are taken at once. When a row has no
 * edge on one side the original counts it twice, and the ones below it with it. */
static void tl_flat(ow_tiles *t, uint16_t colour)
{
    int32_t y, row = t->top, first, last, i;
    int h;
    for (y = t->top; y <= t->bottom && row < DOWN; y++, row++) {
        if (!tl_row(t, row, 0, &first, &last)) {
            row++;
            continue;
        }
        for (i = first; i <= last; i++) {
            tile *one = &t->tiles[i];
            for (h = 0; h < 2; h++) {
                one->now[h] = one->open[h] & one->inside[h];
                one->open[h] &= ~one->inside[h];
                one->inside[h] = ALL;
            }
            if ((one->now[0] | one->now[1]) != 0u) t->queue[t->queued++] = one;
        }
    }
    tl_one_colour(t, colour);
}

static void tl_corner(tile *one, uint32_t u, uint32_t v, uint32_t stamp, const uint16_t *list)
{
    one->uv[0] = u;
    one->uv[1] = v;
    one->stamp = stamp;
    one->list  = list;
}

/* 0x4FA657: a texture that lies flat to the eye, by three corners */
static void tl_affine(ow_tiles *t, const ow_poly *p)
{
    const uint16_t *list = t->plain + ((p->flags & OW_POLY_CLEAR) != 0u ? 0 : p->level & 0x1F00);
    uint32_t d[2][2], uv[2][2], right[2] = {0u, 0u}, down[2] = {0u, 0u}, from[2], begin[2];
    int32_t det, y, first, last, i;
    int k, n;
    for (n = 0; n < 2; n++)
        for (k = 0; k < 2; k++) {
            d[n][k]  = (uint32_t)tl_sar((uint32_t)p->at[n][k] - (uint32_t)p->at[2][k], 5u);
            uv[n][k] = (uint32_t)p->uv[n][k] - (uint32_t)p->uv[2][k];
        }
    det = (int32_t)(d[1][0] * d[0][1] - d[0][0] * d[1][1]);
    for (k = 0; k < 2; k++) {
        const uint32_t scale = k != 0 ? t->shift : 0u;
        const int32_t a = (int32_t)(uv[1][k] * d[0][1] - uv[0][k] * d[1][1]);
        const int32_t b = (int32_t)(uv[0][k] * d[1][0] - uv[1][k] * d[0][0]);
        if (det != 0) {
            right[k] = (uint32_t)((int64_t)a / det) << scale;
            down[k]  = (uint32_t)((int64_t)b / det) << scale;
        }
        from[k]  = (uint32_t)p->uv[0][k] << scale;
        begin[k] = (uint32_t)tl_sar((uint32_t)p->at[0][k], 5u);
    }
    for (y = t->top; y <= t->bottom; y++) {
        uint32_t at[2], dx, dy;
        if (!tl_row(t, y, 1, &first, &last)) continue;
        dx = ((uint32_t)(first - y * ACROSS) << 3) - begin[0];
        dy = ((uint32_t)y << 3) - begin[1];
        for (k = 0; k < 2; k++) at[k] = from[k] + dx * right[k] + dy * down[k];
        for (i = first; i <= last; i++) {
            tile *one = &t->tiles[i];
            one->now[0] = one->open[0] & one->inside[0];
            one->now[1] = one->open[1] & one->inside[1];
            if ((one->now[0] | one->now[1]) != 0u) {
                t->queue[t->queued++] = one;
                tl_corner(one, at[0], at[1], t->stamp, list);
                tl_corner(one + ACROSS, at[0] + (down[0] << 3), at[1] + (down[1] << 3), t->stamp, list);
                tl_corner(one + 1, at[0] + (right[0] << 3), at[1] + (right[1] << 3), t->stamp, list);
            } else {
                one->inside[0] = one->inside[1] = ALL;
            }
            for (k = 0; k < 2; k++) at[k] += right[k] << 3;
        }
    }
    tl_texture(t);
}

/* The planes of a polygon as a row of tiles goes along them */
typedef struct deep {
    const ow_poly *p;
    float right[OW_PLANES], below[OW_PLANES], a[OW_PLANES][3]; /* for 256 of them, which is a tile */
    float fog;      /* 0x13FADD0 */
    int   lamp;     /* a light near by, */
    float far2, bright, weaker;
    int   lit;      /* and whether anything makes a difference to its colours */
} deep;

static double tl_plane(const deep *d, const float *at, int k, int down)
{
    return down ? (double)at[k] + d->below[k] : (double)at[k];
}

/* What a corner of a tile shows of the texture, and how bright */
static void tl_deep_corner(const ow_tiles *t, tile *one, const deep *d, const float *at, int down)
{
    const double z = 1.0 / tl_plane(d, at, OW_PLANE_NEAR, down);
    const uint16_t *list = t->plain;
    float depth = (float)z;
    uint32_t uv[2];
    int k;
    if (!(z >= d->p->nearest))
        depth = d->p->nearest;
    else if (depth > d->p->farthest)
        depth = d->p->farthest;
    for (k = 0; k < 2; k++) uv[k] = tl_round(tl_plane(d, at, OW_PLANE_U + k, down) * depth);
    if (d->lit) {
        float light = (float)((double)depth * d->fog + 4096.0);
        if (light > 8191.0f) light = 8191.0f;
        if (d->lamp) {
            const double a = tl_plane(d, at, OW_PLANE_X, down) * depth, b = tl_plane(d, at, OW_PLANE_Y, down) * depth;
            const double c = tl_plane(d, at, OW_PLANE_Z, down) * depth, away = a * a + b * b + c * c;
            if (!(away >= d->far2)) light = (float)(light - (1.0 - (double)(float)away * d->weaker) * d->bright);
        }
        list += (int32_t)(tl_round(light) & 0x1F00u) - LISTS;
    }
    tl_corner(one, uv[0], uv[1], t->stamp, list);
}

/* Which dots of a tile are drawn now, and which behind a shadow. Returns
 * whether there are any. */
static int tl_deep_tile(ow_tiles *t, tile *one, int shadow, int simple)
{
    uint32_t now[2];
    int h;
    for (h = 0; h < 2; h++) now[h] = one->open[h] & one->inside[h];
    if ((now[0] | now[1]) == 0u) {
        for (h = 0; h < 2; h++) {
            one->now[h]    = 0u;
            one->inside[h] = ALL;
        }
        return 0;
    }
    if (simple) {
        memcpy(one->now, now, sizeof now);
        t->queue[t->queued++] = one;
        return 1;
    }
    if (((now[0] & one->shade[0]) | (now[1] & one->shade[1])) != 0u) t->behind[t->behinds++] = one;
    for (h = 0; h < 2; h++) one->now[h] = shadow ? now[h] : now[h] & ~one->shade[h];
    if ((one->now[0] | one->now[1]) != 0u) t->queue[t->queued++] = one;
    return 1;
}

/* 0x4FC22C, 0x4FC9EC, 0x4FCF3C: a texture with its depth */
static void tl_deep(ow_tiles *t, const ow_poly *p)
{
    const int clear = (p->flags & OW_POLY_CLEAR) != 0u, shadow = (p->flags & OW_POLY_SHADOW) != 0u;
    const float scale = (float)(1u << t->shift);
    int32_t y, first, last, i;
    int k, simple;
    deep d;
    memset(&d, 0, sizeof d);
    d.p    = p;
    d.lit  = !(shadow || (clear && (p->flags & OW_POLY_LAMP) == 0u));
    d.fog  = clear ? 0.0f : (float)(4096.0 / p->range);
    d.lamp = d.lit && (p->flags & OW_POLY_LAMP) != 0u && p->lamp >= 0 && p->lamp < t->lamp_count;
    if (d.lamp) {
        const ow_tiles_lamp *lamp = &t->lamps[p->lamp];
        d.far2   = (float)((double)lamp->reach * lamp->reach);
        d.bright = lamp->bright;
        d.weaker = lamp->weaker;
    }
    /* 0x4FA44F: without shadows or special lighting, the original
     * still computes fog but never inspects the shadow masks. */
    simple = d.lit && t->reduction == 2 && (p->flags & 0x4080u) == 0u;
    for (k = 0; k < OW_PLANES; k++) {
        const float by = k == OW_PLANE_V ? scale : 1.0f;
        for (i = 0; i < 3; i++) d.a[k][i] = (float)((double)by * p->plane[k][i]);
        d.right[k] = (float)((double)(float)(256.0 * by) * p->plane[k][1]);
        d.below[k] = (float)((double)(float)(256.0 * by) * p->plane[k][2]);
    }
    for (y = t->top; y <= t->bottom; y++) {
        float at[OW_PLANES];
        double dx, dy;
        if (!tl_row(t, y, d.lit && !simple, &first, &last)) continue;
        dx = (double)(int32_t)((uint32_t)(first - y * ACROSS) << 8) - p->from[0];
        dy = (double)(int32_t)((uint32_t)y << 8) - p->from[1];
        at[OW_PLANE_NEAR] = (float)((dy * d.a[OW_PLANE_NEAR][2] + dx * d.a[OW_PLANE_NEAR][1]) + d.a[OW_PLANE_NEAR][0]);
        /* Only 0x4FC22C stores and reloads dx between depth and UV
         * (0x4FC36D, 0x4FC39E). The other two keep it in the x87. */
        if (d.lit && !simple) dx = (float)dx;
        for (k = 0; k < OW_PLANE_NEAR; k++) at[k] = (float)((dy * d.a[k][2] + dx * d.a[k][1]) + d.a[k][0]);
        for (i = first; i <= last; i++) {
            tile *one = &t->tiles[i];
            const int some = tl_deep_tile(t, one, shadow, simple);
            if (some) {
                if (one->stamp != t->stamp) tl_deep_corner(t, one, &d, at, 0);
                tl_deep_corner(t, one + ACROSS, &d, at, 1);
            }
            for (k = 0; k < OW_PLANES; k++) at[k] = (float)((double)at[k] + d.right[k]);
            if (some && one[1].stamp != t->stamp) tl_deep_corner(t, one + 1, &d, at, 0);
        }
    }
    if (shadow && t->queued != 0) {
        tl_shade(t);
        return;
    }
    if (t->behinds != 0) tl_behind(t);
    tl_texture(t);
}

/* 0x4FDF0C: a line, one dot wide, with both of its ends */
static void tl_line(ow_tiles *t, int32_t x, int32_t y, int32_t end_x, int32_t end_y, uint16_t colour)
{
    const int32_t dx = end_x - x, dy = end_y - y, ax = abs(dx), ay = abs(dy), sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
    const int vertical = ax <= ay;
    const int32_t major = vertical ? ay : ax, minor = vertical ? ax : ay;
    int32_t error = minor - major / 2;
    for (;;) {
        if (x >= t->dots[0] && x <= t->dots[1] && y >= t->dots[2] && y <= t->dots[3]) {
            uint32_t *open = &t->tiles[(y / DOTS + 2) * ACROSS + x / DOTS + 2].open[y % DOTS / 4];
            const uint32_t bit = 1u << (y % 4 * 8 + x % DOTS);
            if ((*open & bit) != 0u) {
                t->picture[(ptrdiff_t)y * t->pitch + x] = colour;
                *open &= ~bit;
            }
        }
        if (vertical ? y == end_y : x == end_x) return;
        if (error > 0) {
            error -= major;
            if (vertical) x += sx;
            else y += sy;
        }
        error += minor;
        if (vertical) y += sy;
        else x += sx;
    }
}

/* ---- all together --------------------------------------------------------- */

ow_tiles *ow_tiles_new(void)
{
    ow_tiles *t = (ow_tiles *)calloc(1u, sizeof *t);
    int32_t i;
    if (t == NULL) return NULL;
    tl_make_masks(t->masks);
    for (i = 0; i < TILES; i++) {
        t->tiles[i].inside[0] = t->tiles[i].inside[1] = ALL;
        t->tiles[i].stamp = ALL;
    }
    return t;
}

void ow_tiles_free(ow_tiles *t) { free(t); }

static int32_t tl_tile_of(int32_t dot) { return tl_sar((uint32_t)dot << 5, 8u) + 2; }

static int tl_in_view(const ow_tiles *t, int32_t x, int32_t y)
{
    return y >= t->view[0] && y <= t->view[1] && x >= t->view[2] && x <= t->view[3];
}

void ow_tiles_begin(ow_tiles *t, uint16_t *picture, int32_t pitch, int32_t width, int32_t height,
                    int32_t left, int32_t right, int32_t top, int32_t bottom)
{
    const uint32_t odd = (uint32_t)width & 7u, over = (uint32_t)height & 7u;
    const uint32_t side = odd != 0u ? ((1u << odd) - 1u) * 0x01010101u : ALL;
    int32_t x, y;
    int r;
    t->picture = picture;
    t->pitch   = pitch;
    t->height  = height;
    t->extra_column = -1;
    t->dots[0] = left;
    t->dots[1] = right < width ? right : width - 1;
    t->dots[2] = top;
    t->dots[3] = bottom < height ? bottom : height - 1;
    t->view[0] = tl_tile_of(top);
    t->view[1] = tl_tile_of(t->dots[3]);
    t->view[2] = tl_tile_of(left);
    t->view[3] = tl_tile_of(t->dots[1]);
    for (y = 0; y < DOWN; y++)
        for (x = 0; x < ACROSS; x++) {
            tile *one   = &t->tiles[y * ACROSS + x];
            const int in = tl_in_view(t, x, y);
            t->in_view[y * ACROSS + x] = (uint8_t)in;
            if (!in) continue;
            /* An edge can reach beyond the span that consumed its masks.
             * Independent captures need fresh edges as well as fresh coverage. */
            one->inside[0] = one->inside[1] = ALL;
            one->open[0]  = one->open[1] = x == t->view[3] ? side : ALL;
            one->shade[0] = one->shade[1] = 0u;
            for (r = 0; y == t->view[1] && over != 0u && r < DOTS; r++)
                if ((uint32_t)r >= over) one->open[r / 4] &= ~(255u << (r % 4 * 8));
        }
}

/* 0x4F9D30 adds the view number once more to the edge flags pointer.
 * Slot 1 ends at width - 1, slot 2 at width inclusive (0x4F9B24). With
 * 640 dots, neither masks the rightmost tile. The span and open bits
 * still include it, so the texture fills the whole tile at a join. */
void ow_tiles_begin_panel(ow_tiles *t, uint16_t *picture, int32_t width, int32_t height, int overlay)
{
    const int slot = overlay ? 2 : 1;
    const int32_t last = tl_tile_of(overlay ? width : width - 1) - slot;
    int32_t x, y;
    ow_tiles_begin(t, picture, width, width, height, 0, width - 1, 0, height - 1);
    for (y = t->view[0]; y <= t->view[1]; y++)
        for (x = last + 1; x <= t->view[3]; x++)
            t->in_view[y * ACROSS + x] = 0;
    /* At a whole tile boundary slot 2 admits the next column into
     * the span. Its +0x24 offsets are all zero (0x4F9B24, 0x511980).
     * Its pixels land in the top left tile without closing that tile.
     * Only enable this where the destination holds a whole tile. */
    if (overlay && width >= DOTS && height >= DOTS && width % DOTS == 0 && t->view[3] < ACROSS - 2) {
        t->extra_column = ++t->view[3];
        for (y = t->view[0]; y <= t->view[1]; y++) {
            tile *one = &t->tiles[y * ACROSS + t->extra_column];
            one->inside[0] = one->inside[1] = ALL;
            one->open[0] = one->open[1] = ALL;
            one->shade[0] = one->shade[1] = 0u;
        }
    }
}

/* 0x47AA8B selects slot zero while the 480-line buffer and existing
 * coverage stay in force. Edge tests include the rightmost tile again.
 * Lines stop at bottom, spans may still reach the end of its tile. */
void ow_tiles_scene(ow_tiles *t, int32_t bottom)
{
    int32_t x, y;
    if (bottom < t->dots[3]) t->dots[3] = bottom;
    t->view[1] = tl_tile_of(t->dots[3]);
    t->view[3] = tl_tile_of(t->dots[1]);
    t->extra_column = -1;
    for (y = 0; y < DOWN; y++)
        for (x = 0; x < ACROSS; x++)
            t->in_view[y * ACROSS + x] = (uint8_t)tl_in_view(t, x, y);
}

int ow_tiles_is_open(const ow_tiles *t, int32_t x, int32_t y)
{
    const tile *one = &t->tiles[tl_tile_of(y) * ACROSS + tl_tile_of(x)];
    return (int)(one->open[(y & 7) >> 2] >> ((y & 3) * 8 + (x & 7)) & 1u);
}

void ow_tiles_use(ow_tiles *t, const ow_tiles_texture *textures, int32_t texture_count,
                  const ow_tiles_lamp *lamps, int32_t lamp_count)
{
    t->textures      = textures;
    t->texture_count = texture_count;
    t->lamps         = lamps;
    t->lamp_count    = lamp_count;
}

void ow_tiles_reduction(ow_tiles *t, int reduction)
{
    t->reduction = reduction;
}

void ow_tiles_draw(ow_tiles *t, const ow_poly *p)
{
    t->queued = t->behinds = 0;
    t->stamp++;
    if (p->count == 2) {
        tl_line(t, tl_sar((uint32_t)p->corners[0][0], 5u) - 16, tl_sar((uint32_t)p->corners[0][1], 5u) - 16,
                tl_sar((uint32_t)p->corners[1][0], 5u) - 16, tl_sar((uint32_t)p->corners[1][1], 5u) - 16, p->colour);
        return;
    }
    if (p->count < 3 || p->count > OW_POLY_CORNERS || !tl_edges(t, p->corners, p->count)) return;
    if ((p->flags & OW_POLY_TEXTURED) == 0u) {
        tl_flat(t, p->colour);
    } else if (tl_use_texture(t, p->texture)) {
        t->keyed = (p->flags & OW_POLY_KEYED) != 0u;
        if ((p->flags & OW_POLY_DEEP) != 0u)
            tl_deep(t, p);
        else
            tl_affine(t, p);
    }
}
