/* OpenOutwars: from the meshes that are in view to polygons in the picture.
 * See ow_mesh.h for the original's routines; src/hook/render.c has them
 * transcribed one by one.
 *
 * What the original keeps in memory has 24 bits, and what stays in its
 * processor 53. Here the first is a float and the second a double. */
#include "standalone/ow_mesh.h"

#include "standalone/ow_collide.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

/* What some meshes are (+2) */
enum {
    WATER       = 0x1C84, /* its picture moves in waves */
    WAVES       = 0x1C88,
    FLOWS       = 0x1C89, /* two corners of the picture move */
    BEAM_SHAKES = 0x1C8C,
    BEAM_BENDS  = 0x1C8D,
    DARK        = 0x1CB6  /* it makes what is behind it darker */
};

enum { CORNERS = 7, PLANES = 6, POOL = CORNERS + 2 * PLANES };

#define FAR_AWAY 1.0e6f /* beyond all fog */

typedef struct corner {
    float p[3];  /* from the eye: to the right, down and away */
    float uv[2]; /* in the texture, 4096 for a dot */
    float at[2]; /* in the picture */
    float near;  /* one by how far away it is */
} corner;

/* A polygon on its way (0x1291D20) */
typedef struct work {
    const ow_mesh_frame *f;
    const ow_mesh_seen  *mesh;
    const ow_mesh_owner *owner;
    const uint8_t       *raw, *corners, *poly;
    uint32_t             size;
    uint16_t             kind;
    float                basis[9];  /* of the mesh, and where it is */
    float                from[3];
    float                unit;      /* +0x54 */
    corner               pool[POOL];
    corner              *list[POOL];
    int                  count, used, cut;
    uint32_t             flags;
    float                nearest, farthest; /* +0x70, +0x5C */
    float                range;             /* +0x60 */
    int32_t              lamp;
    int32_t              textures; /* the number of the file's first one */
    int32_t              texture;
    uint32_t             colour;
    int                  through; /* +0x78: a card lets what is behind it through, */
    int                  mode;    /* +0xB8: in this way */
} work;

/* ---- the file ------------------------------------------------------------- */

static uint32_t mh_u32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t mh_u16(const uint8_t *p)
{
    return (uint16_t)(p[0] | p[1] << 8);
}

static int32_t mh_i16(const uint8_t *p)
{
    return (int16_t)mh_u16(p);
}

/* What an address in the file stands for, or NULL if so many bytes from it are not in it */
static const uint8_t *mh_follow(const ow_mesh_model *m, const uint8_t *p, uint32_t bytes)
{
    const uint32_t to = (mh_u32(p) - m->base) & ~3u;
    return to <= m->size && m->size - to >= bytes ? m->raw + to : NULL;
}

/* The polygon's corner: three short numbers, eight bytes each */
static const uint8_t *mh_corner(const work *w, int i)
{
    const ptrdiff_t at = w->corners - w->raw + (ptrdiff_t)mh_i16(w->poly + 4 + i * 2) * 8;
    return at >= 0 && at + 6 <= (ptrdiff_t)w->size ? w->raw + at : NULL;
}

/* ---- where things are ----------------------------------------------------- */

static void mh_turn(const float m[9], double x, double y, double z, float out[3])
{
    int i;
    for (i = 0; i < 3; i++) out[i] = (float)((x * m[i * 3] + y * m[i * 3 + 1]) + z * m[i * 3 + 2]);
}

static void mh_seen(const work *w, int32_t x, int32_t y, int32_t z, float out[3])
{
    mh_turn(w->basis, (double)x + w->from[0], (double)y + w->from[1], (double)z + w->from[2], out);
}

static void mh_project(const ow_mesh_frame *f, corner *c)
{
    int i;
    if (c->p[2] == 0.0f) c->p[2] = 1.0f;
    c->near = (float)(1.0 / c->p[2]);
    for (i = 0; i < 2; i++) c->at[i] = (float)((double)c->p[i] * f->scale[i] * c->near + f->centre[i]);
}

/* 0x4D7270: where the light from above the eye throws the corner. No shadow
 * falls on what looks away from it. */
static int mh_shadow(const work *w, const uint8_t *from, float out[3])
{
    static const int32_t FORWARD[3] = {0, 0, 4095};
    const ow_mesh_frame *f = w->f;
    const double shorter[3] = {(float)(1.0 / f->longer[0]), (float)(1.0 / f->longer[1]), 1.0};
    float normal[3], way[3], feet[3], p[3];
    double wide[3], steep[3], h;
    int32_t v[3], turned[3];
    int i;
    mh_turn(w->basis, mh_i16(w->poly + 0x0C), mh_i16(w->poly + 0x0E), mh_i16(w->poly + 0x10), normal);
    ow_col_mat3_mul_vec(f->turned, FORWARD, turned);
    for (i = 0; i < 3; i++) {
        normal[i] = (float)(normal[i] * shorter[i]);
        wide[i] = turned[i] * shorter[i];
        way[i] = (float)wide[i];
        v[i] = (int32_t)((uint32_t)w->owner->at[i] + (uint32_t)f->at[i]);
    }
    if (wide[1] * normal[1] + wide[0] * normal[0] + wide[2] * normal[2] <= 0.0) return 0;
    ow_col_mat3_mul_vec(f->turned, v, turned);
    for (i = 0; i < 3; i++) {
        feet[i] = (float)(turned[i] * shorter[i]);
        steep[i] = way[i] / 4096.0;
    }
    if (!((double)way[1] * feet[1] + (double)way[0] * feet[0] + (double)way[2] * feet[2] < 0.0)) return 0;
    mh_seen(w, mh_i16(from), mh_i16(from + 2), mh_i16(from + 4), p);
    for (i = 0; i < 2; i++) p[i] = (float)(p[i] * shorter[i]);
    h = (p[1] - 8.0 * feet[1]) * steep[1] + (p[0] - 8.0 * feet[0]) * steep[0] + (p[2] - 8.0 * feet[2]) * steep[2];
    for (i = 0; i < 3; i++) out[i] = (float)(p[i] - steep[i] * h);
    for (i = 0; i < 2; i++) out[i] = (float)((double)out[i] * f->longer[i]);
    return 1;
}

