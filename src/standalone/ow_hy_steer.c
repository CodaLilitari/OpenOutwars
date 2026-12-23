/* OpenOutwars: the Hydran ground actors' steering object (ow_hy_steer.h). */
#include "ow_hy_steer.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_hy_rules.h"
#include "ow_proj_core.h"
#include "ow_unit_setup.h"

#include <string.h>

/* 32-bit arithmetic as the original's */
static int32_t st_add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t st_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t st_mul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
static int32_t st_abs(int32_t v) { return (v < 0) ? (int32_t)(0u - (uint32_t)v) : v; }

static int32_t st_rand(const ow_hy_steer_env *env)
{
    if (env->draws != NULL)
        (*env->draws)++;
    return ow_unit_rand(env->seed);
}

/* rand_bit_half (0x410060): one draw, 1 when rand() % 0x1000 >= 0x800 */
static int32_t st_sign(const ow_hy_steer_env *env)
{
    return (st_rand(env) % 0x1000 >= 0x800) ? 1 : -1;
}

/* the distance of two points on the ground plane (z taken as 0) */
static int32_t st_dist2d(const int32_t a[3], const int32_t b[3])
{
    int32_t p[3], q[3];
    p[0] = a[0];
    p[1] = a[1];
    p[2] = 0;
    q[0] = b[0];
    q[1] = b[1];
    q[2] = 0;
    return ow_proj_dist_approx(p, q);
}

void ow_hy_steer_init(ow_hy_steer *s, int32_t margin)
{
    if (s == NULL)
        return;
    memset(s, 0, sizeof *s);
    /* the constructor (0x417FE8), then the vtable's init (0x418138) */
    s->probe = 0x3C0;
    s->probe_base = 0x3C0;
    s->state = 2;
    s->avoid_step = 0xAA;
    s->side = 1;
    s->f6c = 0x7FFF;
    s->f70 = 0x400;
    s->stuck = 1;
    s->margin = margin;
}

void ow_hy_steer_reset(ow_hy_steer *s)
{
    if (s == NULL)
        return;
    s->heading[0] = s->heading[1] = s->heading[2] = 0;
    s->point[0] = s->point[1] = s->point[2] = 0;
    s->avoid = 0;
    s->state = 2;
    s->avoid_step = 0xAA;
    s->side = 1;
    s->mode = 0;
    s->frames = 0;
    s->duration = 0;
    s->wander[0] = s->wander[1] = s->wander[2] = 0;
    s->probe = s->probe_base;
    s->active = 0;
}

void ow_hy_steer_set_mode(ow_hy_steer *s, int8_t mode)
{
    if (s == NULL || s->mode == mode)
        return;
    s->frames = 0;
    s->duration = 1;
    s->mode = mode;
}

const int16_t *ow_hy_steer_heading(ow_hy_steer *s, const int32_t pos[3])
{
    if (st_dist2d(pos, s->point) <= 0x80)
        s->heading[0] = s->heading[1] = s->heading[2] = -1;
    return s->heading;
}

/* A wander point off the last obstacle: back along its normal by r */
static void st_back_off(ow_hy_steer *s, const int32_t pos[3], int32_t r)
{
    s->wander[0] = st_add(pos[0], st_mul(-s->normal[0], r) >> 12);
    s->wander[1] = st_add(pos[1], st_mul(-s->normal[1], r) >> 12);
    s->wander[2] = pos[2];
}

/* The length of mode 3's step: ((rand() % 50) << 5) + 0x640, kept when no
 * longer than the probe's base length, else drawn again */
static int32_t st_mode3_step(ow_hy_steer *s, const ow_hy_steer_env *env)
{
    int32_t r = ((st_rand(env) % 50) << 5) + 0x640;
    if (r <= s->probe_base)
        return s->probe_base;
    return ((st_rand(env) % 50) << 5) + 0x640;
}

/* The next wander's length in frames */
static int32_t st_duration(const ow_hy_steer_env *env, int32_t span, int32_t base)
{
    int32_t r = st_rand(env) % span;
    int32_t dt = (int32_t)(int16_t)env->dt_ticks;
    if (dt == 0)
        dt = 1;
    return (r + base) / dt;
}

