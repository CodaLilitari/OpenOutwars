/* OpenOutwars Phase 4: 64-bit Standalone Hierarchy Collision & Physics Contact.
 *
 * Direct, pointer-clean 64-bit C11 port of the verified Phase 2 collision path
 * from outwars.exe (reimplemented in src/hook/heightfield.c, src/hook/world.c,
 * src/hook/mat3.c, src/hook/angles.c, src/hook/vec.c, and src/hook/mission.c):
 *
 *   - ow_col_hierarchy_collide   <- hierarchy_collide      (0x4E82E4)
 *   - ow_col_part_collide_world  <- part_collide_world     (0x4EAFF0)
 *   - ow_col_hierarchy_raycast   <- hierarchy_raycast      (0x4C8FD0 / 0x4C8F38)
 *   - ow_col_world_point_query   <- world_point_query      (0x4E32A0)
 *   - ow_col_ramps_query         <- terrain_height_at      (0x4EBFB4, 0x4EBFEC)
 *   - ow_col_player_physics_step <- player_physics_collide (0x42F8E0)
 */

#include "standalone/ow_collide.h"

#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <string.h>

#define OW_COL_PI          3.14159265358979323846
#define OW_COL_STACK_CAP   256u
#define OW_COL_MAT_CAP     64u
#define OW_COL_MAX_ITERS   65536u

/* ---------------------------------------------------------------------------
 * Portable UB-Free Fixed-Point & Integer Arithmetic Helpers
 * --------------------------------------------------------------------------- */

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

static int32_t wneg(int32_t a)
{
    return (int32_t)(0u - (uint32_t)a);
}