/* ---- sprites -------------------------------------------------------------- */

static double mh_sin(int32_t angle)
{
    return ow_col_sin_4c51c4(angle & 0xFFF);
}

/* 0x4D6E10: around the first corner, so wide and so high to each side */
static int mh_point(work *w, int32_t wide, int32_t high)
{
    corner *c = w->pool;
    const double k = w->unit;
    float half[2], full[2];
    double left;
    int i;
    half[0] = (float)((double)wide * w->f->longer[0] * k);
    half[1] = (float)((double)high * w->f->longer[1] * k);
    for (i = 0; i < 3; i++) c[0].p[i] = (float)(k * c[0].p[i]);
    w->nearest = w->farthest = c[0].p[2];
    if (w->farthest <= 1.0f) return 0;
    left = (double)c[0].p[0] - half[0];
    for (i = 0; i < 2; i++) full[i] = (float)(2.0 * half[i]);
    c[0].p[0] = (float)left;
    c[0].p[1] = (float)((double)c[0].p[1] - half[1]);
    c[1].p[0] = (float)(left + full[0]);
    c[1].p[1] = c[0].p[1];
    c[2].p[0] = (float)((double)c[0].p[0] + full[0]);
    c[2].p[1] = c[3].p[1] = (float)((double)c[0].p[1] + full[1]);
    c[3].p[0] = c[0].p[0];
    for (i = 1; i < 4; i++) c[i].p[2] = c[0].p[2];
    w->flags = (w->flags | OW_POLY_SPRITE) & ~OW_POLY_DEEP;
    return 1;
}

/* A beam's end: up or down from the corner, and in some it swings */
static void mh_beam_end(const work *w, const uint8_t *from, int32_t high, float out[3])
{
    int32_t v[3], i;
    for (i = 0; i < 3; i++) v[i] = mh_i16(from + i * 2);
    v[2] = (int16_t)(v[2] + high);
    for (i = 0; i < 2 && w->kind == BEAM_BENDS; i++)
        v[i] = (int16_t)(v[i] + (int32_t)floor(mh_sin(v[2] * 32 + w->f->waves[i]) / 512.0));
    mh_seen(w, v[0], v[1], v[2], out);
}

/* 0x4D6F40: from one end to the other, so wide to each side */
static int mh_segment(work *w, float end[2][3], int32_t half)
{
    corner *c = w->pool;
    const double k = w->unit;
    float delta[3], normal[3], length, factor;
    double wide[3];
    int32_t i, j, h;
    i = end[0][2] > end[1][2];
    w->farthest = (float)(k * end[1 - i][2]);
    if (w->farthest <= 1.0f) return 0;
    w->nearest = (float)(k * end[i][2]);
    for (i = 0; i < 3; i++) delta[i] = (float)((double)end[1][i] - end[0][i]);
    for (i = 0; i < 3; i++) {
        j = (i + 1) % 3;
        h = (i + 2) % 3;
        wide[i] = (double)end[0][j] * delta[h] - (double)end[0][h] * delta[j];
        normal[i] = (float)wide[i];
    }
    length = (float)sqrt((wide[1] * normal[1] + wide[0] * normal[0]) + wide[2] * normal[2]);
    if (length == 0.0f) return 0;
    factor = (float)((double)(float)half * w->f->longer[0] / length * k);
    for (i = 0; i < 3; i++) {
        const float a = (float)(k * end[0][i]), b = (float)(k * end[1][i]), n = (float)((double)normal[i] * factor);
        c[0].p[i] = (float)((double)a + n);
        c[1].p[i] = (float)((double)a - n);
        c[2].p[i] = (float)((double)b - n);
        c[3].p[i] = (float)((double)b + n);
    }
    w->flags |= OW_POLY_SPRITE;
    return 1;
}

/* A sprite of a mesh: around one of its corners, or along one */
static int mh_sprite(work *w, int beam)
{
    const uint8_t *from = mh_corner(w, 0);
    corner *c = w->pool;
    float end[2][3];
    if (from == NULL || (!beam && w->owner->shadow)) return 0;
    if (!beam) {
        mh_seen(w, mh_i16(from), mh_i16(from + 2), mh_i16(from + 4), c[0].p);
        return mh_point(w, mh_i16(w->poly + 6), mh_i16(w->poly + 8));
    }
    mh_beam_end(w, from, mh_i16(w->poly + 8), end[0]);
    mh_beam_end(w, from, -mh_i16(w->poly + 8), end[1]);
    if (!mh_segment(w, end, mh_i16(w->poly + 6))) return 0;
    if (w->kind == BEAM_SHAKES) {
        c[0].p[0] = (float)(c[0].p[0] + mh_sin(mh_i16(from) * 32 + w->f->waves[0]) * 0.00010986328125);
        c[1].p[0] = (float)(c[1].p[0] + mh_sin(mh_i16(from + 2) * 32 + w->f->waves[1]) * 0.00013427734375);
    }
    return 1;
}

/* ---- polygons ------------------------------------------------------------- */

