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

/* hierarchy_raycast (0x4C8FD0). */
#include <math.h>

/* 0x4C85DC: squared distance from center to a closed segment.
 * The game spills the input differences, the first dot product and
 * the final distance to single precision. Keep the products wide. */
static double ray_dot(const float a[3], const float b[3])
{
    return (double)a[1] * b[1] + (double)a[0] * b[0] + (double)a[2] * b[2];
}

int32_t ow_segment_sphere_test(const int32_t center[3], int32_t radius,
                               const int32_t start[3], const int32_t end[3],
                               int32_t padding)
{
    float dir[3], from_start[3], from_end[3];
    volatile float projection, distance2;
    uint32_t r;
    int i;
    if (radius > 0xB504)
        return 1;
    for (i = 0; i < 3; ++i) {
        dir[i] = (float)(int32_t)((uint32_t)end[i] - (uint32_t)start[i]);
        from_start[i] = (float)(int32_t)((uint32_t)center[i] - (uint32_t)start[i]);
    }
    projection = (float)ray_dot(dir, from_start);
    if (projection <= 0.0f) {
        distance2 = (float)ray_dot(from_start, from_start);
    } else {
        for (i = 0; i < 3; ++i)
            from_end[i] = (float)(int32_t)((uint32_t)center[i] - (uint32_t)end[i]);
        if (ray_dot(dir, from_end) >= 0.0) {
            distance2 = (float)ray_dot(from_end, from_end);
        } else {
            distance2 = (float)(ray_dot(from_start, from_start)
                        - (double)projection * projection / ray_dot(dir, dir));
        }
    }
    r = (uint32_t)radius + (uint32_t)padding;
    return (double)(int32_t)(r * r) > distance2;
}

/* 0x4CBAFC: clip X low, X high, Y low and Y high in that order.
 * The strict sign tests leave a point outside if the other endpoint
 * is exactly on the boundary. A later rejection keeps earlier edits. */
static int ray_clip_side(int32_t start[3], int32_t end[3], int axis,
                         int32_t bound, int upper)
{
    uint32_t a = (uint32_t)start[axis] - (uint32_t)bound;
    uint32_t b = (uint32_t)end[axis] - (uint32_t)bound;
    int32_t da = (int32_t)(upper ? 0u - a : a);
    int32_t db = (int32_t)(upper ? 0u - b : b);
    int32_t *out, *other;
    int32_t num, denom, t;
    int i;
    if (da < 0 && db < 0)
        return 0;
    if (da < 0 && db > 0) {
        out = start;
        other = end;
    } else if (db < 0 && da > 0) {
        out = end;
        other = start;
    } else {
        return 1;
    }
    num = (int32_t)((0u - (uint32_t)(out == start ? da : db)) << 16);
    denom = (int32_t)(out == start ? (uint32_t)db - (uint32_t)da
                                   : (uint32_t)da - (uint32_t)db);
    t = num / denom;
    out[axis] = bound;
    for (i = 0; i < 3; ++i) {
        uint32_t diff, step;
        if (i == axis)
            continue;
        diff = (uint32_t)other[i] - (uint32_t)out[i];
        if (upper)
            diff = 0u - diff;
        step = (uint32_t)((int32_t)(diff * (uint32_t)t) >> 16);
        /* At the upper face the game adds to the first point
         * (0x4CBC01, 0x4CBD6D) and subtracts from the second. */
        if (upper && out == end)
            step = 0u - step;
        out[i] = (int32_t)((uint32_t)out[i] + step);
    }
    return 1;
}

int32_t ow_clip_grid_segment(int32_t start[3], int32_t end[3],
                             int32_t xmin, int32_t xmax,
                             int32_t ymin, int32_t ymax)
{
    return ray_clip_side(start, end, 0, xmin, 0)
        && ray_clip_side(start, end, 0, xmax, 1)
        && ray_clip_side(start, end, 1, ymin, 0)
        && ray_clip_side(start, end, 1, ymax, 1);
}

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
        uint32_t sh = (0u - (uint32_t)diff) & 31;
        return (int32_t)((uint32_t)value << sh);
    }
    if (diff > 0)
        return value >> (diff & 31);
    return value;
}