static uint32_t abs32_u(int32_t v)
{
    return (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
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
    uint32_t sh = shift & 31u;
    return (int32_t)((uint32_t)v << sh);
}

static int32_t rescale32(int32_t value, int32_t diff)
{
    if (diff < 0) {
        uint32_t sh = (0u - (uint32_t)diff) & 31u;
        return lsh32(value, sh);
    }
    if (diff > 0) {
        return ashr32(value, (uint32_t)diff);
    }
    return value;
}

static int32_t safe_div32(int32_t num, int32_t den)
{
    if (den == 0) return 0;
    if (num == INT32_MIN && den == -1) return INT32_MAX;
    return num / den;
}

static int32_t clamp_d_to_i32(double d)
{
    if (!isfinite(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;
}

/* What fistp stores: the nearest one, and the even one of two that are as near.
 * Safe against float-cast-overflow. (After 0x4CDF84 it is cut off instead.) */
static int32_t col_iround(double d)
{
    double fl, frac;
    if (!isfinite(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    fl = floor(d);
    frac = d - fl;
    if (frac > 0.5) {
        fl += 1.0;
    } else if (frac == 0.5) {
        int64_t iv = (int64_t)fl;
        if ((iv & 1) != 0) fl += 1.0;
    }
    return clamp_d_to_i32(fl);
}

static int32_t col_isqrt32(int32_t value)
{
    uint32_t root = 0u;
    uint32_t bit = 0x40000000u;
    int32_t rem = value;

    while (bit != 0u) {
        int32_t diff = wsub(rem, (int32_t)bit);
        if (diff >= 0 && wsub(diff, (int32_t)root) >= 0) {
            rem = wsub(diff, (int32_t)root);
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return (int32_t)root;
}

static int32_t col_isqrt_abs_shift(int32_t v, int32_t shift)
{
    uint32_t rem, root = 0u, bit = 0x40000000u;
    if (v == 0) return 0;
    rem = abs32_u(v);
    while (bit != 0u) {
        uint32_t step = root + bit;
        if (rem >= step) {
            rem -= step;
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return ashr32((int32_t)root, (uint32_t)shift);
}

/* ---------------------------------------------------------------------------
 * Math tables. The sine table is computed: it equals the game's sintab.dat
 * entry for entry. The arctangent table is the one atan2_fixed (0x4C52BC)
 * reads at 0x52D7A4 in outwars.exe: 513 i16 entries, atan(i/512) in 4096ths
 * of a turn. No simple formula reproduces it (rounding atan() misses 472 of
 * the 513 entries, the best fit still misses 19), so it is kept as data.
 * --------------------------------------------------------------------------- */

static int     g_col_tables_ready = 0;
static int32_t g_col_sintab[1024];
static const int16_t g_col_atantab[513] = {
      0,   1,   2,   3,   4,   6,   7,   8,  10,  11,  12,  13,  15,  16,  17,  18,
     20,  21,  22,  24,  25,  26,  27,  29,  30,  31,  32,  34,  35,  36,  38,  39,
     40,  41,  43,  44,  45,  46,  48,  49,  50,  51,  53,  54,  55,  56,  58,  59,
     60,  62,  63,  64,  65,  67,  68,  69,  70,  72,  73,  74,  75,  77,  78,  79,
     80,  82,  83,  84,  85,  87,  88,  89,  90,  91,  93,  94,  95,  97,  98,  99,
    100, 102, 103, 104, 105, 106, 108, 109, 110, 111, 113, 114, 115, 116, 118, 119,
    120, 121, 123, 124, 125, 126, 127, 129, 130, 131, 132, 134, 135, 136, 137, 138,
    140, 141, 142, 143, 144, 146, 147, 148, 149, 150, 152, 153, 154, 155, 156, 158,
    159, 160, 161, 162, 164, 165, 166, 167, 168, 169, 171, 172, 173, 174, 176, 177,
    178, 179, 180, 181, 183, 184, 185, 186, 187, 188, 190, 191, 192, 193, 194, 195,
    197, 198, 199, 200, 201, 202, 203, 205, 206, 207, 208, 209, 210, 211, 213, 214,
    215, 216, 217, 218, 219, 221, 222, 223, 224, 225, 226, 227, 228, 229, 231, 232,
    233, 234, 235, 236, 237, 238, 240, 241, 242, 243, 244, 245, 246, 247, 248, 249,
    250, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 264, 265, 266, 267,
    268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279, 281, 282, 283, 284,
    285, 286, 287, 288, 289, 290, 291, 292, 293, 294, 295, 296, 297, 298, 299, 300,
    301, 302, 303, 304, 305, 306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316,
    317, 318, 319, 320, 321, 322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 332,
    333, 334, 335, 336, 337, 338, 339, 340, 341, 342, 342, 343, 344, 345, 346, 347,
    348, 349, 350, 351, 352, 353, 354, 355, 356, 356, 357, 358, 359, 360, 361, 362,
    363, 364, 365, 366, 367, 368, 368, 369, 370, 371, 372, 373, 374, 375, 376, 377,
    377, 378, 379, 380, 381, 382, 383, 384, 384, 385, 386, 387, 388, 389, 390, 391,
    391, 392, 393, 394, 395, 396, 397, 397, 398, 399, 400, 401, 402, 402, 403, 404,
    405, 406, 407, 408, 408, 409, 410, 411, 412, 413, 413, 414, 415, 416, 417, 417,
    418, 419, 420, 421, 422, 422, 423, 424, 425, 426, 426, 427, 428, 429, 430, 430,
    431, 432, 433, 434, 434, 435, 436, 437, 437, 438, 439, 440, 441, 441, 442, 443,
    444, 444, 445, 446, 447, 447, 448, 449, 450, 450, 451, 452, 453, 453, 454, 455,
    456, 456, 457, 458, 459, 459, 460, 461, 462, 462, 463, 464, 465, 465, 466, 467,
    467, 468, 469, 469, 470, 471, 472, 472, 473, 474, 475, 475, 476, 477, 477, 478,
    479, 480, 480, 481, 482, 482, 483, 484, 484, 485, 486, 486, 487, 488, 488, 489,
    490, 490, 491, 492, 492, 493, 494, 494, 495, 496, 497, 497, 498, 498, 499, 500,
    500, 501, 502, 502, 503, 504, 504, 505, 506, 506, 507, 508, 508, 509, 509, 510,
    511
};

static void col_ensure_tables(void)
{
    int i;
    if (g_col_tables_ready) return;
    for (i = 0; i < 1024; i++) {
        double s = sin((double)i * (OW_COL_PI / 2048.0)) * 4096.0;
        g_col_sintab[i] = (int32_t)floor(s + 0.5);
    }
    g_col_tables_ready = 1;
}

static void col_sin_cos(int32_t angle, int32_t *sin_out, int32_t *cos_out)
{
    uint32_t a;
    col_ensure_tables();
    if (angle < 0) {
        a = 0x1000u - (abs32_u(angle) & 0xFFFu);
    } else {
        a = (uint32_t)angle & 0xFFFu;
    }
    if (a == 0x1000u) a = 0u;

    if (a < 0x400u) {
        *sin_out = g_col_sintab[a];
        *cos_out = g_col_sintab[0x3FFu - a];
    } else if (a < 0x800u) {
        *sin_out = g_col_sintab[0x7FFu - a];
        *cos_out = -g_col_sintab[a - 0x400u];
    } else if (a < 0xC00u) {
        *sin_out = -g_col_sintab[a - 0x800u];
        *cos_out = -g_col_sintab[0xBFFu - a];
    } else {
        *sin_out = -g_col_sintab[0xFFFu - a];
        *cos_out = g_col_sintab[a - 0xC00u];
    }
}

int32_t ow_col_sin_4c51c4(int32_t angle)
{
    int32_t s = 0, c = 0;
    col_sin_cos(angle, &s, &c);
    return s;
}

int32_t ow_col_cos_4c5230(int32_t angle)
{
    int32_t s = 0, c = 0;
    col_sin_cos(angle, &s, &c);
    return c;
}

static int32_t col_atan2_fixed(int32_t y, int32_t x)
{
    uint32_t ay = abs32_u(y);
    uint32_t ax = abs32_u(x);
    uint32_t code = 0u;
    uint32_t idx;

    col_ensure_tables();
    if (x == 0) {
        return (y < 0) ? -0x400 : 0x400;
    }
    if (y == 0) {
        return (x < 0) ? 0x800 : 0;
    }
    if (y < 0) code |= 1u;
    if (x < 0) code |= 2u;
    if (ax <= ay) code |= 4u;

    if ((code & 4u) == 0u) {
        idx = (uint32_t)(((uint64_t)ay << 9) / (uint64_t)ax);
    } else {
        idx = (uint32_t)(((uint64_t)ax << 9) / (uint64_t)ay);
    }
    if (idx > 512u) idx = 512u;

    switch (code) {
    case 0u: return (int32_t)g_col_atantab[idx];
    case 1u: return -(int32_t)g_col_atantab[idx];
    case 2u: return (int32_t)(int16_t)(0x800 - (int32_t)g_col_atantab[idx]);
    case 3u: return (int32_t)(int16_t)((int32_t)g_col_atantab[idx] - 0x800);
    case 4u: return (int32_t)(int16_t)(0x400 - (int32_t)g_col_atantab[idx]);
    case 5u: return (int32_t)(int16_t)((int32_t)g_col_atantab[idx] - 0x400);
    case 6u: return (int32_t)(int16_t)((int32_t)g_col_atantab[idx] + 0x400);
    default: return (int32_t)(int16_t)(-0x400 - (int32_t)g_col_atantab[idx]);
    }
}

int32_t ow_col_atan2_fixed(int32_t y, int32_t x)
{
    return col_atan2_fixed(y, x);
}

/* 0x4315CC: player_slide_response (src/hook/mission.c:23135-23194) */
void ow_col_slide_response(int32_t local_vy, int16_t cur_yaw,
                           int walk_flag, int run_flag,
                           int airborne, int glider_active,
                           int32_t walk_speed, int32_t run_speed, int32_t glider_max,
                           const int32_t nrm[3], int16_t out[3])
{
    int32_t nx = nrm[0];
    int32_t ny = nrm[1];
    int32_t nz = nrm[2];
    int32_t sp;
    int32_t h, ny_c, h_c;
    int16_t d16;
    int32_t ad, att;

    if (walk_flag != 0) {
        sp = safe_div32(lsh32(local_vy, 12u), walk_speed > 0 ? walk_speed : 0x90);
    } else if (run_flag != 0 || (airborne != 0 && glider_active == 0)) {
        sp = safe_div32(lsh32(local_vy, 12u), run_speed > 0 ? run_speed : 0x410);
    } else if (airborne != 0) {
        sp = safe_div32(lsh32(local_vy, 12u), glider_max > 0 ? glider_max : 0x8D0);
    } else {
        sp = 0;
    }
    sp = (int32_t)(int16_t)sp;
    if (sp > 0x1000) sp = 0x1000;
    out[0] = (int16_t)sp;

    h = col_isqrt32(wadd(wmul(ny, ny), wmul(nx, nx)));
    ny_c = (ny != 0) ? ny : 1;
    h_c  = (h != 0) ? h : 1;

    out[1] = (int16_t)col_atan2_fixed(nx, ny_c);
    out[2] = (int16_t)(-col_atan2_fixed(nz, h_c));

    d16 = (int16_t)((int32_t)cur_yaw - (int32_t)out[1]);
    while (d16 > 0x7FE) d16 = (int16_t)(d16 - 0xFFF);
    while (d16 < -0x7FF) d16 = (int16_t)(d16 + 0xFFF);
    if (d16 > 0) out[1] = (int16_t)(out[1] + 0x400);
    else         out[1] = (int16_t)(out[1] - 0x400);

    ad = (int32_t)(int16_t)abs32_u((int32_t)d16);
    att = ashr32(wmul((int32_t)out[0], wsub(0x1000, lsh32(ad, 2u))), 12u);
    out[0] = (int16_t)abs32_u(att);
}

/* ---------------------------------------------------------------------------
 * Public Fixed-Point Matrix & Vector Helpers
 * --------------------------------------------------------------------------- */

static int32_t col_dot3_q12(int32_t m0, int32_t v0, int32_t m1, int32_t v1,
                            int32_t m2, int32_t v2)
{
    int32_t acc = wadd(wmul(m1, v1), wmul(v0, m0));
    acc = wadd(wmul(v2, m2), acc);
    return ashr32(acc, 12u);
}

void ow_col_mat3_mul_vec(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    int32_t r0 = col_dot3_q12(m[0], v[0], m[1], v[1], m[2], v[2]);
    int32_t r1 = col_dot3_q12(m[3], v[0], m[4], v[1], m[5], v[2]);
    int32_t r2 = col_dot3_q12(m[6], v[0], m[7], v[1], m[8], v[2]);
    out[0] = r0;
    out[1] = r1;
    out[2] = r2;
}

void ow_col_mat3_mul_vec_t(const int32_t m[9], const int32_t v[3], int32_t out[3])
{
    int32_t r0 = col_dot3_q12(m[0], v[0], m[3], v[1], m[6], v[2]);
    int32_t r1 = col_dot3_q12(m[1], v[0], m[4], v[1], m[7], v[2]);
    int32_t r2 = col_dot3_q12(m[2], v[0], m[5], v[1], m[8], v[2]);
    out[0] = r0;
    out[1] = r1;
    out[2] = r2;
}

void ow_col_mat3_mul_vec_i16(const int32_t m[9], const int16_t v[3], int32_t out[3])
{
    int32_t v0 = (int32_t)v[0];
    int32_t v1 = (int32_t)v[1];
    int32_t v2 = (int32_t)v[2];
    int32_t r0 = col_dot3_q12(m[0], v0, m[3], v1, m[6], v2);
    int32_t r1 = col_dot3_q12(m[1], v0, m[4], v1, m[7], v2);
    int32_t r2 = col_dot3_q12(m[2], v0, m[5], v1, m[8], v2);
    out[0] = r0;
    out[1] = r1;
    out[2] = r2;
}

/* 0x4C5140: normalize to 4.12 using inv = 0x0FFF0000 / max(1, isqrt(len2)) */
void ow_col_vec3_normalize_q12(const int32_t v[3], int32_t out[3])
{
    int32_t len2 = wadd(wadd(wmul(v[1], v[1]), wmul(v[0], v[0])), wmul(v[2], v[2]));
    int32_t root = col_isqrt32(len2);
    int32_t inv;
    if (root <= 0) root = 1;
    inv = 0x0FFF0000 / root;
    out[0] = ashr32(wmul(v[0], inv), 16u);
    out[1] = ashr32(wmul(v[1], inv), 16u);
    out[2] = ashr32(wmul(v[2], inv), 16u);
}

/* 0x4C5DB0: angles_to_matrix ([pitch, roll, yaw] in 4096ths -> 3x3 Q12 row matrix) */
void ow_col_angles_to_matrix(const int16_t angles[3], int32_t out[9])
{
    int32_t sx = 0, cx = 0, sy = 0, cy = 0, sz = 0, cz = 0;
    int32_t t;

    col_sin_cos((int32_t)angles[2], &sz, &cz);
    col_sin_cos((int32_t)angles[0], &sx, &cx);
    col_sin_cos((int32_t)angles[1], &sy, &cy);

    t = ashr32(wmul(sy, sx), 12u);
    out[0] = ashr32(wadd(wmul(t, sz), wmul(cy, cz)), 12u);
    out[1] = ashr32(wadd(wmul(cz, t), wmul(wneg(sz), cy)), 12u);
    out[2] = ashr32(wmul(sy, cx), 12u);
    out[3] = ashr32(wmul(cx, sz), 12u);
    out[4] = ashr32(wmul(cx, cz), 12u);
    out[5] = wneg(sx);
    t = ashr32(wmul(cy, sx), 12u);
    out[6] = ashr32(wadd(wmul(sz, t), wmul(wneg(sy), cz)), 12u);
    out[7] = ashr32(wadd(wmul(cz, t), wmul(sy, sz)), 12u);
    out[8] = ashr32(wmul(cy, cx), 12u);
}

/* 0x431734: push = ((-normal) * depth) >> 12 */
void ow_col_collide_push_vec(const ow_col_hit *hit, int32_t out_push[3])
{
    int i;
    if (!hit || !out_push) return;
    for (i = 0; i < 3; i++) {
        out_push[i] = ashr32(wmul(wneg(hit->normal[i]), hit->depth), 12u);
    }
}

/* 0x431A60: exact 6 player collision probes (walking vs glider) */
void ow_col_setup_player_part(ow_col_part *part,
                              const int32_t pos[3],
                              const int16_t angles_ow[3],
                              int glider_active)
{
    if (!part) return;
    memset(part, 0, sizeof(*part));
    ow_col_angles_to_matrix(angles_ow, part->rot);
    part->pos[0] = pos[0];
    part->pos[1] = pos[1];
    part->pos[2] = pos[2];
    part->probe_count = (int32_t)OW_COL_PLAYER_PROBES;
    part->bound_radius = OW_COL_SUIT_BOUND;
    part->z_proj_mask = 0u;

    if (glider_active) {
        /* 0x431A83..0x431B35: Glider wing probes */
        part->probes[0][0] = 0;     part->probes[0][1] = 0;    part->probes[0][2] = 192;
        part->probes[1][0] = -320;  part->probes[1][1] = -64;  part->probes[1][2] = 96;
        part->probes[2][0] = 320;   part->probes[2][1] = -64;  part->probes[2][2] = 96;
        part->probes[3][0] = 0;     part->probes[3][1] = 320;  part->probes[3][2] = -64;
    } else {
        /* 0x431B3C..0x431BEE: Walking suit probes */
        part->probes[0][0] = 0;     part->probes[0][1] = 0;    part->probes[0][2] = 128;
        part->probes[1][0] = -96;   part->probes[1][1] = -32;  part->probes[1][2] = 0;
        part->probes[2][0] = 96;    part->probes[2][1] = -32;  part->probes[2][2] = 0;
        part->probes[3][0] = 0;     part->probes[3][1] = 96;   part->probes[3][2] = 32;
    }
    /* Shared lower probes p4 (feet, -96) and p5 (deep probe, -192) (0x431BF0..0x431C4A) */
    part->probes[4][0] = 0;         part->probes[4][1] = 0;    part->probes[4][2] = -96;
    part->probes[5][0] = 0;         part->probes[5][1] = 0;    part->probes[5][2] = -192;
}

/* ---------------------------------------------------------------------------
 * Bounds-Checked Raw DPC Byte & Offset Helpers
 * --------------------------------------------------------------------------- */

static uint32_t rd32_u(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static int32_t rd32_s(const uint8_t *p)
{
    return (int32_t)rd32_u(p);
}

static uint16_t rd16_u(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static int16_t rd16_s(const uint8_t *p)
{
    return (int16_t)rd16_u(p);
}

static void rd_mat3(const uint8_t *p, int32_t out[9])
{
    int i;
    for (i = 0; i < 9; i++) {
        out[i] = rd32_s(p + (size_t)i * 4u);
    }
}

static int dpc_ptr_to_off(const ow_dpc_scene *scene, uint32_t raw_ptr,
                          size_t min_bytes, size_t *out_off)
{
    uint32_t delta;
    size_t off;
    if (!scene || !scene->raw_data || raw_ptr == 0u || raw_ptr < scene->raw_base) {
        return 0;
    }
    delta = raw_ptr - scene->raw_base;
    off = (size_t)(delta & ~3u);
    if (off > scene->raw_size || min_bytes > scene->raw_size - off) {
        return 0;
    }
    *out_off = off;
    return 1;
}

static int dpc_check_range(const ow_dpc_scene *scene, size_t off, size_t len)
{
    return scene && scene->raw_data && off <= scene->raw_size && len <= scene->raw_size - off;
}

/* Test a point against a convex half-space block (3..6 planes) in raw DPC bytes.
 * Layout: m0[9] at +0x00, d0[3] at +0x24, m1[9] at +0x30, d1[3] at +0x54. */
static int col_test_halfspaces_raw(const ow_dpc_scene *scene, size_t block_off,
                                   uint8_t nplanes, const int32_t pos[3])
{
    int32_t m[9], v[3];
    const uint8_t *b;
    if (nplanes == 0u || nplanes > 6u) return 0;
    if (!dpc_check_range(scene, block_off, (nplanes > 3u) ? 0x60u : 0x30u)) return 0;
    b = scene->raw_data + block_off;
    rd_mat3(b, m);
    ow_col_mat3_mul_vec(m, pos, v);
    if (wadd(v[0], rd32_s(b + 0x24u)) <= 0) return 0;
    if (wadd(v[1], rd32_s(b + 0x28u)) <= 0) return 0;
    if (wadd(v[2], rd32_s(b + 0x2Cu)) <= 0) return 0;
    if (nplanes <= 3u) return 1;

    rd_mat3(b + 0x30u, m);
    ow_col_mat3_mul_vec(m, pos, v);
    if (wadd(v[0], rd32_s(b + 0x54u)) <= 0) return 0;
    if (nplanes <= 4u) return 1;
    if (wadd(v[1], rd32_s(b + 0x58u)) <= 0) return 0;
    if (nplanes <= 5u) return 1;
    if (wadd(v[2], rd32_s(b + 0x5Cu)) <= 0) return 0;
    return 1;
}

/* ---------------------------------------------------------------------------
 * Heightfield Point Test (0x50EE30) & Ray Test (0x4CB48C / 0x4CBAFC)
 * --------------------------------------------------------------------------- */

static int col_hf_test_layer(const uint8_t *cell, uint32_t sub_x, uint32_t sub_y,
                             uint32_t mask_x, uint32_t mask_y, int16_t out[4])
{
    uint32_t fx = sub_x;
    uint32_t fy;
    if ((cell[6] & 2u) != 0u) fx = ~fx;
    fx &= mask_x;
    fy = sub_y & mask_y;
    if (fx > fy) {
        if ((cell[6] & 1u) == 0u) return 0;
        out[0] = rd16_s(cell + 0u);
        out[1] = rd16_s(cell + 2u);
        out[2] = rd16_s(cell + 4u);
        out[3] = rd16_s(cell + 0x10u);
    } else {
        if ((cell[0xEu] & 1u) == 0u) return 0;
        out[0] = rd16_s(cell + 8u);
        out[1] = rd16_s(cell + 0xAu);
        out[2] = rd16_s(cell + 0xCu);
        out[3] = rd16_s(cell + 0x12u);
    }
    return 1;
}

static int col_hf_point_test_raw(const ow_dpc_scene *scene, size_t grid_off,
                                 const int32_t point[3], int32_t shift,
                                 int16_t out1[4], int16_t out2[4],
                                 int *has_layer2, ow_col_left *left)
{
    const uint8_t *grid;
    int32_t extent_x, extent_y, origin_x, origin_y;
    int32_t local_x, local_y;
    uint32_t total_x, total_y, mask_x, mask_y;
    uint32_t cell_x, cell_y, cols, stride, sub_x, sub_y;
    size_t cell_off;
    int result = 1;

    *has_layer2 = 0;
    if (!dpc_check_range(scene, grid_off, 0x20u)) return 0;
    grid = scene->raw_data + grid_off;

    extent_x = rd32_s(grid + 4u);
    extent_y = rd32_s(grid + 8u);
    origin_x = rd32_s(grid + 0xCu);
    origin_y = rd32_s(grid + 0x10u);

    if (extent_x <= 0 || extent_y <= 0) return 0;
    if (point[0] < origin_x || point[0] > wadd(origin_x, extent_x) ||
        point[1] < origin_y || point[1] > wadd(origin_y, extent_y)) {
        return 0;
    }

    total_x = ((uint32_t)grid[0x18u] + (uint32_t)shift) & 31u;
    total_y = ((uint32_t)grid[0x1Au] + (uint32_t)shift) & 31u;
    local_x = wsub(point[0], origin_x);
    local_y = wsub(point[1], origin_y);
    if (local_x < 0 || local_y < 0) return 0;

    mask_x = (1u << ((total_x - (uint32_t)grid[0x19u]) & 31u)) - 1u;
    mask_y = (1u << ((total_y - (uint32_t)grid[0x1Bu]) & 31u)) - 1u;
    cell_x = (uint32_t)local_x >> total_x;
    cell_y = (uint32_t)local_y >> total_y;
    cols   = (uint32_t)extent_x >> total_x;
    if (cols == 0u) return 0;

    stride = ((grid[0x1Cu] & 1u) != 0u) ? 0x28u : 0x14u;
    {
        uint64_t idx = (uint64_t)cell_y * (uint64_t)cols + (uint64_t)cell_x;
        uint64_t rel = 0x20u + idx * (uint64_t)stride;
        if (rel > (uint64_t)(scene->raw_size - grid_off) ||
            (uint64_t)stride > (uint64_t)(scene->raw_size - grid_off) - rel) {
            return 0;
        }
        cell_off = grid_off + (size_t)rel;
    }

    sub_x = (uint32_t)local_x >> (grid[0x19u] & 31u);
    sub_y = (uint32_t)local_y >> (grid[0x1Bu] & 31u);

    if (!col_hf_test_layer(scene->raw_data + cell_off, sub_x, sub_y, mask_x, mask_y, out1)) {
        result = 0;
    } else if (left != NULL) {
        left->cell_set = 1;
        left->cell     = (int32_t)((uint32_t)(uint16_t)out1[2] | (uint32_t)(uint16_t)out1[3] << 16);
    }
    if ((grid[0x1Cu] & 1u) != 0u) {
        *has_layer2 = 1;
        if (!col_hf_test_layer(scene->raw_data + cell_off + 0x14u, sub_x, sub_y,
                               mask_x, mask_y, out2)) {
            result = 0;
        }
    }
    return result;
}

/* ---------------------------------------------------------------------------
 * Core Hierarchy Collision (0x4E82E4) & World Wrapper (0x4EAFF0)
 * --------------------------------------------------------------------------- */

typedef struct col_work_frame {
    size_t  node_off;
    int32_t pos[3];
    int32_t mat_depth;
    int32_t special_id;
    int32_t sub_id;
    int32_t shift;
} col_work_frame;

typedef struct col_mat3 {
    int32_t m[9];
} col_mat3;

static void col_unwind_normal(const col_mat3 mats[OW_COL_MAT_CAP],
                              int32_t mat_depth, int32_t normal[3])
{
    int32_t ti;
    for (ti = mat_depth - 1; ti >= 0; ti--) {
        int32_t tmp[3] = { normal[0], normal[1], normal[2] };
        ow_col_mat3_mul_vec_t(mats[ti].m, tmp, normal);
    }
}

/* Fallback when scene->raw_data == NULL (synthetic scenes constructed in unit tests) */
static int32_t col_hierarchy_fallback_hf(const ow_dpc_scene *scene,
                                         const ow_col_part *part,
                                         ow_col_hit hits[OW_COL_MAX_PROBES])
{
    int32_t pi;
    int32_t nprobes = part->probe_count;
    if (nprobes > (int32_t)OW_COL_MAX_PROBES) nprobes = (int32_t)OW_COL_MAX_PROBES;
    if (!scene || scene->heightfield_count == 0u) return 0;

    for (pi = 0; pi < nprobes; pi++) {
        int32_t woff[3];
        ow_hf_contact contact;
        if (hits[pi].hit != 0) continue;
        ow_col_mat3_mul_vec_i16(part->rot, part->probes[pi], woff);
        if (ow_dpc_query_heightfield_contact(scene, part->pos, woff, &contact)) {
            hits[pi].hit         = 1;
            hits[pi].normal[0]   = -(int32_t)contact.plane[0];
            hits[pi].normal[1]   = -(int32_t)contact.plane[1];
            hits[pi].normal[2]   = -(int32_t)contact.plane[2];
            hits[pi].depth       = contact.world_depth;
            hits[pi].source_type = 0;
            hits[pi].surface     = 0u;
            hits[pi].sub_id      = 0u;
            hits[pi].special_id  = -1;
        }
    }
    return 0;
}

static int32_t col_hierarchy(const ow_dpc_scene *scene, const ow_col_visual *visual,
                                 const ow_col_part *part,
                                 const int32_t prev_rot[9],
                                 const int32_t prev_pos[3],
                                 int32_t extra_r_sq,
                                 ow_col_hit hits[OW_COL_MAX_PROBES])
{
    col_work_frame stack[OW_COL_STACK_CAP];
    col_mat3 mat_stack[OW_COL_MAT_CAP];
    uint32_t sp = 0u;
    uint32_t iters = 0u;
    int32_t base_shift;
    int32_t nprobes;
    int32_t remain;
    int32_t last_mat_depth = 0;
    int32_t pi;

    if (!scene || !part || !hits) return 0;
    nprobes = part->probe_count;
    if (nprobes <= 0) return 0;
    if (nprobes > (int32_t)OW_COL_MAX_PROBES) nprobes = (int32_t)OW_COL_MAX_PROBES;

    if (!scene->raw_data || scene->raw_size < 0x18u) {
        return col_hierarchy_fallback_hf(scene, part, hits);
    }

    base_shift = (int32_t)scene->root_shift;
    remain = 0;
    for (pi = 0; pi < nprobes; pi++) {
        if (hits[pi].hit == 0) remain++;
    }
    if (remain <= 0) return 0;

    if (!dpc_check_range(scene, (size_t)scene->root_offset, 1u)) return 0;

    stack[sp].node_off   = (size_t)scene->root_offset;
    if (visual) {
        /* 0x4EAFF0 transforms the center and the probe offset separately.
         * Keeping the visual in the matrix stack also transforms the sweep
         * delta and unwinds the normal back into the player's world. */
        int32_t diff[3];
        for (int k = 0; k < 3; ++k) diff[k] = wsub(part->pos[k], visual->pos[k]);
        memcpy(mat_stack[0].m, visual->mat, sizeof visual->mat);
        ow_col_mat3_mul_vec(mat_stack[0].m, diff, stack[sp].pos);
        stack[sp].mat_depth = 1;
    } else {
        memcpy(stack[sp].pos, part->pos, sizeof part->pos);
        stack[sp].mat_depth = 0;
    }
    stack[sp].special_id = 0;
    stack[sp].sub_id     = 0;
    stack[sp].shift      = base_shift;
    sp++;

    while (sp > 0u && remain > 0 && iters < OW_COL_MAX_ITERS) {
        col_work_frame work;
        const uint8_t *node;
        uint8_t op;

        iters++;
        sp--;
        work = stack[sp];
        last_mat_depth = work.mat_depth;
        if (!dpc_check_range(scene, work.node_off, 1u)) continue;
        node = scene->raw_data + work.node_off;
        op = node[0];

        switch (op) {
        case 1u: { /* Sphere branch node */
            int vis;
            int32_t f5, s0;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, work.node_off, 0x18u)) break;
            if ((node[0x15u] & 1u) != 0u) break; /* bit 0 = collision disabled (NOT bit 1!) */
            if ((node[0x15u] & 4u) != 0u) {
                vis = 1;
            } else {
                int32_t radius = rd32_s(node + 0x10u);
                if (radius > 0xB504) {
                    vis = 1;
                } else {
                    /* In 32 bits: some of what is far away passes as well. */
                    int32_t d0 = wsub(rd32_s(node + 4u), work.pos[0]);
                    int32_t d1 = wsub(rd32_s(node + 8u), work.pos[1]);
                    int32_t d2 = wsub(rd32_s(node + 0xCu), work.pos[2]);
                    int32_t dist2 = wadd(wadd(wmul(d0, d0), wmul(d1, d1)), wmul(d2, d2));
                    vis = dist2 >= 0 && dist2 < wadd(wmul(radius, radius), extra_r_sq);
                }
            }
            if (!vis) break;
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)rd16_u(node + 0x16u);
            }
            cnt = node[0x14u];
            if (!dpc_check_range(scene, work.node_off, 0x18u + (size_t)cnt * 4u)) break;
            for (j = 0u; j < cnt; j++) {
                size_t coff = 0u;
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(node + 0x18u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = work;
                    stack[sp].node_off   = coff;
                    stack[sp].special_id = f5;
                    stack[sp].sub_id     = s0;
                    sp++;
                }
            }
            break;
        }
        case 2u: { /* LOD branch node */
            uint32_t cl = (uint32_t)work.shift & 31u;
            int32_t t0, t1, t2;
            uint32_t dist;
            int32_t bcnt, bi;
            if (!dpc_check_range(scene, work.node_off, 0x14u)) break;
            t0 = ashr32(wsub(rd32_s(node + 4u), work.pos[0]), cl);
            t1 = ashr32(wsub(rd32_s(node + 8u), work.pos[1]), cl);
            t2 = ashr32(wsub(rd32_s(node + 0xCu), work.pos[2]), cl);
            dist = (uint32_t)t0 * (uint32_t)t0 + (uint32_t)t1 * (uint32_t)t1 + (uint32_t)t2 * (uint32_t)t2;
            bcnt = rd32_s(node + 0x10u);
            if (bcnt <= 0 || bcnt > 64) break;
            if (!dpc_check_range(scene, work.node_off, 0x14u + (size_t)bcnt * 4u)) break;
            for (bi = 0; bi < bcnt; bi++) {
                size_t boff = 0u;
                if (!dpc_ptr_to_off(scene, rd32_u(node + 0x14u + (size_t)bi * 4u), 12u, &boff)) {
                    continue;
                }
                {
                    const uint8_t *band = scene->raw_data + boff;
                    uint32_t dmin = rd32_u(band + 4u);
                    uint32_t dmax = rd32_u(band + 0u);
                    if (dist >= dmin && dist < dmax) {
                        size_t coff = 0u;
                        if (sp < OW_COL_STACK_CAP &&
                            dpc_ptr_to_off(scene, rd32_u(band + 8u), 1u, &coff)) {
                            stack[sp] = work;
                            stack[sp].node_off = coff;
                            sp++;
                        }
                        break;
                    }
                }
            }
            break;
        }
        case 3u: { /* Animation/frame switch node */
            int32_t f5, s0;
            uint32_t sel;
            size_t coff = 0u;
            if (!dpc_check_range(scene, work.node_off, 0x24u)) break;
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)node[4u];
            }
            sel = node[0x0Cu];
            if (!dpc_check_range(scene, work.node_off, 0x20u + ((size_t)sel + 1u) * 4u)) break;
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(node + 0x20u + (size_t)sel * 4u), 1u, &coff)) {
                stack[sp] = work;
                stack[sp].node_off   = coff;
                stack[sp].special_id = f5;
                stack[sp].sub_id     = s0;
                sp++;
            }
            break;
        }
        case 4u: { /* Translation node */
            int32_t f5, s0;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, work.node_off, 0x14u)) break;
            if ((node[0x13u] & 1u) != 0u) break;
            work.pos[0] = wsub(work.pos[0], rd32_s(node + 4u));
            work.pos[1] = wsub(work.pos[1], rd32_s(node + 8u));
            work.pos[2] = wsub(work.pos[2], rd32_s(node + 0xCu));
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)rd16_u(node + 0x10u);
            }
            cnt = node[0x12u];
            if (!dpc_check_range(scene, work.node_off, 0x14u + (size_t)cnt * 4u)) break;
            for (j = 0u; j < cnt; j++) {
                size_t coff = 0u;
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(node + 0x14u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = work;
                    stack[sp].node_off   = coff;
                    stack[sp].special_id = f5;
                    stack[sp].sub_id     = s0;
                    sp++;
                }
            }
            break;
        }
        case 5u: { /* Rotation + translation node */
            int32_t rel[3], mat[9];
            int32_t f5, s0;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, work.node_off, 0x38u)) break;
            if ((node[0x37u] & 1u) != 0u) break;
            if (work.mat_depth < 0 || (uint32_t)work.mat_depth >= OW_COL_MAT_CAP) break;
            if (visual && visual->suit && rd16_u(node + 0x34u) == 1u) {
                /* Apply the shared skeleton without modifying the cached DPC. */
                for (int k = 0; k < 3; ++k)
                    rel[k] = wsub(work.pos[k], visual->joint.pos[k]);
                ow_col_angles_to_matrix(visual->joint.angles, mat);
            } else {
                rel[0] = wsub(work.pos[0], rd32_s(node + 0x28u));
                rel[1] = wsub(work.pos[1], rd32_s(node + 0x2Cu));
                rel[2] = wsub(work.pos[2], rd32_s(node + 0x30u));
                if (!visual || !ow_col_pose_turn(&visual->pose, rd16_u(node + 2u), mat))
                    rd_mat3(node + 4u, mat);
            }
            ow_col_mat3_mul_vec(mat, rel, work.pos);
            memcpy(mat_stack[work.mat_depth].m, mat, sizeof(mat));
            work.mat_depth++;
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)rd16_u(node + 0x34u);
            }
            cnt = node[0x36u];
            if (!dpc_check_range(scene, work.node_off, 0x38u + (size_t)cnt * 4u)) break;
            for (j = 0u; j < cnt; j++) {
                size_t coff = 0u;
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(node + 0x38u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = work;
                    stack[sp].node_off   = coff;
                    stack[sp].special_id = f5;
                    stack[sp].sub_id     = s0;
                    sp++;
                }
            }
            break;
        }
        case 9u: { /* Switch node */
            int32_t f5, s0;
            uint32_t sel;
            size_t coff = 0u;
            if (!dpc_check_range(scene, work.node_off, 0x10u)) break;
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)rd16_u(node + 4u);
            }
            sel = node[7u];
            if (visual) {
                const int child = ow_col_pose_child(&visual->pose, rd16_u(node + 2u), node[6u]);
                if (child >= 0) sel = (uint32_t)child;
            }
            if (!dpc_check_range(scene, work.node_off, 0x10u + ((size_t)sel + 1u) * 4u)) break;
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(node + 0x10u + (size_t)sel * 4u), 1u, &coff)) {
                stack[sp] = work;
                stack[sp].node_off   = coff;
                stack[sp].special_id = f5;
                stack[sp].sub_id     = s0;
                sp++;
            }
            break;
        }
        case 0xCu: { /* Scale shift node */
            int32_t child_shift, diff;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, work.node_off, 8u)) break;
            child_shift = (int32_t)rd16_u(node + 4u);
            diff = work.shift - child_shift;
            work.pos[0] = rescale32(work.pos[0], diff);
            work.pos[1] = rescale32(work.pos[1], diff);
            work.pos[2] = rescale32(work.pos[2], diff);
            work.shift  = child_shift;
            cnt = rd16_u(node + 6u);
            if (!dpc_check_range(scene, work.node_off, 8u + (size_t)cnt * 4u)) break;
            for (j = 0u; j < cnt; j++) {
                size_t coff = 0u;
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(node + 8u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = work;
                    stack[sp].node_off = coff;
                    sp++;
                }
            }
            break;
        }
        case 0xBu: { /* Zone half-space selector */
            int inside = 1;
            int32_t f5, s0;
            uint32_t zcnt, j;
            size_t coff = 0u;
            if (!dpc_check_range(scene, work.node_off, 0x10u)) break;
            if ((node[4u] & 1u) != 0u) break;
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)node[5u];
            }
            zcnt = node[6u];
            if (!dpc_check_range(scene, work.node_off, 0x10u + (size_t)zcnt * 4u)) break;
            for (j = 0u; inside && j < zcnt; j++) {
                size_t zoff = 0u;
                if (!dpc_ptr_to_off(scene, rd32_u(node + 0x10u + (size_t)j * 4u), 0x34u, &zoff)) {
                    continue;
                }
                if (col_test_halfspaces_raw(scene, zoff + 4u, scene->raw_data[zoff], work.pos)) {
                    inside = 0;
                }
            }
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(node + (inside ? 8u : 0xCu)), 1u, &coff)) {
                stack[sp] = work;
                stack[sp].node_off   = coff;
                stack[sp].special_id = f5;
                stack[sp].sub_id     = s0;
                sp++;
            }
            break;
        }
        case 8u: { /* Convex collision brush (3..6 planes + optional sphere + cutout -2) */
            int32_t type;
            uint8_t nplanes;
            int32_t m0[9], m1[9];
            size_t need;
            if (!dpc_check_range(scene, work.node_off, 0x40u)) break;
            if (node[7u] == 1u) break;
            nplanes = node[4u];
            if (nplanes == 0u || nplanes > 6u) break;
            need = (node[9u] != 0u) ? 0x80u : ((nplanes > 3u) ? 0x70u : 0x40u);
            if (!dpc_check_range(scene, work.node_off, need)) break;

            type = (int32_t)(int8_t)node[5u];
            rd_mat3(node + 0x10u, m0);
            if (nplanes > 3u) {
                rd_mat3(node + 0x40u, m1);
            } else {
                memset(m1, 0, sizeof(m1));
            }

            if (type == -2) {
                /* CSG cutout volume: mark penetrating probes as hit=2 so later terrain skips them */
                for (pi = 0; pi < nprobes; pi++) {
                    int32_t pt[3];
                    int32_t k, shift_d;
                    if (hits[pi].hit != 0) continue;
                    ow_col_mat3_mul_vec_i16(part->rot, part->probes[pi], pt);
                    for (k = 0; k < work.mat_depth; k++) {
                        int32_t tmp[3] = { pt[0], pt[1], pt[2] };
                        ow_col_mat3_mul_vec(mat_stack[k].m, tmp, pt);
                    }
                    shift_d = work.shift - base_shift;
                    if (shift_d < 0) {
                        pt[0] = ashr32(pt[0], (uint32_t)(-shift_d));
                        pt[1] = ashr32(pt[1], (uint32_t)(-shift_d));
                        pt[2] = ashr32(pt[2], (uint32_t)(-shift_d));
                    } else if (shift_d > 0) {
                        pt[0] = lsh32(pt[0], (uint32_t)shift_d);
                        pt[1] = lsh32(pt[1], (uint32_t)shift_d);
                        pt[2] = lsh32(pt[2], (uint32_t)shift_d);
                    }
                    pt[0] = wadd(pt[0], work.pos[0]);
                    pt[1] = wadd(pt[1], work.pos[1]);
                    pt[2] = wadd(pt[2], work.pos[2]);

                    if (col_test_halfspaces_raw(scene, work.node_off + 0x10u, nplanes, pt)) {
                        hits[pi].hit = 2;
                        remain--;
                    }
                }
                break;
            }

            /* Solid op8 collision volume */
            for (pi = 0; pi < nprobes; pi++) {
                int32_t probe_off[3], wprobe[3], lpt[3], v0[3], v1[3];
                int32_t cur_d[6];
                int32_t k, shift_d, hitp = 0;
                int32_t normal[3] = { 0, 0, 0 };
                int32_t depth = 0;

                if (hits[pi].hit != 0) continue;

                ow_col_mat3_mul_vec_i16(part->rot, part->probes[pi], probe_off);
                wprobe[0] = wadd(probe_off[0], part->pos[0]);
                wprobe[1] = wadd(probe_off[1], part->pos[1]);
                wprobe[2] = wadd(probe_off[2], part->pos[2]);

                lpt[0] = probe_off[0];
                lpt[1] = probe_off[1];
                lpt[2] = probe_off[2];
                for (k = 0; k < work.mat_depth; k++) {
                    int32_t tmp[3] = { lpt[0], lpt[1], lpt[2] };
                    ow_col_mat3_mul_vec(mat_stack[k].m, tmp, lpt);
                }
                shift_d = work.shift - base_shift;
                if (shift_d < 0) {
                    lpt[0] = ashr32(lpt[0], (uint32_t)(-shift_d));
                    lpt[1] = ashr32(lpt[1], (uint32_t)(-shift_d));
                    lpt[2] = ashr32(lpt[2], (uint32_t)(-shift_d));
                } else if (shift_d > 0) {
                    lpt[0] = lsh32(lpt[0], (uint32_t)shift_d);
                    lpt[1] = lsh32(lpt[1], (uint32_t)shift_d);
                    lpt[2] = lsh32(lpt[2], (uint32_t)shift_d);
                }
                lpt[0] = wadd(lpt[0], work.pos[0]);
                lpt[1] = wadd(lpt[1], work.pos[1]);
                lpt[2] = wadd(lpt[2], work.pos[2]);

                memset(cur_d, 0, sizeof(cur_d));
                ow_col_mat3_mul_vec(m0, lpt, v0);
                if (part->left != NULL) {
                    part->left->set  = 1;
                    part->left->side = v0[1];
                }
                cur_d[0] = wadd(rd32_s(node + 0x34u), v0[0]);
                if (cur_d[0] > 0) {
                    cur_d[1] = wadd(rd32_s(node + 0x38u), v0[1]);
                    if (cur_d[1] > 0) {
                        cur_d[2] = wadd(rd32_s(node + 0x3Cu), v0[2]);
                        if (cur_d[2] > 0) hitp = 1;
                    }
                }
                if (hitp && nplanes > 3u) {
                    hitp = 0;
                    ow_col_mat3_mul_vec(m1, lpt, v1);
                    cur_d[3] = wadd(rd32_s(node + 0x64u), v1[0]);
                    if (cur_d[3] > 0) {
                        if (nplanes <= 4u) {
                            hitp = 1;
                        } else {
                            cur_d[4] = wadd(rd32_s(node + 0x68u), v1[1]);
                            if (cur_d[4] > 0) {
                                if (nplanes <= 5u) {
                                    hitp = 1;
                                } else {
                                    cur_d[5] = wadd(rd32_s(node + 0x6Cu), v1[2]);
                                    if (cur_d[5] > 0) hitp = 1;
                                }
                            }
                        }
                    }
                }
                if (!hitp) continue;

                if (part->ray) { /* 0x4E88DD */
                    const int own = rd16_u(node + 2u) != 0u;
                    hits[pi].hit        = 1;
                    hits[pi].special_id = own ? rd16_s(node + 2u) : (int16_t)(uint16_t)work.special_id;
                    hits[pi].sub_id     = own ? (uint16_t)node[6u] : (uint16_t)work.sub_id;
                    return last_mat_depth;
                }
                if (node[9u] != 0u) {
                    /* Optional sphere surface extension (heightfield.c:1582-1625) */
                    int32_t sv[3];
                    int32_t sr = rd32_s(node + 0x7Cu);
                    int32_t dd;
                    sv[0] = wsub(rd32_s(node + 0x70u), lpt[0]);
                    sv[1] = wsub(rd32_s(node + 0x74u), lpt[1]);
                    sv[2] = wsub(rd32_s(node + 0x78u), lpt[2]);
                    dd = wsub(wadd(wadd(wmul(sv[0], sv[0]), wmul(sv[1], sv[1])),
                                   wmul(sv[2], sv[2])),
                              wmul(sr, sr));
                    depth = col_isqrt_abs_shift(dd, work.shift);
                    if (node[9u] == 1u) {
                        if (dd <= 0) {
                            depth = 0;
                        } else {
                            ow_col_vec3_normalize_q12(sv, normal);
                            normal[0] = wneg(normal[0]);
                            normal[1] = wneg(normal[1]);
                            normal[2] = wneg(normal[2]);
                        }
                    } else if (node[9u] == 2u && dd < 0) {
                        ow_col_vec3_normalize_q12(sv, normal);
                    } else {
                        depth = 0;
                    }
                    if (depth == 0) continue;
                } else if (type < 0) {
                    /* Two-point swept min-plane search (0x4E8CD0..0x4E8F1F) */
                    int32_t pprobe[3], delta[3], lprev[3], pv0[3], pv1[3];
                    int32_t prev_d[6];
                    int32_t best = INT32_MAX, bi = -1, ii;
                    int32_t pk = 0;

                    if (prev_rot && prev_pos) {
                        ow_col_mat3_mul_vec_i16(prev_rot, part->probes[pi], pprobe);
                        pprobe[0] = wadd(pprobe[0], prev_pos[0]);
                        pprobe[1] = wadd(pprobe[1], prev_pos[1]);
                        pprobe[2] = wadd(pprobe[2], prev_pos[2]);
                    } else {
                        pprobe[0] = wprobe[0];
                        pprobe[1] = wprobe[1];
                        pprobe[2] = wprobe[2];
                    }
                    delta[0] = wsub(pprobe[0], wprobe[0]);
                    delta[1] = wsub(pprobe[1], wprobe[1]);
                    delta[2] = wsub(pprobe[2], wprobe[2]);
                    for (k = 0; k < work.mat_depth; k++) {
                        int32_t tmp[3] = { delta[0], delta[1], delta[2] };
                        ow_col_mat3_mul_vec(mat_stack[k].m, tmp, delta);
                    }
                    if (shift_d < 0) {
                        delta[0] = ashr32(delta[0], (uint32_t)(-shift_d));
                        delta[1] = ashr32(delta[1], (uint32_t)(-shift_d));
                        delta[2] = ashr32(delta[2], (uint32_t)(-shift_d));
                    } else if (shift_d > 0) {
                        delta[0] = lsh32(delta[0], (uint32_t)shift_d);
                        delta[1] = lsh32(delta[1], (uint32_t)shift_d);
                        delta[2] = lsh32(delta[2], (uint32_t)shift_d);
                    }
                    lprev[0] = wadd(delta[0], lpt[0]);
                    lprev[1] = wadd(delta[1], lpt[1]);
                    lprev[2] = wadd(delta[2], lpt[2]);

                    memset(prev_d, 0, sizeof(prev_d));
                    ow_col_mat3_mul_vec(m0, lprev, pv0);
                    prev_d[0] = wadd(rd32_s(node + 0x34u), pv0[0]);
                    prev_d[1] = wadd(rd32_s(node + 0x38u), pv0[1]);
                    prev_d[2] = wadd(rd32_s(node + 0x3Cu), pv0[2]);
                    if (nplanes > 3u) {
                        ow_col_mat3_mul_vec(m1, lprev, pv1);
                        prev_d[3] = wadd(rd32_s(node + 0x64u), pv1[0]);
                        prev_d[4] = wadd(rd32_s(node + 0x68u), pv1[1]);
                        prev_d[5] = wadd(rd32_s(node + 0x6Cu), pv1[2]);
                    }
                    for (ii = 0; ii < (int32_t)nplanes; ii++) {
                        if (prev_d[ii] <= 0 && cur_d[ii] < best) {
                            best = cur_d[ii];
                            bi = ii;
                        }
                    }
                    if (bi == -1) {
                        best = INT32_MAX;
                        for (ii = 0; ii < (int32_t)nplanes; ii++) {
                            if (prev_d[ii] < best) {
                                best = prev_d[ii];
                                bi = ii;
                            }
                        }
                    }
                    if (bi < 0 || bi >= (int32_t)nplanes) bi = 0;
                    if (bi < 3) {
                        normal[0] = m0[bi * 3 + 0];
                        normal[1] = m0[bi * 3 + 1];
                        normal[2] = m0[bi * 3 + 2];
                        pk = rd32_s(node + 0x34u + (size_t)bi * 4u);
                    } else {
                        int32_t b3 = bi - 3;
                        normal[0] = m1[b3 * 3 + 0];
                        normal[1] = m1[b3 * 3 + 1];
                        normal[2] = m1[b3 * 3 + 2];
                        pk = rd32_s(node + 0x64u + (size_t)b3 * 4u);
                    }
                    depth = cur_d[bi];
                    if ((part->z_proj_mask & (1u << ((uint32_t)pi & 31u))) != 0u &&
                        normal[2] != 0) {
                        int32_t num = wadd(wadd(lsh32(pk, 12u), wmul(normal[0], lpt[0])),
                                           wmul(normal[1], lpt[1]));
                        depth = wsub(wneg(safe_div32(num, normal[2])), lpt[2]);
                    }
                    if (shift_d < 0) {
                        depth = lsh32(depth, (uint32_t)(-shift_d));
                    } else if (shift_d > 0) {
                        depth = ashr32(depth, (uint32_t)shift_d);
                    }
                } else {
                    /* Fixed plane index from node[5] (type >= 0) */
                    int32_t pk;
                    int32_t ti = (type < (int32_t)nplanes) ? type : 0;
                    if (ti < 3) {
                        normal[0] = m0[ti * 3 + 0];
                        normal[1] = m0[ti * 3 + 1];
                        normal[2] = m0[ti * 3 + 2];
                        pk = rd32_s(node + 0x34u + (size_t)ti * 4u);
                    } else {
                        int32_t t3 = ti - 3;
                        normal[0] = m1[t3 * 3 + 0];
                        normal[1] = m1[t3 * 3 + 1];
                        normal[2] = m1[t3 * 3 + 2];
                        pk = rd32_s(node + 0x64u + (size_t)t3 * 4u);
                    }
                    depth = cur_d[ti];
                    if ((part->z_proj_mask & (1u << ((uint32_t)pi & 31u))) != 0u &&
                        normal[2] != 0) {
                        int32_t num = wadd(wadd(lsh32(pk, 12u), wmul(normal[0], lpt[0])),
                                           wmul(normal[1], lpt[1]));
                        depth = wsub(wneg(safe_div32(num, normal[2])), lpt[2]);
                    }
                    if (shift_d < 0) {
                        depth = lsh32(depth, (uint32_t)(-shift_d));
                    } else if (shift_d > 0) {
                        depth = ashr32(depth, (uint32_t)shift_d);
                    }
                }

                /* Contact write (keep deepest hit if already hit) */
                if (!(hits[pi].hit == 1 && depth <= hits[pi].depth)) {
                    col_unwind_normal(mat_stack, work.mat_depth, normal);
                    hits[pi].hit         = 1;
                    hits[pi].source_type = 0;
                    hits[pi].depth       = depth;
                    hits[pi].normal[0]   = normal[0];
                    hits[pi].normal[1]   = normal[1];
                    hits[pi].normal[2]   = normal[2];
                    if (rd16_u(node + 2u) == 0u) {
                        hits[pi].special_id = (int16_t)(uint16_t)work.special_id;
                        hits[pi].sub_id     = (uint16_t)work.sub_id;
                    } else {
                        hits[pi].special_id = rd16_s(node + 2u);
                        hits[pi].sub_id     = (uint16_t)node[6u];
                    }
                    hits[pi].surface = (uint16_t)node[8u];
                }
            }
            break;
        }
        case 0xFu: { /* Heightfield grid node + children */
            size_t grid_off = 0u;
            int32_t f5, s0;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, work.node_off, 0xCu)) break;
            if (dpc_ptr_to_off(scene, rd32_u(node + 4u), 0x20u, &grid_off)) {
                for (pi = 0; pi < nprobes; pi++) {
                    int32_t lpt[3], k, shift_d;
                    int16_t out1[4] = { 0, 0, 0, 0 };
                    int16_t out2[4] = { 0, 0, 0, 0 };
                    int has_l2 = 0;

                    if (hits[pi].hit != 0) continue;

                    ow_col_mat3_mul_vec_i16(part->rot, part->probes[pi], lpt);
                    for (k = 0; k < work.mat_depth; k++) {
                        int32_t tmp[3] = { lpt[0], lpt[1], lpt[2] };
                        ow_col_mat3_mul_vec(mat_stack[k].m, tmp, lpt);
                    }
                    shift_d = work.shift - base_shift;
                    if (shift_d < 0) {
                        lpt[0] = ashr32(lpt[0], (uint32_t)(-shift_d));
                        lpt[1] = ashr32(lpt[1], (uint32_t)(-shift_d));
                        lpt[2] = ashr32(lpt[2], (uint32_t)(-shift_d));
                    } else if (shift_d > 0) {
                        lpt[0] = lsh32(lpt[0], (uint32_t)shift_d);
                        lpt[1] = lsh32(lpt[1], (uint32_t)shift_d);
                        lpt[2] = lsh32(lpt[2], (uint32_t)shift_d);
                    }
                    lpt[0] = wadd(lpt[0], work.pos[0]);
                    lpt[1] = wadd(lpt[1], work.pos[1]);
                    lpt[2] = wadd(lpt[2], work.pos[2]);

                    if (col_hf_point_test_raw(scene, grid_off, lpt, work.shift,
                                              out1, out2, &has_l2, part->left)) {
                        int32_t normal[3] = { out1[0], out1[1], out1[2] };
                        int32_t plane_d = out1[3];
                        int32_t depth;
                        int32_t min_depth = -lsh32(0x32, (uint32_t)work.shift);

                        depth = wadd(ashr32(wadd(wadd(wmul(normal[0], lpt[0]),
                                                      wmul(normal[1], lpt[1])),
                                                 wmul(normal[2], lpt[2])),
                                            12u),
                                     plane_d);
                        if (has_l2 && depth >= 0) {
                            normal[0] = out2[0];
                            normal[1] = out2[1];
                            normal[2] = out2[2];
                            plane_d   = out2[3];
                            depth = wadd(ashr32(wadd(wadd(wmul(normal[0], lpt[0]),
                                                          wmul(normal[1], lpt[1])),
                                                     wmul(normal[2], lpt[2])),
                                                12u),
                                         plane_d);
                        }
                        if (depth < 0 && depth > min_depth) {
                            int32_t out_depth = depth;
                            int32_t unwound[3] = { normal[0], normal[1], normal[2] };
                            col_unwind_normal(mat_stack, work.mat_depth, unwound);
                            if ((part->z_proj_mask & (1u << ((uint32_t)pi & 31u))) != 0u &&
                                normal[2] != 0) {
                                int32_t num = wadd(wadd(lsh32(plane_d, 12u),
                                                        wmul(normal[0], lpt[0])),
                                                   wmul(normal[1], lpt[1]));
                                out_depth = wadd(safe_div32(num, normal[2]), lpt[2]);
                            }
                            if (shift_d < 0) {
                                out_depth = lsh32(out_depth, (uint32_t)(-shift_d));
                            } else if (shift_d > 0) {
                                out_depth = ashr32(out_depth, (uint32_t)shift_d);
                            }
                            hits[pi].hit         = 1;
                            hits[pi].source_type = 0;
                            hits[pi].normal[0]   = wneg(unwound[0]);
                            hits[pi].normal[1]   = wneg(unwound[1]);
                            hits[pi].normal[2]   = wneg(unwound[2]);
                            hits[pi].depth       = wneg(out_depth);
                            hits[pi].surface     = 0u;
                            if (rd16_u(node + 2u) == 0u) {
                                hits[pi].special_id = (int16_t)(uint16_t)work.special_id;
                                hits[pi].sub_id     = (uint16_t)work.sub_id;
                            } else {
                                hits[pi].special_id = rd16_s(node + 2u);
                                hits[pi].sub_id     = rd16_u(node + 8u);
                            }
                        }
                    }
                }
            }
            if (rd16_u(node + 2u) == 0u) {
                f5 = work.special_id;
                s0 = work.sub_id;
            } else {
                f5 = (int32_t)rd16_u(node + 2u);
                s0 = (int32_t)rd16_u(node + 8u);
            }
            cnt = node[0xAu];
            if (!dpc_check_range(scene, work.node_off, 0xCu + (size_t)cnt * 4u)) break;
            for (j = 0u; j < cnt; j++) {
                size_t coff = 0u;
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(node + 0xCu + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = work;
                    stack[sp].node_off   = coff;
                    stack[sp].special_id = f5;
                    stack[sp].sub_id     = s0;
                    sp++;
                }
            }
            break;
        }
        default:
            break;
        }
    }
    return last_mat_depth;
}

