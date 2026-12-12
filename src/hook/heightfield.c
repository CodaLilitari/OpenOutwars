/* heightfield_point_test (0x50EE30): the opcode-15 collision grid
 * point query, transcribed from the GOG exe.
 *
 * The grid hangs off node+4 (see owhook.h for the layout). Bounds
 * are inclusive on every side (a point exactly on origin+extent
 * passes and lands in the would-be next cell - kept). The caller's
 * coordinate shift adds to the grid's per-axis cell shifts; inside a
 * cell the sub-shifts position the diagonal test, with the x side
 * bit-inverted when the triangle record's flag byte has bit 1 set.
 * Each 20-byte triangle pair carries two planes (coefficients at
 * +0/+2/+4 and +8/+0xA/+0xC, constants at +0x10/+0x12, presence in
 * bit 0 of the bytes at +6 and +0xE); flag byte +0x1C bit 0 stacks a
 * second 20-byte layer into the cell record. A missing triangle
 * clears the result but leaves that layer's output untouched. */
#include "owhook.h"
#include <string.h>

static uint32_t rd32(const uint8_t *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}

static int16_t rd16s(const uint8_t *p)
{
    int16_t v;
    memcpy(&v, p, 2);
    return v;
}

static int test_layer(const uint8_t *cell, uint32_t sub_x, uint32_t sub_y,
                      uint32_t mask_x, uint32_t mask_y, int16_t out[4])
{
    uint32_t fx = sub_x;
    uint32_t fy;
    if (cell[6] & 2)
        fx = ~fx;
    fx &= mask_x;
    fy = sub_y & mask_y;
    if (fx > fy) {
        if (!(cell[6] & 1))
            return 0;
        out[0] = rd16s(cell + 0);
        out[1] = rd16s(cell + 2);
        out[2] = rd16s(cell + 4);
        out[3] = rd16s(cell + 0x10);
    } else {
        if (!(cell[0xE] & 1))
            return 0;
        out[0] = rd16s(cell + 8);
        out[1] = rd16s(cell + 0xA);
        out[2] = rd16s(cell + 0xC);
        out[3] = rd16s(cell + 0x12);
    }
    return 1;
}

int32_t ow_heightfield_point_test(const uint8_t *node,
                                  const int32_t point[3], int32_t shift,
                                  int16_t out1[4], int16_t out2[4])
{
    const uint8_t *grid;
    int32_t extent_x, extent_y, origin_x, origin_y;
    int32_t local_x, local_y, result = 1;
    uint32_t total_x, total_y, mask_x, mask_y;
    uint32_t cell_x, cell_y, cols, stride, sub_x, sub_y;
    const uint8_t *cell;

    grid = (const uint8_t *)(uintptr_t)rd32(node + 4);
    extent_x = (int32_t)rd32(grid + 4);
    extent_y = (int32_t)rd32(grid + 8);
    origin_x = (int32_t)rd32(grid + 0xC);
    origin_y = (int32_t)rd32(grid + 0x10);

    if (point[0] < origin_x || origin_x + extent_x < point[0] ||
        origin_y > point[1] || origin_y + extent_y < point[1])
        return 0;

    total_x = (uint32_t)(grid[0x18] + shift);
    total_y = (uint32_t)(grid[0x1A] + shift);
    local_x = point[0] - origin_x;
    local_y = point[1] - origin_y;

    /* shift counts ride in CL, which the hardware masks to 5 bits */
    mask_x = (1u << ((total_x - grid[0x19]) & 31)) - 1u;
    mask_y = (1u << ((total_y - grid[0x1B]) & 31)) - 1u;
    cell_x = (uint32_t)local_x >> (total_x & 31);
    cell_y = (uint32_t)local_y >> (total_y & 31);
    cols = (uint32_t)extent_x >> (total_x & 31);
    stride = (grid[0x1C] & 1) ? 0x28 : 0x14;
    cell = grid + 0x20 + (size_t)stride * (cell_y * cols + cell_x);

    sub_x = (uint32_t)local_x >> (grid[0x19] & 31);
    sub_y = (uint32_t)local_y >> (grid[0x1B] & 31);

    if (!test_layer(cell, sub_x, sub_y, mask_x, mask_y, out1))
        result = 0;

    if (grid[0x1C] & 1) {
        if (!test_layer(cell + 0x14, sub_x, sub_y, mask_x, mask_y, out2))
            result = 0;
    }
    return result;
}

/* heightfield_cell_ray_test (0x4CB48C): segment vs the cell at
 * ray+4, entirely in the ray scratch block. */

static void wr32o(uint8_t *p, size_t at, uint32_t v)
{
    memcpy(p + at, &v, 4);
}

static uint32_t rd32o(const uint8_t *p, size_t at)
{
    uint32_t v;
    memcpy(&v, p + at, 4);
    return v;
}

static float rf32(const uint8_t *p)
{
    float f;
    memcpy(&f, p, 4);
    return f;
}

static void wf32(uint8_t *p, float f)
{
    memcpy(p, &f, 4);
}

static const uint8_t *ray_ptr(const uint8_t *ray, size_t off)
{
    const uint8_t *p;
    memcpy(&p, ray + off, sizeof p);
    return p;
}

static void ray_set_ptr(uint8_t *ray, size_t off, const uint8_t *p)
{
    memcpy(ray + off, &p, sizeof p);
}

/* fistp with the default x87 rounding (nearest, ties to even) */
static int32_t ray_iround(double d)
{
    int64_t whole = (int64_t)d;
    double fl = d < 0 && (double)whole != d ? (double)(whole - 1)
                                             : (double)whole;
    double frac = d - fl;
    if (frac > 0.5)
        fl += 1;
    else if (frac == 0.5 && ((int64_t)fl & 1) != 0)
        fl += 1;
    return (int32_t)fl;
}

/* Tests one triangle of a record (coeffs at rec+second*8,
 * constant at rec+0x10 or rec+0x12). On a hit passing the
 * diagonal test returns 1 and *t_out gets t. second selects
 * the opposite diagonal inequality. */
static int ray_tri(uint8_t *ray, const uint8_t *rec, int second,
                   float *t_out)
{
    const uint8_t *tri = rec + (second ? 8 : 0);
    const uint8_t *grid = ray_ptr(ray, 0x50);
    double f0 = rf32(ray + 0x2C), f1 = rf32(ray + 0x30),
           f2 = rf32(ray + 0x34);
    double e0 = rf32(ray + 0x38), e1 = rf32(ray + 0x3C),
           e2 = rf32(ray + 0x40);
    double nx = rd16s(tri), ny = rd16s(tri + 2), nz = rd16s(tri + 4);
    double hk = (double)rd16s(rec + (second ? 0x12 : 0x10)) * 4096.0;
    /* 0x4CB48C evaluates the same plane at both segment endpoints.
     * The separate deltas at +0x44/+0x48 only interpolate u and v. */
    float a = (float)((f2 * nz + f0 * nx) + f1 * ny + hk);
    float b = (float)((e2 * nz + e0 * nx) + e1 * ny + hk);
    float t;
    int32_t iu, iv, lhs, rhs;
    wf32(ray, a);
    if (a < 0.0f)
        return 0;
    if (b >= 0.0f)
        return 0;
    t = (float)((double)a / ((double)a - (double)b));
    *t_out = t;
    iu = ray_iround((double)t * (double)rf32(ray + 0x44) + f0);
    iv = ray_iround((double)t * (double)rf32(ray + 0x48) + f1);
    if (iu < (int32_t)rd32(ray + 8) || iu > (int32_t)rd32(ray + 0xC))
        return 0;
    if (iv < (int32_t)rd32(ray + 0x10)
        || iv > (int32_t)rd32(ray + 0x14))
        return 0;
    rhs = (iv - (int32_t)rd32(ray + 0x10)) >> (grid[0x1B] & 31);
    if (tri[6] & 2)
        lhs = ((int32_t)rd32(ray + 0xC) - iu) >> (grid[0x19] & 31);
    else
        lhs = (iu - (int32_t)rd32(ray + 8)) >> (grid[0x19] & 31);
    if (!second) {
        if (lhs < rhs)
            return 0;
    } else {
        if (lhs > rhs)
            return 0;
    }
    return 1;
}

int32_t ow_heightfield_cell_ray_test(uint8_t *ray)
{
    const uint8_t *cell = ray_ptr(ray, 4);
    const uint8_t *grid = ray_ptr(ray, 0x50);
    int hit = 0;
    float t = 0.0f;

    if (cell[6] & 1) {
        if (ray_tri(ray, cell, 0, &t)) {
            ray_set_ptr(ray, 0x1C, cell);
            wf32(ray + 0x18, t);
            hit = 1;
        }
    }
    if ((cell[0xE] & 1) && !hit) {
        if (ray_tri(ray, cell, 1, &t)) {
            ray_set_ptr(ray, 0x1C, cell + 8);
            wf32(ray + 0x18, t);
            hit = 1;
        }
    }
    if (grid[0x1C] & 1) {
        const uint8_t *cell2 = cell + 0x14;
        if (cell2[6] & 1) {
            float t2 = 0.0f;
            if (ray_tri(ray, cell2, 0, &t2)) {
                if (!hit || rf32(ray + 0x18) >= t2) {
                    ray_set_ptr(ray, 0x1C, cell2);
                    wf32(ray + 0x18, t2);
                }
                return 1;
            }
        }
        if (cell2[0xE] & 1) {
            float t2 = 0.0f;
            if (ray_tri(ray, cell2, 1, &t2)) {
                if (!hit || rf32(ray + 0x18) >= t2) {
                    ray_set_ptr(ray, 0x1C, cell2 + 8);
                    wf32(ray + 0x18, t2);
                }
                return 1;
            }
        }
    }
    return hit;
}

/* hierarchy_raycast (0x4C8FD0): slot-transcribed; L[] mirrors
 * the original esp frame dword-for-dword (S(off) = [esp+off]). */

#include <math.h>

#define RS(off) L[(off) / 4]
#define RSB(off) ((uint8_t *)L)[off]

static void ray_mat3(const ow_raycast_ops *ops, uint32_t va,
                     const int32_t *mat, const int32_t *vec,
                     int32_t *out)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)mat;
    a.edx = (int32_t)(uintptr_t)vec;
    a.ebx = (int32_t)(uintptr_t)out;
    (void)ops->call_regs(va, &a);
}

static int32_t ray_call(const ow_raycast_ops *ops, uint32_t va,
                        int32_t eax, int32_t edx, int32_t ebx,
                        int32_t ecx, int32_t s0, int32_t s1,
                        int32_t s2)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax;
    a.edx = edx;
    a.ebx = ebx;
    a.ecx = ecx;
    a.stack[0] = s0;
    a.stack[1] = s1;
    a.stack[2] = s2;
    return ops->call_regs(va, &a);
}

/* 0x4C6990: push {node, vecA, vecB, ecx, s0, s1, s2} to the
 * queue at result+0x34, depth in scratch+0 (cap 0xC8) */
static void ray_queue_push(const ow_raycast_globals *g,
                           const uint8_t *node, const int32_t *va3,
                           const int32_t *vb3, int32_t ecx,
                           int32_t s0, int32_t s1, int32_t s2)
{
    int32_t depth = (int32_t)rd32(g->scratch);
    uint8_t *entry = g->result + 0x34 + (size_t)depth * 0x30;
    int i;
    wr32o(entry, 0, (uint32_t)(uintptr_t)node);
    for (i = 0; i < 3; i++) {
        wr32o(entry, 4 + (size_t)i * 4, (uint32_t)va3[i]);
        wr32o(entry, 0x10 + (size_t)i * 4, (uint32_t)vb3[i]);
    }
    wr32o(entry, 0x1C, (uint32_t)ecx);
    wr32o(entry, 0x20, (uint32_t)s0);
    wr32o(entry, 0x24, (uint32_t)s1);
    wr32o(entry, 0x28, (uint32_t)s2);
    if (depth < 0xC8)
        depth++;
    wr32o(g->scratch, 0, (uint32_t)depth);
}