/* 0x4CA0AE stores matrix pointers starting at 0xF8F954. Box and
 * terrain hits unwind them from the last transform to the first. */
static void ray_world_normal(const ow_raycast_globals *g,
                             const ow_raycast_ops *ops,
                             const uint8_t *qe, int32_t normal[3])
{
    uint32_t n = rd32(qe + 0x1C);
    while (n != 0) {
        int32_t tmp[3];
        const int32_t *m = (const int32_t *)(uintptr_t)
            rd32(g->scratch + 0x10 + 4 * --n);
        memcpy(tmp, normal, sizeof tmp);
        ray_mat3(ops, 0x4C6684, m, tmp, normal);
    }
}

static int32_t ray_step(int32_t dir, int32_t len)
{
    return (int32_t)((uint32_t)dir * (uint32_t)len) >> 12;
}

/* Type 11 tests the origin against groups of up to six planes.
 * A strictly positive result on every plane selects the inside arm. */
static int ray_inside(const ow_raycast_ops *ops, const uint8_t *planes,
                      const int32_t *pos)
{
    int i;
    for (i = 0; i < 2; ++i) {
        int32_t v[3];
        int j;
        const uint8_t *block = planes + i * 0x30;
        if (i && planes[0] <= 3)
            break;
        ray_mat3(ops, 0x4C6610, (const int32_t *)(block + 4), pos, v);
        for (j = 0; j < 3 && (!i || j + 3 < planes[0]); ++j)
            if ((int32_t)((uint32_t)v[j] + rd32(block + 0x28 + 4*j)) <= 0)
                return 0;
    }
    return 1;
}

/* Type 2 (0x4C9CB3) chooses the first matching distance interval.
 * 0x4C9D64 adds the start coordinate on the second distance test. */
static const uint8_t *ray_lod(const uint8_t *rec, const int32_t pos[3],
                              const int32_t dir[3], int32_t len,
                              int32_t scale)
{
    int32_t i;
    uint32_t a = 0, b = 0, dist;
    for (i = 0; i < 3; ++i) {
        uint32_t center = rd32(rec + 4 + i * 4);
        int32_t x = (int32_t)(center - (uint32_t)pos[i]) >> (scale & 31);
        int32_t y = (int32_t)(center - (uint32_t)ray_step(dir[i], len)
                              + (uint32_t)pos[i]) >> (scale & 31);
        a += (uint32_t)x * (uint32_t)x;
        b += (uint32_t)y * (uint32_t)y;
    }
    dist = (int32_t)b < (int32_t)a ? b : a;
    for (i = 0; i < (int32_t)rd32(rec + 0x10); ++i) {
        const uint8_t *range =
            (const uint8_t *)(uintptr_t)rd32(rec + 0x14 + i * 4);
        if (dist >= rd32(range + 4) && dist < rd32(range))
            return (const uint8_t *)(uintptr_t)rd32(range + 8);
    }
    return NULL;
}

/* The popped queue slot is reused by the first child. Keep the parent
 * data in locals so later children see the same transformed segment. */
