/* sin_cos (0x4C5440) and angles_to_matrix (0x4C5DB0), reimplemented
 * instruction by instruction from the GOG exe.
 *
 * sin_cos: angle in 4096ths of a turn -> sine and cosine in 4.12 fixed
 * point, from the quarter-wave table the game loads from sintab.dat
 * (1024 i32 entries, angle 0..0x3FF). The quadrant folds below copy the
 * original's index arithmetic exactly, including its offsets from the
 * table base and its negation order; do not "clean them up" - the
 * off-by-one shapes (T[0x3FF-a] for the cosine) are the game's.
 *
 * angles_to_matrix: every product is shifted >> 12 exactly where the
 * original shifts (some addends are deliberately not shifted before the
 * add), because the matrix feeds a fixed-point renderer and off-by-one
 * rounding is visible. Returns the out pointer, like the original. */
#include "owhook.h"

static int32_t mul12(int32_t a, int32_t b)
{
    /* the original's imul + sar 12: 32-bit wrap, arithmetic shift */
    return (int32_t)(((int64_t)(int32_t)((uint32_t)a * (uint32_t)b)) >> 12);
}

static int32_t wrap_mul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

void ow_sin_cos(const int32_t *table, int32_t angle, int32_t *sin_out, int32_t *cos_out)
{
    uint32_t a;

    if (angle < 0)
        a = 0x1000u - ((uint32_t)(-angle) & 0xFFFu);
    else
        a = (uint32_t)angle & 0xFFFu;
    if (a == 0x1000u) /* a negative full turn: the original reads table[-1] and
                       * table[1024] here. A seeker's angles (0x48FF48) run on
                       * that far */
        a = 0;

    if (a < 0x400u) {
        *sin_out = table[a];
        *cos_out = table[0x3FFu - a];
    } else if (a < 0x800u) {
        *sin_out = table[0x7FFu - a];
        *cos_out = -table[a - 0x400u];
    } else if (a < 0xC00u) {
        *sin_out = -table[a - 0x800u];
        *cos_out = -table[0xBFFu - a];
    } else {
        *sin_out = -table[0xFFFu - a];
        *cos_out = table[a - 0xC00u];
    }
}

int32_t *ow_angles_to_matrix(const int32_t *table, const int16_t angles[3],
                             int32_t out[9])
{
    int32_t sx, cx, sy, cy, sz, cz;
    int32_t t;

    ow_sin_cos(table, angles[2], &sz, &cz);
    ow_sin_cos(table, angles[0], &sx, &cx);
    ow_sin_cos(table, angles[1], &sy, &cy);

    t = mul12(sy, sx);
    out[0] = (wrap_mul(t, sz) + wrap_mul(cy, cz)) >> 12;
    out[1] = (wrap_mul(cz, t) + wrap_mul(-sz, cy)) >> 12;
    out[2] = mul12(sy, cx);
    out[3] = mul12(cx, sz);
    out[4] = mul12(cx, cz);
    out[5] = -sx;
    t = mul12(cy, sx);
    out[6] = (wrap_mul(sz, t) + wrap_mul(-sy, cz)) >> 12;
    out[7] = (wrap_mul(cz, t) + wrap_mul(sy, sz)) >> 12;
    out[8] = mul12(cy, cx);
    return out;
}

/* approach_i32 (0x4C650C) and its precomputed-diff variant
 * (0x4C6570): step = (20 * diff * rate / scale) / 100 with
 * truncating divisions, the result nudged by one when the
 * step underflows short of the target and clamped against
 * overshoot. scale is the caller-read [0x52CEC4] value. */
static int32_t approach_step(int32_t cur, int32_t target,
                             int32_t diff, int32_t rate,
                             int32_t scale)
{
    int32_t tmp = (int32_t)((uint32_t)diff * (uint32_t)rate);
    int32_t step = (int32_t)((uint32_t)tmp * 20u) / scale / 100;
    int32_t result = (int32_t)((uint32_t)cur + (uint32_t)step);
    if (result == cur) {
        if (result == target)
            return result;
        return diff > 0 ? result + 1 : result - 1;
    }
    if (cur < target)
        return result <= target ? result : target;
    return result >= target ? result : target;
}

int32_t ow_approach_i32(int32_t cur, int32_t target, int32_t rate,
                        int32_t scale)
{
    return approach_step(cur, target,
                         (int32_t)((uint32_t)target
                                   - (uint32_t)cur),
                         rate, scale);
}

int32_t ow_approach_diff_i32(int32_t diff, int32_t cur,
                             int32_t target, int32_t rate,
                             int32_t scale)
{
    return approach_step(cur, target, diff, rate, scale);
}

/* frame_dt_ms (0x4CC53C): mov ax,[0x52CEC0] - every
 * consumer sign-extends the word; frame_scale_get
 * (0x4CC544): the dword at 0x52CEC4 as-is. */
int32_t ow_frame_dt_ms(const int16_t *dt)
{
    return *dt;
}

int32_t ow_frame_scale_get(const int32_t *scale)
{
    return *scale;
}

/* sin_4c51c4 (0x4C51C4): sine only, raw quadrant
 * folds as dumped (see owhook.h for the table[-1]
 * full-turn case). */
int32_t ow_sin_4c51c4(const int32_t *table, int32_t angle)
{
    int32_t a;
    if (angle < 0)
        a = 0x1000 - (int32_t)((uint32_t)(-angle) & 0xFFFu);
    else
        a = (int32_t)((uint32_t)angle & 0xFFFu);
    if (a < 0x400)
        return table[a];
    if (a < 0x800)
        return table[0x7FF - a];
    if (a < 0xC00)
        return -table[a - 0x800];
    return -table[0xFFF - a];
}

/* cos_4c5230 (0x4C5230): cosine only, raw quadrant folds matching the game
 * (including a == 0x1000 -> table[0x400] for negative multiples of 4096). */
int32_t ow_cos_4c5230(const int32_t *table, int32_t angle)
{
    int32_t a;
    if (angle < 0)
        a = 0x1000 - (int32_t)((0u - (uint32_t)angle) & 0xFFFu);
    else
        a = (int32_t)((uint32_t)angle & 0xFFFu);
    if (a < 0x400)
        return table[0x3FF - a];
    if (a < 0x800)
        return -table[a - 0x400];
    if (a < 0xC00)
        return -table[0xBFF - a];
    return table[a - 0xC00];
}

/* fps_get_4cc524 (0x4CC524): mov eax, [0x52CECC]. */
int32_t ow_fps_get_4cc524(const int32_t *fps)
{
    return *fps;
}

float ow_frame_dt_sec(const float *dt_sec_f8ffe8)
{
    return *dt_sec_f8ffe8;
}

float ow_frame_dt_scaled_sec(const float *dt_scaled_f8ffec)
{
    return *dt_scaled_f8ffec;
}
