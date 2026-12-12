/* The fixed-point 3x3/vector helpers at 0x4C6610..0x4C68B8, transcribed
 * from the disassembly. All arithmetic is 32-bit wrapping imul/add with a
 * single arithmetic >> 12 per component, exactly as the originals do it
 * (no per-product shifting). Matrices are 9 x i32 by rows in 4.12. */
#include "owhook.h"

static int32_t wmul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

static int32_t wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t dot3(int32_t m0, int32_t v0, int32_t m1, int32_t v1,
                    int32_t m2, int32_t v2)
{
    /* the original's accumulation order: ((m1*v1 + v0*m0) + v2*m2) >> 12 */
    int32_t acc = wadd(wmul(m1, v1), wmul(v0, m0));
    acc = wadd(wmul(v2, m2), acc);
    return acc >> 12;
}

void ow_mat3_mul_vec(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    out[0] = dot3(m[0], v[0], m[1], v[1], m[2], v[2]);
    out[1] = dot3(m[3], v[0], m[4], v[1], m[5], v[2]);
    out[2] = dot3(m[6], v[0], m[7], v[1], m[8], v[2]);
}

void ow_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    out[0] = dot3(m[0], v[0], m[3], v[1], m[6], v[2]);
    out[1] = dot3(m[1], v[0], m[4], v[1], m[7], v[2]);
    out[2] = dot3(m[2], v[0], m[5], v[1], m[8], v[2]);
}

/* 0x4DE950. Visibility of a node in the current hierarchy. */
int32_t ow_hierarchy_visible(const int32_t *center, int32_t radius,
                             const int32_t *offset, const int32_t *first,
                             const int32_t *second, int32_t shift,
                             int32_t bypass, int32_t range)
{
    int32_t point[3], dist[3];
    int32_t edge, far_edge;
    int i;
    if (bypass)
        return 1;
    for (i = 0; i < 3; ++i)
        point[i] = wadd(center[i], offset[i]);
    edge = (int32_t)(0u - (uint32_t)radius);
    ow_mat3_mul_vec_t(first, point, dist);
    if (dist[0] < edge || dist[1] < edge || dist[2] < edge)
        return 0;
    ow_mat3_mul_vec_t(second, point, dist);
    if (dist[0] < edge || dist[1] < edge)
        return 0;

    /* 0x4DE9F9 uses CL. The x86 shift masks the count to five bits. */
    far_edge = (int32_t)((uint32_t)edge -
                         ((uint32_t)range << ((uint32_t)shift & 31)));
    return dist[2] >= far_edge;
}

void ow_mat3_mul_vec_i16(const int32_t m[9], const int16_t v[3], int32_t out[3])
{
    out[0] = dot3(m[0], v[0], m[3], v[1], m[6], v[2]);
    out[1] = dot3(m[1], v[0], m[4], v[1], m[7], v[2]);
    out[2] = dot3(m[2], v[0], m[5], v[1], m[8], v[2]);
}

static int32_t isqrt32(int32_t value)
{
    /* the original's bit-by-bit root (0x4C6813): signed compares, logical
     * shifts of root and bit */
    int32_t root = 0;
    int32_t bit = (int32_t)0x40000000;
    int32_t rem = value;

    for (;;) {
        /* SUB/JL at 0x4C681C compares signed operands even on overflow.
         * Test before subtracting, including when len2 wrapped negative. */
        if (rem >= bit && rem - bit >= root) {
            rem = rem - bit - root;
            root = (int32_t)((uint32_t)root >> 1) | bit;
        } else {
            root = (int32_t)((uint32_t)root >> 1);
        }
        bit = (int32_t)((uint32_t)bit >> 2);
        if (bit == 0)
            break;
    }
    return root;
}

void ow_vec3_normalize(const int32_t v[3], int32_t out[3])
{
    int32_t len2 = wadd(wadd(wmul(v[1], v[1]), wmul(v[0], v[0])),
                        wmul(v[2], v[2]));
    int32_t root = isqrt32(len2);
    int i;

    if (root <= 0) {
        out[0] = out[1] = out[2] = 0;
        return;
    }
    for (i = 0; i < 3; i++)
        out[i] = (int32_t)((uint32_t)v[i] * 0xFFFu) / root;
}

int32_t ow_vec3_distance(const int32_t a[3], const int32_t b[3])
{
    /* octahedral approximation, branch-for-branch from 0x4C68B8:
     * max + mid/2 + min/4 over the absolute deltas (arithmetic shifts) */
    int32_t x = a[0] - b[0];
    int32_t y = a[1] - b[1];
    int32_t z = a[2] - b[2];
    if (x < 0) x = -x;
    if (y < 0) y = -y;
    if (z < 0) z = -z;

    if (x > y) {
        if (x > z) {
            if (y > z)
                return x + (y >> 1) + (z >> 2);
            return x + (z >> 1) + (y >> 2);
        }
        return z + (x >> 1) + (y >> 2);
    }
    if (y > z) {
        if (x > z)
            return y + (x >> 1) + (z >> 2);
        return y + (z >> 1) + (x >> 2);
    }
    return z + (y >> 1) + (x >> 2);
}
