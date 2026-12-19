/* OpenOutwars 64-bit Standalone Projectile & Weapon Core (Item 5 Stage 2)
 *
 * Line-for-line 64-bit UB-free C11 port of the verified Phase 2 projectile
 * physics and collision routines in src/hook/mission.c (Batch 179 & 180a-16).
 */

#include "standalone/ow_proj_core.h"
#include "standalone/ow_ai.h"

#include <math.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * 64-bit UB-Free Integer & Float Helpers
 * --------------------------------------------------------------------------- */

static int32_t p_abs32(int32_t v)
{
    uint32_t u = (v < 0) ? (0u - (uint32_t)v) : (uint32_t)v;
    return (u > 0x7FFFFFFFu) ? INT32_MAX : (int32_t)u;
}

static int32_t p_wadd(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t p_d_to_i32(double d)
{
    if (!isfinite(d)) return 0;
    if (d >= 2147483647.0) return INT32_MAX;
    if (d <= -2147483648.0) return INT32_MIN;
    return (int32_t)d;
}

static float p_clampf(float v, float lo, float hi)
{
    if (!isfinite(v)) return 0.0f;
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

static int32_t p_rand15(ow_proj_rand15_fn fn, void *user)
{
    if (fn == NULL) return 0;
    return fn(user) & 0x7FFF;
}

/* ---------------------------------------------------------------------------
 * 0x4C68B8: Outwars Fast 3D Distance Approximation
 * --------------------------------------------------------------------------- */

int32_t ow_proj_dist_approx(const int32_t a[3], const int32_t b[3])
{
    /* vec3_distance (0x4C68B8): the largest of |dx|, |dy|, |dz| plus half
     * the middle one plus a quarter of the smallest (arithmetic shifts), in
     * 32-bit arithmetic. Checked against the original under emulation. */
    int32_t x, y, z, hi, mid, lo;
    if (a == NULL || b == NULL) return 0;
    x = (int32_t)((uint32_t)a[0] - (uint32_t)b[0]);
    y = (int32_t)((uint32_t)a[1] - (uint32_t)b[1]);
    z = (int32_t)((uint32_t)a[2] - (uint32_t)b[2]);
    if (x < 0) x = (int32_t)(0u - (uint32_t)x);
    if (y < 0) y = (int32_t)(0u - (uint32_t)y);
    if (z < 0) z = (int32_t)(0u - (uint32_t)z);
    if (x > y) {
        if (x > z) {
            hi = x;
            if (y > z) { mid = y; lo = z; } else { mid = z; lo = y; }
        } else {
            hi = z; mid = x; lo = y;
        }
    } else if (y > z) {
        hi = y;
        if (x > z) { mid = x; lo = z; } else { mid = z; lo = x; }
    } else {
        hi = z; mid = y; lo = x;
    }
    return (int32_t)((uint32_t)hi + (uint32_t)(mid >> 1) + (uint32_t)(lo >> 2));
}

/* ---------------------------------------------------------------------------
 * 0x475808: weapon_cooldown_tick (mission.c:21704-21734)
 * --------------------------------------------------------------------------- */

void ow_proj_weapon_cooldown_tick(int32_t *cd_ticks,
                                  int32_t *ammo,
                                  int32_t max_ammo,
                                  int32_t regen_interval,
                                  int32_t *regen_accum,
                                  int32_t dt_ticks)
{
    if (cd_ticks == NULL || dt_ticks <= 0) return;

    if (*cd_ticks > 0) {
        int32_t cd = *cd_ticks - dt_ticks;
        *cd_ticks = (cd > 0) ? cd : 0;
        return;
    }

    if (regen_interval >= 1 && ammo != NULL && regen_accum != NULL) {
        int32_t acc = *regen_accum + dt_ticks;
        *regen_accum = acc;
        if (acc >= regen_interval) {
            int32_t rem = acc - regen_interval;
            int32_t cap = regen_interval - 1;
            int32_t next_ammo;
            if (rem >= cap) rem = cap;
            *regen_accum = rem;
            next_ammo = *ammo + 1;
            if (next_ammo > max_ammo) next_ammo = max_ammo;
            *ammo = next_ammo;
        }
    }
}

/* ---------------------------------------------------------------------------
 * 0x41E59C: ow_proj_linear_step (mission.c:19084-19102)
 * --------------------------------------------------------------------------- */

void ow_proj_linear_step(int32_t pos[3],
                         float vel[3],
                         int use_gravity,
                         float dt_sec)
{
    int k;
    if (pos == NULL || vel == NULL || !isfinite(dt_sec) || dt_sec <= 0.0f) return;

    if (use_gravity) {
        float vz = (float)((double)p_clampf(vel[2], -100000.0f, 100000.0f) -
                           (double)OW_PROJ_GRAVITY_0x480 * (double)dt_sec);
        vel[2] = p_clampf(vz, -100000.0f, 100000.0f);
    }
    for (k = 0; k < 3; k++) {
        double v = (double)p_clampf(vel[k], -100000.0f, 100000.0f) * (double)dt_sec;
        pos[k] = p_d_to_i32(v + (double)pos[k]);
    }
}

/* ---------------------------------------------------------------------------
 * 0x451624: ow_ballistic_mover_tick (mission.c:19381-19417)
 * --------------------------------------------------------------------------- */

void ow_proj_ballistic_step(int32_t pos[3],
                            float vel[3],
                            int stopped,
                            float dt_sec)
{
    float vx, vy, vz;
    double drag;

    if (pos == NULL || vel == NULL || stopped || !isfinite(dt_sec) || dt_sec <= 0.0f) {
        return;
    }

    vx = p_clampf(vel[0], -100000.0f, 100000.0f);
    vy = p_clampf(vel[1], -100000.0f, 100000.0f);
    vz = (float)((double)p_clampf(vel[2], -100000.0f, 100000.0f) -
                 (double)OW_PROJ_GRAVITY_0x480 * (double)dt_sec);
    if (vz < OW_PROJ_BALLISTIC_TERM_VZ) {
        vz = OW_PROJ_BALLISTIC_TERM_VZ;
    }
    vel[2] = vz;

    pos[0] = p_d_to_i32((double)pos[0] + (double)vx * (double)dt_sec);
    pos[1] = p_d_to_i32((double)pos[1] + (double)vy * (double)dt_sec);
    pos[2] = p_d_to_i32((double)pos[2] + (double)vz * (double)dt_sec);

    /* Exact 0x451624 horizontal air drag: 1.0 - dt * 0.1 */
    drag = 1.0 - (double)dt_sec * 0.1;
    if (drag < 0.0) drag = 0.0;
    vel[0] = (float)((double)vx * drag);
    vel[1] = (float)((double)vy * drag);
}

/* ---------------------------------------------------------------------------
 * 0x451770 + 0x451A80: Homing Angle Steering & Mover Step (mission.c:19211-19379)
 * --------------------------------------------------------------------------- */

static int16_t steer_angle_axis_4096(int32_t cur, int32_t tgt,
                                     int32_t turn_rate, float dt_sec)
{
    int32_t adiff;
    double step;
    int32_t out;

    if (cur - tgt > 0x800) tgt += 0x1000;
    if (tgt - cur > 0x800) tgt -= 0x1000;
    adiff = p_abs32(cur - tgt);
    step  = (double)turn_rate * (double)dt_sec;
    if (!((double)adiff > step)) {
        out = tgt;
    } else if (cur < tgt) {
        out = p_d_to_i32((double)cur + step);
    } else {
        out = p_d_to_i32((double)cur - step);
    }
    while (out >= 0x1000) out -= 0x1000;
    while (out < 0)       out += 0x1000;
    return (int16_t)out;
}

void ow_proj_homing_step(int32_t pos[3],
                         float vel[3],
                         int16_t angles[3],
                         int32_t *cur_spd,
                         int32_t tgt_spd,
                         int32_t accel,
                         int32_t turn_rate,
                         int have_target,
                         const int32_t target_pos[3],
                         float dt_sec)
{
    int32_t mat[9];
    int32_t v_in[3], v_out[3];
    int32_t spd;

    if (pos == NULL || vel == NULL || angles == NULL || cur_spd == NULL ||
        !isfinite(dt_sec) || dt_sec <= 0.0f) {
        return;
    }

    if (have_target && target_pos != NULL) {
        int32_t dx = p_d_to_i32((double)target_pos[0] - (double)pos[0]);
        int32_t dy = p_d_to_i32((double)target_pos[1] - (double)pos[1]);
        int32_t dz = p_d_to_i32((double)target_pos[2] - (double)pos[2]);
        int32_t ax = p_abs32(dx);
        int32_t ay = p_abs32(dy);
        int32_t hdist = (ax < ay) ? ((ax >> 1) + ay) : ((ay >> 1) + ax);
        int32_t yaw   = (ow_col_atan2_fixed(dx, dy != 0 ? dy : 1) + 0x1000) % 0x1000;
        int32_t pitch = (0x1000 - ow_col_atan2_fixed(dz, hdist != 0 ? hdist : 1)) % 0x1000;

        if (pitch > 0x400 && pitch < 0xC00) {
            pitch = (0x400 - pitch + 0x1000) % 0x1000;
        }
        angles[2] = steer_angle_axis_4096((int32_t)(uint16_t)angles[2] & 0xFFF, yaw, turn_rate, dt_sec);
        angles[0] = steer_angle_axis_4096((int32_t)(uint16_t)angles[0] & 0xFFF, pitch, turn_rate, dt_sec);
    }

    ow_col_angles_to_matrix(angles, mat);

    spd = *cur_spd;
    if (spd < tgt_spd && accel > 0) {
        int32_t nc = p_d_to_i32((double)spd + (double)accel * (double)dt_sec);
        if (nc > tgt_spd) nc = tgt_spd;
        spd = nc;
        *cur_spd = spd;
    } else if (spd > tgt_spd && accel > 0) {
        int32_t nc = p_d_to_i32((double)spd - (double)accel * (double)dt_sec);
        if (nc < tgt_spd) nc = tgt_spd;
        spd = nc;
        *cur_spd = spd;
    }

    v_in[0] = 0;
    v_in[1] = p_d_to_i32((double)spd * (double)dt_sec);
    v_in[2] = 0;
    ow_col_mat3_mul_vec_t(mat, v_in, v_out);

    pos[0] = p_wadd(pos[0], v_out[0]);
    pos[1] = p_wadd(pos[1], v_out[1]);
    pos[2] = p_wadd(pos[2], v_out[2]);

    /* Keep float vel synced with steered direction for telemetry/renderers */
    {
        int32_t unit_f[3] = { 0, spd, 0 };
        int32_t wvel[3];
        ow_col_mat3_mul_vec_t(mat, unit_f, wvel);
        vel[0] = (float)wvel[0];
        vel[1] = (float)wvel[1];
        vel[2] = (float)wvel[2];
    }
}

/* ---------------------------------------------------------------------------
 * 0x48FF48: ow_swarm_mover_tick (mission.c:19419-19479)
 * --------------------------------------------------------------------------- */

void ow_proj_swarm_step(int32_t pos[3],
                        float vel[3],
                        int16_t angles[3],
                        int16_t ang_vel[3],
                        int32_t speed,
                        int have_target,
                        const int32_t target_pos[3],
                        float dt_sec,
                        ow_proj_rand15_fn rng_fn,
                        void *rng_user)
{
    int32_t step;
    int32_t mat[9], v_in[3], v_out[3];
    int32_t tot[3] = { 0, 0, 0 };
    int k;

    if (pos == NULL || vel == NULL || angles == NULL || ang_vel == NULL ||
        !isfinite(dt_sec) || dt_sec <= 0.0f) {
        return;
    }

    step = p_d_to_i32((double)speed * (double)dt_sec);

    if (have_target && target_pos != NULL) {
        int32_t dist = ow_proj_dist_approx(target_pos, pos);
        if (dist < 2) dist = 2;
        for (k = 0; k < 3; k++) {
            int64_t d = (int64_t)target_pos[k] - (int64_t)pos[k];
            int32_t mv = (int32_t)((d * (int64_t)step) / (int64_t)dist);
            pos[k] = p_wadd(pos[k], mv);
            tot[k] = p_wadd(tot[k], mv);
        }
    } else {
        /* No target: continue straight along current velocity */
        for (k = 0; k < 3; k++) {
            int32_t mv = p_d_to_i32((double)p_clampf(vel[k], -100000.0f, 100000.0f) * (double)dt_sec);
            pos[k] = p_wadd(pos[k], mv);
            tot[k] = p_wadd(tot[k], mv);
        }
    }

    for (k = 0; k < 3; k++) {
        double ang = (double)angles[k] + ((double)ang_vel[k] * (double)dt_sec) * 60.0;
        angles[k] = (int16_t)(p_d_to_i32(ang) & 0xFFF);
    }

    ow_col_angles_to_matrix(angles, mat);
    v_in[0] = 0;
    v_in[1] = (step * 3) >> 3;
    v_in[2] = 0;
    ow_col_mat3_mul_vec_t(mat, v_in, v_out);
    for (k = 0; k < 3; k++) {
        pos[k] = p_wadd(pos[k], v_out[k]);
        tot[k] = p_wadd(tot[k], v_out[k]);
    }

    if ((p_rand15(rng_fn, rng_user) & 0x1F) == 0) {
        ang_vel[0] = (int16_t)((p_rand15(rng_fn, rng_user) & 0x7F) - 0x40);
        ang_vel[1] = (int16_t)((p_rand15(rng_fn, rng_user) & 0x7F) - 0x40);
        ang_vel[2] = (int16_t)((p_rand15(rng_fn, rng_user) & 0x7F) - 0x40);
    }

    if (have_target && dt_sec > 1e-4f) {
        for (k = 0; k < 3; k++) {
            vel[k] = p_clampf((float)((double)tot[k] / (double)dt_sec), -100000.0f, 100000.0f);
        }
    }
}

/* ---------------------------------------------------------------------------
 * 0x477AA0: ow_actor_segment_hit (mission.c:20106-20231)
 * --------------------------------------------------------------------------- */

/* 0x477AA0. A rifle has zero projectile radius. Test the end first,
 * then the start, then the projected distance using the collision
 * routine's 1.5 times longest axis. Only the shell needs a model ray. */
int ow_proj_model_contact(const int32_t pos[3], const int32_t mat[9],
                          int32_t bound, int32_t extra, const ow_dpc_scene *model,
                          const int32_t start[3], const int32_t end[3])
{
    int32_t a[3], b[3], local_a[3], local_b[3];
    int64_t a2 = 0, b2 = 0, dot = 0, width = 0, reach = 0, distance;
    int64_t radius = bound;
    int64_t inner = radius / 2 + extra, outer = radius + extra;
    ow_col_ray_result hit;
    int k;
    if (!pos || !mat || !start || !end || bound <= 0 || extra < 0 || extra > INT16_MAX) return 0;
    if (extra > 0 && ow_proj_dist_approx(end, pos) <= extra) return 1;
    inner *= inner;
    outer *= outer;
    for (k = 0; k < 3; ++k) {
        int64_t x = (int64_t)start[k] - pos[k];
        int64_t y = (int64_t)end[k] - pos[k];
        int64_t span = x > y ? x - y : y - x;
        /* Keep the three squared components and dot product in int64. */
        if (x < -0x3fffffff || x > 0x3fffffff || y < -0x3fffffff || y > 0x3fffffff)
            return 0;
        if (span > width) width = span;
        if (x > reach) reach = x;
        if (-x > reach) reach = -x;
        a[k] = (int32_t)x;
        b[k] = (int32_t)y;
        a2 += x * x;
        b2 += y * y;
        /* 0x477D12..67 projects d0 onto d1 - d0, where each d is
         * visual minus endpoint. Both signs reverse in our coordinates. */
        dot += x * (y - x);
    }
    if (!b2) return 1;
    width = width ? width * 3 / 2 : 1;
    if (reach - width > radius + extra) return 0;
    if (b2 < outer || a2 < outer) {
        distance = b2 < outer ? b2 : a2;
        if (distance < inner) return 1;
    } else {
        int64_t along = dot / width;
        if (along < 0) return 0;
        distance = a2 - along * along;
        if (distance > outer) return 0;
        if (distance <= inner) return 1;
    }
    if (!model) return 0;
    ow_col_mat3_mul_vec(mat, a, local_a);
    ow_col_mat3_mul_vec(mat, b, local_b);
    return ow_col_hierarchy_raycast(model, local_a, local_b, 1, &hit);
}

int ow_proj_actor_segment_hit(const int32_t p0[3],
                              const int32_t p1[3],
                              int32_t proj_rad,
                              const int32_t actor_pos[3],
                              int32_t actor_rad)
{
    int64_t r = (actor_rad > 0) ? (int64_t)actor_rad : (int64_t)OW_PROJ_PLAYER_HIT_RADIUS;
    int64_t rad = (proj_rad > 0) ? (int64_t)proj_rad : 0;
    int64_t outer_r  = r + rad;
    int64_t outer_sq = outer_r * outer_r;
    int64_t dx0, dy0, dz0, dx1, dy1, dz1;
    int64_t adx, ady, adz, seg_len;
    int64_t d0_sq, d1_sq;

    if (p0 == NULL || p1 == NULL || actor_pos == NULL) return 0;

    /* Endpoint proximity check (0x477AA0 line 20132) */
    if (rad > 0 && ow_proj_dist_approx(p1, actor_pos) <= proj_rad) {
        return 1;
    }

    dx0 = (int64_t)actor_pos[0] - (int64_t)p0[0];
    dy0 = (int64_t)actor_pos[1] - (int64_t)p0[1];
    dz0 = (int64_t)actor_pos[2] - (int64_t)p0[2];
    dx1 = (int64_t)actor_pos[0] - (int64_t)p1[0];
    dy1 = (int64_t)actor_pos[1] - (int64_t)p1[1];
    dz1 = (int64_t)actor_pos[2] - (int64_t)p1[2];

    adx = (p1[0] > p0[0]) ? ((int64_t)p1[0] - (int64_t)p0[0]) : ((int64_t)p0[0] - (int64_t)p1[0]);
    ady = (p1[1] > p0[1]) ? ((int64_t)p1[1] - (int64_t)p0[1]) : ((int64_t)p0[1] - (int64_t)p1[1]);
    adz = (p1[2] > p0[2]) ? ((int64_t)p1[2] - (int64_t)p0[2]) : ((int64_t)p0[2] - (int64_t)p1[2]);
    seg_len = adx;
    if (ady > seg_len) seg_len = ady;
    if (adz > seg_len) seg_len = adz;
    seg_len = (seg_len * 3) >> 1; /* 0x4A8D28 line 20269 */
    if (seg_len < 1) seg_len = 1;

    /* Chebyshev broadphase reject (0x477AA0 line 20153-20159) */
    {
        int64_t m0 = (dx0 < 0 ? -dx0 : dx0);
        int64_t ay0 = (dy0 < 0 ? -dy0 : dy0);
        int64_t az0 = (dz0 < 0 ? -dz0 : dz0);
        if (ay0 > m0) m0 = ay0;
        if (az0 > m0) m0 = az0;
        if (m0 - seg_len > outer_r) {
            return 0;
        }
    }

    d1_sq = dx1 * dx1 + dy1 * dy1 + dz1 * dz1;
    if (d1_sq < outer_sq) {
        return 1;
    }

    d0_sq = dx0 * dx0 + dy0 * dy0 + dz0 * dz0;
    if (d0_sq < outer_sq) {
        return 1;
    }

    /* Closest point on segment p0 -> p1 (exact swept capsule test) */
    {
        int64_t vx = (int64_t)p1[0] - (int64_t)p0[0];
        int64_t vy = (int64_t)p1[1] - (int64_t)p0[1];
        int64_t vz = (int64_t)p1[2] - (int64_t)p0[2];
        int64_t len_sq = vx * vx + vy * vy + vz * vz;
        int64_t dot;
        if (len_sq <= 0) return 0;
        dot = dx0 * vx + dy0 * vy + dz0 * vz;
        if (dot <= 0 || dot >= len_sq) return 0;
        /* perp_sq = d0_sq - (dot^2 / len_sq) <= outer_sq */
        {
            double d0d = (double)d0_sq;
            double dd  = (double)dot;
            double lsd = (double)len_sq;
            double perp_sq = d0d - (dd * dd) / lsd;
            if (perp_sq <= (double)outer_sq) {
                return 1;
            }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 0x4A8C4C: Swept World Ray Pass (mission.c:19946-19975)
 * --------------------------------------------------------------------------- */

/* 0x4A8C4C calls 0x4EBA08 from the new position back to the old one. */
static int projectile_segment(const ow_dpc_scene *scene, const int32_t prev[3],
                              const int32_t pos[3], ow_proj_world_hit *out)
{
    ow_col_part part = {0};
    ow_col_hit hits[OW_COL_MAX_PROBES] = {0};
    int64_t span = 0;
    int32_t radius;
    int i, k, steps;
    /* The ray part's zero-angle matrix (0x1353850) uses 4095.
     * Positive offsets shrink before conversion to heightfield cells. */
    part.rot[0] = part.rot[4] = part.rot[8] = 4095;
    for (k = 0; k < 3; ++k) {
        int64_t d = (int64_t)prev[k] - pos[k];
        span += d < 0 ? -d : d;
        part.pos[k] = (int32_t)(((int64_t)pos[k] + prev[k]) >> 1);
    }
    steps = (int)(span >> 8);
    if (steps >= (int)OW_COL_MAX_PROBES) steps = (int)OW_COL_MAX_PROBES - 1;
    if (steps < 1) steps = 1;
    part.probe_count = steps + 1;
    for (i = 0; i <= steps; ++i)
        for (k = 0; k < 3; ++k)
            part.probes[i][k] = (int16_t)((int64_t)pos[k] - part.pos[k] +
                                          (((int64_t)prev[k] - pos[k]) / steps) * i);
    radius = ow_proj_dist_approx(pos, part.pos);
    if (radius < 0 || radius > 46340) radius = 46340;
    /* 0x4EB8EC reads the first probe contact, including its inherited
     * object ID. A geometric ray alone can lose this ID on terrain. */
    ow_col_hierarchy_collide(scene, &part, part.rot, part.pos, radius * radius, hits);
    for (i = 0; i <= steps; ++i) {
        int oid = hits[i].special_id;
        if (!hits[i].hit) continue;
        if ((oid > 2000 && oid < 3000) ||
            oid == 100 || oid == 200 || oid == 300 || oid == 400) return 0;
        if (out) {
            int32_t offset[3];
            /* 0x4EB9DE returns the transformed probe used for the hit. */
            ow_col_mat3_mul_vec_i16(part.rot, part.probes[i], offset);
            out->hit = 1;
            for (k = 0; k < 3; ++k) {
                out->pos[k] = (int32_t)((uint32_t)part.pos[k] + (uint32_t)offset[k]);
                out->normal[k] = hits[i].normal[k];
            }
            out->oid = oid;
            out->sid = hits[i].sub_id;
        }
        return 1;
    }
    return 0;
}

int ow_proj_world_ray_test(const ow_dpc_scene *scene,
                           const ow_ramps_world *ramps,
                           const int32_t p0[3],
                           const int32_t p1[3],
                           ow_proj_world_hit *out)
{
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (p0 == NULL || p1 == NULL) return 0;
    if (p0[0] == p1[0] && p0[1] == p1[1] && p0[2] == p1[2]) return 0;

    if (scene && scene->raw_data)
        return projectile_segment(scene, p0, p1, out);

    /* Fallback for synthetic unit tests with scene->raw_data == NULL */
    {
        double dx = (double)((int64_t)p1[0] - (int64_t)p0[0]);
        double dy = (double)((int64_t)p1[1] - (int64_t)p0[1]);
        double dz = (double)((int64_t)p1[2] - (int64_t)p0[2]);
        double seg_len = sqrt(dx * dx + dy * dy + dz * dz);
        if (seg_len > 0.5 && isfinite(seg_len)) {
            float ray_max = (seg_len > 1e7) ? 1e7f : (float)seg_len;
            ow_ray_hit rh = ow_raycast_world(
                scene, ramps,
                (float)p0[0], (float)p0[1], (float)p0[2],
                (float)(dx / seg_len), (float)(dy / seg_len), (float)(dz / seg_len),
                ray_max);
            if (rh.hit) {
                if (out != NULL) {
                    out->hit       = 1;
                    out->pos[0]    = p_d_to_i32((double)rh.pos[0] + (rh.pos[0] >= 0.0f ? 0.5 : -0.5));
                    out->pos[1]    = p_d_to_i32((double)rh.pos[1] + (rh.pos[1] >= 0.0f ? 0.5 : -0.5));
                    out->pos[2]    = p_d_to_i32((double)rh.pos[2] + (rh.pos[2] >= 0.0f ? 0.5 : -0.5));
                    out->normal[0] = p_d_to_i32((double)rh.normal[0] * 4096.0);
                    out->normal[1] = p_d_to_i32((double)rh.normal[1] * 4096.0);
                    out->normal[2] = p_d_to_i32((double)rh.normal[2] * 4096.0);
                    out->oid       = (rh.kind == OW_RAY_HIT_DESTRUCTIBLE) ? (int32_t)rh.special_id : 0;
                    out->sid       = 0;
                }
                return 1;
            }
        }
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * 0x4A8D28: Exact Ground Bounce Math (mission.c:20426-20466)
 * --------------------------------------------------------------------------- */

int ow_proj_ground_bounce(int32_t pos[3],
                          float vel[3],
                          int32_t ground_z,
                          int is_outball,
                          int is_ecm,
                          int *out_stopped)
{
    static const float k02 = 0.2f; /* exact 0x3E4CCCCD from 0x4A8D28 */
    float vx, vy, vz, nvx, nvy, nvz;
    int32_t nz;

    if (out_stopped != NULL) *out_stopped = 0;
    if (pos == NULL || vel == NULL) return 1;

    vx = p_clampf(vel[0], -100000.0f, 100000.0f);
    vy = p_clampf(vel[1], -100000.0f, 100000.0f);
    vz = p_clampf(vel[2], -100000.0f, 100000.0f);

    nvx = (float)((vx * 4.0f) * k02);
    nvy = (float)((vy * 4.0f) * k02);
    nvz = (float)((-(vz * 3.0f)) * 0.25f);

    vel[0] = nvx;
    vel[1] = nvy;
    vel[2] = nvz;

    /* Exact 0x4A8D28 line 20441: nz = gz + ((gz - pos[2]) * 5) / 6 */
    {
        int64_t pen = (int64_t)ground_z - (int64_t)pos[2];
        if (pen < 0) pen = 0;
        nz = (int32_t)((int64_t)ground_z + (pen * 5) / 6);
        if (nz <= ground_z) nz = ground_z + 1;
        pos[2] = nz;
    }

    if (is_outball && nvz < 2.0f) {
        vel[0] = 0.0f;
        vel[1] = 0.0f;
        vel[2] = 0.0f;
        if (out_stopped != NULL) *out_stopped = 1;
        return 0;
    }
    if (is_ecm) {
        if (nvz < 1.0f) {
            vel[0] = 0.0f;
            vel[1] = 0.0f;
            vel[2] = 0.0f;
            if (out_stopped != NULL) *out_stopped = 1;
        }
        return 0;
    }
    /* Grenades/cluster detonate once bounce nvz < 1.0f (0x3F800000, mission.c:20465) */
    return (nvz >= 1.0f) ? 0 : 1;
}

/* ---------------------------------------------------------------------------
 * 0x4AB374: Chebyshev Splash Radius + World LOS Check (mission.c:20793-20815)
 * --------------------------------------------------------------------------- */

int ow_proj_splash_can_hit(const ow_dpc_scene *scene,
                           const int32_t exp_pos[3],
                           const int32_t actor_pos[3],
                           int32_t splash_rad,
                           int32_t actor_rad,
                           int is_mine_explosion)
{
    int64_t dx, dy, dz, md;
    int32_t los_src[3];

    if (exp_pos == NULL || actor_pos == NULL || splash_rad <= 0) return 0;

    dx = (int64_t)actor_pos[0] - (int64_t)exp_pos[0];
    dy = (int64_t)actor_pos[1] - (int64_t)exp_pos[1];
    dz = (int64_t)actor_pos[2] - (int64_t)exp_pos[2];
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    if (dz < 0) dz = -dz;
    md = (dx >= dy) ? dx : dy;
    if (dz > md) md = dz;
    if (md > (int64_t)actor_rad + (int64_t)splash_rad) {
        return 0;
    }

    los_src[0] = exp_pos[0];
    los_src[1] = exp_pos[1];
    los_src[2] = is_mine_explosion ? p_wadd(exp_pos[2], 0x20) : exp_pos[2];

    /* Retail 0x4AB374 line 20813: world ray from actor to explosion center;
     * if occluded by solid geometry, splash does NOT pass through walls! */
    if (scene != NULL && scene->raw_data != NULL) {
        ow_col_ray_result ray;
        if (ow_col_hierarchy_raycast(scene, actor_pos, los_src, 0, &ray) != 0) {
            return 0;
        }
    }
    return 1;
}