/* Whether the eye is behind it */
static int mh_looks_away(const work *w, const uint8_t *from)
{
    int64_t sum = 0;
    int i;
    for (i = 0; i < 3; i++)
        sum += (int64_t)mh_i16(w->poly + 0x0C + i * 2)
             * (int32_t)((uint32_t)w->mesh->at[i] + (uint32_t)mh_i16(from + i * 2));
    return sum >= 0;
}

static int mh_corners(work *w, int count)
{
    const double k = w->unit;
    int i, j;
    w->farthest = 0.0f;
    w->nearest = 32767.0f;
    for (i = 0; i < count; i++) {
        const uint8_t *from = mh_corner(w, i);
        corner *c = &w->pool[i];
        if (from == NULL) return 0;
        if (!w->owner->shadow) mh_seen(w, mh_i16(from), mh_i16(from + 2), mh_i16(from + 4), c->p);
        else if (!mh_shadow(w, from, c->p)) return 0;
        for (j = 0; j < 3; j++) c->p[j] = (float)(c->p[j] * k);
        if (c->p[2] < w->nearest) w->nearest = c->p[2];
        if (c->p[2] > w->farthest) w->farthest = c->p[2];
    }
    return w->farthest > 1.0f;
}

/* 0x4D77AC, 0x4D7504: the picture on it moves */
static void mh_waves(work *w, int count)
{
    static const double WIDE[4] = {2.6, 4.3, 3.0, 3.8};
    static const int32_t OFTEN[4] = {17, 9, 7, 23};
    const int32_t *wave = w->f->waves;
    int i, first;
    if (w->kind == WATER || w->kind == WAVES) {
        for (i = 0; i < count; i++) {
            const uint8_t *from = mh_corner(w, i);
            const int32_t x = mh_i16(from), y = mh_i16(from + 2);
            float *uv = w->pool[i].uv;
            uv[0] = (float)(uv[0] + mh_sin(x * OFTEN[0] + wave[0]) * WIDE[0] * 0.5);
            uv[0] = (float)(uv[0] + mh_sin(y * OFTEN[1] + wave[1]) * WIDE[1] * 0.5);
            uv[1] = (float)(uv[1] + mh_sin(x * OFTEN[2] + wave[1]) * WIDE[2] * 0.5);
            uv[1] = (float)(uv[1] + mh_sin(y * OFTEN[3] + wave[0]) * WIDE[3] * 0.5);
        }
    } else if (w->kind == FLOWS) {
        first = w->pool[0].uv[1] == 2048.0f || w->pool[1].uv[1] == 2048.0f ? 0 : 2;
        for (i = 0; i < 4 && first + (i & 1) < count; i++) {
            float *uv = &w->pool[first + (i & 1)].uv[i / 2];
            const int32_t at = mh_i16(mh_corner(w, first + (i & 1)) + i / 2 * 2);
            *uv = (float)(*uv + (mh_sin(at * OFTEN[i] + wave[0]) * WIDE[i] - 16384.0));
        }
    }
}

/* ---- the edges of the picture --------------------------------------------- */

/* 0x4D5BD4: what is on the right side of a plane. A corner on the plane stays,
 * and makes no other one. */
static int mh_clip(work *w, int plane)
{
    corner *from[POOL], *last;
    float before, here, part;
    const int count = w->count;
    int i, j;
    memcpy(from, w->list, sizeof from);
    w->count = 0;
    if (count <= 0) return 0;
    last = from[count - 1];
    /* The view used by collection stays fixed. Only clipping for a wider
     * presentation may look further to either side of the eye. */
    const double extent = w->f->clip_extents && plane >= 1 && plane <= 4
                        ? (double)w->f->clip_extents[(plane - 1) / 2] : 1.0;
#define SIDE(c) \
    (plane == 0 ? (float)((double)(c)->p[2] - 0.1f) : \
     plane == 5 ? (float)((double)w->f->end - (c)->p[2]) : \
     (plane & 1) != 0 ? (float)(extent * (c)->p[2] - (c)->p[plane / 2]) : \
                        (float)(extent * (c)->p[2] + (c)->p[plane / 2 - 1]))
    before = SIDE(last);
    for (i = 0; i < count; i++) {
        corner *c = from[i];
        here = SIDE(c);
        if ((before < 0.0f && here > 0.0f) || (before > 0.0f && here < 0.0f)) {
            corner *in = before < 0.0f ? c : last, *out = before < 0.0f ? last : c, *made;
            if (w->used >= POOL || w->count >= POOL) return 0;
            made = &w->pool[w->used++];
            part = before < 0.0f ? (float)(here / ((double)here - before)) : (float)(before / ((double)before - here));
            for (j = 0; j < 3; j++) made->p[j] = (float)(((double)out->p[j] - in->p[j]) * part + in->p[j]);
            if (w->f->clip_extents || w->f->hard)
                for (j = 0; j < 2; j++)
                    made->uv[j] = (float)(((double)out->uv[j] - in->uv[j]) * part + in->uv[j]);
            w->list[w->count++] = made;
            w->cut = 1;
        }
        if (!(here < 0.0f)) {
            if (w->count >= POOL) return 0;
            w->list[w->count++] = c;
        }
        last = c;
        before = here;
    }
#undef SIDE
    return w->count >= 3;
}

/* ---- light and fog -------------------------------------------------------- */

/* 0x4D6884: a bounded one that reaches a corner, or the one that is nearest to
 * any. The original has a kind that shines the same way everywhere as well, but
 * nobody makes one (0x4E70A0). */