/* the recurring scale-normalize: value << or >> by the byte
 * distance between node scale and the record scale */
static int32_t ray_rescale(int32_t value, int32_t diff)
{
    if (diff < 0) {
        uint32_t sh = (uint32_t)(-diff) & 31;
        return (int32_t)((uint32_t)value << sh);
    }
    if (diff > 0)
        return value >> (diff & 31);
    return value;
}

int32_t ow_hierarchy_raycast(int32_t a0, const int32_t *p_ebx,
                             const int32_t *p_ecx,
                             const uint8_t *node, int32_t st0,
                             int32_t st1, const ow_raycast_globals *g,
                             const ow_raycast_ops *ops)
{
    int32_t L[0x99];
    uint8_t *RB = g->result;
    uint8_t *SC = g->scratch;
    const uint8_t *nd;
    int32_t i;
    memset(L, 0, sizeof L);
    RS(0x22C) = a0;
    RS(0x230) = (int32_t)(uintptr_t)p_ebx;
    RS(0x250) = st0;
    RS(0x254) = st1;
    RS(0x258) = (int32_t)(uintptr_t)node;
    wr32o(RB, 0, 0);
    wr32o(RB, 0x10, 0);
    {
        uint16_t w = 0xFFFF;
        memcpy(RB + 8, &w, 2);
        memcpy(RB + 0xA, &w, 2);
    }
    if (*g->node_cur_a != node) {
        int32_t tmp[3];
        for (i = 0; i < 3; i++)
            tmp[i] = p_ebx[i] - (int32_t)rd32(node + 0xEC + i * 4);
        ray_mat3(ops, 0x4C6610, (const int32_t *)(node + 0xB4), tmp,
                 &RS(0xA8));
        for (i = 0; i < 3; i++)
            tmp[i] = p_ecx[i] - (int32_t)rd32(node + 0xEC + i * 4);
        ray_mat3(ops, 0x4C6610, (const int32_t *)(node + 0xB4), tmp,
                 &RS(0x114));
    } else {
        for (i = 0; i < 3; i++) {
            RS(0x114 + i * 4) = p_ecx[i];
            RS(0xA8 + i * 4) = p_ebx[i];
        }
    }
    {
        int64_t len2;
        int32_t len;
        for (i = 0; i < 3; i++)
            RS(0x6C + i * 4) = RS(0x114 + i * 4) - RS(0xA8 + i * 4);
        len2 = (int64_t)RS(0x6C) * RS(0x6C)
               + (int64_t)RS(0x70) * RS(0x70)
               + (int64_t)RS(0x74) * RS(0x74);
        RS(0x17C) = (int32_t)len2;
        len = ray_iround(sqrt((double)(float)(int32_t)len2));
        RS(0x150) = len;
        if (len > 0) {
            for (i = 0; i < 3; i++)
                RS(0xD8 + i * 4) = (RS(0x6C + i * 4) << 12) / len;
        } else {
            RS(0xD8) = RS(0xDC) = RS(0xE0) = 0;
        }
        wr32o(SC, 4, (uint32_t)RS(0x150));
    }
    nd = (const uint8_t *)(uintptr_t)RS(0x258);
    if ((int32_t)rd32(nd + 0x160) != 0) {
        int32_t q0, saved155 = RS(0x254);
        wr32o((uint8_t *)nd, 0x10, 1);
        wr32o(SC, 0xC, 0);
        RS(0x16C) = 0;
        RS(0x154) = (int32_t)(uintptr_t)RB;
        RS(0x158) = 1;
        RS(0x228) = saved155;
        q0 = *g->scale_52d218; /* 0x4DF86C */
        RS(0x160) = q0;
        wr32o(SC, 0, 0);
        ray_queue_push(g,
                       (const uint8_t *)(uintptr_t)rd32(nd + 0x160),
                       &RS(0xA8), &RS(0xD8), 0, q0, 0, 0);
        {
            int32_t depth = (int32_t)rd32(SC) - 1;
            wr32o(SC, 0, (uint32_t)depth);
            if (depth >= 0)
                RS(0x16C) = (int32_t)(uintptr_t)(RB + 0x34
                            + (size_t)depth * 0x30);
        }
        if ((int32_t)rd32(SC) >= 0)
            goto queue_loop;
    }
    goto sibling_walk;

queue_loop:
    {
        int32_t depth = (int32_t)rd32(SC) - 1;
        wr32o(SC, 0, (uint32_t)depth);
        if (depth >= 0)
            RS(0x16C) = (int32_t)(uintptr_t)(RB + 0x34
                        + (size_t)depth * 0x30);
        if ((int32_t)rd32(SC) < 0)
            goto sibling_walk;
    }
    goto queue_dispatch;

sibling_walk:
    if (RS(0x250) == 0)
        goto main_check;
    wr32o(SC, 4, (uint32_t)RS(0x150));
    RS(0x258) = (int32_t)(uintptr_t)*g->node_cur_b;
    if (RS(0x258) == 0)
        goto main_check;
    for (;;) {
        nd = (const uint8_t *)(uintptr_t)RS(0x258);
        if ((int32_t)rd32(RB) != 0)
            break;
        if ((int32_t)rd32(RB) == (int32_t)rd32(nd + 0xC)
            || (int32_t)rd32(RB) == (int32_t)rd32(nd + 0x10))
            goto next_sibling;
        {
            const uint8_t *sub =
                (const uint8_t *)(uintptr_t)rd32(nd + 0x160);
            int32_t v78[3];
            int16_t di = (int16_t)rd32(sub + 2);
            int16_t si = (int16_t)rd32(sub + 0x16);
            for (i = 0; i < 3; i++) {
                int32_t mv[3];
                mv[0] = RS(0xD8);
                mv[1] = RS(0xDC);
                mv[2] = RS(0xE0);
                v78[i] = (mv[i] * (int32_t)rd32(SC + 4)) >> 12;
            }
            if (RS(0x22C) != (int32_t)rd32(nd + 0x15C)) {
                int32_t hit = ray_call(
                    ops, 0x4C85DC, (int32_t)(uintptr_t)(nd + 0xEC),
                    (int32_t)rd32(sub + 0x10),
                    (int32_t)(uintptr_t)&RS(0xA8),
                    (int32_t)(uintptr_t)v78, 0, 0, 0);
                if (hit != 0) {
                    uint16_t w = (uint16_t)di;
                    memcpy(RB + 0xA, &w, 2);
                    w = (uint16_t)si;
                    memcpy(RB + 0xC, &w, 2);
                    wr32o(RB, 0x20, (uint32_t)(uintptr_t)nd);
                    wr32o(RB, 0, 1);
                }
            }
        }
    next_sibling:
        RS(0x258) = (int32_t)rd32(nd + 0x164);
        if (RS(0x258) == 0)
            break;
    }

main_check:
    if ((RB[0] & 1) == 0)
        goto finish;
    nd = (const uint8_t *)(uintptr_t)RS(0x258);
    if (*g->node_cur_a != nd) {
        /* CAE0A: transform direction back out to the end points */
        int32_t out[3];
        ray_mat3(ops, 0x4C6684, (const int32_t *)(nd + 0xB4),
                 &RS(0x6C), &RS(0xD8));
        (void)out;
        for (i = 0; i < 3; i++) {
            int32_t v = (RS(0x6C + i * 4) * (int32_t)rd32(SC + 4))
                        >> 12;
            wr32o(RB, 0x24 + (size_t)i * 4,
                 (uint32_t)(p_ebx[i] + v));
        }
        goto finish;
    }
    /* in-node quick endpoint */
    {
        int32_t len = (int32_t)rd32(SC + 4);
        for (i = 0; i < 3; i++) {
            int32_t v = (RS(0xD8 + i * 4) * len) >> 12;
            wr32o(RB, 0x24 + (size_t)i * 4, (uint32_t)(p_ebx[i] + v));
        }
    }
    goto finish;

queue_dispatch:
    {
        const uint8_t *rec =
            *(const uint8_t **)(uintptr_t)RS(0x16C);
        uint32_t type = rec[0];
        if (type > 0xF)
            goto advance;
        switch (type) {
        case 1: goto h_type1;
        case 2: goto h_type2;
        case 3: goto h_type3;
        case 4: goto h_type4;
        case 5: goto h_type5;
        case 8: goto h_box;
        case 9: goto h_type9;
        case 11: goto h_type11;
        case 12: goto h_type12;
        case 15: goto h_grid;
        default: goto advance;
        }
    }

advance: /* 0x4CADEA */
    if (RS(0x158) != 0)
        goto queue_loop;
    goto sibling_walk;

h_box: { /* 0x4C9466, register-faithful */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ecx_r = 0, scaled, kk;
    if (rec[7] == 1)
        goto advance;
    if ((int32_t)(int8_t)rec[5] == -2)
        goto advance;
    RS(0x160) = (int32_t)(uintptr_t)rec;
    scaled = ray_rescale((int32_t)rd32(SC + 4),
                         RS(0x15C) - (int32_t)rd32(qe + 0x28));
    for (i = 0; i < 3; i++)
        RS(0x48 + i * 4) = (int32_t)rd32(qe + 4 + (size_t)i * 4)
            + ((int32_t)rd32(qe + 0x10 + (size_t)i * 4) * scaled
               >> 12);
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x10),
             (const int32_t *)(qe + 4), &RS(0xF0));
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x10), &RS(0x48),
             &RS(0x120));
    {
        int32_t bias = (int32_t)rd32(RB + 0x30);
        RS(0x168) = (int32_t)(uintptr_t)RB;
        for (i = 0; i < 3; i++) {
            RS(i * 4) = bias + (int32_t)rd32(rec + 0x34 + i * 4)
                        + RS(0xF0 + i * 4);
            RS(0x30 + i * 4) = bias
                + (int32_t)rd32(rec + 0x34 + i * 4)
                + RS(0x120 + i * 4);
            ecx_r = RS(i * 4);
            if (ecx_r < 0 && RS(0x30 + i * 4) < 0) {
                ecx_r = 0;
                goto box_miss;
            }
        }
        if (rec[4] > 3) {
            ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x40),
                     (const int32_t *)(qe + 4), &RS(0xF0));
            ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x40),
                     &RS(0x48), &RS(0x120));
            RS(0xC) = bias + (int32_t)rd32(rec + 0x64) + RS(0xF0);
            RS(0x3C) = bias + (int32_t)rd32(rec + 0x64) + RS(0x120);
            ecx_r = RS(0xC);
            if (ecx_r < 0 && RS(0x3C) < 0) {
                ecx_r = 0;
                goto box_miss;
            }
        }
        if (rec[4] > 4) {
            RS(0x10) = bias + (int32_t)rd32(rec + 0x68) + RS(0xF4);
            RS(0x40) = bias + (int32_t)rd32(rec + 0x68) + RS(0x124);
            ecx_r = RS(0x10);
            if (ecx_r < 0 && RS(0x40) < 0) {
                ecx_r = 0;
                goto box_miss;
            }
        }
        if (rec[4] > 5) {
            RS(0x14) = bias + (int32_t)rd32(rec + 0x6C) + RS(0xF8);
            RS(0x44) = bias + (int32_t)rd32(rec + 0x6C) + RS(0x128);
            ecx_r = RS(0x14);
            if (ecx_r < 0 && RS(0x44) < 0) {
                ecx_r = 0;
                goto box_miss;
            }
        }
    }
    {
        int32_t n_cross = 0, out_b = 0;
        float best_t;
        for (kk = 0; kk < rec[4]; kk++) {
            if (RS(kk * 4) < 0 && RS(0x30 + kk * 4) >= 0) {
                RS(0x18 + out_b) = kk;
                out_b += 4;
                n_cross++;
            }
        }
        if (n_cross == 0) {
            ecx_r = 0;
            goto box_miss;
        }
        RS(0x174) = 0;
        ecx_r = 0;
        {
            int32_t byte_i;
            for (byte_i = 0; byte_i < n_cross * 4; byte_i += 4) {
                int32_t axis = RS(0x18 + byte_i);
                float t = (float)((double)-RS(axis * 4)
                    / (double)(RS(0x30 + axis * 4) - RS(axis * 4)));
                float best;
                memcpy(&best, &RS(0x174), 4);
                if (t > best) {
                    memcpy(&RS(0x174), &t, 4);
                    ecx_r = axis;
                }
            }
        }
        memcpy(&best_t, &RS(0x174), 4);
        for (i = 0; i < 3; i++)
            RS(0xCC + i * 4) = ray_iround(
                (double)(RS(0x48 + i * 4)
                         - (int32_t)rd32(qe + 4 + (size_t)i * 4))
                * (double)best_t)
                + (int32_t)rd32(qe + 4 + (size_t)i * 4);
    }
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x10),
             &RS(0xCC), &RS(0xF0));
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 0x40),
             &RS(0xCC), &RS(0x120));
    {
        int32_t bias = (int32_t)rd32(RB + 0x30);
        int32_t win = ecx_r;
        if (win != 0
            && bias + (int32_t)rd32(rec + 0x34) + RS(0xF0) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        if (win != 1
            && bias + (int32_t)rd32(rec + 0x38) + RS(0xF4) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        if (win != 2
            && bias + (int32_t)rd32(rec + 0x3C) + RS(0xF8) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        if (win != 3 && rec[4] > 3
            && bias + (int32_t)rd32(rec + 0x64) + RS(0x120) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        if (win != 4 && rec[4] > 4
            && bias + (int32_t)rd32(rec + 0x68) + RS(0x124) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        if (win != 5 && rec[4] > 5
            && bias + (int32_t)rd32(rec + 0x6C) + RS(0x128) < 0) {
            ecx_r = 0;
            goto box_miss;
        }
        wr32o(RB, 0, 1);
        {
            int32_t sel = ecx_r;
            int32_t chain_i;
            const uint8_t *chain_node =
                (const uint8_t *)(uintptr_t)RS(0x234);
            if (sel <= 2) {
                RS(0xE4) = (int32_t)rd32(rec + 0x10 + sel * 0xC);
                RS(0xE8) = (int32_t)rd32(rec + 0x14 + sel * 0xC);
                RS(0xEC) = (int32_t)rd32(rec + 0x18 + sel * 0xC);
            } else {
                sel -= 3;
                RS(0xE4) = (int32_t)rd32(rec + 0x40 + sel * 0xC);
                RS(0xE8) = (int32_t)rd32(rec + 0x44 + sel * 0xC);
                RS(0xEC) = (int32_t)rd32(rec + 0x48 + sel * 0xC);
            }
            chain_i = (int32_t)rd32(chain_node + 0x1C) - 1;
            if (chain_i >= 0) {
                int32_t ecx_b = chain_i * 4;
                for (;;) {
                    const int32_t *mat;
                    int32_t in[3];
                    RS(0xFC) = RS(0xE4);
                    RS(0x100) = RS(0xE8);
                    RS(0x104) = RS(0xEC);
                    ecx_b -= 4;
                    mat = (const int32_t *)(uintptr_t)
                        rd32o(SC + 0x14, (size_t)ecx_b);
                    in[0] = RS(0xFC);
                    in[1] = RS(0x100);
                    in[2] = RS(0x104);
                    chain_i--;
                    ray_mat3(ops, 0x4C6684, mat, in, &RS(0xE4));
                    if (ecx_b < 0)
                        break;
                }
            }
            wr32o(RB, 0x14, (uint32_t)-RS(0xE4));
            wr32o(RB, 0x18, (uint32_t)-RS(0xE8));
            wr32o(RB, 0x1C, (uint32_t)-RS(0xEC));
        }
        wr32o(SC, 4, (uint32_t)ray_iround(
                 (double)(int32_t)rd32(SC + 4)
                 * (double)rf32((const uint8_t *)&RS(0x174))));
        goto hit_tail;
    }

box_miss:
    wr32o(RB, 0x10, (uint32_t)ecx_r);
    if ((int32_t)rd32(RB) == 0)
        goto advance;
    if (RS(0x228) == 0)
        goto advance;
    RS(0x158) = 0;
    goto advance;
}

hit_tail: { /* 0x4CAD3D: enqueue the hit record's children */
    const uint8_t *rec = (const uint8_t *)(uintptr_t)RS(0x1AC);
    const uint8_t *qe = (const uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebp_v;
    int32_t count;
    int32_t idx;
    if ((uint16_t)rd32(rec + 2) != 0) {
        ebp_v = (uint16_t)rd32(rec + 8);
        RS(0x21C) = (uint16_t)rd32(rec + 2);
    } else {
        RS(0x21C) = (int32_t)rd32(qe + 0x24);
        ebp_v = (int32_t)rd32(qe + 0x20);
    }
    if ((int32_t)rd32(RB) != 0 && RS(0x228) != 0)
        RS(0x158) = 0;
    count = rec[0xA];
    for (idx = 0; idx < count; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 4
                + (size_t)idx * 4 + 4);
        ray_queue_push(g, child,
                       (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C),
                       ebp_v, RS(0x21C), (int32_t)rd32(qe + 0x28));
    }
    goto advance;
}

h_type1: { /* 0x4C9B6D */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t scaled, ebp_v, idx, cnt;
    if (rec[0x15] & 1)
        goto advance;
    scaled = ray_rescale((int32_t)rd32(SC + 4),
                         RS(0x15C) - (int32_t)rd32(qe + 0x28));
    for (i = 0; i < 3; i++)
        RS(0x54 + i * 4) = (int32_t)rd32(qe + 4 + (size_t)i * 4)
            + ((int32_t)rd32(qe + 0x10 + (size_t)i * 4) * scaled
               >> 12);
    if (ray_call(ops, 0x4C85DC, (int32_t)(uintptr_t)(rec + 4),
                 (int32_t)rd32(rec + 0x10),
                 (int32_t)(uintptr_t)&RS(0x54),
                 (int32_t)(uintptr_t)&RS(0x54), 0, 0, 0)
        == 0)
        goto advance;
    if ((uint16_t)rd32(rec + 2) == 0) {
        RS(0x210) = (int32_t)rd32(qe + 0x20);
        ebp_v = (int32_t)rd32(qe + 0x24);
    } else {
        RS(0x210) = (uint16_t)rd32(rec + 2);
        ebp_v = (uint16_t)rd32(rec + 0x16);
    }
    cnt = rec[0x14];
    RS(0x178) = cnt;
    if (cnt <= 0)
        goto advance;
    for (idx = 0; idx < cnt; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 0x18
                + (size_t)idx * 4);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C), RS(0x210), ebp_v,
                       (int32_t)rd32(qe + 0x28));
    }
    goto advance;
}

h_type2: { /* 0x4C9CB3 */
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    const uint8_t *node2 =
        (const uint8_t *)(uintptr_t)rd32(qe);
    int32_t scaled, mind, s19;
    int32_t ebp_i;
    RS(0x180) = (int32_t)(uintptr_t)node2;
    RS(0x188) = 1;
    scaled = ray_rescale((int32_t)rd32(SC + 4),
                         *g->scale_52d218
                             - (int32_t)rd32(qe + 0x28));
    for (i = 0; i < 3; i++) {
        RS(0xB4 + i * 4) = (int32_t)rd32(node2 + 4 + i * 4)
                           - (int32_t)rd32(qe + 4 + (size_t)i * 4);
        RS(0x90 + i * 4) = (int32_t)rd32(node2 + 4 + i * 4)
            - (((int32_t)rd32(qe + 0x10 + (size_t)i * 4) * scaled)
               >> 12)
            + (int32_t)rd32(qe + 4 + (size_t)i * 4);
    }
    s19 = (uint8_t)qe[0x28];
    {
        int32_t d2a, d1a;
        for (i = 0; i < 3; i++) {
            RS(0xB4 + i * 4) >>= (s19 & 31);
            RS(0x90 + i * 4) >>= (s19 & 31);
        }
        d2a = RS(0xB4) * RS(0xB4) + RS(0xB8) * RS(0xB8)
              + RS(0xBC) * RS(0xBC);
        d1a = RS(0x90) * RS(0x90) + RS(0x94) * RS(0x94)
              + RS(0x98) * RS(0x98);
        mind = d1a < d2a ? d1a : d2a;
    }
    RS(0x184) = mind;
    if ((int32_t)rd32(node2 + 0x10) <= 0)
        goto advance;
    if (RS(0x188) == 0)
        goto advance;
    for (ebp_i = 0; ebp_i < (int32_t)rd32(node2 + 0x10); ebp_i++) {
        const uint8_t *entry =
            (const uint8_t *)(uintptr_t)rd32(node2 + 0x14
                + (size_t)ebp_i * 4);
        if ((uint32_t)mind >= rd32(entry + 4)
            && (uint32_t)mind < rd32(entry)) {
            const uint8_t *child =
                (const uint8_t *)(uintptr_t)rd32(entry + 8);
            /* the original also zeroes [esp+0x18C] here */
            ray_queue_push(g, child, (const int32_t *)(qe + 4),
                           (const int32_t *)(qe + 0x10),
                           (int32_t)rd32(qe + 0x1C),
                           (int32_t)rd32(qe + 0x20),
                           (int32_t)rd32(qe + 0x24),
                           (int32_t)rd32(qe + 0x28));
        }
    }
    goto advance;
}

h_type4: { /* 0x4C9EF7 */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebp_v, idx, cnt;
    if (rec[0x13] & 1)
        goto advance;
    for (i = 0; i < 3; i++)
        wr32o(qe, 4 + (size_t)i * 4,
             rd32(qe + 4 + (size_t)i * 4)
                 - rd32(rec + 4 + (size_t)i * 4));
    if ((uint16_t)rd32(rec + 2) == 0) {
        RS(0x214) = (int32_t)rd32(qe + 0x20);
        RS(0x220) = (int32_t)rd32(qe + 0x24);
        ebp_v = (int32_t)rd32(rec + 0x24);
    } else {
        RS(0x214) = (uint16_t)rd32(rec + 2);
        RS(0x220) = (uint16_t)rd32(rec + 0x10);
        ebp_v = (int32_t)(uintptr_t)rec;
    }
    cnt = rec[0x12];
    RS(0x178) = cnt;
    if (cnt <= 0)
        goto advance;
    for (idx = 0; idx < cnt; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 0x10
                + (size_t)idx * 4);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C), RS(0x214),
                       RS(0x220), (int32_t)rd32(qe + 0x28));
    }
    goto advance;
}