static void ray_children(const ow_raycast_globals *g,
                         const ow_raycast_ops *ops, const uint8_t *qe,
                         const uint8_t *rec, int32_t scale)
{
    int32_t pos[3], dir[3], tmp[3];
    int32_t depth = (int32_t)rd32(qe + 0x1C);
    int32_t id = (int32_t)rd32(qe + 0x20);
    int32_t part = (int32_t)rd32(qe + 0x24);
    int32_t shift = (int32_t)rd32(qe + 0x28);
    int32_t len = ray_rescale((int32_t)rd32(g->scratch + 4), scale - shift);
    uint16_t key = (uint16_t)rd16s(rec + 2);
    const uint8_t *child = NULL;
    const uint8_t *list = NULL;
    int i, count = 0;
    memcpy(pos, qe + 4, sizeof pos);
    memcpy(dir, qe + 0x10, sizeof dir);
    switch (rec[0]) {
    case 1:
        if (rec[0x15] & 1)
            return;
        for (i = 0; i < 3; ++i)
            tmp[i] = (int32_t)((uint32_t)pos[i]
                     + (uint32_t)ray_step(dir[i], len));
        if (!ray_call(ops, 0x4C85DC, (int32_t)(uintptr_t)(rec + 4),
                      (int32_t)rd32(rec + 0x10), (int32_t)(uintptr_t)pos,
                      (int32_t)(uintptr_t)tmp, 0, 0, 0))
            return;
        if (key) {
            id = key;
            part = (uint16_t)rd16s(rec + 0x16);
        }
        list = rec + 0x18;
        count = rec[0x14];
        break;
    case 2:
        child = ray_lod(rec, pos, dir, len, shift);
        break;
    case 3:
        if (key) {
            id = key;
            part = rec[4];
        }
        child = (const uint8_t *)(uintptr_t)rd32(rec + 0x20 + rec[0xC]*4);
        break;
    case 4:
    case 5:
        if (rec[0] == 4) {
            if (rec[0x13] & 1)
                return;
            for (i = 0; i < 3; ++i)
                pos[i] = (int32_t)((uint32_t)pos[i] - rd32(rec + 4 + i*4));
            if (key) {
                id = key;
                part = (uint16_t)rd16s(rec + 0x10);
            }
            list = rec + 0x14;
            count = rec[0x12];
        } else {
            const int32_t *m = (const int32_t *)(rec + 4);
            if (rec[0x37] & 1)
                return;
            for (i = 0; i < 3; ++i)
                tmp[i] = (int32_t)((uint32_t)pos[i] - rd32(rec + 0x28 + i*4));
            ray_mat3(ops, 0x4C6610, m, tmp, pos);
            memcpy(tmp, dir, sizeof tmp);
            ray_mat3(ops, 0x4C6610, m, tmp, dir);
            if ((uint32_t)depth >= (0x650 - 0x10) / 4)
                return;
            wr32o(g->scratch, 0x10 + depth * 4, (uint32_t)(uintptr_t)m);
            ++depth;
            if (key) {
                id = key;
                part = (uint16_t)rd16s(rec + 0x34);
            }
            list = rec + 0x38;
            count = rec[0x36];
        }
        break;
    case 9:
        if (key) {
            id = key;
            part = (uint16_t)rd16s(rec + 4);
        }
        child = (const uint8_t *)(uintptr_t)rd32(rec + 0x10 + rec[7]*4);
        break;
    case 11:
        if (rec[4] & 1)
            return;
        if (key) {
            id = key;
            part = rec[5];
        }
        for (i = 0; i < rec[6]; ++i) {
            const uint8_t *planes =
                (const uint8_t *)(uintptr_t)rd32(rec + 0x10 + i * 4);
            if (ray_inside(ops, planes, pos))
                break;
        }
        if (i == rec[6]) {
            child = (const uint8_t *)(uintptr_t)rd32(rec + 8);
            /* 0x4CA48B saves the node pointer as the outside part. */
            part = (int32_t)(uintptr_t)rec;
        } else {
            child = (const uint8_t *)(uintptr_t)rd32(rec + 0xC);
        }
        break;
    case 12:
        for (i = 0; i < 3; ++i)
            pos[i] = ray_rescale(pos[i], shift - (uint16_t)rd16s(rec + 4));
        shift = (uint16_t)rd16s(rec + 4);
        count = (uint16_t)rd16s(rec + 6);
        list = rec + 8;
        break;
    default:
        return;
    }
    if (child)
        ray_queue_push(g, child, pos, dir, depth, id, part, shift);
    for (i = 0; i < count; ++i) {
        child = (const uint8_t *)(uintptr_t)rd32(list + i * 4);
        if (child)
            ray_queue_push(g, child, pos, dir, depth, id, part, shift);
    }
}

/* Type 8, 0x4C9466. Each matrix holds three plane normals followed
 * by their offsets. The last entering plane fixes the contact. */
