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

    collide138_cases();

    printf(failures ? "%d failure(s)\n" : "all cases passed\n", failures);
    return failures;
}
