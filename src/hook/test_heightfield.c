/* Parity checks for heightfield_point_test (0x50EE30) over synthetic
 * opcode-15 grids: bounds, cell/diagonal selection (both flip
 * forms), missing triangles, the second layer, and the caller's
 * coordinate shift. Exit code is the number of failed checks. */
#include "owhook.h"
#include <stdio.h>
#include <string.h>

static int failures;

static void expect_i(const char *name, int32_t got, int32_t want)
{
    if (got != want) {
        printf("FAIL %-36s got %d want %d\n", name, (int)got, (int)want);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

static void expect_plane(const char *name, const int16_t got[4],
                         int32_t a, int32_t b, int32_t c, int32_t d)
{
    if (got[0] != a || got[1] != b || got[2] != c || got[3] != d) {
        printf("FAIL %-36s got (%d,%d,%d,%d) want (%d,%d,%d,%d)\n", name,
               got[0], got[1], got[2], got[3], (int)a, (int)b, (int)c, (int)d);
        failures++;
    } else {
        printf("ok   %-36s\n", name);
    }
}

/* grid: extent 256x128 at origin (-100, 50); cell shifts 6/6 with
 * sub-shifts 5/5, so cells are 64 wide and the diagonal test bit is
 * at 32; cols = 4, rows = 2. */
static uint8_t grid[0x20 + 8 * 0x28];
static uint8_t node[8];

static void put32(uint8_t *p, size_t at, uint32_t v) { memcpy(p + at, &v, 4); }
static uint32_t get32(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}
static void put16(uint8_t *p, size_t at, uint16_t v) { memcpy(p + at, &v, 2); }

static void build_grid(int two_layer)
{
    int i;
    size_t stride = two_layer ? 0x28 : 0x14;
    memset(grid, 0, sizeof grid);
    put32(grid, 4, 256);
    put32(grid, 8, 128);
    put32(grid, 0xC, (uint32_t)-100);
    put32(grid, 0x10, 50);
    grid[0x18] = 6;
    grid[0x19] = 5;
    grid[0x1A] = 6;
    grid[0x1B] = 5;
    grid[0x1C] = two_layer ? 1 : 0;
    for (i = 0; i < 8; i++) {
        uint8_t *cell = grid + 0x20 + i * stride;
        int layer;
        for (layer = 0; layer < (two_layer ? 2 : 1); layer++) {
            uint8_t *rec = cell + layer * 0x14;
            int base = 1000 * (i + 1) + 500 * layer;
            /* tri A (fx > fy): coeffs +0,+2,+4, const +0x10, flags +6 */
            put16(rec, 0, (uint16_t)(base + 1));
            put16(rec, 2, (uint16_t)(base + 2));
            put16(rec, 4, (uint16_t)(base + 3));
            put16(rec, 0x10, (uint16_t)(base + 4));
            rec[6] = 1; /* present, no flip */
            /* tri B: coeffs +8,+0xA,+0xC, const +0x12, flags +0xE */
            put16(rec, 8, (uint16_t)(base + 5));
            put16(rec, 0xA, (uint16_t)(base + 6));
            put16(rec, 0xC, (uint16_t)(base + 7));
            put16(rec, 0x12, (uint16_t)(base + 8));
            rec[0xE] = 1;
        }
    }
    put32(node, 4, (uint32_t)(uintptr_t)grid);
}

static int32_t query(int32_t x, int32_t y, int32_t shift,
                     int16_t out1[4], int16_t out2[4])
{
    int32_t p[3];
    p[0] = x;
    p[1] = y;
    p[2] = 0;
    out1[0] = out1[1] = out1[2] = out1[3] = (int16_t)0xEE11;
    out2[0] = out2[1] = out2[2] = out2[3] = (int16_t)0xEE11;
    return ow_heightfield_point_test(node, p, shift, out1, out2);
}

static void hf_call0(uint32_t va) { (void)va; }
static int32_t hf_regs_count(uint32_t va, ow_cb_args *a)
{
    (void)va;
    (void)a;
    return 0;
}

/* batch 138: hierarchy_collide over scripted fakes */
static uint8_t col_stack[0x2000], col_mats[0x100],
    col_vecs[0x100], col_cst[0x40], col_obj[0x170],
    col_mvrec[0x40], col_mblock[0x200], col_grp[0x40],
    col_mesh[0x80], col_fnode[0x20];
static uint8_t *col_stack_base, *col_movers_p, *col_vec98_p;
static int32_t col_sn, col_saved, col_v369c, col_dedup[16],
    col_base_shift;
static ow_collide_globals CG;
static int inverse_count;
static uint32_t inverse_mats[2];

static int32_t col_regs(uint32_t va, ow_cb_args *a)
{
    if (va == 0x4C6610u || va == 0x4C6684u) {
        if (va == 0x4C6684u) {
            if (inverse_count < 2)
                inverse_mats[inverse_count] = (uint32_t)a->eax;
            ++inverse_count;
        }
        memcpy((void *)(uintptr_t)a->ebx,
               (const void *)(uintptr_t)a->edx, 0xC);
    } else if (va == 0x4C676Cu) {
        int16_t *in = (int16_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        out[0] = in[0];
        out[1] = in[1];
        out[2] = in[2];
    } else if (va == 0x4C5140u) {
        memcpy((void *)(uintptr_t)a->edx,
               (const void *)(uintptr_t)a->eax, 0xC);
    }
    return 0;
}
static const ow_collide_ops col_ops = { col_regs };

static void col_reset(void)
{
    inverse_count = 0;
    memset(inverse_mats, 0, sizeof inverse_mats);
    memset(col_stack, 0, sizeof col_stack);
    memset(col_mats, 0, sizeof col_mats);
    memset(col_vecs, 0, sizeof col_vecs);
    memset(col_cst, 0, sizeof col_cst);
    memset(col_obj, 0, sizeof col_obj);
    memset(col_mvrec, 0, sizeof col_mvrec);
    memset(col_mblock, 0, sizeof col_mblock);
    memset(col_grp, 0, sizeof col_grp);
    memset(col_mesh, 0, sizeof col_mesh);
    memset(col_fnode, 0, sizeof col_fnode);
    memset(col_dedup, 0, sizeof col_dedup);
    col_stack_base = col_stack;
    col_movers_p = col_mblock;
    col_vec98_p = col_vecs;
    col_sn = 0;
    col_saved = 0;
    col_v369c = 0;
    col_base_shift = 0;
    CG.stack_base = &col_stack_base;
    CG.stack_n = &col_sn;
    CG.saved4 = &col_saved;
    CG.mat_ptrs = col_mats;
    CG.vec98 = &col_vec98_p;
    CG.v369c = &col_v369c;
    CG.movers = &col_movers_p;
    CG.mover_vecs = col_vecs;
    CG.cstate = col_cst;
    CG.dedup = col_dedup;
    CG.base_shift = &col_base_shift;
    put32(col_cst, 0, 10); /* remaining */
    put32(col_mblock, 0xF8, 1); /* one mover */
}

static void col_putp(uint8_t *p, size_t at, const void *v)
{
    put32(p, at, (uint32_t)(uintptr_t)v);
}

/* Repeat the contact under two identity transforms. The fake matrix
 * callback copies coordinates, so check the actual matrix arguments. */
static void nested_contact(const uint8_t *leaf, const int32_t *pos)
{
    uint8_t parent[0x3C], child[0x3C];
    int i;
    memset(parent, 0, sizeof parent);
    parent[0] = 5;
    parent[0x36] = 1;
    for (i = 0; i < 3; ++i)
        put32(parent, 4 + i * 16, 4096);
    memcpy(child, parent, sizeof child);
    col_putp(child, 0x38, leaf);
    col_putp(parent, 0x38, child);
    col_putp(col_obj, 0x160, parent);
    memset(col_mvrec, 0, sizeof col_mvrec);
    col_sn = 0;
    inverse_count = 0;
    (void)ow_hierarchy_collide(col_obj, pos, col_mvrec, 0, &CG, &col_ops);
    expect_i("nested contact", (int32_t)get32(col_mvrec, 4), 1);
    expect_i("nested inverse count", inverse_count, 2);
    expect_i("nested child first", inverse_mats[0] == (uint32_t)(uintptr_t)(child + 4), 1);
    expect_i("nested parent last", inverse_mats[1] == (uint32_t)(uintptr_t)(parent + 4), 1);
}

static void ray_geometry_cases(void)
{
    static const int32_t start[3] = {0, 0, 0}, end[3] = {10, 0, 0};
    static const int32_t before[3] = {-3, 4, 0}, after[3] = {13, 0, -4};
    static const int32_t side[3] = {5, 3, 4}, distant[3] = {100000, 0, 0};
    static const struct {
        int32_t a[3], b[3], out_a[3], out_b[3], accept;
    } clips[] = {
        /* At the high boundaries the two directions are asymmetric. */
        {{13,7,1}, {4,3,5}, {10,8,-1}, {4,3,5}, 1},
        {{4,3,5}, {13,7,1}, {4,3,5}, {10,6,3}, 1},
        {{9,13,4}, {2,4,-6}, {11,10,7}, {2,4,-6}, 1},
        {{2,4,-6}, {9,13,4}, {2,4,-6}, {7,10,1}, 1},
        {{-3,7,1}, {6,3,5}, {0,5,2}, {6,3,5}, 1},
        {{6,3,5}, {-3,7,1}, {6,3,5}, {0,5,2}, 1},
        {{6,-3,5}, {3,6,1}, {5,0,3}, {3,6,1}, 1},
        {{3,6,1}, {6,-3,5}, {3,6,1}, {5,0,3}, 1},
        {{-1,4,0}, {0,5,0}, {-1,4,0}, {0,5,0}, 1},
        {{-1,4,0}, {-2,5,0}, {-1,4,0}, {-2,5,0}, 0},
        {{-2,12,0}, {2,14,2}, {0,13,1}, {2,14,2}, 0},
        {{5,2,3}, {5,2,3}, {5,2,3}, {5,2,3}, 1}
    };
    size_t i;
    expect_i("sphere before start", ow_segment_sphere_test(before, 6, start, end, 0), 1);
    expect_i("sphere start tangent", ow_segment_sphere_test(before, 5, start, end, 0), 0);
    expect_i("sphere past end", ow_segment_sphere_test(after, 4, start, end, 0), 0);
    expect_i("sphere end margin", ow_segment_sphere_test(after, 4, start, end, 2), 1);
    expect_i("sphere middle tangent", ow_segment_sphere_test(side, 5, start, end, 0), 0);
    expect_i("sphere middle reversed", ow_segment_sphere_test(side, 6, end, start, 0), 1);
    expect_i("sphere point segment", ow_segment_sphere_test(side, 6, start, start, 0), 0);
    expect_i("sphere last small radius", ow_segment_sphere_test(distant, 46340, start, end, 0), 0);
    expect_i("sphere large radius", ow_segment_sphere_test(distant, 46341, start, end, 0), 1);
    for (i = 0; i < sizeof clips / sizeof clips[0]; ++i) {
        int32_t a[3], b[3];
        char label[40];
        memcpy(a, clips[i].a, sizeof a);
        memcpy(b, clips[i].b, sizeof b);
        sprintf(label, "grid clip %u acceptance", (unsigned)i);
        expect_i(label, ow_clip_grid_segment(a, b, 0, 10, 0, 10), clips[i].accept);
        sprintf(label, "grid clip %u first", (unsigned)i);
        expect_i(label, memcmp(a, clips[i].out_a, sizeof a) == 0, 1);
        sprintf(label, "grid clip %u second", (unsigned)i);
        expect_i(label, memcmp(b, clips[i].out_b, sizeof b) == 0, 1);
    }
}

/* A root, two sibling spheres and a translated, rescaled leaf.
 * The game starts at EBX and advances towards ECX (0x4C910F). */
static int seen_rays;
static int32_t ray_origins[4][3], ray_ends[4][3], ray_ids[4];
static int32_t ray_case_regs(uint32_t addr, ow_cb_args *a)
{
    if (addr == 0x4C85DC && seen_rays < 4) {
        int n = seen_rays++;
        ray_ids[n] = a->edx;
        memcpy(ray_origins[n], (const void *)(uintptr_t)a->ebx, 12);
        memcpy(ray_ends[n], (const void *)(uintptr_t)a->ecx, 12);
        return 1;
    }
    if (addr == 0x4C6610 || addr == 0x4C6684) {
        /* Swap axes to make an ignored or reversed transform visible. */
        const int32_t *v = (const int32_t *)(uintptr_t)a->edx;
        int32_t *out = (int32_t *)(uintptr_t)a->ebx;
        out[0] = v[1];
        out[1] = v[0];
        out[2] = v[2];
    }
    return 0;
}

static void ray_queue_cases(void)
{
    static uint8_t result[0x2600], scratch[0x700], obj[0x170];
    static uint8_t root[0x20], one[0x20], two[0x20], tr[0x40], shift[12];
    const uint8_t *current = obj, *sibling = NULL;
    int32_t scale = 2;
    int32_t from[3] = {12, 7, 0}, to[3] = {15, 11, 0};
    ow_raycast_globals g;
    ow_raycast_ops ops;
    g.result = result;
    g.scratch = scratch;
    g.node_cur_a = &current;
    g.node_cur_b = &sibling;
    g.scale_52d218 = &scale;
    ops.call0 = hf_call0;
    ops.call_regs = ray_case_regs;

    put32(obj, 0x160, (uint32_t)(uintptr_t)root);
    root[0] = one[0] = two[0] = 1;
    put32(root, 0x10, 77);
    put32(one, 0x10, 31);
    put32(two, 0x10, 32);
    root[0x14] = 2;
    put32(root, 0x18, (uint32_t)(uintptr_t)one);
    put32(root, 0x1C, (uint32_t)(uintptr_t)two);
    seen_rays = 0;
    (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
    expect_i("ray root and both children", seen_rays, 3);
    expect_i("ray root first", ray_ids[0], 77);
    expect_i("ray last child first", ray_ids[1], 32);
    expect_i("ray first child last", ray_ids[2], 31);
    expect_i("ray root x", ray_origins[0][0], 12);
    expect_i("ray root end x fixed point", ray_ends[0][0], 14);
    expect_i("ray child end y fixed point", ray_ends[1][1], 10);
    expect_i("ray exhausted", (int32_t)get32(scratch, 0), -1);

    put32(obj, 0x160, (uint32_t)(uintptr_t)tr);
    tr[0] = 4;
    put32(tr, 4, 2);
    put32(tr, 8, 1);
    put16(tr, 2, 103);
    put16(tr, 0x10, 17);
    tr[0x12] = 1;
    put32(tr, 0x14, (uint32_t)(uintptr_t)shift);
    shift[0] = 12;
    put16(shift, 4, 3);
    put16(shift, 6, 1);
    put32(shift, 8, (uint32_t)(uintptr_t)one);
    seen_rays = 0;
    (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
    expect_i("ray translated leaf", seen_rays, 1);
    expect_i("ray scale pos x", ray_origins[0][0], 20);
    expect_i("ray scale pos y", ray_origins[0][1], 12);
    expect_i("ray scale length", ray_ends[0][1], 19);
    expect_i("ray inherited id", get32(result, 0x34 + 0x20), 103);
    expect_i("ray inherited part", get32(result, 0x34 + 0x24), 17);
    expect_i("ray new scale", get32(result, 0x34 + 0x28), 3);

    memset(tr, 0, sizeof tr);
    tr[0] = 5;
    put32(tr, 0x28, 2);
    tr[0x36] = 1;
    put32(tr, 0x38, (uint32_t)(uintptr_t)one);
    seen_rays = 0;
    (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
    expect_i("ray matrix leaf", seen_rays, 1);
    expect_i("ray transformed x", ray_origins[0][0], 7);
    expect_i("ray transformed y", ray_origins[0][1], 10);
    expect_i("ray transformed end", ray_ends[0][0], 10);
    expect_i("ray matrix base", get32(scratch, 0x10),
             (int32_t)(uintptr_t)(tr + 4));

    /* A type 11 splitter selects its +0xC arm only when all three
     * axes in this plane group are strictly positive. */
    {
        static uint8_t split[20], planes[0x64];
        split[0] = 11;
        split[6] = 1;
        planes[0] = 3;
        put32(planes, 0x30, 1);
        put32(split, 8, (uint32_t)(uintptr_t)one);
        put32(split, 0xC, (uint32_t)(uintptr_t)two);
        put32(split, 0x10, (uint32_t)(uintptr_t)planes);
        put32(obj, 0x160, (uint32_t)(uintptr_t)split);
        seen_rays = 0;
        (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
        expect_i("ray inside arm", ray_ids[0], 32);
        expect_i("ray inside count", seen_rays, 1);
        put32(planes, 0x30, 0);
        seen_rays = 0;
        (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
        expect_i("ray boundary arm", ray_ids[0], 31);
        expect_i("ray boundary count", seen_rays, 1);
        expect_i("ray outside metadata", get32(result, 0x34 + 0x24),
                 (int32_t)(uintptr_t)split);
    }
    {
        static uint8_t other[0x170];
        put32(obj, 0x160, 0);
        put32(other, 0xC, 1);
        put32(other, 0x10, 1);
        put32(other, 0x15C, 41);
        put32(other, 0x160, (uint32_t)(uintptr_t)one);
        put16(one, 2, 17);
        put16(one, 0x16, 42);
        sibling = other;
        seen_rays = 0;
        (void)ow_hierarchy_raycast(41, from, to, obj, 1, 0, &g, &ops);
        expect_i("ray sibling filter", seen_rays, 0);
        (void)ow_hierarchy_raycast(40, from, to, obj, 1, 0, &g, &ops);
        expect_i("ray sibling count", seen_rays, 1);
        expect_i("ray sibling identity", get32(result, 0x20),
                 (int32_t)(uintptr_t)other);
        expect_i("ray sibling id", result[0xA], 17);
        expect_i("ray sibling part", result[0xC], 42);
        expect_i("ray sibling world start", ray_origins[0][0], 12);
        expect_i("ray sibling transformed step", ray_ends[0][0], 3);
        expect_i("ray sibling final x", get32(result, 0x24), 14);
    }

    /* sqrt(8) is chopped to 2 by 0x4CDF84. */
    put32(obj, 0x160, 0);
    to[0] = 14;
    to[1] = 9;
    (void)ow_hierarchy_raycast(0, from, to, obj, 0, 0, &g, &ops);
    expect_i("ray truncated length", get32(scratch, 4), 2);
}

/* Type 8 through the public walk. The fixture occupies [0,10]^3. */
static int32_t box_regs(uint32_t va, ow_cb_args *a)
{
    const int32_t *m = (const int32_t *)(uintptr_t)a->eax;
    const int32_t *v = (const int32_t *)(uintptr_t)a->edx;
    int32_t *out = (int32_t *)(uintptr_t)a->ebx;
    int i, j;
    if (va != 0x4C6610 && va != 0x4C6684)
        return 0;
    for (i = 0; i < 3; ++i) {
        int32_t sum = 0;
        for (j = 0; j < 3; ++j)
            sum += m[va == 0x4C6610 ? 3 * i + j : 3 * j + i] * v[j];
        out[i] = sum >> 12;
    }
    return 0;
}

static void ray_box_cases(void)
{
    static uint8_t rb[0x4000], sc[0x100], obj[0x170], box[0x80], rot[0x3C];
    static const ow_raycast_ops ops = { hf_call0, box_regs };
    static const int32_t left[] = {-4, 2, 5}, right[] = {6, 2, 5};
    static const int32_t above[] = {6, 2, 14};
    static const int32_t corner[] = {-1, -4, 5}, across[] = {5, 4, 5};
    static const int32_t below[] = {-2, -4, 5}, up[] = {-2, 6, 5};
    const uint8_t *cur = obj, *other = NULL;
    int32_t scale = 0;
    ow_raycast_globals g;
    int i;
    g.result = rb;
    g.scratch = sc;
    g.node_cur_a = &cur;
    g.node_cur_b = &other;
    g.scale_52d218 = &scale;
    put32(obj, 0x160, (uint32_t)(uintptr_t)box);
    box[0] = 8;
    box[4] = 6;
    put16(box, 2, 0x4567);
    box[6] = 9;
    for (i = 0; i < 3; ++i) {
        put32(box, 0x10 + i * 16, 4096);
        put32(box, 0x40 + i * 16, (uint32_t)-4096);
        put32(box, 0x64 + i * 4, 10);
    }
    ow_hierarchy_raycast(0, left, right, obj, 0, 0, &g, &ops);
    expect_i("box hit", get32(rb, 0), 1);
    expect_i("box flag", get32(rb, 0x10), 1);
    expect_i("box id and part", get32(rb, 0xA), 0x00094567);
    expect_i("box distance", get32(sc, 4), 4);
    expect_i("box face x", get32(rb, 0x14), 4096);
    expect_i("box contact x", get32(rb, 0x24), 0);

    ow_hierarchy_raycast(0, above, right, obj, 0, 1, &g, &ops);
    expect_i("box opposite face z", (int32_t)get32(rb, 0x1C), -4096);
    expect_i("box top contact", get32(rb, 0x2C), 10);

    /* Both x and y enter. Fixed-point normalization reconstructs
     * deltas of (5,7), so the last crossing is at 4/7 of 10. */
    ow_hierarchy_raycast(0, corner, across, obj, 0, 0, &g, &ops);
    expect_i("box last entry x", get32(rb, 0x14), 0);
    expect_i("box last entry y", get32(rb, 0x18), 4096);
    expect_i("box last entry length", get32(sc, 4), 6);
    ow_hierarchy_raycast(0, right, left, obj, 0, 0, &g, &ops);
    expect_i("box starts inside", get32(rb, 0), 0);
    expect_i("box miss flag", get32(rb, 0x10), 0);

    box[7] = 1;
    ow_hierarchy_raycast(0, left, right, obj, 0, 0, &g, &ops);
    expect_i("box disabled", get32(rb, 0), 0);
    box[7] = 0;
    box[5] = 0xFE;
    ow_hierarchy_raycast(0, left, right, obj, 0, 0, &g, &ops);
    expect_i("box ignored type", get32(rb, 0), 0);
    box[5] = 0;

    /* Rotate world +Y onto local +X. Inherit both parent words. */
    put16(box, 2, 0);
    put32(obj, 0x160, (uint32_t)(uintptr_t)rot);
    rot[0] = 5;
    put16(rot, 2, 0x2345);
    put32(rot, 8, 4096);
    put32(rot, 0x10, (uint32_t)-4096);
    put32(rot, 0x24, 4096);
    put16(rot, 0x34, 0x3456);
    rot[0x36] = 1;
    put32(rot, 0x38, (uint32_t)(uintptr_t)box);
    ow_hierarchy_raycast(0, below, up, obj, 0, 0, &g, &ops);
    expect_i("box rotated hit", get32(rb, 0), 1);
    expect_i("box inherited words", get32(rb, 0xA), 0x34562345);
    expect_i("box rotated normal x", get32(rb, 0x14), 0);
    expect_i("box rotated normal y", get32(rb, 0x18), 4096);
    expect_i("box rotated contact", get32(rb, 0x28), 0);
}

/* Type 15 through the public walk. Only the upper layer of cell
 * (2,1) is present in this 4 by 2 grid at (32,-32). */
static int grid_clip_ok, grid_clip_calls;
static int32_t grid_clip_regs(uint32_t va, ow_cb_args *a)
{
    if (va != 0x4CBAFC)
        return 0;
    if (grid_clip_calls++ == 0) {
        const int32_t *start = (const int32_t *)(uintptr_t)a->eax;
        const int32_t *end = (const int32_t *)(uintptr_t)a->edx;
        expect_i("grid clip x min", a->ebx, 32);
        expect_i("grid clip x max", a->ecx, 288);
        expect_i("grid clip y min", a->stack[0], -32);
        expect_i("grid clip y max", a->stack[1], 96);
        expect_i("grid clip start y", start[1], -16);
        expect_i("grid clip fixed end y", end[1], 79);
    }
    return grid_clip_ok;
}

static void ray_grid_cases(void)
{
    static uint8_t rb[0x4000], sc[0x700], obj[0x170], rec[0x10], child[4];
    static uint8_t map[0x20 + 8 * 0x28];
    static const ow_raycast_ops ops = { hf_call0, grid_clip_regs };
    static const int32_t start[3] = {224, -16, 80};
    static const int32_t end[3] = {224, 80, -48};
    static const int32_t rev[3] = {256, 64, 80};
    static const int32_t back[3] = {64, 64, -176};
    static const int32_t high[3] = {208, 48, 6};
    static const int32_t low[3] = {208, 48, -4};
    const uint8_t *cur = obj, *other = NULL;
    uint8_t *tri = map + 0x20 + 6 * 0x28 + 0x14;
    int32_t scale = 0;
    ow_raycast_globals g;
    g.result = rb;
    g.scratch = sc;
    g.node_cur_a = &cur;
    g.node_cur_b = &other;
    g.scale_52d218 = &scale;
    put32(obj, 0x160, (uint32_t)(uintptr_t)rec);
    rec[0] = 15;
    put32(rec, 4, (uint32_t)(uintptr_t)map);
    put32(map, 4, 256);
    put32(map, 8, 128);
    put32(map, 0xC, 32);
    put32(map, 0x10, (uint32_t)-32);
    map[0x18] = map[0x1A] = 6;
    map[0x1C] = 1;
    tri[6] = 1;
    put16(tri, 4, 4096);
    grid_clip_ok = 1;
    grid_clip_calls = 0;

    /* Travel in column 3 exactly on the shared x edge. The Y-major
     * walk must probe column 2 even though there are only two rows. */
    (void)ow_hierarchy_raycast(0, start, end, obj, 0, 0, &g, &ops);
    expect_i("grid hit flags", get32(rb, 0), 5);
    expect_i("grid neighboring upper triangle", get32(sc, 0x650 + 0x1C),
             (int32_t)(uintptr_t)tri);
    expect_i("grid plane distance", get32(rb, 0x10), 80 * 4096);
    expect_i("grid normal z", (int32_t)get32(rb, 0x1C), -4096);
    expect_i("grid shortened segment", get32(sc, 4), 100);
    expect_i("grid hit y", get32(rb, 0x28), 43);
    expect_i("grid hit z", get32(rb, 0x2C), 0);

    (void)ow_hierarchy_raycast(0, rev, back, obj, 0, 0, &g, &ops);
    expect_i("grid reverse x hit", get32(rb, 0), 5);
    expect_i("grid reverse x position", get32(rb, 0x24), 196);

    /* z = 4096/3000, so the retained distance is trunc(4.634...). */
    put16(tri, 4, 3000);
    put16(tri, 0x10, (uint16_t)-1);
    (void)ow_hierarchy_raycast(0, high, low, obj, 0, 0, &g, &ops);
    expect_i("grid fractional hit", get32(rb, 0), 5);
    expect_i("grid distance truncates", get32(sc, 4), 4);

    grid_clip_ok = 0;
    put16(rec, 2, 37);
    put16(rec, 8, 83);
    rec[0xA] = 1;
    put32(rec, 0xC, (uint32_t)(uintptr_t)child);
    (void)ow_hierarchy_raycast(0, start, end, obj, 0, 0, &g, &ops);
    expect_i("grid rejected clip", get32(rb, 0), 0);
    expect_i("grid still queues child", get32(rb, 0x34),
             (int32_t)(uintptr_t)child);
    expect_i("grid child id", get32(rb, 0x34 + 0x20), 37);
    expect_i("grid child sub", get32(rb, 0x34 + 0x24), 83);
    expect_i("grid clip calls", grid_clip_calls, 4);
}

static void collide138_cases(void)
{
    int32_t pos[3];

    /* group -> mesh contact (plane from type 0) */
    col_reset();
    col_putp(col_obj, 0x160, col_grp);
    col_grp[0] = 1;
    col_grp[0x15] = 4; /* always visible */
    col_grp[0x14] = 1;
    col_putp(col_grp, 0x18, col_mesh);
    col_mesh[0] = 8;
    col_mesh[4] = 3; /* plane count */
    put32(col_mesh, 0x34, 100000);
    put32(col_mesh, 0x38, 100000);
    put32(col_mesh, 0x3C, 100000);
    put32(col_mesh, 0x18, 4096); /* normal z */
    pos[0] = pos[1] = pos[2] = 0;
    expect_i("col138 grp ret",
             ow_hierarchy_collide(col_obj, pos, col_mvrec,
                                  0, &CG, &col_ops),
             0);
    expect_i("col138 grp contact",
             (int32_t)get32(col_mvrec, 4), 1);
    expect_i("col138 grp depth",
             (int32_t)get32(col_mvrec, 0x14), 100000);
    expect_i("col138 grp nz",
             (int32_t)get32(col_mvrec, 0x10), 4096);
    expect_i("col138 grp drained", col_sn, -1);
    nested_contact(col_mesh, pos);

    /* hidden group: no descend, no contact */
    col_reset();
    col_putp(col_obj, 0x160, col_grp);
    col_grp[0] = 1;
    col_grp[0x15] = 1;
    col_grp[0x14] = 1;
    col_putp(col_grp, 0x18, col_mesh);
    col_mesh[0] = 8;
    (void)ow_hierarchy_collide(col_obj, pos, col_mvrec, 0,
                                &CG, &col_ops);
    expect_i("col138 hidden contact",
             (int32_t)get32(col_mvrec, 4), 0);

    /* heightfield root: contact at depth 38 */
    col_reset();
    build_grid(0);
    put16(grid, 0x20 + 0x12, (uint16_t)-30);
    col_fnode[0] = 0xF;
    col_putp(col_fnode, 4, grid);
    col_putp(col_obj, 0x160, col_fnode);
    pos[0] = -90;
    pos[1] = 58;
    pos[2] = 0;
    (void)ow_hierarchy_collide(col_obj, pos, col_mvrec, 0,
                                &CG, &col_ops);
    expect_i("col138 hf contact",
             (int32_t)get32(col_mvrec, 4), 1);
    expect_i("col138 hf depth",
             (int32_t)get32(col_mvrec, 0x14), 38);
    expect_i("col138 hf nx",
             (int32_t)get32(col_mvrec, 8), -1005);
    nested_contact(col_fnode, pos);
}

int main(void)
{
    int16_t o1[4], o2[4];

    build_grid(0);
    /* local (10, 8): cell (0,0), sub (0,0): fx=0 <= fy=0 -> tri B */
    expect_i("cell00 triB ret", query(-90, 58, 0, o1, o2), 1);
    expect_plane("cell00 triB plane", o1, 1005, 1006, 1007, 1008);
    /* local (40, 8): sub fx = (40>>5)&1 = 1 > fy 0 -> tri A, same cell */
    expect_i("cell00 triA ret", query(-60, 58, 0, o1, o2), 1);
    expect_plane("cell00 triA plane", o1, 1001, 1002, 1003, 1004);
    /* local (70, 70): cell (1,1) index 5, sub (0,0) -> tri B */
    expect_i("cell11 ret", query(-30, 120, 0, o1, o2), 1);
    expect_plane("cell11 plane", o1, 6005, 6006, 6007, 6008);
    /* flip bit on cell 0: fx inverted, so (40,8) now selects tri B */
    grid[0x20 + 6] = 1 | 2;
    expect_i("flip ret", query(-60, 58, 0, o1, o2), 1);
    expect_plane("flip picks triB", o1, 1005, 1006, 1007, 1008);
    grid[0x20 + 6] = 1;
    /* missing tri B -> 0, output untouched */
    grid[0x20 + 0xE] = 0;
    expect_i("missing triB ret", query(-90, 58, 0, o1, o2), 0);
    expect_plane("missing triB untouched", o1,
                 (int16_t)0xEE11, (int16_t)0xEE11,
                 (int16_t)0xEE11, (int16_t)0xEE11);
    grid[0x20 + 0xE] = 1;

    /* bounds: strictly outside fails, edges are inclusive */
    expect_i("west outside", query(-101, 58, 0, o1, o2), 0);
    expect_i("east outside", query(157, 58, 0, o1, o2), 0);
    expect_i("south outside", query(-90, 49, 0, o1, o2), 0);
    expect_i("north outside", query(-90, 179, 0, o1, o2), 0);
    expect_i("origin corner in", query(-100, 50, 0, o1, o2), 1);
    expect_i("south edge in", query(-90, 50, 0, o1, o2), 1);

    /* caller shift 1: totals 7 -> cell 128, cols 2; local (70,70)
     * is cell (0,0), sub masks (1<<(7-5))-1 = 3, sub (2,2):
     * fx 2 <= fy 2 -> tri B of cell 0 */
    expect_i("shift1 ret", query(-30, 120, 1, o1, o2), 1);
    expect_plane("shift1 cell0 triB", o1, 1005, 1006, 1007, 1008);

    /* two layers, stride 0x28 */
    build_grid(1);
    expect_i("two-layer ret", query(-90, 58, 0, o1, o2), 1);
    expect_plane("layer1 plane", o1, 1005, 1006, 1007, 1008);
    expect_plane("layer2 plane", o2, 1505, 1506, 1507, 1508);
    /* layer-2 triangle missing: result 0, layer 1 still written */
    grid[0x20 + 0x14 + 0xE] = 0;
    expect_i("layer2 missing ret", query(-90, 58, 0, o1, o2), 0);
    expect_plane("layer1 still written", o1, 1005, 1006, 1007, 1008);
    expect_plane("layer2 untouched", o2,
                 (int16_t)0xEE11, (int16_t)0xEE11,
                 (int16_t)0xEE11, (int16_t)0xEE11);

    /* ---- cell ray test ---- */
    {
        static uint8_t ray[0x58];
        static uint8_t cellbuf[0x28];
        float half = 0.5f;
        uint32_t tbits;
        memcpy(&tbits, &half, 4);
        build_grid(1);
        memset(ray, 0, sizeof ray);
        memset(cellbuf, 0, sizeof cellbuf);
        put32(ray, 4, (uint32_t)(uintptr_t)cellbuf);
        put32(ray, 0x50, (uint32_t)(uintptr_t)grid);
        put32(ray, 8, 0);
        put32(ray, 0xC, 200);
        put32(ray, 0x10, 0);
        put32(ray, 0x14, 100);
        {
            /* Segment endpoints, followed by the X and Y deltas. */
            float f[8] = {10.0f, 20.0f, 32.0f, 210.0f,
                          120.0f, -32.0f, 200.0f, 100.0f};
            memcpy(ray + 0x2C, f, sizeof f);
        }
        cellbuf[6] = 1;
        put16(cellbuf, 4, 4096);
        /* z = 0 at t = 0.5, iu = 110, iv = 70. */
        expect_i("ray tri1 hit", ow_heightfield_cell_ray_test(ray), 1);
        expect_i("ray tri1 cell",
                 (int32_t)get32(ray, 0x1C)
                     == (int32_t)(uintptr_t)cellbuf,
                 1);
        expect_i("ray tri1 t", (int32_t)get32(ray, 0x18),
                 (int32_t)tbits);

        /* narrower u bound: diagonal sends tri1 to tri2 */
        memset(ray + 0x18, 0, 8);
        put32(ray, 0xC, 100);
        {
            float x = 110.0f, e = 100.0f;
            memcpy(ray + 0x38, &x, 4);
            memcpy(ray + 0x44, &e, 4);
        }
        cellbuf[0xE] = 1;
        put16(cellbuf, 0xC, 4096);
        expect_i("ray tri2 hit", ow_heightfield_cell_ray_test(ray), 1);
        expect_i("ray tri2 cell",
                 (int32_t)get32(ray, 0x1C)
                     == (int32_t)(uintptr_t)(cellbuf + 8),
                 1);

        /* Ending exactly on the plane (B = 0) is a miss. */
        put16(cellbuf, 0x10, 32);
        put16(cellbuf, 0x12, 32);
        expect_i("ray plane miss", ow_heightfield_cell_ray_test(ray),
                 0);
        put16(cellbuf, 0x10, 0);
        put16(cellbuf, 0x12, 0);

        /* layer 2 nearer hit replaces */
        put32(ray, 0xC, 200);
        {
            float x = 210.0f, e = 200.0f;
            memcpy(ray + 0x38, &x, 4);
            memcpy(ray + 0x44, &e, 4);
        }
        cellbuf[0x14 + 6] = 1;
        put16(cellbuf, 0x14 + 4, 4096);
        put16(cellbuf, 0x14 + 0x10, (uint16_t)-16);
        expect_i("ray layer2 hit", ow_heightfield_cell_ray_test(ray),
                 1);
        expect_i("ray layer2 cell",
                 (int32_t)get32(ray, 0x1C)
                     == (int32_t)(uintptr_t)(cellbuf + 0x14),
                 1);
        expect_i("ray nearer layer t=1/4", (int32_t)get32(ray, 0x18),
                 0x3E800000);
        /* A present triangle on the upper layer can miss the diagonal.
         * The opposite triangle must still be considered. */
        put32(ray, 0xC, 100);
        {
            float x = 110.0f, e = 100.0f;
            memcpy(ray + 0x38, &x, 4);
            memcpy(ray + 0x44, &e, 4);
        }
        cellbuf[0x14 + 0xE] = 1;
        put16(cellbuf, 0x14 + 0xC, 4096);
        put16(cellbuf, 0x14 + 0x12, (uint16_t)-16);
        /* At t=1/4 use an unshifted grid to separate u=35 and v=45. */
        grid[0x19] = grid[0x1B] = 0;
        expect_i("ray upper second triangle", ow_heightfield_cell_ray_test(ray), 1);
        expect_i("ray upper second pointer", (int32_t)get32(ray, 0x1C),
                 (int32_t)(uintptr_t)(cellbuf + 0x14 + 8));

        /* A sloping plane exercises all three signed coefficients. */
        grid[0x1C] = 0;
        memset(cellbuf, 0, sizeof cellbuf);
        {
            float f[8] = {40, 16, 8, 40, 16, -8, 0, 0};
            memcpy(ray + 0x2C, f, sizeof f);
        }
        cellbuf[6] = 1;
        put16(cellbuf, 0, (uint16_t)-1024);
        put16(cellbuf, 2, 2048);
        put16(cellbuf, 4, 4096);
        expect_i("ray slope hit", ow_heightfield_cell_ray_test(ray), 1);
        expect_i("ray slope A=24576", (int32_t)get32(ray, 0), 0x46C00000);
        expect_i("ray slope t=3/8", (int32_t)get32(ray, 0x18), 0x3EC00000);
    }

    /* ---- hierarchy_raycast smoke ---- */
    {
        static uint8_t rb[0x4000];
        static uint8_t sc[0x100];
        static uint8_t nodebuf[0x200];
        static const uint8_t *cur_a;
        static const uint8_t *cur_b;
        static int32_t scale_v;
        ow_raycast_globals rg;
        static int32_t rcalls;
        ow_raycast_ops rops;
        static const int32_t from[3] = {0, 0, 0};
        static const int32_t to[3] = {3000, 4000, 0};
        int32_t ret;
        memset(rb, 0x5A, sizeof rb);
        memset(sc, 0, sizeof sc);
        memset(nodebuf, 0, sizeof nodebuf);
        cur_a = nodebuf; /* identity path */
        cur_b = NULL;
        rg.result = rb;
        rg.scratch = sc;
        rg.node_cur_a = &cur_a;
        rg.node_cur_b = &cur_b;
        rg.scale_52d218 = &scale_v;
        rops.call0 = hf_call0;
        rops.call_regs = hf_regs_count;
        rcalls = 0;
        (void)rcalls;
        ret = ow_hierarchy_raycast(0, from, to, nodebuf, 0, 0, &rg,
                                   &rops);
        expect_i("raycast ret is result",
                 ret == (int32_t)(uintptr_t)rb, 1);
        expect_i("raycast result clear", (int32_t)get32(rb, 0), 0);
        expect_i("raycast len stored", (int32_t)get32(sc, 4), 5000);
    }

    ray_geometry_cases();
    ray_queue_cases();
    ray_box_cases();
    ray_grid_cases();
    collide138_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}