static void mh_lamps(work *w)
{
    float best = FAR_AWAY;
    int i, j, k;
    for (i = 0; i < OW_MESH_LAMPS; i++) {
        const ow_mesh_lamp *l = &w->f->lamps[i];
        for (j = 0; j < w->count && l->on; j++) {
            double d[3];
            float far;
            int alone;
            for (k = 0; k < 3; k++) d[k] = (double)w->list[j]->p[k] - l->at[k];
            far = (float)(d[0] * (float)d[0] + d[1] * (float)d[1] + d[2] * (float)d[2]);
            alone = l->bounded && (double)l->shine.reach * l->shine.reach > far;
            if (alone || far < best) {
                w->flags |= OW_POLY_LAMP;
                w->lamp = i;
                best = far;
            }
            if (alone) return;
        }
    }
}

/* 0x4E8000: a colour in the picture */
static uint16_t mh_565(uint32_t rgb)
{
    return (uint16_t)((rgb >> 8 & 0xF800u) | (rgb >> 5 & 0x7E0u) | (rgb >> 3 & 31u));
}

/* 0x4D9084: on the way from one colour to another */
static uint32_t mh_between(uint32_t from, uint32_t to, float part)
{
    uint32_t out = 0u;
    int shift;
    for (shift = 0; shift < 24; shift += 8) {
        const float a = (float)(from >> shift & 255u), b = (float)(to >> shift & 255u);
        out |= ((uint32_t)lrint(a + ((double)b - a) * part) & 255u) << shift;
    }
    return out;
}

/* How thick the fog is for this one. What it hides has its colour alone. */
static void mh_fog(work *w)
{
    const ow_mesh_frame *f = w->f;
    const uint32_t thin = mh_u32(w->poly + 0x14) >> 1 & 63u;
    if (w->owner->sky || !f->foggy || (w->owner->fog == 0 && thin == 63u)) {
        w->range = FAR_AWAY;
        w->flags |= OW_POLY_CLEAR;
    } else if (w->owner->fog != 0) {
        w->range = (float)((double)f->fog / w->owner->fog);
    } else {
        w->range = (float)((double)thin * f->fog * 0.25);
        if ((w->flags & OW_POLY_TEXTURED) == 0u) {
            w->colour = w->nearest >= w->range ? f->fog_colour
                      : mh_between(w->colour, f->fog_colour, (float)((double)w->nearest / w->range));
        } else if (w->nearest > w->range) {
            w->colour = f->fog_colour;
            w->flags &= ~(OW_POLY_TEXTURED | OW_POLY_DEEP);
        }
    }
}

/* ---- what is drawn -------------------------------------------------------- */

/* 0x4D5DD0: exact to 1,024, and rougher and rougher behind that */
static uint16_t mh_depth(int32_t depth, int given, int32_t behind)
{
    if (given) return (uint16_t)(depth >= 0xFFF ? 0xFFE : depth >= 1 ? depth : 1);
    if (depth < 0x400) {
        if (depth > 0) {
            depth = (int32_t)((uint32_t)depth + (uint32_t)behind);
            if (depth < 1) depth = 1;
        }
    } else if (depth < 0x1000) depth = ((depth - 0x400) >> 2) + 0x400;
    else if (depth < 0x4000) depth = ((depth - 0x1000) >> 3) + 0x700;
    else depth = ((depth - 0x4000) >> 5) + 0xD00;
    return (uint16_t)(depth >= 0xFFF ? 0xFFE : depth < 0 ? 0 : depth);
}

/* 0x4D5E70: what goes on evenly over the picture, from the values at the
 * polygon's first three corners. Some of the sums lose bits on the way. */
typedef struct slope { double x[2], y[2], by; } slope;

static double mh_24(double v)
{
    return (float)v;
}

static void mh_plane(ow_poly *p, const slope *s, int plane, double a, double b, double c)
{
    double first, second, x, y;
    if (plane >= OW_PLANE_X && plane <= OW_PLANE_Z) {
        if (plane == OW_PLANE_X) a = mh_24(a);
        b = mh_24(b);
        c = mh_24(c);
    }
    first = a - c;
    second = b - c;
    if (plane == OW_PLANE_X) second = mh_24(second);
    x = plane == OW_PLANE_Y ? mh_24(first) : first;
    y = plane == OW_PLANE_V || plane == OW_PLANE_Y || plane == OW_PLANE_Z ? mh_24(second) : second;
    p->plane[plane][0] = (float)a;
    p->plane[plane][1] = (float)((second * s->y[0] - x * s->y[1]) * s->by);
    p->plane[plane][2] = (float)((first * s->x[1] - y * s->x[0]) * s->by);
}

static void mh_planes(const work *w, ow_poly *p)
{
    const corner *c = w->pool;
    slope s;
    double v[3];
    int i, j;
    for (i = 0; i < 2; i++) {
        s.x[i] = mh_24((double)c[i].at[0] - c[2].at[0]);
        s.y[i] = mh_24((double)c[i].at[1] - c[2].at[1]);
        p->from[i] = (float)((double)c[0].at[i] - 16.0);
    }
    s.by = mh_24(1.0 / (s.x[1] * s.y[0] - s.x[0] * s.y[1]));
    mh_plane(p, &s, OW_PLANE_NEAR, c[0].near, c[1].near, c[2].near);
    for (j = 0; j < 2 && (w->flags & OW_POLY_TEXTURED) != 0u; j++) {
        for (i = 0; i < 3; i++) v[i] = (double)c[i].uv[j] * c[i].near;
        mh_plane(p, &s, OW_PLANE_U + j, v[0], v[1], v[2]);
    }
    for (j = 0; j < 3 && (w->flags & OW_POLY_LAMP) != 0u; j++) {
        for (i = 0; i < 3; i++) v[i] = ((double)c[i].p[j] - w->f->lamps[w->lamp].at[j]) * c[i].near;
        mh_plane(p, &s, OW_PLANE_X + j, v[0], v[1], v[2]);
    }
}

