/* The steering of all who fly (0x419248, GOG 1.0). */
#include "ow_fly_steer.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_proj_core.h"
#include "ow_unit_setup.h"

#include <string.h>

static int32_t fly_add(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t fly_rand(uint32_t *seed, int32_t *draws)
{
    if (draws)
        *draws = fly_add(*draws, 1);
    return ow_unit_rand(seed);
}

/* 0x410060 consumes a separate draw after each magnitude. */
static int32_t fly_sign(uint32_t *seed, int32_t *draws)
{
    return (fly_rand(seed, draws) & 0x800) ? 1 : -1;
}

void ow_fly_steer_init(ow_hy_steer *s)
{
    if (!s)
        return;
    /* 0x419230 initializes the base, side and pitch offset. The flyer
     * sets the probe at 0x432DAE and the assassin's width at 0x432475. */
    ow_hy_steer_init(s, 0xE0);
    s->probe = s->probe_base = 0x1900;
}

static int32_t fly_direction(const int32_t from[3], const int32_t to[3],
                             int16_t ang[3])
{
    int32_t delta[3], dist = ow_proj_dist_approx(from, to);
    int k;
    for (k = 0; k < 3; k++)
        delta[k] = (int32_t)((uint32_t)to[k] - (uint32_t)from[k]);
    ow_hy_vec3_to_angles(delta, dist, ang);
    return dist;
}

static void fly_project(const int32_t pos[3], const int16_t ang[3],
                        int32_t dist, int32_t end[3])
{
    int32_t local[3] = {0, dist, 0}, mat[9], step[3];
    int k;
    ow_col_angles_to_matrix(ang, mat);
    ow_col_mat3_mul_vec_t(mat, local, step);
    for (k = 0; k < 3; k++)
        end[k] = fly_add(pos[k], step[k]);
}

/* 0x419271..0x4194BB. Modes 1 and 2 choose a duration, then three
 * independent signed offsets around the actor or the target. */
static void fly_wander(ow_hy_steer *s, const int32_t center[3], int32_t dt,
                       uint32_t *seed, int32_t *draws)
{
    int around_actor = s->mode == 1;
    int k;
    s->duration = (150 + fly_rand(seed, draws) % (around_actor ? 50 : 100)) * dt / 5;
    for (k = 0; k < 3; k++) {
        int32_t offset = fly_rand(seed, draws);
        if (k == 2)
            offset %= (around_actor ? 30 : 20);
        else
            offset = around_actor ? 150 + offset % 150 : offset % 300;
        s->wander[k] = fly_add(center[k], offset * 32 * fly_sign(seed, draws));
    }
}

/* 0x4194E7. Mode 3 takes the bearing away from the target, reverses
 * pitch, and offsets yaw by up to 39 degrees before choosing a range. */
static void fly_away(ow_hy_steer *s, const int32_t pos[3], const int32_t target[3],
                     int32_t dt, uint32_t *seed, int32_t *draws)
{
    int16_t ang[3];
    int32_t turn, range;
    fly_direction(target, pos, ang);
    turn = (fly_rand(seed, draws) % 40) * 4096 / 360;
    ang[0] = (int16_t)-ang[0];
    ang[2] = (int16_t)(ang[2] + turn * fly_sign(seed, draws));
    ow_body_angles_wrap_i16(ang);
    if (ang[0] < -227) ang[0] = -227;
    if (ang[0] > 227) ang[0] = 227;
    range = 0x2580 + (fly_rand(seed, draws) % 50) * 32;
    fly_project(pos, ang, range, s->wander);
    s->duration = (150 + fly_rand(seed, draws) % 100) / (dt ? dt : 1);
}

/* 0x4198AC. Retain the last clear heading and the shortened probe.
 * Increase the yaw offset and climb on the next attempt. */
static void fly_blocked(ow_hy_steer *s, const int32_t pos[3], int16_t yaw,
                        const int32_t hit[3])
{
    int16_t ang[3], diff;
    s->avoid = fly_add(s->avoid, s->avoid_step);
    if (s->avoid >= 4096) {
        s->avoid = 0;
        s->avoid_step >>= 1;
        if (s->avoid_step < 11)
            s->avoid_step = 11;
    }
    s->pitch_offset = 113;
    s->state = 2;
    fly_direction(pos, hit, ang);
    diff = ow_body_angle_wrap_16((int32_t)ang[2] - yaw);
    if (diff == 0)
        s->side = (int8_t)-s->side;
    else
        s->side = diff < 0 ? 1 : -1;
}

void ow_fly_steer_tick(ow_hy_steer *s, const int32_t pos[3], int16_t yaw,
                       const int32_t *target, const ow_hy_world *w,
                       uint32_t *seed, int32_t *draws)
{
    const int32_t *aim = target;
    int16_t ang[3];
    int32_t dist, end[3];
    ow_hy_ray ray;

    if (!s || !pos || !w || !seed || !s->active)
        return;

    if (s->mode >= 1 && s->mode <= 3) {
        /* The mode setter leaves the old point in place for one frame
         * unless the actor is already within this mode's arrival radius. */
        int32_t radius = s->mode == 1 ? 960 : (s->mode == 2 ? 3200 : 640);
        if (s->frames >= s->duration || ow_proj_dist_approx(pos, s->wander) <= radius) {
            int32_t dt = (int16_t)w->dt_ticks;
            if (!target && s->mode != 1)
                return;
            s->frames = 0;
            if (s->mode == 3)
                fly_away(s, pos, target, dt, seed, draws);
            else
                fly_wander(s, s->mode == 1 ? pos : target, dt, seed, draws);
        }
        s->frames = fly_add(s->frames, 1);
        aim = s->wander;
    }

    /* 0x41973C. An existing wander still ages when the target is gone. */
    if (!target && s->mode != 1)
        return;

    /* 0x419751. Turn and pitch the full 3D direction, then cast the
     * widened probe. Only the upward pitch has a limit. */
    dist = fly_direction(pos, aim, ang);
    if (dist < s->probe)
        s->probe = dist;
    ang[2] = (int16_t)(ang[2] + s->side * (int16_t)s->avoid);
    ang[0] = (int16_t)(ang[0] - (int16_t)s->pitch_offset);
    ow_body_angles_wrap_i16(ang);
    if (ang[0] < -682)
        ang[0] = -682;
    fly_project(pos, ang, s->probe, end);

    memset(&ray, 0, sizeof ray);
    if (w->probe)
        w->probe(w->probe_user, pos, end, s->margin, &ray);
    if ((ray.flags & 1u) && (!(ray.flags & 4u) || ray.normal[2] > -1024)) {
        fly_blocked(s, pos, yaw, ray.pos);
        return;
    }

    /* 0x4199B5. The successful probe becomes the next order's heading. */
    s->avoid = s->pitch_offset = 0;
    s->side = 1;
    s->probe = s->probe_base;
    s->avoid_step = 170;
    s->state = 0;
    memcpy(s->heading, ang, sizeof ang);
    memcpy(s->point, end, sizeof end);
}