int32_t ow_col_hierarchy_collide(const ow_dpc_scene *scene,
                                 const ow_col_part *part,
                                 const int32_t prev_rot[9],
                                 const int32_t prev_pos[3],
                                 int32_t extra_r_sq,
                                 ow_col_hit hits[OW_COL_MAX_PROBES])
{
    return col_hierarchy(scene, NULL, part, prev_rot, prev_pos, extra_r_sq, hits);
}

void ow_col_collide_crowd(const ow_col_crowd *crowd, int slot, const ow_col_part *part,
                          const int32_t prev_rot[9], const int32_t prev_pos[3],
                          ow_col_hit hits[OW_COL_MAX_PROBES])
{
    int32_t rad;
    int i;
    if (!crowd || !part) return;
    rad = part->bound_radius > 0 ? part->bound_radius : 1000;
    if (rad > 30000) rad = 30000;
    for (i = 0; i < crowd->count && i < OW_COL_MAX_VISUALS; i++) {
        const ow_col_visual *v = &crowd->visuals[i];
        if (v->model && v->model->raw_data && (v->player == 0 || v->player != slot + 1))
            (void)col_hierarchy(v->model, v, part, prev_rot, prev_pos, rad * rad, hits);
    }
}

void ow_col_part_collide_world(const ow_dpc_scene *scene,
                               const ow_col_part *part,
                               const int32_t prev_rot[9],
                               const int32_t prev_pos[3],
                               int test_terrain,
                               ow_col_hit hits[OW_COL_MAX_PROBES])
{
    int32_t nprobes, i;
    int32_t rad, r_sq;
    if (!part || !hits) return;
    nprobes = part->probe_count;
    if (nprobes < 0) nprobes = 0;
    if (nprobes > (int32_t)OW_COL_MAX_PROBES) nprobes = (int32_t)OW_COL_MAX_PROBES;

    for (i = 0; i < (int32_t)OW_COL_MAX_PROBES; i++) {
        memset(&hits[i], 0, sizeof(hits[i]));
        hits[i].special_id = -1;
    }

    rad = (part->bound_radius > 0) ? part->bound_radius : 1000;
    if (rad > 30000) rad = 30000;
    r_sq = rad * rad;

    if (scene && test_terrain) {
        for (i = 0; i < nprobes; i++) {
            int32_t at[3];
            int k;
            ow_col_mat3_mul_vec_i16(part->rot, part->probes[i], at);
            for (k = 0; k < 3; k++) at[k] = wadd(at[k], part->pos[k]);
            if (ow_dpc_cell_empty(scene, at)) hits[i].hit = 2; /* 0x4EB0E0 */
        }
        (void)ow_col_hierarchy_collide(scene, part, prev_rot, prev_pos, r_sq, hits);
    }

    /* Reset those and the CSG cutout markers (hit == 2) back to 0 (part_collide_world 0x4EAFF0) */
    for (i = 0; i < nprobes; i++) {
        if (hits[i].hit == 2) {
            hits[i].hit = 0;
        }
    }
}