static int32_t mh_whole(float v)
{
    return v >= -2147483648.0f && v < 2147483648.0f ? (int32_t)lrint(v) : INT32_MIN;
}

/* 0x4D638C */
static void mh_poly(const work *w, ow_poly *p)
{
    int i, j;
    memset(p, 0, sizeof *p);
    p->flags = w->flags;
    p->count = w->count;
    p->texture = w->texture;
    p->lamp = w->lamp;
    p->colour = mh_565(w->colour);
    p->range = w->range;
    p->nearest = (float)(w->nearest * 0.8);
    p->farthest = (float)(w->farthest * 1.2);
    if ((w->flags & OW_POLY_TEXTURED) != 0u && (w->flags & OW_POLY_DEEP) != 0u) {
        mh_planes(w, p);
    } else if ((w->flags & OW_POLY_TEXTURED) != 0u) {
        float level = (float)(4096.0 / w->range * w->nearest);
        p->level = mh_whole(level);
        p->level = (p->level < 0 ? 0 : p->level > 4095 ? 4095 : p->level) & 0x1F00;
        for (i = 0; i < 3; i++)
            for (j = 0; j < 2; j++) {
                p->uv[i][j] = mh_whole(w->pool[i].uv[j]);
                p->at[i][j] = mh_whole(w->pool[i].at[j]);
            }
    }
    for (i = 0; i < w->count; i++)
        for (j = 0; j < 2; j++) p->corners[i][j] = mh_whole(w->list[i]->at[j]) | 1;
}

static int mh_room(ow_mesh_list *l)
{
    const uint32_t room = l->room != 0u ? l->room * 2u : 1024u;
    ow_poly *polys;
    uint16_t *depths;
    if (l->count < l->room) return 1;
    if ((polys = realloc(l->polys, room * sizeof *polys)) == NULL) return 0;
    l->polys = polys;
    if ((depths = realloc(l->depths, room * sizeof *depths)) == NULL) return 0;
    l->depths = depths;
    l->room = room;
    return 1;
}

/* So many corners' places in the texture */
static void mh_uv(work *w, const uint8_t *uv, int count)
{
    int i, j;
    for (i = 0; i < count; i++)
        for (j = 0; j < 2; j++)
            w->pool[i].uv[j] = (float)(int32_t)(((uint32_t)mh_u16(uv + i * 4 + j * 2) << 12) + 0x800u);
}

/* The texture, by its number in the frame's table. 0: there is none. */
static int mh_textured(work *w, uint32_t number)
{
    const ow_mesh_texture *t;
    w->texture = (int32_t)(number & 0x1FFu);
    if (w->f->textures == NULL || w->texture >= w->f->texture_count) return 0;
    t = &w->f->textures[w->texture];
    if (t->picture.dots == NULL) return 0;
    w->flags |= OW_POLY_TEXTURED | (t->keyed ? OW_POLY_KEYED : 0u);
    return 1;
}

/* The corners that the edges of the picture and of the view leave of it */
static int mh_cut(work *w, int count, int planes)
{
    int i;
    for (i = 0; i < count; i++) w->list[i] = &w->pool[i];
    w->count = w->used = count;
    w->cut = 0;
    for (i = 0; i < planes; i++)
        if (!mh_clip(w, i)) return 0;
    return 1;
}

/* 0x4D7950: the same for a card. The program has its display's size less a
 * tenth of a dot as the edge, and lets a texture with holes begin and end in
 * the middle of its first and last dots, so that nothing of the other side
 * comes in where the card mixes them. */
static void mh_hard(const work *w, ow_hard_poly *p)
{
    static const float EDGE[2] = {639.9f, 479.9f};
    const ow_mesh_texture *t = (w->flags & OW_POLY_TEXTURED) != 0u ? &w->f->textures[w->texture] : NULL;
    float scale[2] = {0.0f, 0.0f}, bias[2] = {0.0f, 0.0f};
    int i, j;
    p->count = w->count;
    p->texture = t != NULL ? w->texture : -1;
    p->foggy = (w->flags & OW_POLY_CLEAR) == 0u;
    p->mode = (uint8_t)(w->through ? w->mode : t != NULL && t->keyed ? OW_HARD_HOLES : OW_HARD_SOLID);
    for (j = 0; j < 2 && t != NULL; j++) {
        const double size = j != 0 ? t->picture.height : t->picture.width;
        if (t->keyed && !t->rough) {
            const double by = 1.0 / size;
            bias[j] = (float)(0.5 * by);
            scale[j] = (float)((size - 1.0) * by / (size * 4096.0));
        } else {
            scale[j] = (float)(1.0 / (size * 4096.0));
        }
    }
    for (i = 0; i < w->count; i++) {
        const corner *c = w->list[i];
        ow_hard_corner *out = &p->corners[i];
        float at[2], clear;
        for (j = 0; j < 2; j++) {
            /* 0x4C576C, 0x4C56B0: whole dots here, and for the software renderer 32nds with an edge */
            const double wide = (w->f->scale[j] + 0.5) / 32.0, middle = (w->f->centre[j] - 512.0) / 32.0;
            at[j] = (float)((double)c->p[j] * wide * c->near + middle);
            if (at[j] < 0.0f) at[j] = 0.0f;
            if (at[j] > EDGE[j]) at[j] = EDGE[j];
            out->uv[j] = t != NULL ? (float)((double)c->uv[j] * scale[j] + bias[j]) : 0.0f;
        }
        out->x = at[0];
        out->y = at[1];
        out->z = c->p[2];
        out->rhw = c->near;
        clear = (float)(255.0 - (double)c->p[2] * 255.0 / w->range);
        out->clear = !p->foggy || clear > 255.0f ? 0xFF000000u : clear > 0.0f ? (uint32_t)(int32_t)clear << 24 : 0u;
        out->colour = (w->flags & OW_POLY_SHADOW) != 0u ? 0x3C000000u
                    : t != NULL ? (w->through ? 0xC0FFFFFFu : 0xFFFFFFFFu)
                                : w->colour | (w->through ? 0x80000000u : 0xFF000000u);
    }
}