static int ray_box(const ow_raycast_globals *g, const ow_raycast_ops *ops,
                   const uint8_t *qe, const uint8_t *rec, int32_t scale)
{
    uint8_t *result = g->result;
    const int32_t *start = (const int32_t *)(qe + 4);
    const int32_t *mat[2];
    int32_t end[3], point[3], normal[3], a[3], b[3], offset[6];
    int32_t len = (int32_t)rd32(g->scratch + 4);
    int32_t local_len, face = 0, hit = 0, entered = 0;
    int count = rec[4], planes = count < 3 ? 3 : count;
    int i, j;
    volatile float best = 0.0f;
    uint16_t id, part;

    if (rec[7] == 1 || rec[5] == 0xFE || count > 6)
        return 0;
    local_len = ray_rescale(len, scale - (int32_t)rd32(qe + 0x28));
    for (i = 0; i < 3; ++i) {
        int32_t d = (int32_t)(rd32(qe + 0x10 + i * 4) * (uint32_t)local_len);
        end[i] = (int32_t)((uint32_t)start[i] + (uint32_t)(d >> 12));
    }
    mat[0] = (const int32_t *)(rec + 0x10);
    mat[1] = (const int32_t *)(rec + 0x40);
    for (i = 0; i < planes; ++i) {
        int32_t from, to;
        j = i % 3;
        if (j == 0) {
            ray_mat3(ops, 0x4C6610, mat[i / 3], start, a);
            ray_mat3(ops, 0x4C6610, mat[i / 3], end, b);
        }
        offset[i] = (int32_t)(rd32(result + 0x30)
            + rd32(rec + (i < 3 ? 0x34 : 0x64) + j * 4));
        from = (int32_t)((uint32_t)offset[i] + (uint32_t)a[j]);
        to = (int32_t)((uint32_t)offset[i] + (uint32_t)b[j]);
        if (from < 0 && to < 0)
            goto done;
        if (i < count && from < 0 && to >= 0) {
            /* 0x4C97E6 compares the unrounded quotient to the previous
             * single-precision winner. The stored fraction is float. */
            int32_t num = (int32_t)(0u - (uint32_t)from);
            int32_t den = (int32_t)((uint32_t)to - (uint32_t)from);
            double t = (double)num / (double)den;
            entered = 1;
            if (t > best) {
                best = (float)t;
                face = i;
            }
        }
    }
    if (!entered)
        goto done;
    for (i = 0; i < 3; ++i) {
        int32_t d = (int32_t)((uint32_t)end[i] - (uint32_t)start[i]);
        point[i] = (int32_t)((uint32_t)start[i]
                         + (uint32_t)ray_iround((double)d * best));
    }
    ray_mat3(ops, 0x4C6610, mat[0], point, a);
    ray_mat3(ops, 0x4C6610, mat[1], point, b);
    for (i = 0; i < planes; ++i) {
        int32_t v = i < 3 ? a[i] : b[i - 3];
        if (i != face && (int32_t)((uint32_t)v + (uint32_t)offset[i]) < 0)
            goto done;
    }
    hit = 1;
    wr32o(result, 0, 1);
    memcpy(normal, mat[face / 3] + (face % 3) * 3, sizeof normal);
    ray_world_normal(g, ops, qe, normal);
    memcpy(result + 0x14, normal, sizeof normal);
    wr32o(g->scratch, 4, (uint32_t)ray_iround((double)len * best));

done:
    /* 0x4C9AE2 stores this box's flag, then checks the accumulated
     * result. Even a miss past a previous hit updates the IDs. */
    wr32o(result, 0x10, (uint32_t)hit);
    if (rd32(result) == 0)
        return 0;
    id = (uint16_t)rd16s(rec + 2);
    part = rec[6];
    if (!id) {
        id = (uint16_t)rd16s(qe + 0x20);
        part = (uint16_t)rd16s(qe + 0x24);
    }
    memcpy(result + 0xA, &id, 2);
    memcpy(result + 0xC, &part, 2);
    return 1;
}

/* 0x4CA511. The integer endpoints get clipped for the walk. The
 * triangle test still interpolates the original, unclipped segment. */
typedef struct {
    uint8_t *ray;
    const uint8_t *grid;
    int32_t pos[2];
    uint32_t count[2], shift[2];
} ray_grid_cursor;