/* ---------------------------------------------------------------------------
 * Hierarchy Raycast (0x4C8FD0 / 0x4C8F38)
 * --------------------------------------------------------------------------- */

typedef struct col_ray_frame {
    size_t   node_off;
    int32_t  pos[3];
    int32_t  dir[3];
    int32_t  mat_depth;
    uint16_t special_id;
    uint16_t sub_id;
    int32_t  shift;
} col_ray_frame;

static int32_t ray_step(int32_t dir, int32_t len)
{
    return ashr32(wmul(dir, len), 12u);
}

static double ray_dot_f(const float a[3], const float b[3])
{
    return (double)a[1] * b[1] + (double)a[0] * b[0] + (double)a[2] * b[2];
}

#define COL_FARTHEST 0xB504 /* the square of anything more has no room in 32 bits */

/* 0x4C85DC: squared distance from sphere center to closed segment */
static int col_segment_sphere_test(const int32_t center[3], int32_t radius, int32_t margin,
                                   const int32_t start[3], const int32_t end[3])
{
    float dir[3], from_start[3], from_end[3];
    float proj, dist2;
    uint32_t padded;
    int i;
    if (radius > COL_FARTHEST) return 1;
    if (radius < 0) return 0;
    for (i = 0; i < 3; i++) {
        dir[i] = (float)wsub(end[i], start[i]);
        from_start[i] = (float)wsub(center[i], start[i]);
    }
    proj = (float)ray_dot_f(dir, from_start);
    if (proj <= 0.0) {
        dist2 = (float)ray_dot_f(from_start, from_start);
    } else {
        for (i = 0; i < 3; i++) {
            from_end[i] = (float)wsub(center[i], end[i]);
        }
        if (ray_dot_f(dir, from_end) >= 0.0) {
            dist2 = (float)ray_dot_f(from_end, from_end);
        } else {
            dist2 = (float)(ray_dot_f(from_start, from_start)
                          - (double)proj * proj / ray_dot_f(dir, dir));
        }
    }
    padded = (uint32_t)radius + (uint32_t)margin;
    return (double)(int32_t)(padded * padded) > dist2;
}

/* 0x4CBAFC: clip 3D segment to [xmin, xmax] x [ymin, ymax] */
static int col_ray_clip_side(int32_t start[3], int32_t end[3], int axis,
                             int32_t bound, int upper)
{
    int64_t a = (int64_t)start[axis] - (int64_t)bound;
    int64_t b = (int64_t)end[axis] - (int64_t)bound;
    int64_t da = upper ? -a : a;
    int64_t db = upper ? -b : b;
    int32_t *out_pt, *other_pt;
    double frac;
    int i;

    if (da < 0 && db < 0) return 0;
    if (da < 0 && db > 0) {
        out_pt = start;
        other_pt = end;
        frac = (double)(-da) / (double)(db - da);
    } else if (db < 0 && da > 0) {
        out_pt = end;
        other_pt = start;
        frac = (double)(-db) / (double)(da - db);
    } else {
        return 1;
    }

    out_pt[axis] = bound;
    for (i = 0; i < 3; i++) {
        if (i == axis) continue;
        {
            double diff = (double)other_pt[i] - (double)out_pt[i];
            out_pt[i] = clamp_d_to_i32((double)out_pt[i] + diff * frac);
        }
    }
    return 1;
}

static int col_clip_grid_segment(int32_t start[3], int32_t end[3],
                                 int32_t xmin, int32_t xmax,
                                 int32_t ymin, int32_t ymax)
{
    return col_ray_clip_side(start, end, 0, xmin, 0) &&
           col_ray_clip_side(start, end, 0, xmax, 1) &&
           col_ray_clip_side(start, end, 1, ymin, 0) &&
           col_ray_clip_side(start, end, 1, ymax, 1);
}