/* So many as there are polygons */
static int mh_more(void **all, uint32_t *room, uint32_t wanted, size_t size)
{
    void *more;
    if (wanted <= *room) return 1;
    more = realloc(*all, wanted * size);
    if (more == NULL) return 0;
    *all = more;
    *room = wanted;
    return 1;
}

/* It goes to the end of the list. 0 without memory. */
static int mh_give(work *w, int32_t depth, int given, ow_mesh_list *list)
{
    int i;
    for (i = 0; i < 3 && w->cut; i++) mh_project(w->f, &w->pool[i]);
    if (w->count > OW_POLY_CORNERS) return 1;
    if (!mh_room(list)) return 0;
    if (w->f->clip_extents) {
        void *faces = list->faces;
        const int good = mh_more(&faces, &list->face_room, list->room, sizeof *list->faces);
        list->faces = faces;
        if (!good) return 0;
        for (i = 0; i < w->count; i++) {
            ow_mesh_vertex *v = &list->faces[list->count].vertices[i];
            memcpy(v->p, w->list[i]->p, sizeof v->p);
            memcpy(v->uv, w->list[i]->uv, sizeof v->uv);
        }
    }
    if (w->f->hard) {
        void *hard = list->hard;
        const int good = mh_more(&hard, &list->hard_room, list->room, sizeof *list->hard);
        list->hard = hard;
        if (!good) return 0;
        mh_hard(w, &list->hard[list->count]);
    }
    list->depths[list->count] = mh_depth(depth, given, list->behind);
    mh_poly(w, &list->polys[list->count++]);
    return 1;
}

/* The mesh's own word for how far away it is */
static int mh_marked(const uint8_t *node, int32_t *depth)
{
    *depth = (int32_t)(mh_u32(node + 0x18) >> 19 & 0xFFFu);
    return (mh_u16(node + 0x1A) & 0x7FF8u) != 0u;
}

/* 0x4D593D. Distant textures at reduced detail are a single colour.
 * The red byte indexes a dot, and its plain palette entry is expanded
 * back into RGB (0x4E813C) before the fog is applied. */
static void mh_distant(work *w)
{
    const ow_tiles_texture *t;
    uint32_t dot, rgb;
    if (!w->f->reduction || w->nearest < (w->f->reduction == 2 ? 5000.0f : 7500.0f)) return;
    t = &w->f->textures[w->texture].picture;
    dot = w->colour >> 16;
    if (!t->plain || dot >= (uint64_t)t->width * t->height) return;
    rgb = t->plain[t->dots[dot]];
    w->colour = (rgb & 0xF800u) << 8 | (rgb & 0x07E0u) << 5 | (rgb & 31u) << 3;
    w->flags &= ~OW_POLY_TEXTURED;
}

/* A polygon of the mesh, or nothing */
static int mh_draw(work *w, uint32_t bytes, ow_mesh_list *list)
{
    const uint8_t *poly = w->poly, *from;
    const uint32_t command = mh_u32(poly + 0x10), seventh = mh_u32(poly + 0x14);
    const uint32_t shape = command >> 16 & 7u, dots = poly[0] & 0x7Fu;
    const uint32_t uv = 0x18u + (command >> 28 & 7u) * 4u, tag = uv + dots * 4u;
    const int count = shape < 2u ? 4 : (int)shape;
    int32_t depth;
    int i, given;

    if (shape == 2u || bytes < 0x1Cu || (from = mh_corner(w, 0)) == NULL) return 1;
    w->flags = OW_POLY_DEEP | (list->clear ? OW_POLY_CLEAR : 0u);
    if (shape > 2u && !w->owner->shadow && mh_looks_away(w, from)) return 1;
    list->behind = (int32_t)((seventh >> 7 & 63u) ^ 32u) - 32 + w->owner->behind;
    if (dots != 0u && (tag + 2u > bytes || uv + (uint32_t)count * 4u > bytes)) return 1;
    if (dots != 0u) mh_uv(w, poly + uv, count);
    if (shape < 2u ? !mh_sprite(w, shape == 1u) : !mh_corners(w, count)) return 1;
    if (shape > 2u && dots != 0u) mh_waves(w, count);
    if (!mh_cut(w, count, w->owner->sky ? PLANES - 1 : PLANES)) return 1;

    /* how far away: the mesh or its owner says so, or it is where its farthest corner is */
    given = mh_marked(w->raw + w->mesh->node, &depth);
    if (!given && (given = w->owner->depth != 0) != 0) depth = w->owner->depth;
    if (!given) {
        w->farthest = 0.0f;
        w->nearest = 32768.0f;
        for (i = 0; i < w->count; i++) {
            if (w->list[i]->p[2] > w->farthest) w->farthest = w->list[i]->p[2];
            if (w->list[i]->p[2] < w->nearest) w->nearest = w->list[i]->p[2];
        }
        depth = mh_whole(w->farthest);
    }

    w->colour = mh_u32(poly + 0x18) & 0xFFFFFFu;
    w->through = poly[0x1B] & 2;
    w->mode = OW_HARD_SOLID;
    if (dots == 0u)
        w->flags &= ~(OW_POLY_TEXTURED | OW_POLY_DEEP);
    else {
        w->mode = mh_u16(poly + tag) >> 12 & 3;
        if (!mh_textured(w, mh_u16(poly + tag) + (uint32_t)w->mesh->model->textures)) return 1;
        mh_distant(w);
    }
    for (i = 0; i < w->count; i++) mh_project(w->f, w->list[i]);
    mh_fog(w);
    if (w->kind == DARK || w->owner->shadow) w->flags |= OW_POLY_SHADOW;
    if (w->f->reduction == 2 && (w->flags & OW_POLY_SHADOW) != 0u) return 1;
    if (!w->f->reduction && w->f->lit && (w->flags & OW_POLY_TEXTURED) != 0u &&
        w->f->textures[w->texture].lit) mh_lamps(w);
    return mh_give(w, depth, given, list);
}