h_type5: { /* 0x4C9FD2 */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebp_v, idx, cnt;
    int32_t local3[3];
    if (rec[0x37] & 1)
        goto advance;
    RS(0x194) = (int32_t)(uintptr_t)rec;
    for (i = 0; i < 3; i++)
        wr32o(qe, 4 + (size_t)i * 4,
             rd32(qe + 4 + (size_t)i * 4)
                 - rd32(rec + 0x28 + (size_t)i * 4));
    for (i = 0; i < 3; i++)
        local3[i] = (int32_t)rd32(qe + 4 + (size_t)i * 4);
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 4), local3,
             &RS(0x108));
    for (i = 0; i < 3; i++)
        local3[i] = (int32_t)rd32(qe + 0x10 + (size_t)i * 4);
    ray_mat3(ops, 0x4C6610, (const int32_t *)(rec + 4), local3,
             &RS(0x144));
    {
        int32_t cnt1c = (int32_t)rd32(qe + 0x1C);
        wr32o((uint8_t *)(uintptr_t)
                 rd32(SC + 0x14 + (size_t)cnt1c * 4),
             0, (uint32_t)(uintptr_t)(rec + 4));
        wr32o(qe, 0x1C, (uint32_t)(cnt1c + 1));
    }
    if ((uint16_t)rd32(rec + 2) == 0) {
        RS(0x218) = (int32_t)rd32(qe + 0x20);
        ebp_v = (int32_t)rd32(qe + 0x24);
    } else {
        RS(0x218) = (uint16_t)rd32(rec + 2);
        ebp_v = (uint16_t)rd32(rec + 0x34);
    }
    cnt = rec[0x36];
    for (idx = 0; idx < cnt; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 0x34
                + (size_t)idx * 4 + 4);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C), ebp_v, RS(0x218),
                       (int32_t)rd32(qe + 0x28));
    }
    goto advance;
}

