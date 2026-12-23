/* OpenOutwars: level-setup hierarchy walk over a raw .dpc image.
 * See ow_dpc_walk.h for what is kept from hierarchy_walk_named (0x4DFCE4)
 * and environment_dpc_setup (0x4209A0); src/hook/walk.c and src/hook/model.c
 * are the transcriptions this follows arm by arm. */
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_collide.h"

#include <stdlib.h>
#include <string.h>

#define WALK_FRAMES     0x44Du /* indices 0..0x44C */
#define WALK_PUSH_LIMIT 0x44C
/* The original has no limit; a cyclic image would hang it. Real levels pop
 * at most a few tens of thousands of frames. */
#define WALK_MAX_POPS   (1u << 22)

typedef struct walk_frame {
    int32_t  state;
    uint32_t node;
    int32_t  pos[3];
    int32_t  shift;
} walk_frame;

struct ow_dpc_walker {
    walk_frame frames[WALK_FRAMES];
    int32_t    mats[WALK_FRAMES][9];
    uint8_t   *numbered; /* where the polygons' numbers go, or NULL without any */
    uint32_t   next;     /* and the next of them */
};

/* 0x52D224: the walk's identity has 4095 on the diagonal */
static const int32_t k_walk_identity[9] = { 4095, 0, 0, 0, 4095, 0, 0, 0, 4095 };