/* A matrix as it is calculated with, and where what it turns begins */
static void mh_basis(work *w, const int32_t turned[9], const int32_t at[3], int32_t shift)
{
    int i;
    w->unit = (float)(1.0 / (double)(int32_t)(1u << (shift & 31)));
    for (i = 0; i < 9; i++) w->basis[i] = (float)(turned[i] * (1.0 / 4096.0));
    for (i = 0; i < 3; i++) w->from[i] = (float)at[i];
}

/* The mesh's lists. Returns how many polygons it has. */
static uint32_t mh_begin(work *w, const ow_mesh_frame *frame, const ow_mesh_model *m, uint32_t node)
{
    memset(w, 0, sizeof *w);
    if (node > m->size || m->size - node < 0x2Cu) return 0u;
    w->f = frame;
    w->raw = m->raw;
    w->size = m->size;
    w->kind = mh_u16(m->raw + node + 2u);
    w->corners = mh_follow(m, m->raw + node + 4u, 0u);
    w->poly = mh_follow(m, m->raw + node + 0x0Cu, 0u);
    return w->corners != NULL && w->poly != NULL ? mh_u32(m->raw + node + 0x10u) : 0u;
}

/* How long the next one is, or 0 when the file ends in it */
static uint32_t mh_next(const work *w)
{
    const uint32_t rest = (uint32_t)(w->raw + w->size - w->poly);
    const uint32_t bytes = rest >= 4u ? w->poly[2] * 4u : 0u;
    return bytes <= rest ? bytes : 0u;
}

int ow_mesh_draw(const ow_mesh_frame *frame, const ow_mesh_seen *mesh, ow_mesh_list *list)
{
    work w;
    uint32_t left = mh_begin(&w, frame, mesh->model, mesh->node), bytes;
    w.mesh = mesh;
    w.owner = &frame->owners[mesh->owner];
    if (frame->reduction == 2 && (w.owner->sky || w.owner->shadow)) return 1; /* 0x4D505B, 0x4D508C */
    list->clear = w.owner->sky || !frame->foggy;
    mh_basis(&w, frame->turns[mesh->turn], mesh->at, mesh->shift);
    for (; left > 0u && (bytes = mh_next(&w)) != 0u; left--) {
        if (!mh_draw(&w, bytes, list)) return 0;
        w.poly += bytes;
    }
    return 1;
}

void ow_mesh_place(const ow_mesh_frame *frame, const int32_t at[3], float out[3])
{
    work w;
    int i;
    mh_basis(&w, frame->turned, frame->at, OW_MESH_SHIFT);
    mh_seen(&w, at[0], at[1], at[2], out);
    for (i = 0; i < 3; i++) out[i] = (float)((double)out[i] * w.unit);
}

/* 0x4D7E70 */
int ow_mesh_sprite_draw(const ow_mesh_frame *frame, const ow_mesh_sprite *s, ow_mesh_list *list)
{
    const uint32_t across[2] = {s->part[0], (uint32_t)s->part[0] + s->part[2]};
    const uint32_t down[2] = {s->part[1], (uint32_t)s->part[1] + s->part[3]};
    float end[2][3];
    int32_t depth;
    work w;
    int i;
    memset(&w, 0, sizeof w);
    w.f = frame;
    w.flags = OW_POLY_DEEP;
    w.range = FAR_AWAY;
    w.colour = s->colour;
    w.through = s->through;
    w.mode = s->mode;
    mh_basis(&w, frame->turned, frame->at, OW_MESH_SHIFT);
    for (i = 0; i < 4; i++) { /* from the left at the top on, or from another one */
        const int c = (i + s->first) & 3;
        w.pool[i].uv[0] = (float)((across[c == 1 || c == 2] << 12) + 0x800u);
        w.pool[i].uv[1] = (float)((down[c >= 2] << 12) + 0x800u);
    }
    list->behind = s->behind;
    mh_seen(&w, s->at[0], s->at[1], s->at[2], end[0]);
    mh_seen(&w, s->to[0], s->to[1], s->to[2], end[1]);
    if (!s->beam) memcpy(w.pool[0].p, end[0], sizeof end[0]);
    if (!(s->beam ? mh_segment(&w, end, s->wide) : mh_point(&w, s->wide, s->high))) return 1;
    depth = (int32_t)w.farthest;
    if (s->beam) {
        w.farthest = (float)(w.farthest * 10.0);
        w.nearest = (float)(w.nearest * 0.1);
    }
    if (depth <= 0 || (s->texture >= 0 && !mh_textured(&w, (uint32_t)s->texture))) return 1;
    w.flags |= OW_POLY_CLEAR;
    if (!mh_cut(&w, 4, PLANES - 1)) return 1;
    for (i = 0; i < w.count; i++) mh_project(frame, w.list[i]);
    return mh_give(&w, depth, 0, list);
}