typedef struct col_hf_ray_scratch {
    const uint8_t *grid;
    const uint8_t *cell;
    const uint8_t *hit_tri;
    int32_t        cell_xmin, cell_xmax;
    int32_t        cell_ymin, cell_ymax;
    float          fstart[3];
    float          fend[3];
    float          fdelta[3];
    float          best_t;
    int            seconds; /* so many second halves has it come to, */
    float          over;    /* and its end is so far over the last one */
} col_hf_ray_scratch;

static int col_hf_ray_tri(col_hf_ray_scratch *rs, const uint8_t *rec,
                          int second, float *t_out)
{
    const uint8_t *tri = rec + (second ? 8u : 0u);
    double nx = (double)rd16_s(tri + 0u);
    double ny = (double)rd16_s(tri + 2u);
    double nz = (double)rd16_s(tri + 4u);
    double hk = (double)rd16_s(rec + (second ? 0x12u : 0x10u)) * 4096.0;
    double a = ((double)rs->fstart[2] * nz + (double)rs->fstart[0] * nx) +
               (double)rs->fstart[1] * ny + hk;
    double b = ((double)rs->fend[2] * nz + (double)rs->fend[0] * nx) +
               (double)rs->fend[1] * ny + hk;
    double denom;
    float t;
    int32_t iu, iv, lhs, rhs;

    if (rec == rs->cell && second) { /* 0x4CB67A */
        rs->over = (float)b;
        rs->seconds++;
    }
    if (a < 0.0 || b >= 0.0) return 0;
    denom = a - b;
    if (denom <= 0.0) return 0;
    t = (float)(a / denom);
    *t_out = t;

    iu = col_iround((double)t * (double)rs->fdelta[0] + (double)rs->fstart[0]);
    iv = col_iround((double)t * (double)rs->fdelta[1] + (double)rs->fstart[1]);
    if (iu < rs->cell_xmin || iu > rs->cell_xmax) return 0;
    if (iv < rs->cell_ymin || iv > rs->cell_ymax) return 0;

    rhs = ashr32(wsub(iv, rs->cell_ymin), (uint32_t)rs->grid[0x1Bu]);
    if ((tri[6] & 2u) != 0u) {
        lhs = ashr32(wsub(rs->cell_xmax, iu), (uint32_t)rs->grid[0x19u]);
    } else {
        lhs = ashr32(wsub(iu, rs->cell_xmin), (uint32_t)rs->grid[0x19u]);
    }
    if (!second) {
        if (lhs < rhs) return 0;
    } else {
        if (lhs > rhs) return 0;
    }
    return 1;
}

static int col_hf_cell_ray_test(col_hf_ray_scratch *rs)
{
    const uint8_t *cell = rs->cell;
    int hit = 0;
    float t = 0.0f;

    if ((cell[6] & 1u) != 0u) {
        if (col_hf_ray_tri(rs, cell, 0, &t)) {
            rs->hit_tri = cell;
            rs->best_t = t;
            hit = 1;
        }
    }
    if ((cell[0xEu] & 1u) != 0u && !hit) {
        if (col_hf_ray_tri(rs, cell, 1, &t)) {
            rs->hit_tri = cell + 8u;
            rs->best_t = t;
            hit = 1;
        }
    }
    if ((rs->grid[0x1Cu] & 1u) != 0u) {
        const uint8_t *cell2 = cell + 0x14u;
        if ((cell2[6] & 1u) != 0u) {
            float t2 = 0.0f;
            if (col_hf_ray_tri(rs, cell2, 0, &t2)) {
                if (!hit || rs->best_t >= t2) {
                    rs->hit_tri = cell2;
                    rs->best_t = t2;
                }
                return 1;
            }
        }
        if ((cell2[0xEu] & 1u) != 0u) {
            float t2 = 0.0f;
            if (col_hf_ray_tri(rs, cell2, 1, &t2)) {
                if (!hit || rs->best_t >= t2) {
                    rs->hit_tri = cell2 + 8u;
                    rs->best_t = t2;
                }
                return 1;
            }
        }
    }
    return hit;
}

typedef struct col_ray_grid_cursor {
    const ow_dpc_scene *scene;
    size_t              grid_off;
    col_hf_ray_scratch *rs;
    int32_t             pos[2];
    uint32_t            count[2];
    uint32_t            shift[2];
} col_ray_grid_cursor;

static int col_ray_grid_select(const col_ray_grid_cursor *c)
{
    const uint8_t *grid = c->scene->raw_data + c->grid_off;
    uint32_t stride;
    uint64_t idx, rel;
    int axis;

    if (c->pos[0] < 0 || c->pos[1] < 0 ||
        (uint32_t)c->pos[0] >= c->count[0] ||
        (uint32_t)c->pos[1] >= c->count[1]) {
        return 0;
    }
    stride = ((grid[0x1Cu] & 1u) != 0u) ? 0x28u : 0x14u;
    idx = (uint64_t)(uint32_t)c->pos[1] * (uint64_t)c->count[0] + (uint64_t)(uint32_t)c->pos[0];
    rel = 0x20u + idx * (uint64_t)stride;
    if (rel > (uint64_t)(c->scene->raw_size - c->grid_off) ||
        (uint64_t)stride > (uint64_t)(c->scene->raw_size - c->grid_off) - rel) {
        return 0;
    }
    c->rs->cell = grid + (size_t)rel;
    for (axis = 0; axis < 2; axis++) {
        uint32_t lo = rd32_u(grid + 0xCu + (size_t)axis * 4u) +
                      ((uint32_t)c->pos[axis] << c->shift[axis]);
        uint32_t hi = lo + (1u << c->shift[axis]);
        if (axis == 0) {
            c->rs->cell_xmin = (int32_t)lo;
            c->rs->cell_xmax = (int32_t)hi;
        } else {
            c->rs->cell_ymin = (int32_t)lo;
            c->rs->cell_ymax = (int32_t)hi;
        }
    }
    return 1;
}