static int ray_grid_select(const ray_grid_cursor *c)
{
    uint32_t row, stride;
    int axis;
    if ((uint32_t)c->pos[0] >= c->count[0]
        || (uint32_t)c->pos[1] >= c->count[1])
        return 0;
    row = (uint32_t)c->pos[1] * c->count[0];
    stride = (c->grid[0x1C] & 1) ? 0x28 : 0x14;
    ray_set_ptr(c->ray, 4, c->grid + 0x20
                + (row + (uint32_t)c->pos[0]) * stride);
    for (axis = 0; axis < 2; axis++) {
        uint32_t lo = rd32(c->grid + 0xC + 4 * axis)
                    + ((uint32_t)c->pos[axis] << c->shift[axis]);
        wr32o(c->ray, 8 + 8 * axis, lo);
        wr32o(c->ray, 0xC + 8 * axis, lo + (1u << c->shift[axis]));
    }
    return 1;
}

/* 0x4CA975 and 0x4CAAD9 differ only in the choice of major axis.
 * Probe the two perpendicular neighbors in travel order, even at
 * the final cell. A hit leaves the selected triangle in ray + 0x1C. */
static int ray_grid_walk(uint8_t *ray, const uint8_t *grid,
                         const int32_t end[3], int32_t shift)
{
    ray_grid_cursor c;
    int32_t finish[2], dist[2], step[2], err;
    int axis, major, minor;
    c.ray = ray;
    c.grid = grid;
    for (axis = 0; axis < 2; axis++) {
        uint32_t origin = rd32(grid + 0xC + 4 * axis);
        uint32_t bits = ((uint32_t)shift + grid[0x18 + axis * 2]) & 31;
        c.shift[axis] = bits;
        c.count[axis] = rd32(grid + 4 + 4 * axis) >> bits;
        c.pos[axis] = (int32_t)(rd32(ray + 0x20 + 4 * axis) - origin) >> bits;
        finish[axis] = (int32_t)((uint32_t)end[axis] - origin) >> bits;
        dist[axis] = finish[axis] - c.pos[axis];
        step[axis] = dist[axis] < 0 ? -1 : 1;
        dist[axis] *= step[axis];
    }
    major = dist[0] < dist[1] ? 1 : 0;
    minor = 1 - major;
    err = 2 * dist[minor] - dist[major];
    for (;;) {
        if (ray_grid_select(&c) && ow_heightfield_cell_ray_test(ray))
            return 1;
        c.pos[minor] += step[minor];
        if (ray_grid_select(&c) && ow_heightfield_cell_ray_test(ray))
            return 1;
        c.pos[minor] -= 2 * step[minor];
        if (ray_grid_select(&c) && ow_heightfield_cell_ray_test(ray))
            return 1;
        c.pos[minor] += step[minor];
        if (c.pos[major] == finish[major]) {
            (void)ray_grid_select(&c);
            return 0;
        }
        if (err > 0) {
            c.pos[minor] += step[minor];
            err -= 2 * dist[major];
        }
        c.pos[major] += step[major];
        err += 2 * dist[minor];
    }
}