static int32_t wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t wsub(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static int32_t wmul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

static int32_t ashr32(int32_t v, uint32_t shift)
{
    uint32_t sh = shift & 31u;
    uint32_t u = (uint32_t)v;
    if (sh == 0u) return v;
    if (v >= 0) return (int32_t)(u >> sh);
    return (int32_t)((u >> sh) | (~0u << (32u - sh)));
}

static int32_t lsh32(int32_t v, uint32_t shift)
{
    return (int32_t)((uint32_t)v << (shift & 31u));
}

static uint32_t abs32_u(int32_t v)
{
    return (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
}

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint16_t rd16(const uint8_t *p)
{
    return (uint16_t)((uint32_t)p[0] | ((uint32_t)p[1] << 8));
}

static int have(const ow_dpc_scene *s, uint32_t off, uint32_t n)
{
    return (size_t)off + (size_t)n <= s->raw_size;
}

int ow_dpc_walk_ptr(const ow_dpc_scene *scene, uint32_t ptr, uint32_t need,
                    uint32_t *out_off)
{
    int32_t rel;
    if (scene == NULL || scene->raw_data == NULL) return 0;
    rel = (int32_t)(ptr - scene->raw_base);
    if (rel < 0) return 0;
    rel = (int32_t)((uint32_t)rel & ~3u); /* align4: (v >> 2) << 2 */
    if (!have(scene, (uint32_t)rel, need)) return 0;
    if (out_off != NULL) *out_off = (uint32_t)rel;
    return 1;
}

/* 0x4C5500 + 0x4C6xxx (src/hook/vec.c ow_mat3_mul_global): out = G x M,
 * ((G[r1]*M[3+c] + G[r0]*M[c]) + G[r2]*M[6+c]) >> 12 per element. */
static void walk_mul_global(const int32_t g[9], const int32_t m[9], int32_t out[9])
{
    int c, r;
    for (c = 0; c < 3; c++) {
        for (r = 0; r < 3; r++) {
            int32_t acc = wadd(wadd(wmul(g[r * 3 + 1], m[3 + c]), wmul(g[r * 3], m[c])),
                               wmul(g[r * 3 + 2], m[6 + c]));
            out[r * 3 + c] = ashr32(acc, 12u);
        }
    }
}

static void walk_rescale(const int32_t in[3], int32_t diff, int32_t out[3])
{
    int k;
    for (k = 0; k < 3; k++) {
        if (diff < 0)
            out[k] = lsh32(in[k], abs32_u(diff));
        else if (diff > 0)
            out[k] = ashr32(in[k], (uint32_t)diff);
        else
            out[k] = in[k];
    }
}

ow_dpc_walker *ow_dpc_walker_create(void)
{
    return (ow_dpc_walker *)calloc(1u, sizeof(ow_dpc_walker));
}

void ow_dpc_walker_destroy(ow_dpc_walker *w)
{
    free(w);
}

/* One push of the original's child loops: write the slot, advance below the
 * limit. Children whose pointer leaves the image are skipped. */
static void walk_push(ow_dpc_walker *w, const ow_dpc_scene *s, int32_t *ebp,
                      uint32_t ptr, int32_t state, const int32_t pos[3], int32_t shift)
{
    uint32_t off = 0u;
    walk_frame *f;
    if (!ow_dpc_walk_ptr(s, ptr, 4u, &off)) return;
    f = &w->frames[*ebp];
    f->state  = state;
    f->node   = off;
    f->pos[0] = pos[0];
    f->pos[1] = pos[1];
    f->pos[2] = pos[2];
    f->shift  = shift;
    if (*ebp < WALK_PUSH_LIMIT) (*ebp)++;
}

/* 0x4E59C8 */
static void walk_number(ow_dpc_walker *w, const ow_dpc_scene *s, uint32_t mesh)
{
    uint32_t at, left;
    if (!have(s, mesh, 0x14u) || !ow_dpc_walk_ptr(s, rd32(s->raw_data + mesh + 0xC), 4u, &at)) return;
    for (left = rd32(s->raw_data + mesh + 0x10); left > 0u && have(s, at, 0x18u); left--) {
        w->numbered[at + 0x15u] = (uint8_t)((w->numbered[at + 0x15u] & 0x1Fu) | w->next << 5);
        w->next = (w->next + 1u) & 7u;
        at += s->raw_data[at + 2u] * 4u;
    }
}

void ow_dpc_walk_named(ow_dpc_walker *w, const ow_dpc_scene *s,
                       uint32_t root_off, int32_t root_shift,
                       ow_dpc_walk_fn fn, void *user)
{
    int32_t depth;
    uint32_t group = OW_DPC_WALK_NO_GROUP;
    uint32_t pops = 0u;

    if (w == NULL || s == NULL || s->raw_data == NULL || !have(s, root_off, 4u)) return;

    memset(&w->frames[0], 0, sizeof(w->frames[0]));
    w->frames[0].node  = root_off;
    w->frames[0].shift = root_shift;
    depth = 1;
    memcpy(w->mats[0], k_walk_identity, sizeof(k_walk_identity));

    while (pops++ < WALK_MAX_POPS) {
        walk_frame fr;
        const uint8_t *node;
        int32_t ebp = depth - 1;
        int32_t id = 0;
        int32_t i;

        if (ebp < 0) return;
        fr = w->frames[ebp];
        depth = ebp; /* the dispatch's pop store (0x4E04B6) */
        node = s->raw_data + fr.node;

        switch (node[0]) {
        case 0u: /* mesh */
            if (w->numbered != NULL) walk_number(w, s, fr.node);
            id = rd16(node + 2);
            break;
        case 1u: /* group: children at +0x18, count byte +0x14 */
            group = fr.node;
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x15u)) break;
            for (i = 0; i < node[0x14]; i++) {
                if (!have(s, fr.node, 0x18u + (uint32_t)i * 4u + 4u)) break;
                walk_push(w, s, &ebp, rd32(node + 0x18 + i * 4), fr.state, fr.pos, fr.shift);
            }
            depth = ebp;
            break;
        case 2u: { /* LOD: records at +0x14, child pointer at record +8 */
            int32_t count;
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x14u)) break;
            count = (int32_t)rd32(node + 0x10);
            for (i = 0; i < count; i++) {
                uint32_t rec = 0u;
                if (!have(s, fr.node, 0x14u + (uint32_t)i * 4u + 4u)) break;
                if (!ow_dpc_walk_ptr(s, rd32(node + 0x14 + i * 4), 0xCu, &rec)) continue;
                walk_push(w, s, &ebp, rd32(s->raw_data + rec + 8), fr.state, fr.pos, fr.shift);
            }
            depth = ebp;
            break;
        }
        case 3u: /* animation: children at +0x20, count byte +0xB */
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x20u)) break;
            for (i = 0; i < node[0xB]; i++) {
                if (!have(s, fr.node, 0x20u + (uint32_t)i * 4u + 4u)) break;
                walk_push(w, s, &ebp, rd32(node + 0x20 + i * 4), fr.state, fr.pos, fr.shift);
            }
            depth = ebp;
            break;
        case 4u: /* translate by +4..+0xC; children at +0x14, count byte +0x12 */
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x14u)) break;
            fr.pos[0] = wadd(fr.pos[0], (int32_t)rd32(node + 4));
            fr.pos[1] = wadd(fr.pos[1], (int32_t)rd32(node + 8));
            fr.pos[2] = wadd(fr.pos[2], (int32_t)rd32(node + 0xC));
            for (i = 0; i < node[0x12]; i++) {
                if (!have(s, fr.node, 0x14u + (uint32_t)i * 4u + 4u)) break;
                walk_push(w, s, &ebp, rd32(node + 0x14 + i * 4), fr.state, fr.pos, fr.shift);
            }
            depth = ebp;
            break;
        case 5u: { /* rotate + translate: matrix +4..+0x24, offset +0x28..+0x30 */
            int32_t m[9], t[9], g[9], local[3], world[3], scaled[3];
            int k;
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x38u)) break;
            for (k = 0; k < 9; k++) m[k] = (int32_t)rd32(node + 4 + k * 4);
            local[0] = wadd(fr.pos[0], (int32_t)rd32(node + 0x28));
            local[1] = wadd(fr.pos[1], (int32_t)rd32(node + 0x2C));
            local[2] = wadd(fr.pos[2], (int32_t)rd32(node + 0x30));
            ow_col_mat3_mul_vec(m, local, world);
            fr.pos[0] = world[0];
            fr.pos[1] = world[1];
            fr.pos[2] = world[2];
            t[0] = m[0]; t[1] = m[3]; t[2] = m[6]; /* transpose (0x4C57DC) */
            t[3] = m[1]; t[4] = m[4]; t[5] = m[7];
            t[6] = m[2]; t[7] = m[5]; t[8] = m[8];
            memcpy(g, w->mats[fr.state], sizeof(g)); /* set_global_matrix */
            walk_mul_global(g, t, w->mats[ebp]);
            for (i = 0; i < node[0x36]; i++) {
                if (!have(s, fr.node, 0x38u + (uint32_t)i * 4u + 4u)) break;
                /* each child's matrix index is its own push index */
                walk_push(w, s, &ebp, rd32(node + 0x38 + i * 4), ebp, fr.pos, fr.shift);
            }
            depth = ebp;
            /* this arm's callback rescales the pre-rotation offset and uses
             * the frame's matrix entry as it is now */
            if (id != 0) {
                walk_rescale(local, wsub(fr.shift, root_shift), scaled);
                ow_col_mat3_mul_vec(w->mats[fr.state], scaled, world);
                if (fn != NULL) fn(user, id, fr.node, world, group);
            }
            continue;
        }
        case 9u: /* switch: every child, at +0x10, count byte +6 */
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x10u)) break;
            for (i = 0; i < node[6]; i++) {
                if (!have(s, fr.node, 0x10u + (uint32_t)i * 4u + 4u)) break;
                walk_push(w, s, &ebp, rd32(node + 0x10 + i * 4), fr.state, fr.pos, fr.shift);
            }
            depth = ebp;
            break;
        case 11u: /* zone pair: +8 then +0xC */
            id = rd16(node + 2);
            if (!have(s, fr.node, 0x10u)) break;
            walk_push(w, s, &ebp, rd32(node + 8), fr.state, fr.pos, fr.shift);
            walk_push(w, s, &ebp, rd32(node + 0xC), fr.state, fr.pos, fr.shift);
            depth = ebp;
            break;
        case 12u: { /* rescale to the shift at +4; children at +8, count u16 +6 */
            int32_t new_shift, diff, count;
            if (!have(s, fr.node, 8u)) break;
            new_shift = rd16(node + 4);
            diff = wsub(fr.shift, new_shift);
            walk_rescale(fr.pos, diff, fr.pos);
            count = rd16(node + 6);
            for (i = 0; i < count; i++) {
                if (!have(s, fr.node, 8u + (uint32_t)i * 4u + 4u)) break;
                walk_push(w, s, &ebp, rd32(node + 8 + i * 4), fr.state, fr.pos, new_shift);
            }
            depth = ebp;
            id = 0;
            break;
        }
        case 8u:
        case 13u:
            id = rd16(node + 2);
            break;
        default: /* 6, 7, 10 and above 13: leaf without a callback */
            id = 0;
            break;
        }

        if (id == 0) continue;
        {
            int32_t scaled[3], world[3];
            walk_rescale(fr.pos, wsub(fr.shift, root_shift), scaled);
            ow_col_mat3_mul_vec(w->mats[fr.state], scaled, world);
            if (fn != NULL) fn(user, id, fr.node, world, group);
        }
    }
}