static int col_ray_grid_walk(const ow_dpc_scene *scene, size_t grid_off,
                             col_hf_ray_scratch *rs,
                             const int32_t clip_start[3], const int32_t clip_end[3],
                             int32_t shift)
{
    const uint8_t *grid = scene->raw_data + grid_off;
    col_ray_grid_cursor c;
    int32_t finish[2], dist[2], step[2], err;
    int axis, major, minor;
    uint32_t walk_guard = 0u;

    c.scene    = scene;
    c.grid_off = grid_off;
    c.rs       = rs;

    for (axis = 0; axis < 2; axis++) {
        uint32_t origin = rd32_u(grid + 0xCu + (size_t)axis * 4u);
        uint32_t bits   = ((uint32_t)shift + (uint32_t)grid[0x18u + (size_t)axis * 2u]) & 31u;
        c.shift[axis]   = bits;
        c.count[axis]   = rd32_u(grid + 4u + (size_t)axis * 4u) >> bits;
        c.pos[axis]     = ashr32(wsub(clip_start[axis], (int32_t)origin), bits);
        finish[axis]    = ashr32(wsub(clip_end[axis], (int32_t)origin), bits);
        dist[axis]      = finish[axis] - c.pos[axis];
        step[axis]      = (dist[axis] < 0) ? -1 : 1;
        dist[axis]      = (dist[axis] < 0) ? -dist[axis] : dist[axis];
    }
    if (c.count[0] == 0u || c.count[1] == 0u) return 0;

    major = (dist[0] < dist[1]) ? 1 : 0;
    minor = 1 - major;
    err = 2 * dist[minor] - dist[major];

    for (;;) {
        if (++walk_guard > 4096u) return 0;
        if (col_ray_grid_select(&c) && col_hf_cell_ray_test(rs)) return 1;
        c.pos[minor] += step[minor];
        if (col_ray_grid_select(&c) && col_hf_cell_ray_test(rs)) return 1;
        c.pos[minor] -= 2 * step[minor];
        if (col_ray_grid_select(&c) && col_hf_cell_ray_test(rs)) return 1;
        c.pos[minor] += step[minor];

        if (c.pos[major] == finish[major]) {
            (void)col_ray_grid_select(&c);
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

static int col_ray_box(const ow_dpc_scene *scene,
                       const col_ray_frame *qe,
                       const col_mat3 mat_stack[OW_COL_MAT_CAP],
                       int32_t base_shift,
                       int32_t *best_len, int32_t margin,
                       ow_col_ray_result *out)
{
    const uint8_t *rec;
    uint8_t nplanes;
    int planes;
    int32_t m0[9], m1[9];
    int32_t local_len, end[3], point[3], a[3], b[3], offset[6];
    int32_t face = 0, entered = 0;
    float best = 0.0f;
    int i, j;

    if (!dpc_check_range(scene, qe->node_off, 0x40u)) return 0;
    rec = scene->raw_data + qe->node_off;
    nplanes = rec[4u];
    if (rec[7u] == 1u || rec[5u] == 0xFEu || nplanes == 0u || nplanes > 6u) {
        return 0;
    }
    planes = (nplanes < 3u) ? 3 : (int)nplanes;
    if (!dpc_check_range(scene, qe->node_off, (planes > 3) ? 0x70u : 0x40u)) return 0;

    local_len = rescale32(*best_len, base_shift - qe->shift);
    for (i = 0; i < 3; i++) {
        end[i] = wadd(qe->pos[i], ray_step(qe->dir[i], local_len));
    }

    rd_mat3(rec + 0x10u, m0);
    if (planes > 3) {
        rd_mat3(rec + 0x40u, m1);
    } else {
        memset(m1, 0, sizeof(m1));
    }

    for (i = 0; i < planes; i++) {
        int32_t from, to;
        j = i % 3;
        if (j == 0) {
            const int32_t *m = (i < 3) ? m0 : m1;
            ow_col_mat3_mul_vec(m, qe->pos, a);
            ow_col_mat3_mul_vec(m, end, b);
        }
        offset[i] = wadd(margin, rd32_s(rec + ((i < 3) ? 0x34u : 0x64u) + (size_t)j * 4u));
        from = wadd(offset[i], a[j]);
        to   = wadd(offset[i], b[j]);
        if (from < 0 && to < 0) return 0;
        if (i < (int)nplanes && from < 0 && to >= 0) {
            double num = (double)(-(int64_t)from);
            double den = (double)((int64_t)to - (int64_t)from);
            double t = (den > 0.0) ? (num / den) : 0.0;
            entered = 1;
            if (t > (double)best) {
                best = (float)t;
                face = i;
            }
        }
    }
    if (!entered) return 0;

    for (i = 0; i < 3; i++) {
        int32_t d = wsub(end[i], qe->pos[i]);
        point[i] = wadd(qe->pos[i], col_iround((double)d * (double)best));
    }
    ow_col_mat3_mul_vec(m0, point, a);
    if (planes > 3) ow_col_mat3_mul_vec(m1, point, b);
    for (i = 0; i < planes; i++) {
        int32_t v = (i < 3) ? a[i] : b[i - 3];
        if (i != face && wadd(v, offset[i]) < 0) return 0;
    }

    {
        int32_t normal[3];
        if (face < 3) {
            normal[0] = m0[face * 3 + 0];
            normal[1] = m0[face * 3 + 1];
            normal[2] = m0[face * 3 + 2];
        } else {
            int f3 = face - 3;
            normal[0] = m1[f3 * 3 + 0];
            normal[1] = m1[f3 * 3 + 1];
            normal[2] = m1[f3 * 3 + 2];
        }
        col_unwind_normal(mat_stack, qe->mat_depth, normal);
        out->hit       = 1;
        out->normal[0] = normal[0];
        out->normal[1] = normal[1];
        out->normal[2] = normal[2];
        *best_len      = col_iround((double)(*best_len) * (double)best);
        {
            uint16_t id = rd16_u(rec + 2u);
            if (id != 0u) {
                out->special_id = id;
                out->sub_id     = (uint16_t)rec[6u];
            } else {
                out->special_id = qe->special_id;
                out->sub_id     = qe->sub_id;
            }
        }
    }
    return 1;
}

static int col_raycast_fallback_hf(const ow_dpc_scene *scene,
                                   const int32_t start[3],
                                   const int32_t end[3],
                                   ow_col_ray_result *out)
{
    int32_t surf_z = 0;
    int16_t surf_n[3] = { 0, 0, 4096 };
    int32_t dz = end[2] - start[2];
    if (!scene || scene->heightfield_count == 0u) return 0;
    /* Vertical downward ground ray fallback for synthetic heightfield scenes */
    if (dz < 0 && start[0] == end[0] && start[1] == end[1]) {
        if (ow_dpc_query_heightfield_surface_z(scene, start[0], start[1], start[2],
                                               &surf_z, surf_n)) {
            if (surf_z <= start[2] && surf_z >= end[2]) {
                out->hit        = 5;
                out->normal[0]  = -(int32_t)surf_n[0];
                out->normal[1]  = -(int32_t)surf_n[1];
                out->normal[2]  = -(int32_t)surf_n[2];
                out->hit_pos[0] = start[0];
                out->hit_pos[1] = start[1];
                out->hit_pos[2] = surf_z;
                out->hit_dist   = start[2] - surf_z;
                return 1;
            }
        }
    }
    return 0;
}

static int col_ray(const ow_dpc_scene *scene, const ow_col_joint *joint, const ow_model_pose *pose,
                   const int32_t start[3], const int32_t end[3], int stop_on_first, int32_t margin,
                   ow_col_ray_result *out);

int ow_col_hierarchy_raycast(const ow_dpc_scene *scene,
                             const int32_t start[3],
                             const int32_t end[3],
                             int stop_on_first,
                             ow_col_ray_result *out)
{
    return col_ray(scene, NULL, NULL, start, end, stop_on_first, 0, out);
}

int ow_col_hierarchy_probe(const ow_dpc_scene *scene,
                           const int32_t start[3],
                           const int32_t end[3],
                           int stop_on_first, int32_t margin,
                           ow_col_ray_result *out)
{
    return col_ray(scene, NULL, NULL, start, end, stop_on_first, margin, out);
}

int ow_col_model_raycast(const ow_dpc_scene *model, const ow_col_joint *joint, const ow_model_pose *pose,
                         const int32_t start[3], const int32_t end[3], ow_col_ray_result *out)
{
    return col_ray(model, joint, pose, start, end, 1, 0, out);
}

static int col_pose_queen(const ow_model_pose *pose)
{
    return pose != NULL && (pose->type == 1170 || pose->type == 1270);
}

int ow_col_pose_child(const ow_model_pose *pose, uint16_t id, uint8_t count)
{
    int32_t child = -1;
    if (pose == NULL) return -1;
    if (col_pose_queen(pose)) {
        if (id == pose->type + 2) child = pose->motion;
        else if (id == pose->type + 4 || id == pose->type + 5) child = pose->frame;
    } else if (id == pose->type + 1) {
        child = pose->motion;
    } else if (id == pose->type + 2 + pose->motion && count > 0u) {
        child = pose->frame < count ? pose->frame : count - 1;
    }
    return child < count ? child : -1;
}

int ow_col_pose_turn(const ow_model_pose *pose, uint16_t id, int32_t mat[9])
{
    if (!col_pose_queen(pose) || (id != pose->type + 3 && id != pose->type + 8)) return 0;
    ow_col_angles_to_matrix(pose->gun, mat);
    return 1;
}

static int col_ray(const ow_dpc_scene *scene, const ow_col_joint *joint, const ow_model_pose *pose,
                   const int32_t start[3], const int32_t end[3], int stop_on_first, int32_t margin,
                   ow_col_ray_result *out)
{
    col_ray_frame stack[OW_COL_STACK_CAP];
    col_mat3 mat_stack[OW_COL_MAT_CAP];
    uint32_t sp = 0u;
    uint32_t iters = 0u;
    int32_t dir[3];
    int32_t len, best_len;
    int32_t base_shift;
    uint32_t sq = 0u;
    int i;

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!scene || !start || !end) return 0;

    if (!scene->raw_data || scene->raw_size < 0x18u) {
        return col_raycast_fallback_hf(scene, start, end, out);
    }

    /* The square of its length has 32 bits. From 46,341 units on it is negative,
     * its root an error and 0, and the ray meets nothing (0x4C9154 to 0x4C917A). */
    for (i = 0; i < 3; i++) {
        const uint32_t d = (uint32_t)wsub(end[i], start[i]);
        sq += d * d;
    }
    len = (int32_t)sq > 0 ? clamp_d_to_i32(sqrt((double)sq)) : 0;
    if (len <= 0) return 0;
    for (i = 0; i < 3; i++) {
        double d = (double)end[i] - (double)start[i];
        dir[i] = clamp_d_to_i32((d * 4096.0) / (double)len);
    }
    best_len = len;
    base_shift = (int32_t)scene->root_shift;

    if (!dpc_check_range(scene, (size_t)scene->root_offset, 1u)) return 0;

    stack[sp].node_off   = (size_t)scene->root_offset;
    stack[sp].pos[0]     = start[0];
    stack[sp].pos[1]     = start[1];
    stack[sp].pos[2]     = start[2];
    stack[sp].dir[0]     = dir[0];
    stack[sp].dir[1]     = dir[1];
    stack[sp].dir[2]     = dir[2];
    stack[sp].mat_depth  = 0;
    stack[sp].special_id = 0u;
    stack[sp].sub_id     = 0u;
    stack[sp].shift      = base_shift;
    sp++;

    while (sp > 0u && iters < OW_COL_MAX_ITERS) {
        col_ray_frame qe;
        const uint8_t *rec;
        int hit = 0;

        iters++;
        sp--;
        qe = stack[sp];
        if (!dpc_check_range(scene, qe.node_off, 1u)) continue;
        rec = scene->raw_data + qe.node_off;
        out->nodes++;

        if (rec[0] == 8u) {
            hit = col_ray_box(scene, &qe, mat_stack, base_shift, &best_len, margin, out);
        } else if (rec[0] == 15u) {
            size_t grid_off = 0u;
            uint16_t id, sub;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, qe.node_off, 0xCu)) continue;
            if (dpc_ptr_to_off(scene, rd32_u(rec + 4u), 0x20u, &grid_off)) {
                const uint8_t *grid = scene->raw_data + grid_off;
                int32_t scaled = rescale32(best_len, base_shift - qe.shift);
                int32_t cstart[3], cend[3];
                col_hf_ray_scratch rs;
                memset(&rs, 0, sizeof(rs));
                rs.grid = grid;
                for (i = 0; i < 3; i++) {
                    int32_t d = ray_step(qe.dir[i], scaled);
                    cstart[i]   = qe.pos[i];
                    cend[i]     = wadd(qe.pos[i], d);
                    rs.fstart[i] = (float)cstart[i];
                    rs.fend[i]   = (float)cend[i];
                    rs.fdelta[i] = (float)d;
                }
                {
                    int32_t gx = rd32_s(grid + 0xCu);
                    int32_t gy = rd32_s(grid + 0x10u);
                    int32_t gw = rd32_s(grid + 4u);
                    int32_t gh = rd32_s(grid + 8u);
                    const int inside = gw > 0 && gh > 0 &&
                        col_clip_grid_segment(cstart, cend, gx, wadd(gx, gw), gy, wadd(gy, gh));
                    if (inside) {
                        const uint32_t bits = ((uint32_t)qe.shift + grid[0x1Au]) & 31u;
                        out->rows = (int32_t)((uint32_t)gh >> bits);
                        out->row  = ashr32(wsub(cend[1], gy), bits);
                    }
                    const int meets = inside && col_ray_grid_walk(scene, grid_off, &rs, cstart, cend, qe.shift);
                    if (rs.seconds != 0) {
                        memcpy(&out->left, &rs.over, sizeof out->left);
                        out->leaves = 1;
                    }
                    if (meets && rs.hit_tri != NULL) {
                        int32_t normal[3];
                        normal[0] = (int32_t)rd16_s(rs.hit_tri + 0u);
                        normal[1] = (int32_t)rd16_s(rs.hit_tri + 2u);
                        normal[2] = (int32_t)rd16_s(rs.hit_tri + 4u);
                        col_unwind_normal(mat_stack, qe.mat_depth, normal);
                        out->hit       = 5;
                        out->normal[0] = wneg(normal[0]);
                        out->normal[1] = wneg(normal[1]);
                        out->normal[2] = wneg(normal[2]);
                        best_len       = clamp_d_to_i32((double)best_len * (double)rs.best_t);
                        hit            = 1;
                    }
                }
            }
            id = rd16_u(rec + 2u);
            if (id == 0u) {
                id  = qe.special_id;
                sub = qe.sub_id;
            } else {
                sub = rd16_u(rec + 8u);
            }
            cnt = rec[0xAu];
            if (dpc_check_range(scene, qe.node_off, 0xCu + (size_t)cnt * 4u)) {
                for (j = 0u; j < cnt; j++) {
                    size_t coff = 0u;
                    if (sp >= OW_COL_STACK_CAP) break;
                    if (dpc_ptr_to_off(scene, rd32_u(rec + 0xCu + (size_t)j * 4u), 1u, &coff)) {
                        stack[sp] = qe;
                        stack[sp].node_off   = coff;
                        stack[sp].special_id = id;
                        stack[sp].sub_id     = sub;
                        sp++;
                    }
                }
            }
        } else {
            /* Branch nodes: 1, 2, 3, 4, 5, 9, 11, 12 */
            int32_t local_len = rescale32(best_len, base_shift - qe.shift);
            uint16_t key = rd16_u(rec + 2u);
            int32_t tmp[3];
            uint32_t j, cnt;
            size_t coff = 0u;

            switch (rec[0]) {
            case 1u:
                if (!dpc_check_range(scene, qe.node_off, 0x18u)) break;
                if ((rec[0x15u] & 1u) != 0u) break;
                for (i = 0; i < 3; i++) {
                    tmp[i] = wadd(qe.pos[i], ray_step(qe.dir[i], local_len));
                }
                {
                    const int32_t center[3] = {
                        rd32_s(rec + 4u), rd32_s(rec + 8u), rd32_s(rec + 0xCu)
                    };
                    const int32_t radius = rd32_s(rec + 0x10u);
                    if (radius <= COL_FARTHEST) {
                        const float aside = (float)wsub(center[0], qe.pos[0]);
                        memcpy(&out->left, &aside, sizeof out->left);
                        out->leaves = 1;
                    }
                    if (!col_segment_sphere_test(center, radius, margin, qe.pos, tmp)) {
                        break;
                    }
                }
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = rd16_u(rec + 0x16u);
                }
                cnt = rec[0x14u];
                if (!dpc_check_range(scene, qe.node_off, 0x18u + (size_t)cnt * 4u)) break;
                for (j = 0u; j < cnt; j++) {
                    if (sp >= OW_COL_STACK_CAP) break;
                    if (dpc_ptr_to_off(scene, rd32_u(rec + 0x18u + (size_t)j * 4u), 1u, &coff)) {
                        stack[sp] = qe;
                        stack[sp].node_off = coff;
                        sp++;
                    }
                }
                break;

            case 2u: {
                /* The nearer end's distance picks the level of detail, in 32
                 * bits. For the far end the original adds the start where it
                 * should take it away, so a ray from far off misses what
                 * stands at its end. */
                uint32_t from = 0u, to = 0u, dist;
                int32_t bcnt, bi;
                if (!dpc_check_range(scene, qe.node_off, 0x14u)) break;
                for (i = 0; i < 3; i++) {
                    int32_t c = rd32_s(rec + 4u + (size_t)i * 4u);
                    int32_t x = ashr32(wsub(c, qe.pos[i]), (uint32_t)qe.shift & 31u);
                    int32_t y = ashr32(wadd(wsub(c, ray_step(qe.dir[i], local_len)), qe.pos[i]),
                                       (uint32_t)qe.shift & 31u);
                    from += (uint32_t)x * (uint32_t)x;
                    to += (uint32_t)y * (uint32_t)y;
                }
                dist = (int32_t)to < (int32_t)from ? to : from;
                out->levels++;
                out->level = (int32_t)dist;
                bcnt = rd32_s(rec + 0x10u);
                if (bcnt <= 0 || bcnt > 64) break;
                if (!dpc_check_range(scene, qe.node_off, 0x14u + (size_t)bcnt * 4u)) break;
                for (bi = 0; bi < bcnt; bi++) {
                    size_t boff = 0u;
                    if (!dpc_ptr_to_off(scene, rd32_u(rec + 0x14u + (size_t)bi * 4u), 12u, &boff)) {
                        continue;
                    }
                    {
                        const uint8_t *band = scene->raw_data + boff;
                        if (dist >= rd32_u(band + 4u) && dist < rd32_u(band + 0u)) {
                            if (sp < OW_COL_STACK_CAP &&
                                dpc_ptr_to_off(scene, rd32_u(band + 8u), 1u, &coff)) {
                                stack[sp] = qe;
                                stack[sp].node_off = coff;
                                sp++;
                            }
                            break;
                        }
                    }
                }
                break;
            }

            case 3u: {
                uint32_t sel;
                if (!dpc_check_range(scene, qe.node_off, 0x24u)) break;
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = (uint16_t)rec[4u];
                }
                sel = rec[0xCu];
                if (!dpc_check_range(scene, qe.node_off, 0x20u + ((size_t)sel + 1u) * 4u)) break;
                if (sp < OW_COL_STACK_CAP &&
                    dpc_ptr_to_off(scene, rd32_u(rec + 0x20u + (size_t)sel * 4u), 1u, &coff)) {
                    stack[sp] = qe;
                    stack[sp].node_off = coff;
                    sp++;
                }
                break;
            }

            case 4u:
                if (!dpc_check_range(scene, qe.node_off, 0x14u)) break;
                if ((rec[0x13u] & 1u) != 0u) break;
                for (i = 0; i < 3; i++) {
                    qe.pos[i] = wsub(qe.pos[i], rd32_s(rec + 4u + (size_t)i * 4u));
                }
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = rd16_u(rec + 0x10u);
                }
                cnt = rec[0x12u];
                if (!dpc_check_range(scene, qe.node_off, 0x14u + (size_t)cnt * 4u)) break;
                for (j = 0u; j < cnt; j++) {
                    if (sp >= OW_COL_STACK_CAP) break;
                    if (dpc_ptr_to_off(scene, rd32_u(rec + 0x14u + (size_t)j * 4u), 1u, &coff)) {
                        stack[sp] = qe;
                        stack[sp].node_off = coff;
                        sp++;
                    }
                }
                break;

            case 5u: {
                int32_t mat[9];
                if (!dpc_check_range(scene, qe.node_off, 0x38u)) break;
                if ((rec[0x37u] & 1u) != 0u) break;
                if (qe.mat_depth < 0 || (uint32_t)qe.mat_depth >= OW_COL_MAT_CAP) break;
                if (joint != NULL && rd16_u(rec + 0x34u) == 1u) {
                    ow_col_angles_to_matrix(joint->angles, mat);
                    for (i = 0; i < 3; i++) tmp[i] = wsub(qe.pos[i], joint->pos[i]);
                } else {
                    if (!ow_col_pose_turn(pose, key, mat)) rd_mat3(rec + 4u, mat);
                    for (i = 0; i < 3; i++)
                        tmp[i] = wsub(qe.pos[i], rd32_s(rec + 0x28u + (size_t)i * 4u));
                }
                ow_col_mat3_mul_vec(mat, tmp, qe.pos);
                tmp[0] = qe.dir[0]; tmp[1] = qe.dir[1]; tmp[2] = qe.dir[2];
                ow_col_mat3_mul_vec(mat, tmp, qe.dir);
                memcpy(mat_stack[qe.mat_depth].m, mat, sizeof(mat));
                qe.mat_depth++;
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = rd16_u(rec + 0x34u);
                }
                cnt = rec[0x36u];
                if (!dpc_check_range(scene, qe.node_off, 0x38u + (size_t)cnt * 4u)) break;
                for (j = 0u; j < cnt; j++) {
                    if (sp >= OW_COL_STACK_CAP) break;
                    if (dpc_ptr_to_off(scene, rd32_u(rec + 0x38u + (size_t)j * 4u), 1u, &coff)) {
                        stack[sp] = qe;
                        stack[sp].node_off = coff;
                        sp++;
                    }
                }
                break;
            }

            case 9u: {
                uint32_t sel;
                if (!dpc_check_range(scene, qe.node_off, 0x10u)) break;
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = rd16_u(rec + 4u);
                }
                {
                    const int child = ow_col_pose_child(pose, key, rec[6u]);
                    sel = child >= 0 ? (uint32_t)child : rec[7u];
                }
                if (!dpc_check_range(scene, qe.node_off, 0x10u + ((size_t)sel + 1u) * 4u)) break;
                if (sp < OW_COL_STACK_CAP &&
                    dpc_ptr_to_off(scene, rd32_u(rec + 0x10u + (size_t)sel * 4u), 1u, &coff)) {
                    stack[sp] = qe;
                    stack[sp].node_off = coff;
                    sp++;
                }
                break;
            }

            case 11u: {
                int inside = 1;
                uint32_t zcnt;
                if (!dpc_check_range(scene, qe.node_off, 0x10u)) break;
                if ((rec[4u] & 1u) != 0u) break;
                if (key != 0u) {
                    qe.special_id = key;
                    qe.sub_id     = (uint16_t)rec[5u];
                }
                zcnt = rec[6u];
                if (!dpc_check_range(scene, qe.node_off, 0x10u + (size_t)zcnt * 4u)) break;
                for (j = 0u; inside && j < zcnt; j++) {
                    size_t zoff = 0u;
                    if (!dpc_ptr_to_off(scene, rd32_u(rec + 0x10u + (size_t)j * 4u), 0x34u, &zoff)) {
                        continue;
                    }
                    if (col_test_halfspaces_raw(scene, zoff + 4u, scene->raw_data[zoff], qe.pos)) {
                        inside = 0;
                    }
                }
                if (sp < OW_COL_STACK_CAP &&
                    dpc_ptr_to_off(scene, rd32_u(rec + (inside ? 8u : 0xCu)), 1u, &coff)) {
                    stack[sp] = qe;
                    stack[sp].node_off = coff;
                    sp++;
                }
                break;
            }

            case 12u: {
                int32_t child_shift;
                if (!dpc_check_range(scene, qe.node_off, 8u)) break;
                child_shift = (int32_t)rd16_u(rec + 4u);
                for (i = 0; i < 3; i++) {
                    qe.pos[i] = rescale32(qe.pos[i], qe.shift - child_shift);
                }
                qe.shift = child_shift;
                cnt = rd16_u(rec + 6u);
                if (!dpc_check_range(scene, qe.node_off, 8u + (size_t)cnt * 4u)) break;
                for (j = 0u; j < cnt; j++) {
                    if (sp >= OW_COL_STACK_CAP) break;
                    if (dpc_ptr_to_off(scene, rd32_u(rec + 8u + (size_t)j * 4u), 1u, &coff)) {
                        stack[sp] = qe;
                        stack[sp].node_off = coff;
                        sp++;
                    }
                }
                break;
            }

            default:
                break;
            }
        }

        if (hit && stop_on_first) break;
    }

    if (out->hit != 0) {
        out->hit_dist = best_len;
        for (i = 0; i < 3; i++) {
            out->hit_pos[i] = wadd(start[i], ray_step(dir[i], best_len));
        }
        return 1;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * World Point Query (0x4E32A0) over Opcode 13 Hazard/Trigger Volumes
 * --------------------------------------------------------------------------- */

typedef struct col_wpq_frame {
    size_t   node_off;
    int32_t  pos[3];
    uint16_t tag;
    uint16_t sub;
    int32_t  shift;
} col_wpq_frame;

static void col_wpq_walk_root(const ow_dpc_scene *scene, size_t root_off,
                              const int32_t pos[3],
                              ow_col_point_query_result *out)
{
    col_wpq_frame stack[OW_COL_STACK_CAP];
    uint32_t sp = 0u;
    uint32_t iters = 0u;
    int stop = 0;

    if (!dpc_check_range(scene, root_off, 1u)) return;
    stack[sp].node_off = root_off;
    stack[sp].pos[0]   = pos[0];
    stack[sp].pos[1]   = pos[1];
    stack[sp].pos[2]   = pos[2];
    stack[sp].tag      = 0u;
    stack[sp].sub      = 0u;
    stack[sp].shift    = (int32_t)scene->root_shift;
    sp++;

    while (!stop && sp > 0u && iters < OW_COL_MAX_ITERS) {
        col_wpq_frame fr;
        const uint8_t *n;
        uint8_t op;
        size_t coff = 0u;

        iters++;
        sp--;
        fr = stack[sp];
        if (!dpc_check_range(scene, fr.node_off, 1u)) continue;
        n = scene->raw_data + fr.node_off;
        op = n[0];

        if (op == 1u) {
            int32_t r;
            uint32_t cnt, j;
            uint16_t nt = fr.tag, ns = fr.sub;
            if (!dpc_check_range(scene, fr.node_off, 0x18u)) continue;
            if ((n[0x15u] & 1u) != 0u) continue;
            r = rd32_s(n + 0x10u);
            if (r <= 0xB504) {
                int64_t dx = (int64_t)rd32_s(n + 4u) - (int64_t)fr.pos[0];
                int64_t dy = (int64_t)rd32_s(n + 8u) - (int64_t)fr.pos[1];
                int64_t dz = (int64_t)rd32_s(n + 0xCu) - (int64_t)fr.pos[2];
                if (dx * dx + dy * dy + dz * dz >= (int64_t)r * (int64_t)r) continue;
            }
            if (rd16_u(n + 2u) != 0u) {
                nt = rd16_u(n + 2u);
                ns = rd16_u(n + 0x16u);
            }
            cnt = n[0x14u];
            if (!dpc_check_range(scene, fr.node_off, 0x18u + (size_t)cnt * 4u)) continue;
            for (j = 0u; j < cnt; j++) {
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(n + 0x18u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = fr;
                    stack[sp].node_off = coff;
                    stack[sp].tag      = nt;
                    stack[sp].sub      = ns;
                    sp++;
                }
            }
        } else if (op == 2u) {
            uint32_t sh = (uint32_t)fr.shift & 31u;
            int32_t dx, dy, dz, bcnt, bi;
            uint64_t d64;
            uint32_t d2;
            if (!dpc_check_range(scene, fr.node_off, 0x14u)) continue;
            dx = ashr32(wsub(rd32_s(n + 4u), fr.pos[0]), sh);
            dy = ashr32(wsub(rd32_s(n + 8u), fr.pos[1]), sh);
            dz = ashr32(wsub(rd32_s(n + 0xCu), fr.pos[2]), sh);
            d64 = (uint64_t)((int64_t)dx * dx + (int64_t)dy * dy + (int64_t)dz * dz);
            d2 = (d64 > 0xFFFFFFFFu) ? 0xFFFFFFFFu : (uint32_t)d64;
            bcnt = rd32_s(n + 0x10u);
            if (bcnt <= 0 || bcnt > 64) continue;
            if (!dpc_check_range(scene, fr.node_off, 0x14u + (size_t)bcnt * 4u)) continue;
            for (bi = 0; bi < bcnt; bi++) {
                size_t boff = 0u;
                if (!dpc_ptr_to_off(scene, rd32_u(n + 0x14u + (size_t)bi * 4u), 12u, &boff)) {
                    continue;
                }
                {
                    const uint8_t *e = scene->raw_data + boff;
                    if (d2 >= rd32_u(e + 4u) && d2 < rd32_u(e + 0u)) {
                        if (sp < OW_COL_STACK_CAP &&
                            dpc_ptr_to_off(scene, rd32_u(e + 8u), 1u, &coff)) {
                            stack[sp] = fr;
                            stack[sp].node_off = coff;
                            sp++;
                        }
                        break;
                    }
                }
            }
        } else if (op == 3u) {
            uint32_t sel;
            if (!dpc_check_range(scene, fr.node_off, 0x24u)) continue;
            if (rd16_u(n + 2u) != 0u) {
                fr.tag = rd16_u(n + 2u);
                fr.sub = (uint16_t)n[4u];
            }
            sel = n[0xCu];
            if (!dpc_check_range(scene, fr.node_off, 0x20u + ((size_t)sel + 1u) * 4u)) continue;
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(n + 0x20u + (size_t)sel * 4u), 1u, &coff)) {
                stack[sp] = fr;
                stack[sp].node_off = coff;
                sp++;
            }
        } else if (op == 4u) {
            uint32_t cnt, j;
            if (!dpc_check_range(scene, fr.node_off, 0x14u)) continue;
            if ((n[0x13u] & 1u) != 0u) continue;
            fr.pos[0] = wsub(fr.pos[0], rd32_s(n + 4u));
            fr.pos[1] = wsub(fr.pos[1], rd32_s(n + 8u));
            fr.pos[2] = wsub(fr.pos[2], rd32_s(n + 0xCu));
            if (rd16_u(n + 2u) != 0u) {
                fr.tag = rd16_u(n + 2u);
                fr.sub = rd16_u(n + 0x10u);
            }
            cnt = n[0x12u];
            if (!dpc_check_range(scene, fr.node_off, 0x14u + (size_t)cnt * 4u)) continue;
            for (j = 0u; j < cnt; j++) {
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(n + 0x14u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = fr;
                    stack[sp].node_off = coff;
                    sp++;
                }
            }
        } else if (op == 5u) {
            int32_t rel[3], mat[9];
            uint32_t cnt, j;
            out->turned++;
            if (!dpc_check_range(scene, fr.node_off, 0x38u)) continue;
            if ((n[0x37u] & 1u) != 0u) continue;
            rel[0] = wsub(fr.pos[0], rd32_s(n + 0x28u));
            rel[1] = wsub(fr.pos[1], rd32_s(n + 0x2Cu));
            rel[2] = wsub(fr.pos[2], rd32_s(n + 0x30u));
            rd_mat3(n + 4u, mat);
            ow_col_mat3_mul_vec(mat, rel, fr.pos);
            if (rd16_u(n + 2u) != 0u) {
                fr.tag = rd16_u(n + 2u);
                fr.sub = rd16_u(n + 0x34u);
            }
            cnt = n[0x36u];
            if (!dpc_check_range(scene, fr.node_off, 0x38u + (size_t)cnt * 4u)) continue;
            for (j = 0u; j < cnt; j++) {
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(n + 0x38u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = fr;
                    stack[sp].node_off = coff;
                    sp++;
                }
            }
        } else if (op == 8u) {
            if (!dpc_check_range(scene, fr.node_off, 0x40u)) continue;
            if (n[7u] == 1u || (int8_t)n[5u] != -2) continue;
            if (col_test_halfspaces_raw(scene, fr.node_off + 0x10u, n[4u], fr.pos)) {
                stop = 1;
            }
        } else if (op == 9u) {
            uint32_t sel;
            if (!dpc_check_range(scene, fr.node_off, 0x10u)) continue;
            if (rd16_u(n + 2u) != 0u) {
                fr.tag = rd16_u(n + 2u);
                fr.sub = rd16_u(n + 4u);
            }
            sel = n[7u];
            if (!dpc_check_range(scene, fr.node_off, 0x10u + ((size_t)sel + 1u) * 4u)) continue;
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(n + 0x10u + (size_t)sel * 4u), 1u, &coff)) {
                stack[sp] = fr;
                stack[sp].node_off = coff;
                sp++;
            }
        } else if (op == 11u) {
            int all_out = 1;
            uint32_t zcnt, j;
            if (!dpc_check_range(scene, fr.node_off, 0x10u)) continue;
            if ((n[4u] & 1u) != 0u) continue;
            if (rd16_u(n + 2u) != 0u) {
                fr.tag = rd16_u(n + 2u);
                fr.sub = (uint16_t)n[5u];
            }
            zcnt = n[6u];
            if (!dpc_check_range(scene, fr.node_off, 0x10u + (size_t)zcnt * 4u)) continue;
            for (j = 0u; j < zcnt && all_out; j++) {
                size_t zoff = 0u;
                if (!dpc_ptr_to_off(scene, rd32_u(n + 0x10u + (size_t)j * 4u), 0x34u, &zoff)) {
                    continue;
                }
                if (col_test_halfspaces_raw(scene, zoff + 4u, scene->raw_data[zoff], fr.pos)) {
                    all_out = 0;
                }
            }
            if (sp < OW_COL_STACK_CAP &&
                dpc_ptr_to_off(scene, rd32_u(n + (all_out ? 8u : 0xCu)), 1u, &coff)) {
                stack[sp] = fr;
                stack[sp].node_off = coff;
                sp++;
            }
        } else if (op == 12u) {
            int32_t nscl, diff;
            uint32_t cnt, j;
            if (!dpc_check_range(scene, fr.node_off, 8u)) continue;
            nscl = (int32_t)rd16_u(n + 4u);
            diff = fr.shift - nscl;
            fr.pos[0] = rescale32(fr.pos[0], diff);
            fr.pos[1] = rescale32(fr.pos[1], diff);
            fr.pos[2] = rescale32(fr.pos[2], diff);
            fr.shift  = nscl;
            cnt = rd16_u(n + 6u);
            if (!dpc_check_range(scene, fr.node_off, 8u + (size_t)cnt * 4u)) continue;
            for (j = 0u; j < cnt; j++) {
                if (sp >= OW_COL_STACK_CAP) break;
                if (dpc_ptr_to_off(scene, rd32_u(n + 8u + (size_t)j * 4u), 1u, &coff)) {
                    stack[sp] = fr;
                    stack[sp].node_off = coff;
                    sp++;
                }
            }
        } else if (op == 13u) {
            if (!dpc_check_range(scene, fr.node_off, 0x40u)) continue;
            if (col_test_halfspaces_raw(scene, fr.node_off + 0x10u, n[4u], fr.pos)) {
                if (out->count < OW_COL_MAX_VOL_HITS) {
                    if (rd16_u(n + 2u) == 0u) {
                        out->tags[out->count] = (int16_t)fr.tag;
                        out->subs[out->count] = (int16_t)fr.sub;
                    } else {
                        out->tags[out->count] = rd16_s(n + 2u);
                        out->subs[out->count] = (int16_t)(uint16_t)n[5u];
                    }
                    out->node_offsets[out->count] = (uint32_t)fr.node_off;
                    /* 3 and more, as the doors' zones have it, do nothing */
                    if (rd32_u(n + 8u) != 0u && n[6u] < 3u) out->tells |= 1u << out->count;
                    out->count++;
                }
            }
        }
    }
}