static int ray_grid(const ow_raycast_globals *g, const ow_raycast_ops *ops,
                    const uint8_t *qe, const uint8_t *rec, int32_t scale)
{
    const uint8_t *grid = (const uint8_t *)(uintptr_t)rd32(rec + 4);
    uint8_t *ray = g->scratch + 0x650; /* 0xF8FF94 */
    int32_t shift = (int32_t)rd32(qe + 0x28);
    int32_t len = (int32_t)rd32(g->scratch + 4);
    int32_t scaled = ray_rescale(len, scale - shift);
    int32_t end[3], id, sub;
    uint32_t x = rd32(grid + 0xC), y = rd32(grid + 0x10);
    int i;
    ray_set_ptr(ray, 0x50, grid);
    for (i = 0; i < 3; i++) {
        uint32_t p = rd32(qe + 4 + i * 4);
        int32_t d = (int32_t)(rd32(qe + 0x10 + i * 4)
                               * (uint32_t)scaled) >> 12;
        end[i] = (int32_t)(p + (uint32_t)d);
        wr32o(ray, 0x20 + i * 4, p);
        wf32(ray + 0x2C + i * 4, (float)(int32_t)p);
        wf32(ray + 0x38 + i * 4, (float)end[i]);
        wf32(ray + 0x44 + i * 4, (float)d);
    }
    if (ray_call(ops, 0x4CBAFC, (int32_t)(uintptr_t)(ray + 0x20),
                 (int32_t)(uintptr_t)end, (int32_t)x,
                 (int32_t)(x + rd32(grid + 4)), (int32_t)y,
                 (int32_t)(y + rd32(grid + 8)), 0)
        && ray_grid_walk(ray, grid, end, shift)) {
        const uint8_t *tri = ray_ptr(ray, 0x1C);
        int32_t normal[3];
        wr32o(g->result, 0, 5);
        for (i = 0; i < 3; i++)
            normal[i] = rd16s(tri + i * 2);
        ray_world_normal(g, ops, qe, normal);
        for (i = 0; i < 3; i++)
            wr32o(g->result, 0x14 + i * 4, 0u - (uint32_t)normal[i]);
        /* 0x4CAD1E and 0x4CAD32 truncate toward zero via 0x4CDF84. */
        wr32o(g->result, 0x10, (uint32_t)(int32_t)rf32(ray));
        wr32o(g->scratch, 4,
              (uint32_t)(int32_t)((double)len * rf32(ray + 0x18)));
    }
    /* A rejected clip and an exhausted walk also reach 0x4CAD3D.
     * Children belong to the opcode record, separate from its grid. */
    id = (uint16_t)rd16s(rec + 2);
    if (id == 0) {
        id = (int32_t)rd32(qe + 0x20);
        sub = (int32_t)rd32(qe + 0x24);
    } else {
        sub = (uint16_t)rd16s(rec + 8);
    }
    for (i = 0; i < rec[0xA]; i++) {
        const uint8_t *child =
            (const uint8_t *)(uintptr_t)rd32(rec + 0xC + 4 * i);
        ray_queue_push(g, child, (const int32_t *)(qe + 4),
                       (const int32_t *)(qe + 0x10),
                       (int32_t)rd32(qe + 0x1C), id, sub, shift);
    }
    return rd32(g->result) != 0;
}

/* 0x4C92AA: optionally search the other instances. This walk has
 * its own length and uses EBX in world space for the sphere query. */
static const uint8_t *ray_siblings(const ow_raycast_globals *g,
                                   const ow_raycast_ops *ops, int32_t a0,
                                   const int32_t *start, const int32_t *dir,
                                   int32_t len)
{
    const uint8_t *at = *g->node_cur_b;
    wr32o(g->scratch, 4, (uint32_t)len);
    while (at && !rd32(g->result)) {
        const uint8_t *sub = (const uint8_t *)(uintptr_t)rd32(at + 0x160);
        if (rd32(at + 0xC) && rd32(at + 0x10) && sub) {
            int32_t step[3];
            int i;
            ray_mat3(ops, 0x4C6610, (const int32_t *)(at + 0xB4), dir, step);
            for (i = 0; i < 3; ++i)
                step[i] = ray_step(step[i], len);
            if ((uint32_t)a0 != rd32(at + 0x15C)
                && ray_call(ops, 0x4C85DC, (int32_t)(uintptr_t)(at + 0xEC),
                            (int32_t)rd32(sub + 0x10), (int32_t)(uintptr_t)start,
                            (int32_t)(uintptr_t)step, 0, 0, 0)) {
                memcpy(g->result + 0xA, sub + 2, 2);
                memcpy(g->result + 0xC, sub + 0x16, 2);
                wr32o(g->result, 0x20, (uint32_t)(uintptr_t)at);
                wr32o(g->result, 0, 1);
            }
        }
        at = (const uint8_t *)(uintptr_t)rd32(at + 0x164);
    }
    return at;
}

