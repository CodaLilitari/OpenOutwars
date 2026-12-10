/* More of the 0x4C5xxx math cluster, transcribed from disassembly:
 * atan2 (0x4C52BC), the global-matrix premultiply (0x4C5AA0), the float
 * vertex transforms (0x4C5FF8 i16 / 0x4C6084 i32 with offset, 0x4C6110
 * i32 without), the perspective projection (0x4C623C) and the angle
 * wraps (0x4C6290 i32 triple, 0x4C6324 i16 triple, 0x4C63A4 i32 single,
 * 0x4C63DC i16 single). */
#include "owhook.h"

static int32_t wmul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

static int32_t wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

int32_t ow_atan2_fixed(const int16_t *table, int32_t y, int32_t x)
{
    /* table: angle (4096ths) of atan(ratio) for ratio = index/512 */
    uint32_t code;
    int32_t ay = y < 0 ? -y : y;
    int32_t ax = x < 0 ? -x : x;

    if (x == 0) {
        if (y < 0)
            return -0x400;
        return 0x400;
    }
    if (y == 0)
        return x < 0 ? 0x800 : 0;

    code = (uint32_t)((y >> 31) & 1) | ((uint32_t)(x >> 30) & 2u);
    if (ax <= ay)
        code |= 4u;

    switch (code) {
    case 0: return table[(y << 9) / x];
    case 1: return -(int32_t)table[((-y) << 9) / x];
    case 2: return (int16_t)(0x800 - table[(y << 9) / (-x)]);
    case 3: return (int16_t)(table[(y << 9) / x] - 0x800);
    case 4: return (int16_t)(0x400 - table[(x << 9) / y]);
    case 5: return (int16_t)(table[(x << 9) / (-y)] - 0x400);
    case 6: return (int16_t)(table[((-x) << 9) / y] + 0x400);
    default: return (int16_t)(-0x400 - table[(x << 9) / y]);
    }
}

void ow_mat3_mul_global(const int32_t g[9], const int32_t m[9], int32_t out[9])
{
    /* out = G x M, accumulation order per element from the disassembly:
     * ((G[1]*M[3c] + G[0]*M[0c]) + G[2]*M[6c]) >> 12 per column c */
    int c;
    for (c = 0; c < 3; c++) {
        out[c] = wadd(wadd(wmul(g[1], m[3 + c]), wmul(g[0], m[c])),
                      wmul(g[2], m[6 + c])) >> 12;
        out[3 + c] = wadd(wadd(wmul(g[4], m[3 + c]), wmul(g[3], m[c])),
                          wmul(g[5], m[6 + c])) >> 12;
        out[6 + c] = wadd(wadd(wmul(g[7], m[3 + c]), wmul(g[6], m[c])),
                          wmul(g[8], m[6 + c])) >> 12;
    }
}

void ow_vec3_xform_f(const float *view, const float in[3], float out[3])
{
    /* view: float matrix at [0..8] (game globals 0xF8D310..), plain
     * M x v with the original product order (v1*m1 + v0*m0) + v2*m2 */
    out[0] = (in[1] * view[1] + in[0] * view[0]) + in[2] * view[2];
    out[1] = (in[1] * view[4] + in[0] * view[3]) + in[2] * view[5];
    out[2] = (in[1] * view[7] + in[0] * view[6]) + in[2] * view[8];
}

void ow_vec3_xform_f_off(const float *view, const float in[3], float out[3])
{
    /* transpose multiply with the offset at view[9..11] added first:
     * out[i] over matrix columns, as fanned out in the original */
    float x = in[0] + view[9];
    float y = in[1] + view[10];
    float z = in[2] + view[11];
    out[0] = (x * view[0] + y * view[3]) + z * view[6];
    out[1] = (x * view[1] + y * view[4]) + z * view[7];
    out[2] = (x * view[2] + y * view[5]) + z * view[8];
}

void ow_vec3_xform_f16(const float *view, const int16_t in[3],
                       float out[3])
{
    /* 0x4C5FF8: plain matrix times (i16 input + view[9..11]
     * offset), rows in the original fan-out order
     * (x*m0 + y*m1) + z*m2 per row - NOT the transpose
     * order of ow_vec3_xform_f_off above */
    float x = (float)in[0] + view[9];
    float y = (float)in[1] + view[10];
    float z = (float)in[2] + view[11];
    out[0] = (x * view[0] + y * view[1]) + z * view[2];
    out[1] = (x * view[3] + y * view[4]) + z * view[5];
    out[2] = (x * view[6] + y * view[7]) + z * view[8];
}

void ow_vec3_project(const float *proj, float v[13])
{
    /* proj: [0]=centre x, [1]=centre y, [2]=scale x, [3]=scale y
     * (game globals 0xF8D350..0xF8D35C) */
    float inv;
    if ((*(uint32_t *)(v + 2) & 0x7FFFFFFFu) == 0)
        v[2] = 1.0f;
    inv = 1.0f / v[2];
    v[12] = inv;
    v[5] = proj[0] + (v[0] * proj[2]) * inv;
    v[6] = proj[1] + (v[1] * proj[3]) * inv;
}

static int32_t wrap_one(int32_t a)
{
    while (a > 0x7FE)
        a -= 0xFFF;
    while (a < -0x7FF)
        a += 0xFFF;
    return a;
}

void ow_angles_wrap_i32(int32_t a[3])
{
    int i;
    for (i = 0; i < 3; i++)
        a[i] = wrap_one(a[i]);
}

void ow_angles_wrap_i16(int16_t a[3])
{
    int i;
    for (i = 0; i < 3; i++)
        a[i] = (int16_t)wrap_one(a[i]);
}

int32_t ow_angle_wrap_i32(int32_t *a)
{
    *a = wrap_one(*a);
    return *a;
}

void ow_angle_wrap_i16(int16_t *a)
{
    *a = (int16_t)wrap_one(*a);
}