h_type9: { /* 0x4CA13B: single queue push */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebx_v, eax_v;
    const uint8_t *child;
    int32_t v170 = RS(0x170);
    const int32_t *vec_a, *vec_b;
    ebx_v = (uint16_t)rd32(rec + 2);
    if (ebx_v == 0) {
        eax_v = (int32_t)rd32(qe + 0x24);
        ebx_v = (int32_t)rd32(qe + 0x20);
    } else {
        eax_v = (uint16_t)rd32(rec + 4);
    }
    /* [esp+0x170] is never written before this read in the
     * original; every other handler uses the queue entry here */
    vec_a = (const int32_t *)((v170 ? (const uint8_t *)(uintptr_t)v170
                                     : qe)
                              + 4);
    vec_b = (const int32_t *)((v170 ? (const uint8_t *)(uintptr_t)v170
                                     : qe)
                              + 0x10);
    child = (const uint8_t *)(uintptr_t)rd32(rec + 0x10
        + (size_t)(uint8_t)rec[7] * 4);
    ray_queue_push(g, child, vec_a, vec_b,
                   (int32_t)rd32(qe + 0x1C), ebx_v, eax_v,
                   (int32_t)rd32(qe + 0x28));
    goto advance;
}

h_type3: { /* 0x4CA1AA */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebx_v, edx_v;
    const uint8_t *child;
    int32_t v170 = RS(0x170);
    const int32_t *vec_a, *vec_b;
    edx_v = (uint16_t)rd32(rec + 2);
    if (edx_v == 0) {
        ebx_v = (int32_t)rd32(qe + 0x24);
        edx_v = (int32_t)rd32(qe + 0x20);
    } else {
        ebx_v = (uint8_t)rec[4];
        edx_v = (uint16_t)rd32(rec + 2);
    }
    vec_a = (const int32_t *)((v170 ? (const uint8_t *)(uintptr_t)v170
                                     : qe)
                              + 4);
    vec_b = (const int32_t *)((v170 ? (const uint8_t *)(uintptr_t)v170
                                     : qe)
                              + 0x10);
    child = (const uint8_t *)(uintptr_t)rd32(rec + 0x20
        + (size_t)(uint8_t)rec[0xC] * 4);
    ray_queue_push(g, child, vec_a, vec_b,
                   (int32_t)rd32(qe + 0x1C), edx_v, ebx_v,
                   (int32_t)rd32(qe + 0x28));
    goto advance;
}

h_type12: { /* 0x4CA21B: rescale queue vecA in place, then
               push word[rec+6] children */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t diff = (int32_t)rd32(qe + 0x28)
                   - (uint16_t)rd32(rec + 4);
    int32_t idx, cnt;
    if (diff < 0) {
        uint32_t sh = (uint32_t)(-diff) & 31;
        for (i = 0; i < 3; i++)
            wr32o(qe, 4 + (size_t)i * 4,
                 rd32(qe + 4 + (size_t)i * 4) << sh);
    } else if (diff > 0) {
        for (i = 0; i < 3; i++)
            wr32o(qe, 4 + (size_t)i * 4,
                 (uint32_t)((int32_t)rd32(qe + 4 + (size_t)i * 4)
                            >> (diff & 31)));
    }
    cnt = (uint16_t)rd32(rec + 6);
    for (idx = 0; idx < cnt; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 4
                + (size_t)idx * 4 + 4);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C),
                       (int32_t)rd32(qe + 0x20),
                       (int32_t)rd32(qe + 0x24),
                       (int32_t)rd32(qe + 0x28));
    }
    goto advance;
}

h_type11: { /* 0x4CA2DD */
    const uint8_t *rec = *(const uint8_t **)(uintptr_t)RS(0x16C);
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    int32_t ebp_v, edx_v, idx, cnt;
    if (rec[4] & 1)
        goto advance;
    if ((uint16_t)rd32(rec + 2) == 0) {
        RS(0x19C) = (int32_t)rd32(qe + 0x20);
        edx_v = (int32_t)rd32(qe + 0x24);
    } else {
        RS(0x19C) = (uint16_t)rd32(rec + 2);
        edx_v = (uint8_t)rec[5];
    }
    RS(0x1A0) = edx_v;
    RS(0x198) = (int32_t)(uintptr_t)qe;
    RS(0x1A8) = 1;
    RS(0x1A4) = (int32_t)rd32(qe);
    RS(0x20C) = RS(0x1A4);
    cnt = rec[0xA];
    for (idx = 0; idx < cnt; idx++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 4
                + (size_t)idx * 4 + 4);
        ebp_v = (uint16_t)rd32(rec + (size_t)idx * 4 + 0xC + 4);
        if ((uint16_t)rd32(rec + 2) == 0 && idx > 0)
            ebp_v = (int32_t)rd32(qe + 0x24);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C), ebp_v, RS(0x21C),
                       (int32_t)rd32(qe + 0x28));
        if (RS(0x1A8) != 0 && RS(0x1A4) != 0
            && (int32_t)rd32((const uint8_t *)(uintptr_t)RS(0x1A4)
                              + 8)
                   != 0) {
            const uint8_t *inner =
                (const uint8_t *)(uintptr_t)RS(0x198);
            const uint8_t *child2 =
                (const uint8_t *)(uintptr_t)rd32(
                    (const uint8_t *)(uintptr_t)RS(0x1A4) + 8);
            ray_queue_push(
                g, child2, (const int32_t *)(qe + 4),
                (const int32_t *)(qe + 0x10),
                (int32_t)rd32(inner + 0x1C),
                (int32_t)rd32((const uint8_t *)(uintptr_t)RS(0x1A4)
                              + 8),
                ebp_v, (int32_t)rd32(inner + 0x28));
        }
        if (RS(0x1A8) != 0 && RS(0x1A4) != 0
            && (int32_t)rd32((const uint8_t *)(uintptr_t)RS(0x1A4)
                              + 0xC)
                   != 0) {
            const uint8_t *inner =
                (const uint8_t *)(uintptr_t)RS(0x198);
            const uint8_t *child2 =
                (const uint8_t *)(uintptr_t)rd32(
                    (const uint8_t *)(uintptr_t)RS(0x1A4) + 0xC);
            ray_queue_push(
                g, child2, (const int32_t *)(qe + 4),
                (const int32_t *)(qe + 0x10),
                (int32_t)rd32(inner + 0x1C),
                (int32_t)rd32((const uint8_t *)(uintptr_t)RS(0x1A4)
                              + 0xC),
                ebp_v, (int32_t)rd32(inner + 0x28));
        }
        RS(0x20C) += 4;
    }
    goto advance;
}