/* 0x4D85C0: whether what is left of it is seen from the front */
static int mh_faces(const work *w)
{
    const corner *a = w->list[0], *b = w->list[1], *c = w->list[2];
    return (double)a->at[0] * b->at[1] + (double)b->at[0] * c->at[1] + (double)c->at[0] * a->at[1] -
           (double)a->at[0] * c->at[1] - (double)b->at[0] * a->at[1] - (double)c->at[0] * b->at[1] > 0.0;
}

/* A polygon of one that has broken. Which piece it belongs to is written in it. */
static int mh_draw_broken(work *w, uint32_t bytes, const uint8_t *node, int32_t gone[8][3], ow_mesh_list *list)
{
    const uint8_t *poly = w->poly;
    const uint32_t command = mh_u32(poly + 0x10), dots = poly[0] & 0x7Fu;
    const uint32_t uv = 0x18u + (command >> 28 & 7u) * 4u, tag = uv + dots * 4u;
    const int32_t *piece = gone[mh_u16(poly + 0x14) >> 13];
    const int count = (int)(command >> 16 & 7u);
    int32_t depth, marked;
    int i, j, given;
    if (count < 3 || bytes < 0x1Cu || (dots != 0u && (tag + 2u > bytes || uv + (uint32_t)count * 4u > bytes))) return 1;
    w->flags = OW_POLY_DEEP | (list->clear ? OW_POLY_CLEAR : 0u);
    w->range = w->f->fog;
    w->colour = mh_u32(poly + 0x18) & 0xFFFFFFu;
    w->through = poly[0x1B] & 2;
    w->mode = dots != 0u ? mh_u16(poly + tag) >> 12 & 3 : OW_HARD_SOLID;
    w->farthest = 0.0f;
    w->nearest = 32767.0f;
    if (dots != 0u) mh_uv(w, poly + uv, count);
    for (i = 0; i < count; i++) {
        const uint8_t *from = mh_corner(w, i);
        corner *c = &w->pool[i];
        int32_t v[3];
        if (from == NULL) return 1;
        for (j = 0; j < 3; j++) v[j] = (int16_t)(uint16_t)(mh_u16(from + j * 2) + (uint32_t)piece[j]);
        mh_seen(w, v[0], v[1], v[2], c->p);
        for (j = 0; j < 3; j++) c->p[j] = (float)(c->p[j] * (double)w->unit);
        if (!(w->nearest < c->p[2])) w->nearest = c->p[2];
        if (w->farthest < c->p[2]) w->farthest = c->p[2];
    }
    depth = (int32_t)w->farthest;
    if (depth <= 0) return 1;
    given = mh_marked(node, &marked);
    if (dots != 0u && !mh_textured(w, mh_u16(poly + tag) + (uint32_t)w->textures)) return 1;
    if (!mh_cut(w, count, PLANES - 1)) return 1;
    for (i = 0; i < w->count; i++) mh_project(w->f, w->list[i]);
    return !mh_faces(w) || mh_give(w, given ? marked : depth, given, list);
}

/* 0x4E427C. Each piece goes the ways of all before it as well. */
int ow_mesh_broken_draw(const ow_mesh_frame *frame, const ow_mesh_broken *b, ow_mesh_list *list)
{
    static const int16_t EVEN[3] = {0, 0, 0};
    static const int32_t HERE[3] = {0, 0, 0};
    int32_t even[9], at[3], gone[8][3];
    work w;
    uint32_t left = mh_begin(&w, frame, b->model, b->node), bytes;
    int i, j;
    w.textures = b->model->textures;
    ow_col_angles_to_matrix(EVEN, even);
    for (j = 0; j < 3; j++) at[j] = (int32_t)((uint32_t)frame->at[j] + (uint32_t)b->at[j]);
    for (i = 0; i < 8; i++) {
        for (j = 0; j < 3; j++) at[j] = (int32_t)((uint32_t)at[j] + (uint32_t)b->gone[i][j]);
        ow_col_mat3_mul_vec(even, at, gone[i]);
    }
    mh_basis(&w, b->turned, HERE, b->shift);
    for (; left > 0u && (bytes = mh_next(&w)) != 0u; left--) {
        if (!mh_draw_broken(&w, bytes, b->model->raw + b->node, gone, list)) return 0;
        w.poly += bytes;
    }
    return 1;
}

/* ---- the order ------------------------------------------------------------ */

void ow_mesh_order(ow_mesh_list *list)
{
    uint32_t begins[0x1001], i;
    uint32_t *order = realloc(list->order, (list->count != 0u ? list->count : 1u) * sizeof *order);
    if (order == NULL) {
        list->count = 0u;
        return;
    }
    list->order = order;
    memset(begins, 0, sizeof begins);
    for (i = 0u; i < list->count; i++) begins[list->depths[i] + 1u]++;
    for (i = 1u; i <= 0x1000u; i++) begins[i] += begins[i - 1u];
    for (i = 0u; i < list->count; i++) order[begins[list->depths[i]]++] = i;
}

void ow_mesh_list_free(ow_mesh_list *list)
{
    free(list->polys);
    free(list->depths);
    free(list->order);
    free(list->faces);
    free(list->hard);
    memset(list, 0, sizeof *list);
}