void ow_hy_steer_tick(ow_hy_steer *s, ow_hy_actor *a, const int32_t *target,
                      const ow_hy_steer_env *env)
{
    int32_t aim[3], dvec[3], m[9], l[3], n[3], p[3], q[3], w[3], end[3], dist;
    const int32_t *pos;
    int32_t ang_a, k, cliff = 0;
    ow_hy_ray ray;

    if (s == NULL || a == NULL || env == NULL || env->seed == NULL || !s->active)
        return;
    pos = a->pos;

    /* 1. is it getting anywhere? Every 100 frames, a target no nearer by
     * more than 0x280 while blocked starts an evasion, longer each time it
     * stays stuck in the same place */
    if (s->mode != 1 && target != NULL) {
        if (s->since_check > 100) {
            int32_t d = ow_proj_dist_approx(pos, target);
            if (st_abs(st_sub(d, s->last_dist)) <= 0x280 && s->state != 0) {
                s->evading = 1;
                s->evade_frame = 0;
                if (ow_proj_dist_approx(s->last_pos, pos) <= 0x640) {
                    s->stuck++;
                    if (s->stuck >= 10)
                        s->stuck = 10;
                } else {
                    s->stuck = 1;
                }
                for (k = 0; k < 3; k++)
                    s->last_pos[k] = pos[k];
                s->f6c = d;
                s->evade_frames = 50 * s->stuck;
            }
            s->since_check = 0;
            s->last_dist = d;
        } else {
            s->since_check++;
        }
    }
    /* 2. the evasion counts down */
    if (s->evading) {
        if (s->evade_frames < s->evade_frame) {
            s->evade_frame = 0;
            s->evade_frames = 0;
            s->evading = 0;
        } else {
            s->f70 = (int32_t)((uint32_t)st_sub(s->evade_frames, s->evade_frame) << 10) /
                     s->evade_frames;
            s->evade_frame++;
        }
    }

    /* 3. where to go */
    if (s->evading) {
        int32_t local[3];
        local[0] = (s->side == 1) ? -0xC80 : 0xC80;
        local[1] = 0;
        local[2] = 0;
        ow_col_angles_to_matrix(a->ang, m);
        ow_col_mat3_mul_vec_t(m, local, w);
        for (k = 0; k < 3; k++)
            s->wander[k] = st_add(pos[k], w[k]);
        for (k = 0; k < 3; k++)
            aim[k] = s->wander[k];
    } else if (s->mode == 1 || s->mode == 2 || s->mode == 3) {
        int32_t near = (s->mode == 2) ? 0x140 : 0x280;
        if (s->duration <= s->frames || st_dist2d(pos, s->wander) <= near) {
            if (s->mode == 1) {
                if (s->state != 2) {
                    int32_t r = st_rand(env) % 400;
                    r = st_mul(r, st_sign(env));
                    s->wander[0] = st_add((int32_t)((uint32_t)r << 5), pos[0]);
                    r = st_rand(env) % 400;
                    r = st_mul(r, st_sign(env));
                    s->wander[2] = 0;
                    s->wander[1] = st_add((int32_t)((uint32_t)r << 5), pos[1]);
                } else {
                    st_back_off(s, pos, ((st_rand(env) % 100) << 5) + 0xC80);
                }
                s->frames = 0;
                s->duration = st_duration(env, 200, 300);
            } else if (s->mode == 2 && target != NULL) {
                if (s->state != 2) {
                    int32_t r = st_rand(env) % 30;
                    r = st_mul(r, st_sign(env));
                    s->wander[0] = st_add((int32_t)((uint32_t)r << 5), target[0]);
                    r = st_rand(env) % 30;
                    r = st_mul(r, st_sign(env));
                    s->wander[1] = st_add((int32_t)((uint32_t)r << 5), target[1]);
                    s->wander[2] = target[2];
                } else {
                    st_back_off(s, pos, ((st_rand(env) % 50) << 5) + 0x640);
                }
                s->frames = 0;
                s->duration = st_duration(env, 100, 200);
            } else if (s->mode == 3 && target != NULL) {
                if (s->state != 2) {
                    int32_t d[3], local[3], m2[9];
                    int16_t ang[3];
                    int32_t yo;
                    for (k = 0; k < 3; k++)
                        d[k] = st_sub(pos[k], target[k]);
                    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(pos, target), ang);
                    yo = (int32_t)((uint32_t)(st_rand(env) % 80) << 12) / 360;
                    yo = st_mul(yo, st_sign(env));
                    ang[0] = 0;
                    ang[1] = 0;
                    ang[2] = (int16_t)st_add(ang[2], yo);
                    ow_col_angles_to_matrix(ang, m2);
                    local[0] = 0;
                    local[1] = st_mode3_step(s, env);
                    local[2] = 0;
                    ow_col_mat3_mul_vec_t(m2, local, w);
                    s->wander[0] = st_add(pos[0], w[0]);
                    s->wander[1] = st_add(pos[1], w[1]);
                    s->wander[2] = pos[2];
                } else {
                    st_back_off(s, pos, st_mode3_step(s, env));
                }
                s->frames = 0;
                s->duration = st_duration(env, 100, 200);
            }
        }
        s->frames++;
        for (k = 0; k < 3; k++)
            aim[k] = s->wander[k];
    } else {
        if (target == NULL)
            return;
        for (k = 0; k < 3; k++)
            aim[k] = target[k];
    }
    if (target == NULL && s->mode != 1 && !s->evading)
        return; /* modes 2 and 3 need a target in the original as well */

    /* 4. the probe: toward the aim, the probe's length long, turned aside by
     * side * avoid, in the ground plane of the body */
    for (k = 0; k < 3; k++)
        dvec[k] = st_sub(aim[k], pos[k]);
    dist = ow_proj_dist_approx(pos, aim);
    if (dist <= s->probe)
        s->probe = dist;
    if (dist >= 0x7D00) {
        for (k = 0; k < 3; k++)
            dvec[k] >>= 3;
    }
    ow_col_angles_to_matrix(a->ang, m);
    ow_col_mat3_mul_vec(m, dvec, l);
    l[2] = 0;
    ow_hy_vec3_normalize(l, n);
    p[0] = st_mul(n[0], s->probe) >> 12;
    p[1] = st_mul(n[1], s->probe) >> 12;
    p[2] = 0;
    ang_a = st_mul((int32_t)s->side, s->avoid);
    if (ang_a != 0) {
        int32_t sn = ow_col_sin_4c51c4(ang_a), cs = ow_col_cos_4c5230(ang_a);
        q[0] = st_add(st_mul(cs, p[0]), st_mul(p[1], sn)) >> 12;
        q[1] = st_add(st_mul(sn, -p[0]), st_mul(p[1], cs)) >> 12;
    } else {
        q[0] = p[0];
        q[1] = p[1];
    }
    q[2] = 0;
    ow_col_mat3_mul_vec_t(m, q, w);
    for (k = 0; k < 3; k++)
        end[k] = st_add(pos[k], w[k]);

    memset(&ray, 0, sizeof ray);
    if (env->ray != NULL)
        env->ray(env->ray_user, pos, end, s->margin, &ray);
    if ((ray.flags & 1u) == 0u && ow_proj_dist_approx(a->body.saved_pos, pos) <= 0xC80 &&
        env->ground != NULL) {
        /* nothing in the way: does the ground fall away at the probe's end,
         * or rise there too steeply to climb? */
        ow_hy_ground g;
        int32_t lim;
        memset(&g, 0, sizeof g);
        env->ground(env->ground_user, end, 5, 0x14, &g);
        lim = g.heightfield ? -0x400 : -0x60E;
        if (st_sub(pos[2], g.z) >= 0x2580 || (int32_t)g.n[2] > lim)
            cliff = 1;
        /* This ray writes its answer over the probe's (0x418E9E reads that one
         * again), so that a slope at the probe's end is an obstacle. */
        if (!g.terrain && g.z != OW_COL_NO_GROUND_Z) {
            ray.flags = g.heightfield ? 5u : 1u;
            for (k = 0; k < 3; k++)
                ray.normal[k] = g.n[k];
        }
    }

    if ((ray.flags & 1u) != 0u &&
        ((((ray.flags & 4u) == 0u) && ray.normal[2] > -0xC00) ||
         (((ray.flags & 4u) != 0u) && ray.normal[2] > -0x400))) {
        /* an obstacle: turn the probe further aside, to the side away from
         * it, and remember the obstacle's normal */
        int32_t ld[3];
        a->body.mode = 0;
        s->avoid = st_add(s->avoid, s->avoid_step);
        if (s->avoid >= 0x1000) {
            s->avoid = 0;
            s->avoid_step >>= 1;
            if (s->avoid_step < 0xB)
                s->avoid_step = 0xB;
        }
        for (k = 0; k < 3; k++)
            s->normal[k] = ray.normal[k];
        s->state = 2;
        ow_col_mat3_mul_vec(m, dvec, ld);
        if (s->avoid == 0) {
            int32_t cross = st_sub(st_mul(dvec[0], s->normal[1]), st_mul(dvec[1], s->normal[0]));
            s->side = (cross > 0) ? -1 : 1;
        } else {
            s->side = (ld[0] >= 0) ? -1 : 1;
        }
        return;
    }
    if (cliff) {
        /* the edge of a drop: the same, with a longer probe once the turns
         * have grown small */
        int32_t ld[3];
        a->body.mode = 0;
        s->avoid = st_add(s->avoid, s->avoid_step);
        if (s->avoid >= 0x1000) {
            s->avoid = 0;
            s->avoid_step >>= 1;
            if (s->avoid_step < 0xB) {
                s->avoid_step = 0xB;
                if (s->probe < 0x1E0)
                    s->probe = 0x1E0;
            }
        }
        s->state = 2;
        ow_col_mat3_mul_vec(m, dvec, ld);
        s->side = (ld[0] < 0) ? 1 : -1;
        ow_hy_vec3_normalize(dvec, s->normal);
        return;
    }
    /* clear: steer along the probe */
    s->avoid = 0;
    s->probe = s->probe_base;
    s->avoid_step = 0xAA;
    s->state = 0;
    {
        int32_t dp[3];
        int16_t ang[3];
        for (k = 0; k < 3; k++)
            dp[k] = st_sub(end[k], pos[k]);
        ow_hy_vec3_to_angles(dp, ow_proj_dist_approx(end, pos), ang);
        ow_body_angles_wrap_i16(ang);
        for (k = 0; k < 3; k++) {
            s->heading[k] = ang[k];
            s->point[k] = end[k];
        }
    }
}