h_grid: { /* 0x4CA511: heightfield grid DDA */
    uint8_t *qe = (uint8_t *)(uintptr_t)RS(0x16C);
    const uint8_t *grid = (const uint8_t *)(uintptr_t)rd32(qe);
    uint8_t *cellb = SC + 0x50;
    int32_t scaled;
    int32_t edx_r, ecx_r, ebx_r, esi_r, edi_r, ebp_r;
    RS(0x1AC) = (int32_t)(uintptr_t)grid;
    scaled = ray_rescale((int32_t)rd32(SC + 4),
                         RS(0x15C) - (int32_t)rd32(qe + 0x28));
    for (i = 0; i < 3; i++)
        RS(0x9C + i * 4) = (int32_t)rd32(qe + 4 + (size_t)i * 4)
            + (((int32_t)rd32(qe + 0x10 + (size_t)i * 4) * scaled)
               >> 12);
    RS(0x1B0) = (int32_t)(uintptr_t)RB;
    RS(0x238) = (int32_t)(uintptr_t)qe;
    for (i = 0; i < 3; i++)
        wf32(cellb + 0x38 + i * 4, (float)RS(0x9C + i * 4));
    wr32o(SC, 0xB0, rd32(grid + 4));
    for (i = 0; i < 3; i++)
        wr32o(cellb, 0x20 + (size_t)i * 4,
             rd32(qe + 4 + (size_t)i * 4));
    RS(0x138) = RS(0x9C);
    RS(0x13C) = RS(0xA0);
    RS(0x140) = RS(0xA4);
    for (i = 0; i < 3; i++)
        wf32(cellb + 0x2C + i * 4,
             (float)(int32_t)rd32(qe + 4 + (size_t)i * 4));
    wf32(cellb + 0x44,
         (float)(RS(0x138) - (int32_t)rd32(cellb + 0x20)));
    wf32(cellb + 0x48,
         (float)(RS(0x13C) - (int32_t)rd32(cellb + 0x24)));
    wf32(cellb + 0x4C,
         (float)(RS(0x140) - (int32_t)rd32(cellb + 0x28)));
    /* [1B4] = qe scale byte + grid shift bytes */
    RS(0x1B4) = (int32_t)rd32(qe + 0x28) + grid[0x18];
    RS(0x1B8) = (int32_t)rd32(qe + 0x28) + grid[0x1A];
    {
        int32_t clip = ray_call(
            ops, 0x4CBAFC, (int32_t)(uintptr_t)(cellb + 0x20),
            (int32_t)(uintptr_t)&RS(0x138),
            (int32_t)rd32(grid + 0xC),
            (int32_t)rd32(grid + 0xC) + (int32_t)rd32(grid + 4),
            (int32_t)rd32(grid + 0x10),
            (int32_t)rd32(grid + 0x10) + (int32_t)rd32(grid + 8),
            0);
        if (clip == 0)
            goto advance;
    }
    /* DDA setup */
    edx_r = ((int32_t)rd32(cellb + 0x20) - (int32_t)rd32(grid + 0xC))
            >> (RSB(0x1B4) & 31);
    RS(0x1BC) = ((int32_t)rd32(cellb + 0x24)
                 - (int32_t)rd32(grid + 0x10)) >> (RSB(0x1B8) & 31);
    RS(0x1C0) = (RS(0x138) - (int32_t)rd32(grid + 0xC))
                >> (RSB(0x1B4) & 31);
    RS(0x1C4) = (RS(0x13C) - (int32_t)rd32(grid + 0x10))
                >> (RSB(0x1B8) & 31);
    RS(0x1C8) = (int32_t)rd32(grid + 4) >> (RSB(0x1B4) & 31);
    RS(0x23C) = (int32_t)rd32(grid + 8) >> (RSB(0x1B8) & 31);
    edi_r = (grid[0x1C] & 1) ? 0x28 : 0x14;
    ebp_r = RS(0x1C8) * edi_r;
    esi_r = 1 << (RSB(0x1B4) & 31);
    ebx_r = 1 << (RSB(0x1B8) & 31);
    wr32o(cellb, 8,
         (uint32_t)(((int32_t)rd32(cellb + 0x20)
                     - (int32_t)rd32(grid + 0xC))
                    >> (RSB(0x1B4) & 31)
                    << (RSB(0x1B4) & 31))
         + rd32(grid + 0xC));
    wr32o(cellb, 0xC,
         rd32(cellb + 8) + (uint32_t)esi_r);
    wr32o(cellb, 0x10,
         (uint32_t)(((int32_t)rd32(cellb + 0x24)
                     - (int32_t)rd32(grid + 0x10))
                    >> (RSB(0x1B8) & 31)
                    << (RSB(0x1B8) & 31))
         + rd32(grid + 0x10));
    wr32o(cellb, 0x14,
         rd32(cellb + 0x10) + (uint32_t)ebx_r);
    wr32o(cellb, 4,
         (uint32_t)(uintptr_t)(grid + 0x20
             + (size_t)(RS(0x1BC) * RS(0x1C8) + edx_r)
                   * (size_t)edi_r));
    wr32o(cellb, 0x4C, (uint32_t)(uintptr_t)grid);
    RS(0x1D8) = RS(0x1C0) - edx_r;
    RS(0x1DC) = RS(0x1D8) < 0 ? -RS(0x1D8) : RS(0x1D8);
    {
        int32_t dyv = RS(0x1C4) - RS(0x1BC);
        RS(0x1E0) = dyv < 0 ? -dyv : dyv;
        (void)dyv;
    }
    if (RS(0x1D8) < 0) {
        RS(0x1CC) = -1;
        edi_r = -edi_r;
        esi_r = -esi_r;
    } else {
        RS(0x1CC) = 1;
    }
    if (RS(0x1C4) - RS(0x1BC) < 0) {
        RS(0x1D0) = -1;
        ebp_r = -ebp_r;
        ebx_r = -ebx_r;
    } else {
        RS(0x1D0) = 1;
    }
    RS(0x204) = RS(0x1DC) * 2;
    RS(0x208) = RS(0x1E0) * 2;
    ecx_r = edx_r;
    edx_r = RS(0x1BC);
    if (RS(0x1DC) < RS(0x1E0)) {
        /* Y-major loop at 0x4CAAD9 */
        RS(0x1D4) = RS(0x204) - RS(0x1E0);
        RS(0x200) = RS(0x204);
        RS(0x1FC) = RS(0x208);
        RS(0x1F8) = RS(0x23C) - 1;
        for (;;) {
            if (ow_heightfield_cell_ray_test(cellb))
                goto grid_hit;
            ecx_r += RS(0x1CC);
            if (ecx_r >= 0 && ecx_r <= RS(0x1F8)) {
                wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)edi_r);
                wr32o(cellb, 8, rd32(cellb + 8) + (uint32_t)esi_r);
                wr32o(cellb, 0xC,
                     rd32(cellb + 0xC) + (uint32_t)esi_r);
                if (ow_heightfield_cell_ray_test(cellb))
                    goto grid_hit;
                wr32o(cellb, 4, rd32(cellb + 4) - (uint32_t)edi_r);
                wr32o(cellb, 8, rd32(cellb + 8) - (uint32_t)esi_r);
                wr32o(cellb, 0xC,
                     rd32(cellb + 0xC) - (uint32_t)esi_r);
            }
            ecx_r -= RS(0x1CC);
            ecx_r -= RS(0x1CC);
            if (ecx_r >= 0 && ecx_r <= RS(0x1F8)) {
                wr32o(cellb, 4, rd32(cellb + 4) - (uint32_t)edi_r);
                wr32o(cellb, 8, rd32(cellb + 8) - (uint32_t)esi_r);
                wr32o(cellb, 0xC,
                     rd32(cellb + 0xC) - (uint32_t)esi_r);
                if (ow_heightfield_cell_ray_test(cellb))
                    goto grid_hit;
                wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)edi_r);
                wr32o(cellb, 8, rd32(cellb + 8) + (uint32_t)esi_r);
                wr32o(cellb, 0xC,
                     rd32(cellb + 0xC) + (uint32_t)esi_r);
            }
            ecx_r += RS(0x1CC);
            if (edx_r == RS(0x1C4))
                goto advance;
            if (RS(0x1D4) > 0) {
                wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)edi_r);
                wr32o(cellb, 8, rd32(cellb + 8) + (uint32_t)esi_r);
                wr32o(cellb, 0xC,
                     rd32(cellb + 0xC) + (uint32_t)esi_r);
                ecx_r += RS(0x1CC);
                RS(0x1D4) -= RS(0x200);
            }
            wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)ebp_r);
            wr32o(cellb, 0x10,
                 rd32(cellb + 0x10) + (uint32_t)ebx_r);
            wr32o(cellb, 0x14,
                 rd32(cellb + 0x14) + (uint32_t)ebx_r);
            edx_r += RS(0x1D0);
            RS(0x1D4) += RS(0x1FC);
        }
    }
    /* X-major loop at 0x4CA975 */
    RS(0x224) = RS(0x208) - RS(0x1DC);
    RS(0x1F4) = RS(0x208);
    RS(0x1F0) = RS(0x204);
    RS(0x1EC) = RS(0x23C) - 1;
    for (;;) {
        if (ow_heightfield_cell_ray_test(cellb))
            goto grid_hit;
        edx_r += RS(0x1D0);
        if (edx_r >= 0 && edx_r <= RS(0x1EC)) {
            wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)ebp_r);
            wr32o(cellb, 0x10, rd32(cellb + 0x10) + (uint32_t)ebx_r);
            wr32o(cellb, 0x14, rd32(cellb + 0x14) + (uint32_t)ebx_r);
            if (ow_heightfield_cell_ray_test(cellb))
                goto grid_hit;
            wr32o(cellb, 4, rd32(cellb + 4) - (uint32_t)ebp_r);
            wr32o(cellb, 0x10, rd32(cellb + 0x10) - (uint32_t)ebx_r);
            wr32o(cellb, 0x14, rd32(cellb + 0x14) - (uint32_t)ebx_r);
        }
        edx_r -= RS(0x1D0);
        edx_r -= RS(0x1D0);
        if (edx_r >= 0 && edx_r <= RS(0x1EC)) {
            wr32o(cellb, 4, rd32(cellb + 4) - (uint32_t)ebp_r);
            wr32o(cellb, 0x10, rd32(cellb + 0x10) - (uint32_t)ebx_r);
            wr32o(cellb, 0x14, rd32(cellb + 0x14) - (uint32_t)ebx_r);
            if (ow_heightfield_cell_ray_test(cellb))
                goto grid_hit;
            wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)ebp_r);
            wr32o(cellb, 0x10, rd32(cellb + 0x10) + (uint32_t)ebx_r);
            wr32o(cellb, 0x14, rd32(cellb + 0x14) + (uint32_t)ebx_r);
        }
        edx_r += RS(0x1D0);
        if (ecx_r == RS(0x1C0))
            goto advance;
        if (RS(0x224) > 0) {
            wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)ebp_r);
            wr32o(cellb, 0x10, rd32(cellb + 0x10) + (uint32_t)ebx_r);
            wr32o(cellb, 0x14, rd32(cellb + 0x14) + (uint32_t)ebx_r);
            edx_r += RS(0x1D0);
            RS(0x224) -= RS(0x1F0);
        }
        wr32o(cellb, 4, rd32(cellb + 4) + (uint32_t)edi_r);
        wr32o(cellb, 8, rd32(cellb + 8) + (uint32_t)esi_r);
        wr32o(cellb, 0xC, rd32(cellb + 0xC) + (uint32_t)esi_r);
        ecx_r += RS(0x1CC);
        RS(0x224) += RS(0x1F4);
    }

grid_hit:
    goto hit_tail;
}

finish:
    return (int32_t)(uintptr_t)g->result;
}

/* hierarchy_collide (0x4E82E4), batch 138 - see
 * owhook.h. Slot-transcribed: CL(off) mirrors
 * dword [esp+off] in the replicated 0x20C frame. */
static int32_t crd(const uint8_t *p, size_t at)
{
    return (int32_t)rd32(p + at);
}
static void cwr(uint8_t *p, size_t at, int32_t v)
{
    wr32o(p, at, (uint32_t)v);
}
static void *crdp(const uint8_t *p, size_t at)
{
    return (void *)(uintptr_t)rd32(p + at);
}
static void cwrp(uint8_t *p, size_t at, const void *v)
{
    wr32o(p, at, (uint32_t)(uintptr_t)v);
}
static uint16_t cr16(const uint8_t *p, size_t at)
{
    uint16_t v;
    memcpy(&v, p + at, 2);
    return v;
}
static void cwr16(uint8_t *p, size_t at, uint16_t v)
{
    memcpy(p + at, &v, 2);
}

#define CL(off) crd(loc, (off))
#define CLW(off, v) cwr(loc, (off), (v))
#define CLP(off) ((uint8_t *)crdp(loc, (off)))
#define CLWP(off, v) cwrp(loc, (off), (v))

/* cstate offsets from 0x1353734 */
#define CS_REMAIN 0x00
#define CS_HIT 0x04
#define CS_FAST 0x08
#define CS_TYPE 0x0C
#define CS_FUDGE 0x10
#define CS_EARLY 0x14
#define CS_BYTE59 0x25

static void col_push(const ow_collide_globals *g,
                     const uint8_t *node, const int32_t *vec,
                     int32_t ebx, int32_t ecx, int32_t s0,
                     int32_t s1)
{
    int32_t n = *g->stack_n;
    uint8_t *e = *g->stack_base + (size_t)n * 0x20;
    cwrp(e, 0, node);
    cwr(e, 4, vec[0]);
    cwr(e, 8, vec[1]);
    cwr(e, 0xC, vec[2]);
    cwr(e, 0x10, ebx);
    cwr(e, 0x14, ecx);
    cwr(e, 0x18, s0);
    cwr(e, 0x1C, s1);
    if (n < 0xC8)
        n++;
    *g->stack_n = n;
}

static void col_mat3(const ow_collide_ops *ops, uint32_t va,
                     const void *mat, const void *in,
                     void *out)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)mat;
    a.edx = (int32_t)(uintptr_t)in;
    a.ebx = (int32_t)(uintptr_t)out;
    (void)ops->call_regs(va, &a);
}