int32_t ow_hierarchy_raycast(int32_t a0, const int32_t *p_ebx,
                             const int32_t *p_ecx, const uint8_t *node,
                             int32_t st0, int32_t st1,
                             const ow_raycast_globals *g,
                             const ow_raycast_ops *ops)
{
    uint8_t *result = g->result;
    const uint8_t *root = (const uint8_t *)(uintptr_t)rd32(node + 0x160);
    const uint8_t *end_node = node;
    int32_t start[3], end[3], dir[3], len;
    uint32_t square = 0;
    int i;
    wr32o(result, 0, 0);
    wr32o(result, 0x10, 0);
    wr32o(result, 8, 0xFFFFFFFFu);
    if (*g->node_cur_a != node) {
        int32_t tmp[3];
        const int32_t *m = (const int32_t *)(node + 0xB4);
        for (i = 0; i < 3; ++i)
            tmp[i] = (int32_t)((uint32_t)p_ebx[i] - rd32(node + 0xEC + i*4));
        ray_mat3(ops, 0x4C6610, m, tmp, start);
        for (i = 0; i < 3; ++i)
            tmp[i] = (int32_t)((uint32_t)p_ecx[i] - rd32(node + 0xEC + i*4));
        ray_mat3(ops, 0x4C6610, m, tmp, end);
    } else {
        memcpy(start, p_ebx, sizeof start);
        memcpy(end, p_ecx, sizeof end);
    }
    /* IMUL wraps at 32 bits. FILD reads a signed dword and 0x4CDF84
     * truncates the root. A negative input yields x87's integer indefinite. */
    for (i = 0; i < 3; ++i) {
        uint32_t delta = (uint32_t)end[i] - (uint32_t)start[i];
        square += delta * delta;
        dir[i] = (int32_t)(delta << 12);
    }
    len = (int32_t)square < 0 ? (int32_t)0x80000000u
                              : (int32_t)sqrt((double)square);
    for (i = 0; i < 3; ++i)
        dir[i] = len > 0 ? dir[i] / len : 0;
    wr32o(g->scratch, 4, (uint32_t)len);
    if (root) {
        int32_t scale = *g->scale_52d218;
        wr32o((uint8_t *)node, 0x10, 1);
        wr32o(g->scratch, 0xC, 0);
        wr32o(g->scratch, 0, 0);
        ray_queue_push(g, root, start, dir, 0, 0, 0, scale);
        /* 0x4C927B pops once and branches straight to 0x4CADDB.
         * A stop-on-hit exits without popping the next record. */
        for (;;) {
            const uint8_t *qe, *rec;
            int32_t n = (int32_t)rd32(g->scratch) - 1;
            int hit = 0;
            wr32o(g->scratch, 0, (uint32_t)n);
            if (n < 0)
                break;
            qe = result + 0x34 + (size_t)n * 0x30;
            rec = (const uint8_t *)(uintptr_t)rd32(qe);
            if (!rec)
                continue;
            if (rec[0] == 8)
                hit = ray_box(g, ops, qe, rec, scale);
            else if (rec[0] == 15)
                hit = ray_grid(g, ops, qe, rec, scale);
            else if (rec[0] <= 12 && rec[0] != 0 && rec[0] != 6
                     && rec[0] != 7 && rec[0] != 10)
                ray_children(g, ops, qe, rec, scale);
            if (hit && st1)
                break;
        }
    }
    if (st0)
        end_node = ray_siblings(g, ops, a0, p_ebx, dir, len);
    if (result[0] & 1) {
        const int32_t *v = dir;
        int32_t world[3];
        /* 0x4CAE0A transforms the unit direction before the final
         * multiply. The sibling cursor can be null after the last hit. */
        if (end_node && *g->node_cur_a != end_node) {
            ray_mat3(ops, 0x4C6684, (const int32_t *)(end_node + 0xB4),
                     dir, world);
            v = world;
        }
        len = (int32_t)rd32(g->scratch + 4);
        for (i = 0; i < 3; ++i)
            wr32o(result, 0x24 + (size_t)i * 4,
                  (uint32_t)p_ebx[i] + (uint32_t)ray_step(v[i], len));
    }
    return (int32_t)(uintptr_t)result;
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