void ow_col_world_point_query(const ow_dpc_scene *scene,
                              const int32_t pos[3],
                              ow_col_point_query_result *out)
{
    uint32_t i;
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!scene || !pos) return;

    if (scene->raw_data && scene->raw_size >= 0x18u) {
        if (scene->volume_root != 0u) col_wpq_walk_root(scene, (size_t)scene->volume_root, pos, out);
        return;
    }

    /* Fallback for synthetic scenes with volumes[] populated directly */
    for (i = 0u; i < scene->volume_count; i++) {
        if (ow_dpc_volume_contains(&scene->volumes[i], pos)) {
            if (out->count < OW_COL_MAX_VOL_HITS) {
                out->tags[out->count]         = (int16_t)scene->volumes[i].special_id;
                out->subs[out->count]         = (int16_t)scene->volumes[i].instance;
                out->node_offsets[out->count] = i + 1u;
                out->count++;
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Exact .GPC/.RPC Ramps Ground Query (src/hook/world.c ow_world_ground_at)
 * --------------------------------------------------------------------------- */

static int32_t ramp_sxw(const uint8_t *p, size_t dword_off)
{
    return (int32_t)rd16_s(p + dword_off + 2u);
}

static int32_t col_world_group_at(const ow_ramps_world *rw, const int32_t point[3])
{
    int32_t count = (int32_t)rw->group_count;
    int32_t result = count - 1;
    int32_t i;

    if (count <= 0) return -1;
    for (i = 0; i < count; i++) {
        const uint8_t *g = rw->groups + (size_t)i * 32u;
        int32_t lx = wsub(point[0], rd32_s(g + 0u));
        int32_t ly = wsub(point[1], rd32_s(g + 4u));
        int32_t size_x = rd32_s(g + 0xCu);
        int32_t size_y = rd32_s(g + 0x10u);
        int inside = 0;

        if (g[0x1Cu] != 0u) {
            int32_t cosv = ramp_sxw(g, 0x14u);
            int32_t sinv = ramp_sxw(g, 0x12u);
            int32_t nx = ashr32(wsub(wmul(lx, cosv), wmul(ly, sinv)), 12u);
            int32_t ny = ashr32(wadd(wmul(cosv, ly), wmul(sinv, lx)), 12u);
            lx = nx;
            ly = ny;
        }
        if (lx >= 0 && ly >= 0 && lx <= size_x && ly <= size_y) {
            uint32_t shape = g[0x1Eu];
            if (shape == 0u) {
                inside = 1;
            } else if (shape == 2u) {
                if (size_x > 0 && !(ly > safe_div32(wmul(size_y, lx), size_x))) {
                    inside = 1;
                }
            } else if (shape == 1u) {
                int32_t half = ashr32(size_y, 1u);
                int32_t quarter = ashr32(size_x, 2u);
                int32_t dy = ly - half;
                if (half > 0) {
                    if (lx < quarter) {
                        if (ly > half) {
                            inside = (lx > safe_div32(wmul(dy, quarter), half));
                        } else {
                            inside = (lx > safe_div32(wmul(half - ly, quarter), half));
                        }
                    } else if (lx < size_x - quarter) {
                        inside = 1;
                    } else {
                        int32_t cx2 = lx - ashr32(wadd(size_x, wmul(size_x, 2)), 2u);
                        if (ly < half) {
                            inside = (cx2 < safe_div32(wmul(ly, quarter), half));
                        } else {
                            inside = (cx2 < safe_div32(wmul(half - dy, quarter), half));
                        }
                    }
                }
            }
        }
        if (inside) {
            result = i;
            if (wadd(point[2], 0xA0) > rd32_s(g + 8u)) {
                return result;
            }
        }
    }
    return result;
}

static int32_t col_ramp_height_rect(const uint8_t *ramp, int32_t u, int32_t v)
{
    int32_t span0 = ramp_sxw(ramp, 0u);
    int32_t span1 = ramp_sxw(ramp, 2u);
    int32_t h0 = rd32_s(ramp + 0x10u);
    int32_t h1 = rd32_s(ramp + 0x14u);
    int32_t h2 = rd32_s(ramp + 0x18u);
    int32_t h3 = rd32_s(ramp + 0x1Cu);

    if (ramp[1] != 0u) {
        int32_t bottom = wadd(h0, safe_div32(wmul(u, wsub(h1, h0)), span0));
        int32_t top    = wadd(h2, safe_div32(wmul(u, wsub(h3, h2)), span0));
        return wadd(bottom, safe_div32(wmul(v, wsub(top, bottom)), span1));
    }
    if (h2 == h0) {
        return wadd(h0, safe_div32(wmul(u, wsub(h1, h0)), span0));
    }
    return wadd(h0, safe_div32(wmul(v, wsub(h2, h0)), span1));
}

static int32_t col_ramp_height_annular(const uint8_t *ramp, int32_t radius, int32_t angle)
{
    int32_t r0 = ramp_sxw(ramp, 0u);
    int32_t a0 = ramp_sxw(ramp, 4u);
    int32_t ang_span = ramp_sxw(ramp, 6u) - a0;
    int32_t rad_span = ramp_sxw(ramp, 2u) - r0;
    int32_t rad_frac = radius - r0;
    int32_t ang = angle - a0;
    int32_t ha = ramp_sxw(ramp, 8u);
    int32_t hb = ramp_sxw(ramp, 0xAu);
    int32_t hc = ramp_sxw(ramp, 0xCu);
    int32_t hd = ramp_sxw(ramp, 0xEu);
    int guard = 0;

    while (ang < 0 && guard++ < 16) ang += 0x1000;
    guard = 0;
    while (ang > 0xB4 && guard++ < 16) ang -= 0x1000;

    if (ramp[1] != 0u) {
        int32_t left  = wadd(ha, safe_div32(wmul(ang, wsub(hb, ha)), ang_span));
        int32_t right = wadd(hc, safe_div32(wmul(ang, wsub(hd, hc)), ang_span));
        return wadd(left, safe_div32(wmul(rad_frac, wsub(right, left)), rad_span));
    }
    if (hc == ha) {
        return wadd(ha, safe_div32(wmul(ang, wsub(hb, ha)), ang_span));
    }
    return wadd(ha, safe_div32(wmul(rad_frac, wsub(hc, ha)), rad_span));
}

static void col_ramp_local_uv(const uint8_t *ramp, int32_t dx, int32_t dy,
                              int32_t *u, int32_t *v)
{
    int32_t dir0 = ramp_sxw(ramp, 4u);
    int32_t dir1 = ramp_sxw(ramp, 6u);
    *u = ashr32(wsub(wmul(dx, dir1), wmul(dy, dir0)), 12u);
    *v = ashr32(wadd(wmul(dy, dir1), wmul(dir0, dx)), 12u);
}

/* How high an annular ramp is at a place, whether the ramp reaches it or not */
static int32_t col_ramp_height_there(const uint8_t *ramp, const int32_t at[2])
{
    const int32_t dx = wsub(at[0], rd32_s(ramp + 0x18u)), dy = wsub(at[1], rd32_s(ramp + 0x1Cu));
    const int32_t radius = col_isqrt32(wadd(wmul(dx, dx), wmul(dy, dy)));
    return col_ramp_height_annular(ramp, radius, col_atan2_fixed(dx, dy));
}

int ow_col_ramps_query(const ow_ramps_world *rw, ow_col_ramp_query *q,
                       const int32_t pos[3], ow_col_ramp_ground *out)
{
    int32_t gi, first, last, i, k;
    int32_t ground, above, hit_ramp = -1;
    const uint8_t *group, *known;
    int32_t ahead[3];

    if (!out) return 0;
    memset(out, 0, sizeof(*out));
    if (!q || !pos) return 0;

    /* 0x4EBFB7: after a query that looked ahead, the height is an older one's */
    for (k = 0; k < (q->ahead != 0u ? 2 : 3); k++) q->before[k] = q->at[k];
    for (k = 0; k < 3; k++) q->at[k] = pos[k];
    if (!rw || !rw->loaded || rw->group_count == 0u || rw->ramp_count == 0u) return 0;

    gi = col_world_group_at(rw, pos);
    if (gi < 0 || (uint32_t)gi >= rw->group_count) return 0;

    group  = rw->groups + (size_t)gi * 32u;
    ground = wsub(rd32_s(group + 8u), (group[0x1Du] != 0u) ? 0 : 0x7D00);
    first  = ramp_sxw(group, 0x16u);
    last   = ramp_sxw(group, 0x18u);
    if (first < 0) first = 0;
    if (last >= (int32_t)rw->ramp_count) last = (int32_t)rw->ramp_count - 1;

    /* where he is after another step like the last one */
    for (k = 0; k < 2; k++) ahead[k] = wsub(pos[k], wsub(q->before[k], pos[k]));
    above = wadd(pos[2], 0xA0);
    known = q->found != 0u && q->ramp < rw->ramp_count ? rw->ramps + (size_t)q->ramp * 40u : NULL;

    for (i = first; i <= last; i++) {
        const uint8_t *ramp = rw->ramps + (size_t)i * 40u;
        int hit = 0;
        if (ramp[0] == 2u) {
            /* Annular ramp (0x4EC6B4) */
            int32_t dx = wsub(pos[0], rd32_s(ramp + 0x18u));
            int32_t dy = wsub(pos[1], rd32_s(ramp + 0x1Cu));
            int32_t ang = col_atan2_fixed(dx, dy);
            int32_t radius, h;
            if (ramp_sxw(ramp, 6u) > 0x800 && ang < 0) ang += 0x1000;
            if (ramp_sxw(ramp, 4u) <= ang && ramp_sxw(ramp, 6u) >= ang) {
                radius = col_isqrt32(wadd(wmul(dx, dx), wmul(dy, dy)));
                if (radius >= ramp_sxw(ramp, 0u) && radius <= ramp_sxw(ramp, 2u)) {
                    h = col_ramp_height_annular(ramp, radius, ang);
                    if (h > ground) {
                        if (h < above) {
                            q->ahead = 0u;
                            hit = 1;
                        } else {
                            const int32_t h2 = col_ramp_height_there(ramp, ahead);
                            if (h2 < above || h2 < wadd(q->before[2], 0xA0)) {
                                q->ahead = 1u;
                                hit = 1;
                            }
                        }
                        if (hit) ground = h;
                    }
                }
            }
        } else {
            /* Rectangular (0) or Triangular (1) ramp (0x4EC378) */
            int32_t dx = wsub(pos[0], rd32_s(ramp + 0x20u));
            int32_t dy = wsub(pos[1], rd32_s(ramp + 0x24u));
            int32_t u = 0, v = 0, h;
            int32_t span0 = ramp_sxw(ramp, 0u);
            int32_t span1 = ramp_sxw(ramp, 2u);
            col_ramp_local_uv(ramp, dx, dy, &u, &v);
            if (u >= 0 && v >= 0 && u <= span0 && v <= span1) {
                int tri_ok = 1;
                if (ramp[0] == 1u && safe_div32(wmul(span1, u), span0) < v) {
                    tri_ok = 0;
                }
                if (tri_ok) {
                    h = col_ramp_height_rect(ramp, u, v);
                    if (h > ground) {
                        if (above > h) {
                            q->ahead = 0u;
                            hit = 1;
                        } else {
                            int32_t u2 = 0, v2 = 0, h2;
                            col_ramp_local_uv(ramp, wsub(ahead[0], rd32_s(ramp + 0x20u)),
                                              wsub(ahead[1], rd32_s(ramp + 0x24u)), &u2, &v2);
                            h2 = col_ramp_height_rect(ramp, u2, v2);
                            if (h2 < above || h2 < wadd(q->before[2], 0xA0)) {
                                q->ahead = 1u;
                                hit = 1;
                            } else if (known != NULL && known[0] == 2u) {
                                if (col_ramp_height_there(known, ahead) < above) {
                                    q->ahead = 1u;
                                    hit = 1;
                                }
                            } else if (known != NULL) {
                                /* 0x4EC54E: the ramp of the last query, with the place on this one */
                                hit = col_ramp_height_rect(known, u2, v2) < above;
                            }
                        }
                        if (hit) ground = h;
                    }
                }
            }
        }
        if (hit) hit_ramp = i;
    }

    q->found         = hit_ramp >= 0;
    out->found       = hit_ramp >= 0;
    out->ground_z    = ground;
    out->group_index = (uint16_t)gi;
    if (hit_ramp >= 0) {
        const uint8_t *ramp = rw->ramps + (size_t)hit_ramp * 40u;
        q->ramp         = (uint16_t)hit_ramp;
        out->ramp_index = (uint16_t)hit_ramp;
        out->normal[0]  = (int16_t)(-rd16_s(ramp + 0xAu));
        out->normal[1]  = (int16_t)(-rd16_s(ramp + 0xCu));
        out->normal[2]  = (int16_t)(-rd16_s(ramp + 0xEu));
    }
    return out->found;
}

int ow_col_ramps_ground_at(const ow_ramps_world *rw, const int32_t pos[3],
                           const int32_t prev_pos[3], ow_col_ramp_ground *out)
{
    ow_col_ramp_query q = {0};
    if (pos != NULL) memcpy(q.at, prev_pos != NULL ? prev_pos : pos, sizeof q.at);
    return ow_col_ramps_query(rw, &q, pos, out);
}

/* ---------------------------------------------------------------------------
 * Full Player Physics Collision Step (0x42F8E0 + 0x428980 Ground Contact)
 * --------------------------------------------------------------------------- */

static void col_accum_push(int32_t acc[3], const int32_t push[3])
{
    int k;
    for (k = 0; k < 3; k++) {
        int32_t pv = push[k];
        int32_t av = acc[k];
        if (abs32_u(pv) > abs32_u(av)) {
            if (pv > 0 && av >= 0) acc[k] = pv;
            else if (pv < 0 && av <= 0) acc[k] = pv;
        }
    }
}

static int16_t col_angle_wrap_16(int32_t a)
{
    while (a > 0x7FE) a -= 0xFFF;
    while (a < -0x7FF) a += 0xFFF;
    return (int16_t)a;
}

/* 0x4315CC: compute head-on impact intensity (slide[0] > 0xDAC triggers glider crash) */
static int16_t col_glider_impact_score(const ow_col_player_params *params,
                                       const int32_t nrm[3])
{
    int32_t max_spd = (params->max_walk_speed > 0) ? params->max_walk_speed : 0x8D0;
    int32_t sp = safe_div32(lsh32(params->forward_speed, 12u), max_spd);
    int32_t ny_c = (nrm[1] != 0) ? nrm[1] : 1;
    int16_t n_yaw, d16;
    int32_t ad, att;

    sp = (int32_t)(int16_t)sp;
    if (sp > 0x1000) sp = 0x1000;
    n_yaw = (int16_t)col_atan2_fixed(nrm[0], ny_c);
    d16 = col_angle_wrap_16(params->cur_angles_ow[2] - (int32_t)n_yaw);
    ad = (int32_t)abs32_u((int32_t)d16);
    att = ashr32(wmul(sp, wsub(0x1000, lsh32(ad, 2u))), 12u);
    return (int16_t)abs32_u(att);
}

void ow_col_player_physics_step(const ow_dpc_scene *scene,
                                const ow_ramps_world *ramps,
                                int32_t pos[3],
                                float pos_frac[3],
                                float vel[3],
                                const ow_col_player_params *params,
                                ow_col_player_result *out)
{
    ow_col_part part;
    ow_col_hit hits[OW_COL_MAX_PROBES];
    ow_col_point_query_result pq;
    int32_t prev_rot[9];
    int32_t prev_pos_lifted[3];
    int16_t cur_ang16[3], prev_ang16[3];
    int32_t acc_push[3] = { 0, 0, 0 };
    int32_t ground_z = OW_COL_NO_GROUND_Z;
    int32_t clearance;
    int grounded;
    int k;

    if (!pos || !pos_frac || !vel || !params || !out) return;
    memset(out, 0, sizeof(*out));
    out->ground_z = OW_COL_NO_GROUND_Z;
    grounded = params->was_grounded;

    /* Stage 1: world_point_query (0x4E32A0) for water/acid/lava/updraft/killzone */
    if (scene) {
        uint32_t qi;
        ow_col_world_point_query(scene, pos, &pq);
        for (qi = 0u; qi < pq.count; qi++) {
            int32_t tag = (int32_t)pq.tags[qi];
            if (tag == 0x1644 || tag == 0x1648) out->in_water = 1;
            if (tag == 0x1648) out->in_acid = 1;
            if (tag == 0x1647) out->in_lava = 1;
            if (tag == 0x164C) out->in_updraft = 1;
            if (tag == 0x15E1) out->in_killzone = 1;
        }
    }

    /* Stage 2: part_collide_world (0x4EAFF0) with 6 exact player probes (0x431A60) */
    for (k = 0; k < 3; k++) {
        cur_ang16[k]  = (int16_t)params->cur_angles_ow[k];
        prev_ang16[k] = (int16_t)params->prev_angles_ow[k];
    }
    ow_col_setup_player_part(&part, pos, cur_ang16, params->glider_active);
    ow_col_angles_to_matrix(prev_ang16, prev_rot);
    prev_pos_lifted[0] = params->prev_pos[0];
    prev_pos_lifted[1] = params->prev_pos[1];
    /* 0x42F8E0 (mission.c:22478): +0x40 airborne / +0x20 grounded lift on prev_pos.z */
    prev_pos_lifted[2] = wadd(params->prev_pos[2], params->was_grounded ? 0x20 : 0x40);

    ow_col_part_collide_world(scene, &part, prev_rot, prev_pos_lifted, 1, hits);

    /* Stage 4: Normal filtering matching 0x42F8E0 (mission.c:22564-22575) */
    if (hits[0].hit != 0 && hits[0].normal[2] <= 0) {
        hits[0].hit = 0;
    }
    if (!params->glider_active) {
        if (hits[3].hit != 0 && hits[3].normal[2] < OW_COL_WALKABLE_NZ) hits[3].hit = 0;
        if (hits[1].hit != 0 && hits[1].normal[2] < OW_COL_WALKABLE_NZ) hits[1].hit = 0;
        if (hits[2].hit != 0 && hits[2].normal[2] < OW_COL_WALKABLE_NZ) hits[2].hit = 0;
    }
    if (hits[4].hit != 0 && hits[4].normal[2] > 0) {
        hits[4].hit = 0;
    }

    /* Resolve probes 0 (head), 3 (front), 1 (left), 2 (right) */
    {
        static const int probe_order[4] = { 0, 3, 1, 2 };
        int oi;
        for (oi = 0; oi < 4; oi++) {
            int pi = probe_order[oi];
            int32_t push[3];
            if (hits[pi].hit == 0) continue;
            out->any_collision = 1;
            ow_col_collide_push_vec(&hits[pi], push);
            col_accum_push(acc_push, push);
            if (params->glider_active) {
                if (col_glider_impact_score(params, hits[pi].normal) > 0xDAC) {
                    out->glider_crash = 1;
                }
            }
            if (pi == 0 && hits[0].normal[2] > 0x555) {
                out->hit_ceiling = 1;
                if (!params->was_grounded && vel[2] > 0.0f) {
                    vel[2] = -vel[2];
                }
                if (params->glider_active) {
                    out->glider_bounce = 1;
                    out->glider_pitch_nudge = 1;
                }
            } else if (pi == 3 && params->glider_active) {
                if (hits[3].normal[2] < -0x71) {
                    out->glider_bounce = 1;
                    out->glider_pitch_nudge = -1;
                } else if (hits[3].normal[2] > 0x71) {
                    out->glider_bounce = 1;
                    out->glider_pitch_nudge = 1;
                }
            }
        }
    }

    /* Apply accumulated push from probes 0..3 (mission.c:22693-22701) */
    if (out->any_collision) {
        for (k = 0; k < 3; k++) {
            pos[k] = wadd(pos[k], acc_push[k]);
        }
    }

    /* Stage 5: Downward ground raycast (0x4C8F38) + ramps query (0x4EBFB4) */
    {
        int32_t p_lo[3], p_hi[3], q_pos[3];
        int32_t lift = 0;
        ow_col_ray_result ray;
        ow_col_ramp_ground rg;

        p_lo[0] = pos[0];
        p_lo[1] = pos[1];
        p_lo[2] = wsub(pos[2], 0x280);

        /* Pre-lift when descending and not hitting ceiling (mission.c:22713-22718) */
        if (vel[2] <= 0.0f && hits[0].hit == 0) {
            lift = 0x60;
            if (vel[2] <= -1872.0f) { /* -0x750 */
                lift += 0x100;
            }
        }
        q_pos[0] = pos[0];
        q_pos[1] = pos[1];
        q_pos[2] = wadd(pos[2], lift);

        p_hi[0] = q_pos[0];
        p_hi[1] = q_pos[1];
        p_hi[2] = wadd(q_pos[2], 0x40);

        if (scene && ow_col_hierarchy_raycast(scene, p_hi, p_lo, 0, &ray)) {
            if (ray.normal[2] < OW_COL_WALKABLE_NZ) {
                ground_z = ray.hit_pos[2];
            } else {
                ground_z = OW_COL_NO_GROUND_Z;
                if (hits[4].hit != 0) {
                    pos[0] = wadd(pos[0], wneg(ashr32(ray.normal[0], 7u)));
                    pos[1] = wadd(pos[1], wneg(ashr32(ray.normal[1], 7u)));
                }
            }
        } else {
            ground_z = OW_COL_NO_GROUND_Z;
        }

        if (ramps && ramps->loaded &&
            ow_col_ramps_ground_at(ramps, q_pos, params->prev_pos, &rg)) {
            if (rg.found && rg.ground_z > ground_z &&
                (int32_t)rg.normal[2] < OW_COL_WALKABLE_NZ) {
                ground_z = rg.ground_z;
            }
        }
    }

    /* Floor hit 4 resolution (mission.c:22765-22804) */
    if (hits[4].hit != 0) {
        int32_t push4[3];
        out->any_collision = 1;
        ow_col_collide_push_vec(&hits[4], push4);
        out->hf_hit      = 1;
        out->hf_depth    = hits[4].depth;
        out->hf_push[0]  = push4[0];
        out->hf_push[1]  = push4[1];
        out->hf_push[2]  = push4[2];

        if (hits[4].normal[2] < OW_COL_WALKABLE_NZ &&
            ground_z != OW_COL_NO_GROUND_Z &&
            ground_z > pos[2] && vel[2] <= 0.0f) {
            pos[2]      = wadd(ground_z, OW_COL_FEET_CLEARANCE);
            pos_frac[2] = 0.0f;
            vel[2]      = 0.0f;
            grounded    = 1;
        } else if (ground_z < pos[2]) {
            pos[0] = wadd(pos[0], push4[0]);
            pos[1] = wadd(pos[1], push4[1]);
            pos[2] = wadd(pos[2], push4[2]);
            if (hits[4].normal[2] < OW_COL_WALKABLE_NZ && vel[2] <= 0.0f) {
                if (ground_z == OW_COL_NO_GROUND_Z) {
                    ground_z = wsub(pos[2], OW_COL_FEET_CLEARANCE);
                }
            }
        }
        if (params->glider_active && hits[3].hit != 0) {
            if (hits[3].normal[2] < -0x71) {
                out->glider_bounce = 1;
                out->glider_pitch_nudge = -1;
            } else if (hits[3].normal[2] > 0x71) {
                out->glider_bounce = 1;
                out->glider_pitch_nudge = 1;
            }
        }
    }

    /* Ground contact & slope hug matching 0x428980 (mission.c:25122-25153) */
    clearance = (ground_z != OW_COL_NO_GROUND_Z)
        ? wsub(wsub(pos[2], ground_z), OW_COL_FEET_CLEARANCE)
        : 0x7FFFFFF;

    if (ground_z != OW_COL_NO_GROUND_Z && clearance <= 0) {
        if (wsub(ground_z, pos[2]) < 0x140) {
            pos[2]      = wadd(ground_z, OW_COL_FEET_CLEARANCE);
            pos_frac[2] = 0.0f;
        }
        if (vel[2] < 0.0f) vel[2] = 0.0f;
        grounded  = 1;
        clearance = 0;
    } else if (ground_z != OW_COL_NO_GROUND_Z &&
               params->was_grounded && !params->thrusting &&
               !params->glider_active && vel[2] <= 0.0f &&
               clearance < 0xA0) {
        if (wsub(ground_z, pos[2]) < 0x140) {
            pos[2]      = wadd(ground_z, OW_COL_FEET_CLEARANCE);
            pos_frac[2] = 0.0f;
        }
        grounded  = 1;
        clearance = 0;
    } else {
        grounded = 0;
    }

    out->grounded  = grounded;
    out->ground_z  = ground_z;
    out->clearance = clearance;
    out->hit_mask  = 0u;
    for (k = 0; k < (int)OW_COL_PLAYER_PROBES; k++) {
        out->hits[k] = hits[k];
        if (hits[k].hit != 0) {
            out->hit_mask |= (1u << (uint32_t)k);
        }
    }
}