static int32_t col_isqrt(int32_t v, int32_t shift)
{
    /* the by-hand integer sqrt (0x40000000 bit
     * descent), then sar by the shift byte */
    uint32_t rem, root = 0, bit = 0x40000000u;
    if (v == 0)
        return 0;
    rem = (uint32_t)(v < 0 ? -v : v);
    while (bit != 0) {
        int32_t diff = (int32_t)(rem - bit);
        if (diff >= 0 && (int32_t)(diff - (int32_t)root) >= 0) {
            rem = (uint32_t)(diff - (int32_t)root);
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)root >> (shift & 0x1F);
}

int32_t ow_hierarchy_collide(uint8_t *obj, const int32_t *pos,
                             uint8_t *movers, int32_t extra,
                             const ow_collide_globals *g,
                             const ow_collide_ops *ops)
{
    uint8_t loc[0x20C];
    memset(loc, 0, sizeof loc);
    CLWP(0x160, NULL);
    *g->stack_n = 0;
    CLW(0x158, (int32_t)(uintptr_t)movers);
    CLW(0x15C, extra);
    col_push(g, (const uint8_t *)crdp(obj, 0x160), pos,
             *g->saved4, 0, 0, *g->base_shift);
    for (;;) {
        uint8_t *work;
        const uint8_t *node;
    loop_head:
        if (crd(g->cstate, CS_REMAIN) < 1)
            break;
        *g->stack_n -= 1;
        if (*g->stack_n >= 0)
            CLWP(0x160,
                 *g->stack_base + (size_t)*g->stack_n * 0x20);
        if (*g->stack_n < 0)
            break;
        work = CLP(0x160);
        node = (const uint8_t *)crdp(work, 0);
        if (node[0] > 0xF)
            goto loop_head;
        switch (node[0]) {
        case 1: {
            int32_t vis, cnt, j;
            const uint8_t *child = node;
            int32_t f5, s0;
            if ((node[0x15] & 1) != 0)
                break;
            if ((node[0x15] & 4) != 0) {
                vis = 1;
            } else {
                int32_t radius = crd(node, 0x10);
                if (radius > 0xB504) {
                    vis = 1;
                } else {
                    int32_t d0 = crd(node, 4) - crd(work, 4);
                    int32_t d1 = crd(node, 8) - crd(work, 8);
                    int32_t d2 = crd(node, 0xC)
                        - crd(work, 0xC);
                    int32_t dist = d0 * d0 + d1 * d1 + d2 * d2;
                    vis = (dist >= 0
                           && dist < radius * radius
                                   + CL(0x15C))
                        ? 1
                        : 0;
                }
            }
            if (!vis)
                break;
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = cr16(node, 0x16);
                f5 = cr16(node, 2);
            }
            cnt = node[0x14];
            for (j = 0; j < cnt; j++) {
                col_push(g,
                         (const uint8_t *)crdp(child, 0x18),
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), f5, s0,
                         crd(work, 0x1C));
                child += 4;
            }
            break;
        }
        case 2: {
            int32_t cl = (uint8_t)crd(work, 0x1C) & 0x1F;
            int32_t t0 = (crd(node, 4) - crd(work, 4)) >> cl;
            int32_t t1 = (crd(node, 8) - crd(work, 8)) >> cl;
            int32_t t2 = (crd(node, 0xC) - crd(work, 0xC))
                >> cl;
            uint32_t dist = (uint32_t)(t0 * t0 + t1 * t1
                                       + t2 * t2);
            int32_t found = 1, bi;
            for (bi = 0; bi < crd(node, 0x10) && found;
                 bi++) {
                const uint8_t *band = (const uint8_t *)
                    crdp(node + (size_t)bi * 4, 0x14);
                if (dist >= (uint32_t)crd(band, 4)
                    && dist < (uint32_t)crd(band, 0)) {
                    col_push(
                        g, (const uint8_t *)crdp(band, 8),
                        (const int32_t *)(work + 4),
                        crd(work, 0x10), crd(work, 0x14),
                        crd(work, 0x18), crd(work, 0x1C));
                    found = 0;
                }
            }
            break;
        }
        case 3: {
            int32_t f5, s0;
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = node[4];
                f5 = cr16(node, 2);
            }
            col_push(g,
                     (const uint8_t *)crdp(
                         node, 0x20 + (size_t)node[0x0C] * 4),
                     (const int32_t *)(work + 4),
                     crd(work, 0x10), f5, s0,
                     crd(work, 0x1C));
            break;
        }
        case 4: {
            int32_t cnt, j, f5, s0;
            const uint8_t *child = node;
            if ((node[0x13] & 1) != 0)
                break;
            cwr(work, 4, crd(work, 4) - crd(node, 4));
            cwr(work, 8, crd(work, 8) - crd(node, 8));
            cwr(work, 0xC, crd(work, 0xC) - crd(node, 0xC));
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = cr16(node, 0x10);
                f5 = cr16(node, 2);
            }
            cnt = node[0x12];
            child += 4;
            for (j = 0; j < cnt; j++) {
                col_push(g,
                         (const uint8_t *)crdp(child, 0x10),
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), f5, s0,
                         crd(work, 0x1C));
                child += 4;
            }
            break;
        }
        case 5: {
            int32_t cnt, j, f5, s0;
            const uint8_t *child = node;
            if ((node[0x37] & 1) != 0)
                break;
            cwr(work, 4, crd(work, 4) - crd(node, 0x28));
            cwr(work, 8, crd(work, 8) - crd(node, 0x2C));
            cwr(work, 0xC, crd(work, 0xC) - crd(node, 0x30));
            memcpy(loc + 0x108, work + 4, 0xC);
            col_mat3(ops, 0x4C6610, node + 4, loc + 0x108,
                     work + 4);
            cwrp(g->mat_ptrs, (size_t)crd(work, 0x10) * 4,
                 node + 4);
            cwr(work, 0x10, crd(work, 0x10) + 1);
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = cr16(node, 0x34);
                f5 = cr16(node, 2);
            }
            cnt = node[0x36];
            child += 4;
            for (j = 0; j < cnt; j++) {
                col_push(g,
                         (const uint8_t *)crdp(child, 0x34),
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), f5, s0,
                         crd(work, 0x1C));
                child += 4;
            }
            break;
        }
        case 9: {
            int32_t f5, s0;
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = cr16(node, 4);
                f5 = cr16(node, 2);
            }
            col_push(g,
                     (const uint8_t *)crdp(
                         node, 0x10 + (size_t)node[7] * 4),
                     (const int32_t *)(work + 4),
                     crd(work, 0x10), f5, s0,
                     crd(work, 0x1C));
            break;
        }
        case 0xC: {
            int32_t diff = crd(work, 0x1C)
                - (int32_t)cr16(node, 4);
            int32_t cnt, j;
            const uint8_t *child = node;
            if (diff < 0) {
                int32_t sh = -diff;
                cwr(work, 4, crd(work, 4) << (sh & 0x1F));
                cwr(work, 8, crd(work, 8) << (sh & 0x1F));
                cwr(work, 0xC,
                    crd(work, 0xC) << (sh & 0x1F));
            } else if (diff > 0) {
                cwr(work, 4, crd(work, 4) >> (diff & 0x1F));
                cwr(work, 8, crd(work, 8) >> (diff & 0x1F));
                cwr(work, 0xC,
                    crd(work, 0xC) >> (diff & 0x1F));
            }
            cnt = cr16(node, 6);
            child += 4;
            for (j = 0; j < cnt; j++) {
                col_push(g,
                         (const uint8_t *)crdp(child, 4),
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), crd(work, 0x14),
                         crd(work, 0x18), cr16(node, 4));
                child += 4;
            }
            break;
        }
        case 0xB: {
            int32_t inside = 1, j, f5, s0;
            const uint8_t *zone = node;
            const uint8_t *child;
            if ((node[4] & 1) != 0)
                break;
            if (cr16(node, 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = node[5];
                f5 = cr16(node, 2);
            }
            for (j = 0; inside && j < node[6]; j++) {
                const uint8_t *z = (const uint8_t *)
                    crdp(zone, 0x10);
                int32_t hit = 0;
                col_mat3(ops, 0x4C6610, z + 4, work + 4,
                         loc + 0x54);
                if (crd(z, 0x28) + CL(0x54) > 0
                    && crd(z, 0x2C) + CL(0x58) > 0
                    && crd(z, 0x30) + CL(0x5C) > 0) {
                    if (z[0] <= 3) {
                        hit = 1;
                    } else {
                        col_mat3(ops, 0x4C6610, z + 0x34,
                                 work + 4, loc + 0x78);
                        if (crd(z, 0x58) + CL(0x78) > 0) {
                            if (z[0] <= 4)
                                hit = 1;
                            else if (crd(z, 0x5C) + CL(0x7C)
                                     > 0) {
                                if (z[0] <= 5)
                                    hit = 1;
                                else if (crd(z, 0x60)
                                             + CL(0x80)
                                         > 0)
                                    hit = 1;
                            }
                        }
                    }
                }
                if (hit)
                    inside = 0;
                zone += 4;
            }
            child = (const uint8_t *)crdp(node,
                                          inside ? 8 : 0xC);
            if (child != NULL)
                col_push(g, child,
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), f5, s0,
                         crd(work, 0x1C));
            break;
        }
        case 8: {
            int32_t type;
            if (node[7] == 1)
                break;
            type = crd(node, 2) >> 0x18;
            CLWP(0x198, node + 0x40);
            CLWP(0x194, node + 0x10);
            CLWP(0x184, node + 0x40);
            CLWP(0x1DC, node + 0x10);
            if (type == -2) {
                if (crd(g->cstate, CS_FAST) != 0) {
                    int32_t t = crd(g->cstate, CS_FUDGE);
                    int32_t hit = 0;
                    col_mat3(ops, 0x4C6610, node + 0x10,
                             work + 4, loc + 0x12C);
                    if (crd(node, 0x34) + CL(0x12C) - t > 0
                        && crd(node, 0x38) + CL(0x130) - t
                            > 0
                        && crd(node, 0x3C) + CL(0x134) > 0) {
                        if (node[4] <= 3) {
                            hit = 1;
                        } else {
                            col_mat3(ops, 0x4C6610,
                                     node + 0x40, work + 4,
                                     loc + 0x12C);
                            if (crd(node, 0x64) + CL(0x12C)
                                    - t
                                > 0) {
                                if (node[4] <= 4)
                                    hit = 1;
                                else if (crd(node, 0x68)
                                             + CL(0x130) - t
                                         > 0) {
                                    if (node[4] <= 5)
                                        hit = 1;
                                    else if (crd(node, 0x6C)
                                                 + CL(0x134)
                                             > 0)
                                        hit = 1;
                                }
                            }
                        }
                    }
                    if (hit)
                        cwr(g->cstate, CS_REMAIN, 0);
                    if (crd(g->cstate, CS_REMAIN) == 0) {
                        cwr(g->cstate, CS_HIT, 1);
                        goto loop_head;
                    }
                    break;
                }
                /* fast-flag movers loop */
                CLWP(0x164, work + 4);
                CLW(0x168, crd(work, 0x10));
                CLWP(0x1FC, (const uint8_t *)(uintptr_t)
                                CL(0x158));
                CLW(0x16C, 0);
                CLW(0x1F8, 0);
                for (;;) {
                    uint8_t *mv = CLP(0x1FC);
                    uint8_t *mb = *g->movers;
                    if (CL(0x16C) >= crd(mb, 0xF8))
                        break;
                    if (crd(mv, 4) == 0) {
                        int32_t k, cnt4 = CL(0x168);
                        ow_cb_args a;
                        memset(&a, 0, sizeof a);
                        a.eax = (int32_t)(uintptr_t)(
                            mb + 0xB4);
                        a.edx = (int32_t)(uintptr_t)(
                            mb + 0xFC + CL(0x1F8));
                        a.ebx = (int32_t)(uintptr_t)(
                            loc + 0x138);
                        a.ecx = cnt4;
                        (void)ops->call_regs(0x4C676C, &a);
                        for (k = 0; k < cnt4; k++) {
                            memcpy(loc + 0x120, loc + 0x138,
                                   0xC);
                            col_mat3(
                                ops, 0x4C6610,
                                crdp(g->mat_ptrs,
                                     (size_t)k * 4),
                                loc + 0x120, loc + 0x138);
                        }
                        {
                            const uint8_t *wp = CLP(0x164);
                            CLW(0x138,
                                CL(0x138) + crd(wp, 0));
                            CLW(0x13C,
                                CL(0x13C) + crd(wp, 4));
                            CLW(0x140,
                                CL(0x140) + crd(wp, 8));
                        }
                        col_mat3(ops, 0x4C6610, CLP(0x170),
                                 loc + 0x138, loc + 0xFC);
                        if (crd(node, 0x34) + CL(0xFC) > 0
                            && crd(node, 0x38) + CL(0x100)
                                > 0
                            && crd(node, 0x3C) + CL(0x104)
                                > 0) {
                            int32_t hit = node[4] <= 3;
                            if (!hit) {
                                col_mat3(ops, 0x4C6610,
                                         CLP(0x174),
                                         loc + 0x138,
                                         loc + 0xCC);
                                if (crd(node, 0x64)
                                        + CL(0xCC)
                                    > 0) {
                                    if (node[4] <= 4)
                                        hit = 1;
                                    else if (crd(node, 0x68)
                                                 + CL(0xD0)
                                             > 0) {
                                        if (node[4] <= 5)
                                            hit = 1;
                                        else if (
                                            crd(node, 0x6C)
                                                + CL(0xD4)
                                            > 0)
                                            hit = 1;
                                    }
                                }
                            }
                            if (hit) {
                                cwr(g->cstate, CS_REMAIN,
                                    crd(g->cstate,
                                        CS_REMAIN)
                                        - 1);
                                cwr(mv, 4, 2);
                            }
                        }
                    }
                    CLWP(0x1FC, CLP(0x1FC) + 0x20);
                    CLW(0x16C, CL(0x16C) + 1);
                    CLW(0x1F8, CL(0x1F8) + 8);
                }
                break;
            }
            /* main movers path */
            CLWP(0x1F4, (const uint8_t *)(uintptr_t)
                            CL(0x158));
            CLW(0x17C, 0);
            CLW(0x180, 0);
            CLW(0x1EC, 0);
            CLW(0x1F0, 0);
            for (;;) {
                uint8_t *mv = CLP(0x1F4);
                uint8_t *mb = *g->movers;
                int32_t k, hitp;
                if (CL(0x17C) >= crd(mb, 0xF8))
                    break;
                if (crd(mv, 4) != 0)
                    goto adv8;
                {
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.eax = (int32_t)(uintptr_t)(mb + 0xB4);
                    a.edx = (int32_t)(uintptr_t)(
                        mb + 0xFC + CL(0x1F0));
                    a.ebx = (int32_t)(uintptr_t)(loc + 0xA8);
                    (void)ops->call_regs(0x4C676C, &a);
                }
                cwr(g->mover_vecs, (size_t)CL(0x1EC),
                    CL(0xA8) + crd(mb, 0xEC));
                cwr(g->mover_vecs, (size_t)CL(0x1EC) + 4,
                    CL(0xAC) + crd(mb, 0xF0));
                cwr(g->mover_vecs, (size_t)CL(0x1EC) + 8,
                    CL(0xB0) + crd(mb, 0xF4));
                for (k = 0; k < crd(work, 0x10); k++) {
                    memcpy(loc + 0xD8, loc + 0xA8, 0xC);
                    col_mat3(ops, 0x4C6610,
                             crdp(g->mat_ptrs,
                                  (size_t)k * 4),
                             loc + 0xD8, loc + 0xA8);
                }
                {
                    int32_t d = crd(work, 0x1C)
                        - *g->base_shift;
                    if (d < 0) {
                        CLW(0xA8, CL(0xA8) >> (-d & 0x1F));
                        CLW(0xAC, CL(0xAC) >> (-d & 0x1F));
                        CLW(0xB0, CL(0xB0) >> (-d & 0x1F));
                    } else if (d > 0) {
                        CLW(0xA8, CL(0xA8) << (d & 0x1F));
                        CLW(0xAC, CL(0xAC) << (d & 0x1F));
                        CLW(0xB0, CL(0xB0) << (d & 0x1F));
                    }
                }
                CLW(0xA8, CL(0xA8) + crd(work, 4));
                CLW(0xAC, CL(0xAC) + crd(work, 8));
                CLW(0xB0, CL(0xB0) + crd(work, 0xC));
                col_mat3(ops, 0x4C6610, CLP(0x194),
                         loc + 0xA8, loc + 0xF0);
                hitp = 0;
                CLW(0x00, crd(node, 0x34) + CL(0xF0));
                if (CL(0x00) > 0) {
                    CLW(0x04, crd(node, 0x38) + CL(0xF4));
                    if (CL(0x04) > 0) {
                        CLW(0x08, crd(node, 0x3C) + CL(0xF8));
                        if (CL(0x08) > 0)
                            hitp = 1;
                    }
                }
                if (hitp && node[4] > 3) {
                    hitp = 0;
                    col_mat3(ops, 0x4C6610, CLP(0x184),
                             loc + 0xA8, loc + 0x114);
                    CLW(0x0C, crd(node, 0x64) + CL(0x114));
                    if (CL(0x0C) > 0) {
                        if (node[4] <= 4) {
                            hitp = 1;
                        } else {
                            CLW(0x10,
                                crd(node, 0x68) + CL(0x118));
                            if (CL(0x10) > 0) {
                                if (node[4] <= 5) {
                                    hitp = 1;
                                } else {
                                    CLW(0x14,
                                        crd(node, 0x6C)
                                            + CL(0x11C));
                                    if (CL(0x14) > 0)
                                        hitp = 1;
                                }
                            }
                        }
                    }
                }
                if (!hitp)
                    goto adv8;
                if (crd(g->cstate, CS_EARLY) != 0) {
                    cwr(g->cstate, CS_REMAIN, 0);
                    cwr(mv, 4, 1);
                    if (cr16(node, 2) == 0) {
                        cwr16(mv, 0x22,
                              (uint16_t)crd(work, 0x14));
                        cwr16(mv, 0x20,
                              (uint16_t)crd(work, 0x18));
                    } else {
                        cwr16(mv, 0x22, cr16(node, 2));
                        cwr16(mv, 0x20, node[6]);
                    }
                    goto loop_head;
                }
                if (node[9] != 0) {
                    int32_t dd, depth;
                    CLW(0x18C, crd(work, 0x1C));
                    CLW(0x84, crd(node, 0x70) - CL(0xA8));
                    CLW(0x88, crd(node, 0x74) - CL(0xAC));
                    CLW(0x8C, crd(node, 0x78) - CL(0xB0));
                    dd = CL(0x84) * CL(0x84)
                        + CL(0x88) * CL(0x88)
                        + CL(0x8C) * CL(0x8C)
                        - crd(node, 0x7C) * crd(node, 0x7C);
                    CLWP(0x188, node);
                    CLW(0x190, dd);
                    depth = col_isqrt(dd, CL(0x18C));
                    if (node[9] == 1) {
                        if (dd <= 0) {
                            depth = 0;
                        } else {
                            ow_cb_args a;
                            memset(&a, 0, sizeof a);
                            a.eax = (int32_t)(uintptr_t)(
                                loc + 0x84);
                            a.edx = (int32_t)(uintptr_t)(
                                loc + 0x6C);
                            (void)ops->call_regs(0x4C5140,
                                                 &a);
                            CLW(0x6C, -CL(0x6C));
                            CLW(0x70, -CL(0x70));
                            CLW(0x74, -CL(0x74));
                        }
                    } else if (node[9] == 2 && dd < 0) {
                        ow_cb_args a;
                        memset(&a, 0, sizeof a);
                        a.eax = (int32_t)(uintptr_t)(
                            loc + 0x84);
                        a.edx = (int32_t)(uintptr_t)(
                            loc + 0x6C);
                        (void)ops->call_regs(0x4C5140, &a);
                    } else {
                        depth = 0;
                    }
                    CLW(0x180, depth);
                    if (depth == 0)
                        goto loop_head;
                }
                if (type < 0 || node[9] != 0) {
                    if (node[9] == 0) {
                        /* second-point min-plane search */
                        int32_t best = 0x7FFFFFFF, bi = -1;
                        int32_t pk, ii;
                        ow_cb_args a;
                        memset(&a, 0, sizeof a);
                        a.eax = *g->v369c;
                        a.edx = (int32_t)(uintptr_t)(
                            mb + 0xFC + CL(0x1F0));
                        a.ebx = (int32_t)(uintptr_t)(
                            loc + 0xE4);
                        (void)ops->call_regs(0x4C676C, &a);
                        {
                            const uint8_t *v9 = *g->vec98;
                            CLW(0xE4, CL(0xE4) + crd(v9, 0));
                            CLW(0xE8, CL(0xE8) + crd(v9, 4));
                            CLW(0xEC, CL(0xEC) + crd(v9, 8));
                        }
                        CLW(0x60,
                            CL(0xE4)
                                - crd(g->mover_vecs,
                                      (size_t)CL(0x1EC)));
                        CLW(0x64,
                            CL(0xE8)
                                - crd(g->mover_vecs,
                                      (size_t)CL(0x1EC)
                                          + 4));
                        CLW(0x68,
                            CL(0xEC)
                                - crd(g->mover_vecs,
                                      (size_t)CL(0x1EC)
                                          + 8));
                        for (k = 0; k < crd(work, 0x10);
                             k++) {
                            memcpy(loc + 0xD8, loc + 0x60,
                                   0xC);
                            col_mat3(
                                ops, 0x4C6610,
                                crdp(g->mat_ptrs,
                                     (size_t)k * 4),
                                loc + 0xD8, loc + 0x60);
                        }
                        {
                            int32_t d = crd(work, 0x1C)
                                - *g->base_shift;
                            if (d < 0) {
                                CLW(0x60,
                                    CL(0x60) >> (-d & 0x1F));
                                CLW(0x64,
                                    CL(0x64) >> (-d & 0x1F));
                                CLW(0x68,
                                    CL(0x68) >> (-d & 0x1F));
                            } else if (d > 0) {
                                CLW(0x60,
                                    CL(0x60) << (d & 0x1F));
                                CLW(0x64,
                                    CL(0x64) << (d & 0x1F));
                                CLW(0x68,
                                    CL(0x68) << (d & 0x1F));
                            }
                        }
                        CLW(0x60, CL(0x60) + CL(0xA8));
                        CLW(0x64, CL(0x64) + CL(0xAC));
                        CLW(0x68, CL(0x68) + CL(0xB0));
                        col_mat3(ops, 0x4C6610, CLP(0x194),
                                 loc + 0x60, loc + 0xF0);
                        CLW(0x18, crd(node, 0x34) + CL(0xF0));
                        CLW(0x1C, crd(node, 0x38) + CL(0xF4));
                        CLW(0x20, crd(node, 0x3C) + CL(0xF8));
                        if (node[4] > 3) {
                            col_mat3(ops, 0x4C6610,
                                     CLP(0x198), loc + 0x60,
                                     loc + 0x114);
                            CLW(0x24,
                                crd(node, 0x64) + CL(0x114));
                            CLW(0x28,
                                crd(node, 0x68) + CL(0x118));
                            CLW(0x2C,
                                crd(node, 0x6C) + CL(0x11C));
                        }
                        for (ii = 0; ii < node[4]; ii++) {
                            if (CL(0x18 + (size_t)ii * 4)
                                    <= 0
                                && CL((size_t)ii * 4)
                                    < best) {
                                best = CL((size_t)ii * 4);
                                bi = ii;
                            }
                        }
                        if (bi == -1) {
                            best = 0x7FFFFFFF;
                            for (ii = 0; ii < node[4];
                                 ii++) {
                                if (CL(0x18
                                       + (size_t)ii * 4)
                                    < best) {
                                    best = CL(0x18
                                              + (size_t)ii
                                                  * 4);
                                    bi = ii;
                                }
                            }
                        }
                        if (bi < 3) {
                            memcpy(loc + 0x6C,
                                   node + 0x10
                                       + (size_t)bi * 0xC,
                                   0xC);
                            pk = crd(node,
                                     0x34 + (size_t)bi * 4);
                        } else {
                            memcpy(loc + 0x6C,
                                   node + 0x40
                                       + (size_t)(bi - 3)
                                           * 0xC,
                                   0xC);
                            pk = crd(node,
                                     0x64
                                         + (size_t)(bi - 3)
                                             * 4);
                        }
                        CLW(0x180, CL((size_t)bi * 4));
                        if ((crd(mb, 0x170)
                             & (1 << (CL(0x17C) & 0x1F)))
                                != 0
                            && CL(0x74) != 0) {
                            CLW(0x180,
                                ((pk << 0xC)
                                 + CL(0x6C) * CL(0xA8)
                                 + CL(0x70) * CL(0xAC))
                                        / CL(0x74)
                                    + CL(0xB0));
                        }
                        {
                            int32_t d = crd(work, 0x1C)
                                - *g->base_shift;
                            if (d < 0)
                                CLW(0x180,
                                    CL(0x180)
                                        << (-d & 0x1F));
                            else if (d > 0)
                                CLW(0x180,
                                    CL(0x180) >> (d & 0x1F));
                        }
                    }
                    /* node[9] != 0: depth/normal already
                     * set above */
                } else {
                    /* plane from type index */
                    int32_t pk;
                    if (type < 3) {
                        memcpy(loc + 0x6C,
                               node + 0x10
                                   + (size_t)type * 0xC,
                               0xC);
                        pk = CL((size_t)type * 4);
                    } else {
                        memcpy(loc + 0x6C,
                               node + 0x40
                                   + (size_t)(type - 3)
                                       * 0xC,
                               0xC);
                        pk = CL((size_t)type * 4);
                    }
                    CLW(0x180, pk);
                    if ((crd(mb, 0x170)
                         & (1 << (CL(0x17C) & 0x1F)))
                            != 0
                        && CL(0x74) != 0) {
                        CLW(0x180,
                            ((pk << 0xC)
                             + CL(0x6C) * CL(0xA8)
                             + CL(0x70) * CL(0xAC))
                                    / CL(0x74)
                                + CL(0xB0));
                    }
                    {
                        int32_t d = crd(work, 0x1C)
                            - *g->base_shift;
                        if (d < 0)
                            CLW(0x180,
                                CL(0x180) << (-d & 0x1F));
                        else if (d > 0)
                            CLW(0x180,
                                CL(0x180) >> (d & 0x1F));
                    }
                }
                /* contact write */
                if (!(crd(mv, 4) == 1
                      && CL(0x180) <= crd(mv, 0x14))) {
                    int32_t ti;
                    cwr(mv, 4, 1);
                    cwr(mv, 0x18, crd(g->cstate, CS_TYPE));
                    cwr(mv, 0x14, CL(0x180));
                    for (ti = crd(work, 0x10) - 1; ti >= 0;
                         ti--) {
                        memcpy(loc + 0x48, loc + 0x6C, 0xC);
                        col_mat3(
                            ops, 0x4C6684,
                            crdp(g->mat_ptrs,
                                 (size_t)ti * 4),
                            loc + 0x48, loc + 0x6C);
                    }
                    cwr(mv, 8, CL(0x6C));
                    cwr(mv, 0xC, CL(0x70));
                    cwr(mv, 0x10, CL(0x74));
                    if (cr16(node, 2) == 0) {
                        cwr16(mv, 0x22,
                              (uint16_t)crd(work, 0x14));
                        cwr16(mv, 0x20,
                              (uint16_t)crd(work, 0x18));
                    } else {
                        cwr16(mv, 0x22, cr16(node, 2));
                        cwr16(mv, 0x20, node[6]);
                    }
                    cwr16(mv, 0x1C, node[8]);
                    if (crd(node, 0xC) != 0
                        && g->dedup[0] < 10) {
                        int32_t di, seen = 0;
                        for (di = 0; di < g->dedup[0];
                             di++) {
                            if (g->dedup[1 + di]
                                == (int32_t)(uintptr_t)node)
                                seen = 1;
                        }
                        if (!seen) {
                            g->dedup[0] += 1;
                            g->dedup[g->dedup[0]]
                                = (int32_t)(uintptr_t)node;
                        }
                    }
                }
            adv8:
                CLW(0x1F0, CL(0x1F0) + 8);
                CLWP(0x1F4, CLP(0x1F4) + 0x20);
                CLW(0x17C, CL(0x17C) + 1);
                CLW(0x1EC, CL(0x1EC) + 0xC);
            }
            break;
        }
        case 0xF: {
            int32_t cnt, j, f5, s0;
            const uint8_t *child = node;
            CLWP(0x1CC, node);
            CLWP(0x1C8, node);
            CLW(0x1D0, 0);
            CLW(0x1E4, 0);
            CLW(0x1E8, 0);
            for (;;) {
                uint8_t *mv = (uint8_t *)(uintptr_t)
                    CL(0x158);
                uint8_t *mb = *g->movers;
                int32_t k;
                mv += (size_t)CL(0x1D0) * 0x20;
                if (CL(0x1D0) >= crd(mb, 0xF8))
                    break;
                if (crd(mv, 4) != 0)
                    goto advf;
                {
                    ow_cb_args a;
                    memset(&a, 0, sizeof a);
                    a.eax = (int32_t)(uintptr_t)(mb + 0xB4);
                    a.edx = (int32_t)(uintptr_t)(
                        mb + 0xFC + CL(0x1E8));
                    a.ebx = (int32_t)(uintptr_t)(loc + 0x30);
                    (void)ops->call_regs(0x4C676C, &a);
                }
                cwr(g->mover_vecs, (size_t)CL(0x1E4),
                    CL(0x30) + crd(mb, 0xEC));
                cwr(g->mover_vecs, (size_t)CL(0x1E4) + 4,
                    CL(0x34) + crd(mb, 0xF0));
                cwr(g->mover_vecs, (size_t)CL(0x1E4) + 8,
                    CL(0x38) + crd(mb, 0xF4));
                for (k = 0; k < crd(work, 0x10); k++) {
                    memcpy(loc + 0x3C, loc + 0x30, 0xC);
                    col_mat3(ops, 0x4C6610,
                             crdp(g->mat_ptrs,
                                  (size_t)k * 4),
                             loc + 0x3C, loc + 0x30);
                }
                CLW(0x1D4,
                    crd(work, 0x1C) - *g->base_shift);
                {
                    int32_t d = CL(0x1D4);
                    if (d < 0) {
                        CLW(0x30, CL(0x30) >> (-d & 0x1F));
                        CLW(0x34, CL(0x34) >> (-d & 0x1F));
                        CLW(0x38, CL(0x38) >> (-d & 0x1F));
                    } else if (d > 0) {
                        CLW(0x30, CL(0x30) << (d & 0x1F));
                        CLW(0x34, CL(0x34) << (d & 0x1F));
                        CLW(0x38, CL(0x38) << (d & 0x1F));
                    }
                }
                CLW(0x30, CL(0x30) + crd(work, 4));
                CLW(0x34, CL(0x34) + crd(work, 8));
                CLW(0x38, CL(0x38) + crd(work, 0xC));
                if (ow_heightfield_point_test(
                        CLP(0x1CC),
                        (const int32_t *)(loc + 0x30),
                        crd(work, 0x1C),
                        (int16_t *)(loc + 0x144),
                        (int16_t *)(loc + 0x14C))
                    != 0) {
                    const uint8_t *cell = (const uint8_t *)
                        crdp(CLP(0x1CC), 4);
                    int32_t depth;
                    CLW(0xB4, CL(0x142) >> 0x10);
                    CLW(0xB8, CL(0x144) >> 0x10);
                    CLW(0xBC, CL(0x146) >> 0x10);
                    depth = ((CL(0xB4) * CL(0x30)
                              + CL(0xB8) * CL(0x34)
                              + CL(0xBC) * CL(0x38))
                             >> 0xC)
                        + (CL(0x148) >> 0x10);
                    if ((cell[0x1C] & 1) != 0 && depth >= 0) {
                        CLW(0xB4, CL(0x14A) >> 0x10);
                        CLW(0xB8, CL(0x14C) >> 0x10);
                        CLW(0xBC, CL(0x14E) >> 0x10);
                        depth = ((CL(0xB4) * CL(0x30)
                                  + CL(0xB8) * CL(0x34)
                                  + CL(0xBC) * CL(0x38))
                                 >> 0xC)
                            + (CL(0x150) >> 0x10);
                    }
                    CLW(0x1D8, depth);
                    if (depth < 0
                        && depth
                            > -(0x32
                                << (crd(work, 0x1C) & 0x1F))) {
                        int32_t ti;
                        cwr(mv, 4, 1);
                        cwr(mv, 0x18,
                            crd(g->cstate, CS_TYPE));
                        if (cr16(CLP(0x1CC), 2) == 0) {
                            cwr16(mv, 0x22,
                                  (uint16_t)crd(work,
                                                 0x14));
                            cwr16(mv, 0x20,
                                  (uint16_t)crd(work,
                                                 0x18));
                        } else {
                            cwr16(mv, 0x22,
                                  cr16(CLP(0x1CC), 2));
                            cwr16(mv, 0x20,
                                  cr16(CLP(0x1CC), 8));
                        }
                        for (ti = crd(work, 0x10) - 1;
                             ti >= 0; ti--) {
                            memcpy(loc + 0x9C, loc + 0xB4,
                                   0xC);
                            col_mat3(
                                ops, 0x4C6684,
                                crdp(g->mat_ptrs,
                                     (size_t)ti * 4),
                                loc + 0x9C, loc + 0xB4);
                        }
                        cwr(mv, 8, -CL(0xB4));
                        cwr(mv, 0xC, -CL(0xB8));
                        cwr(mv, 0x10, -CL(0xBC));
                        cwr16(mv, 0x1C,
                              (uint8_t)crd(g->cstate,
                                            CS_BYTE59));
                        if ((crd(mb, 0x170)
                             & (1 << (CL(0x1D0) & 0x1F)))
                                != 0
                            && CL(0xBC) != 0) {
                            CLW(0x1D8,
                                (((CL(0x148) >> 0x10)
                                  << 0xC)
                                 + CL(0xB4) * CL(0x30)
                                 + CL(0xB8) * CL(0x34))
                                        / CL(0xBC)
                                    + CL(0x38));
                        }
                        {
                            int32_t d = CL(0x1D4);
                            if (d < 0)
                                CLW(0x1D8,
                                    CL(0x1D8)
                                        << (-d & 0x1F));
                            else if (d > 0)
                                CLW(0x1D8,
                                    CL(0x1D8) >> (d & 0x1F));
                        }
                        cwr(mv, 0x14, -CL(0x1D8));
                    }
                }
            advf:
                CLW(0x1E8, CL(0x1E8) + 8);
                CLW(0x1D0, CL(0x1D0) + 1);
                CLW(0x1E4, CL(0x1E4) + 0xC);
            }
            if (cr16(CLP(0x1C8), 2) == 0) {
                s0 = crd(work, 0x18);
                f5 = crd(work, 0x14);
            } else {
                s0 = cr16(CLP(0x1C8), 8);
                f5 = cr16(CLP(0x1C8), 2);
            }
            cnt = CLP(0x1C8)[0x0A];
            child += 4;
            for (j = 0; j < cnt; j++) {
                col_push(g,
                         (const uint8_t *)crdp(child, 8),
                         (const int32_t *)(work + 4),
                         crd(work, 0x10), f5, s0,
                         crd(work, 0x1C));
                child += 4;
            }
            break;
        }
        default:
            break;
        }
    }
    *g->saved4 = crd(CLP(0x160), 0x10);
    return *g->saved4;
}