static int walk_level(ow_dpc_walker *w, const ow_dpc_scene *scene, ow_dpc_walk_fn fn, void *user)
{
    uint32_t roots = 0u, count, i;
    int walked = 0;

    if (scene == NULL || scene->raw_data == NULL || scene->raw_size < 0x18u) return -1;
    if (!ow_dpc_walk_ptr(scene, rd32(scene->raw_data + 0x14), 4u, &roots)) return -1;
    count = rd32(scene->raw_data + roots);
    if (w == NULL) return -1;
    for (i = 0u; i < count; i++) {
        uint32_t root = 0u;
        if (!have(scene, roots + 4u + i * 4u, 4u)) break;
        if (!ow_dpc_walk_ptr(scene, rd32(scene->raw_data + roots + 4u + i * 4u), 4u, &root))
            continue;
        ow_dpc_walk_named(w, scene, root, (int32_t)scene->root_shift, fn, user);
        walked++;
    }
    return walked;
}

int ow_dpc_walk_level(const ow_dpc_scene *scene, ow_dpc_walk_fn fn, void *user)
{
    ow_dpc_walker *w = ow_dpc_walker_create();
    const int walked = walk_level(w, scene, fn, user);
    ow_dpc_walker_destroy(w);
    return walked;
}

uint32_t ow_dpc_walk_numbers(const ow_dpc_scene *scene, uint8_t *raw, uint32_t next)
{
    ow_dpc_walker *w = ow_dpc_walker_create();
    if (w == NULL) return next;
    w->numbered = raw;
    w->next     = next & 7u;
    (void)walk_level(w, scene, NULL, NULL);
    next = w->next;
    ow_dpc_walker_destroy(w);
    return next;
}

typedef struct walk_root {
    const ow_dpc_scene *model;
    int32_t             id;
    uint32_t            last;
} walk_root;

static void walk_keep_group(void *user, int32_t id, uint32_t node_off, const int32_t world_pos[3], uint32_t group_off)
{
    walk_root *r = (walk_root *)user;
    (void)world_pos;
    (void)group_off;
    if (id == r->id && r->model->raw_data[node_off] == 1u) r->last = node_off;
}

void ow_dpc_walk_actor_root(ow_dpc_scene *model)
{
    walk_root r;
    if (model == NULL || model->raw_data == NULL || !have(model, model->root_offset, 4u)) return;
    r.model = model;
    r.id    = (int32_t)rd16(model->raw_data + model->root_offset + 2u);
    r.last  = model->root_offset;
    if (ow_dpc_walk_level(model, walk_keep_group, &r) > 0) model->root_offset = r.last;
}
