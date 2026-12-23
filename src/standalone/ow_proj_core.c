/* OpenOutwars: the projectiles, and what the weapons share. See the header. */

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
 * Making a shot: weapon_launch (0x475628, 0x475418) and projectile_create
 * (0x4AA084)
 * --------------------------------------------------------------------------- */

#define SHOT(form, look)            {OW_PROJ_FORM_##form, OW_PROJ_LOOK_##look, 0, 0, 0}
#define MISSILE(turn, wobble, bolt) {OW_PROJ_FORM_MISSILE, OW_PROJ_LOOK_SOLID, bolt, turn, wobble}

/* By weapon: the jump table 0x4A9FDC, and for the missiles the two switches
 * at 0x4AA47C and 0x4AA499 */
static const ow_proj_kind k_kinds[OW_PROJ_BOMBLET + 1] = {
    [0]  = SHOT(STRAIGHT, BULLET),  [1]  = SHOT(STRAIGHT, BULLET),
    [2]  = SHOT(LOBBED, SOLID),     [3]  = MISSILE(0x21C, 0, 0),
    [4]  = SHOT(PELLETS, BULLET),   [5]  = MISSILE(0, 0, 0),
    [6]  = SHOT(MINE, SOLID),       [7]  = SHOT(MINE, SOLID),
    [8]  = SHOT(MINE, SOLID),       [9]  = SHOT(MINE, SOLID),
    [10] = SHOT(LOBBED, SOLID),     [11] = SHOT(LOBBED, SOLID),
    [12] = MISSILE(0x168, 0, 0),    [13] = MISSILE(0x1E0, 0xE10, 0),
    [16] = SHOT(STRAIGHT, BEAM),    [17] = SHOT(STRAIGHT, BULLET),
    [18] = SHOT(LOBBED, SOLID),     [19] = SHOT(LOBBED, SOLID),
    [20] = SHOT(STRAIGHT, BULLET),  [21] = SHOT(STRAIGHT, BULLET),
    [22] = SHOT(SEEKERS, BULLET),   [23] = MISSILE(0x1A4, 0, 0),
    [24] = SHOT(STRAIGHT, BEAM),    [25] = MISSILE(0x12C, 0, 0),
    [26] = MISSILE(0, 0, 0),        [27] = SHOT(SHELL, SOLID),
    [28] = MISSILE(0x1A4, 0, 0),    [29] = SHOT(SHELL, SOLID),
    [30] = SHOT(PELLETS, BULLET),   [31] = SHOT(LOBBED, SOLID),
    [32] = SHOT(STRAIGHT, BULLET),  [33] = MISSILE(0x21C, 0, 0),
    [34] = MISSILE(0x12C, 0x780, 1),
    [35] = {OW_PROJ_FORM_STRAIGHT, OW_PROJ_LOOK_BEAM, 2, 0, 0},
    [36] = SHOT(STRAIGHT, BEAM),    [37] = SHOT(STRAIGHT, BEAM),
    [38] = SHOT(LOBBED, SOLID),     [39] = SHOT(STRAIGHT, BEAM),
    [40] = SHOT(LOBBED, SOLID),
    /* launched, it would be lobbed like 40; 0x4AD57C makes it a bullet's look */
    [OW_PROJ_BOMBLET] = SHOT(SHELL, BULLET)
};

#undef SHOT
#undef MISSILE

const ow_proj_kind *ow_proj_kind_of(int weapon)
{
    return (weapon >= 0 && weapon <= OW_PROJ_BOMBLET) ? &k_kinds[weapon] : NULL;
}

int32_t ow_proj_mover_of(const ow_proj_kind *kind)
{
    switch (kind != NULL ? kind->form : OW_PROJ_FORM_NONE) {
    case OW_PROJ_FORM_NONE:
        return OW_PROJ_MOVER_NONE;
    case OW_PROJ_FORM_MISSILE:
        return OW_PROJ_MOVER_MISSILE;
    case OW_PROJ_FORM_SEEKERS:
        return OW_PROJ_MOVER_SEEKER;
    case OW_PROJ_FORM_MINE:
        return OW_PROJ_MOVER_MINE;
    default:
        return OW_PROJ_MOVER_LINEAR;
    }
}

int ow_proj_actor_aims(int weapon)
{
    switch (weapon) {
    case 22:
    case 23:
    case 25:
    case 28:
    case 33:
    case 34:
        return 1;
    default:
        return 0;
    }
}

void ow_proj_leave(const int32_t pos[3], const int32_t mat[9], const int32_t muzzle[3],
                   const int32_t vel[3], int32_t scale, int32_t from[3], int32_t carry[3])
{
    int32_t v[3];
    int k;
    ow_col_mat3_mul_vec_t(mat, muzzle, from);
    for (k = 0; k < 3; k++) {
        from[k] = p_wadd(from[k], pos[k]);
        v[k] = (int32_t)((uint32_t)vel[k] * (uint32_t)scale) / 16;
    }
    ow_col_mat3_mul_vec_t(mat, v, carry);
}

/* What ang points along, as long as length */
static void p_ahead(const int16_t ang[3], int32_t length, int32_t out[3])
{
    const int32_t ahead[3] = {0, length, 0};
    int32_t mat[9];
    ow_col_angles_to_matrix(ang, mat);
    ow_col_mat3_mul_vec_t(mat, ahead, out);
}

void ow_proj_start(ow_proj_motion *m, int weapon, int32_t speed, const int16_t ang[3],
                   const int32_t carry[3], ow_proj_rand15_fn rng, void *user)
{
    const ow_proj_kind *kind = ow_proj_kind_of(weapon);
    int32_t v[3] = {0, 0, 0};
    int k;

    memset(m, 0, sizeof *m);
    if (kind == NULL)
        return;
    for (k = 0; k < 3; k++)
        m->ang[k] = ang[k];
    m->mover = ow_proj_mover_of(kind);
    switch (kind->form) {
    case OW_PROJ_FORM_PELLETS: /* 0x4AC043 */
        m->ang[0] = (int16_t)(ang[0] + (p_rand15(rng, user) & 31) - 21);
        m->ang[2] = (int16_t)(ang[2] + (p_rand15(rng, user) & 63) - 32);
        break;
    case OW_PROJ_FORM_LOBBED: /* 0x4AC87A */
        m->ang[0] = (int16_t)(ang[0] - 0x80);
        m->falls = 1;
        break;
    case OW_PROJ_FORM_SHELL:
        m->falls = 1;
        break;
    case OW_PROJ_FORM_MISSILE: /* 0x4AA165, 0x4AA5DE */
        m->top_speed = speed;
        m->speed = speed / 2;
        m->accel = speed / 3;
        m->turn = kind->turn;
        m->wobble = kind->wobble;
        if (weapon == 13) { /* 0x4AA2ED */
            m->ang[0] = (int16_t)(ang[0] - 0x48 - (p_rand15(rng, user) & 127));
            m->ang[2] = (int16_t)(ang[2] + (p_rand15(rng, user) & 255) - 0x80);
        }
        break;
    case OW_PROJ_FORM_SEEKERS: /* 0x4AC17C, 0x48FEE8 */
        m->speed = speed;
        m->ang[2] = (int16_t)(ang[2] + (p_rand15(rng, user) & 255) - 0x80);
        for (k = 0; k < 3; k++)
            m->spin[k] = (int16_t)((p_rand15(rng, user) & 127) - 64);
        break;
    case OW_PROJ_FORM_MINE: /* 0x4AAB5A */
        speed = 0;
        break;
    default:
        break;
    }
    p_ahead(m->ang, m->mover == OW_PROJ_MOVER_MISSILE ? m->speed : speed, v);
    for (k = 0; k < 3; k++) {
        m->vel[k] = (float)v[k];
        if (m->falls || m->mover == OW_PROJ_MOVER_MINE)
            m->vel[k] = (float)((double)m->vel[k] + (double)carry[k]);
    }
}

/* ---------------------------------------------------------------------------
 * The movers
 * --------------------------------------------------------------------------- */

static float p_pull(float vz, float dt)
{
    return (float)((double)vz - (double)OW_PROJ_GRAVITY * (double)dt);
}

/* 0x41E59C */
static void fly_straight(ow_proj_motion *m, int32_t pos[3], float dt)
{
    int k;
    if (m->falls)
        m->vel[2] = p_pull(m->vel[2], dt);
    for (k = 0; k < 3; k++)
        pos[k] = p_d_to_i32((double)m->vel[k] * (double)dt + (double)pos[k]);
}

/* 0x451624. It falls no faster than 4096 a second, and the air slows it
 * sideways. */
static void fly_mine(ow_proj_motion *m, int32_t pos[3], float dt)
{
    const double drag = 1.0 - (double)dt * 0.1;
    int k;
    if (m->rests)
        return;
    m->vel[2] = p_pull(m->vel[2], dt);
    if (m->vel[2] < -4096.0f)
        m->vel[2] = -4096.0f;
    for (k = 0; k < 3; k++)
        pos[k] = p_d_to_i32((double)pos[k] + (double)m->vel[k] * (double)dt);
    m->vel[0] = (float)((double)m->vel[0] * drag);
    m->vel[1] = (float)((double)m->vel[1] * drag);
}

/* One angle's part of 0x451770: turn toward to, then stray. */
static int16_t p_steer(const ow_proj_motion *m, int32_t from, int32_t to, float dt,
                       ow_proj_rand15_fn rng, void *user)
{
    const double step = (double)(float)((double)m->turn * (double)dt);
    int32_t a;
    if (from - to > 0x800)
        to += 0x1000;
    if (to - from > 0x800)
        to -= 0x1000;
    if (!((double)p_abs32(from - to) > step))
        a = to;
    else
        a = p_d_to_i32(from < to ? (double)from + step : (double)from - step);
    if (m->wobble > 0) {
        const double w = (double)m->wobble * (double)dt;
        int32_t range = p_d_to_i32(w * 0.5);
        if (range < 1)
            range = 1; /* the original divides by zero here, above 960 frames a second */
        a = p_d_to_i32((double)(p_rand15(rng, user) % range) - w * 0.25 + (double)(int16_t)a);
    }
    if (a >= 0x1000)
        a -= 0x1000;
    if (a < 0)
        a += 0x1000;
    return (int16_t)a;
}

/* 0x451A80, with its steering 0x451770 */
static void fly_missile(ow_proj_motion *m, int32_t pos[3], const int32_t *target, float dt,
                        ow_proj_rand15_fn rng, void *user)
{
    int32_t step[3];
    int k;

    if (target != NULL) {
        int32_t d[3], ax, ay, flat, yaw, pitch;
        for (k = 0; k < 3; k++)
            d[k] = (int32_t)((uint32_t)target[k] - (uint32_t)pos[k]);
        ax = p_abs32(d[0]);
        ay = p_abs32(d[1]);
        flat = ax < ay ? p_wadd(ax >> 1, ay) : p_wadd(ay >> 1, ax);
        yaw = (ow_col_atan2_fixed(d[0], d[1]) + 0x1000) % 0x1000;
        pitch = (0x1000 - ow_col_atan2_fixed(d[2], flat)) % 0x1000;
        if (pitch > 0x400 && pitch < 0xC00)
            pitch = (0x400 - pitch + 0x1000) % 0x1000;
        m->ang[2] = p_steer(m, m->ang[2], yaw, dt, rng, user);
        m->ang[0] = p_steer(m, m->ang[0], pitch, dt, rng, user);
    }
    if (m->speed < m->top_speed) {
        m->speed = p_d_to_i32((double)m->speed + (double)(float)((double)m->accel * (double)dt));
        if (m->speed > m->top_speed)
            m->speed = m->top_speed;
    }
    p_ahead(m->ang, p_d_to_i32((double)m->speed * (double)dt), step);
    for (k = 0; k < 3; k++)
        pos[k] = p_wadd(pos[k], step[k]);
    p_ahead(m->ang, m->speed, step);
    for (k = 0; k < 3; k++)
        m->vel[k] = (float)step[k];
}

/* 0x48FF48. It goes straight for its target, and on top of that three
 * eighths as fast along angles that turn and now and then change their spin. */
static void fly_seeker(ow_proj_motion *m, int32_t pos[3], const int32_t *target, float dt,
                       ow_proj_rand15_fn rng, void *user)
{
    const int32_t step = p_d_to_i32((double)m->speed * (double)dt);
    const int32_t old[3] = {pos[0], pos[1], pos[2]};
    int32_t stray[3];
    int k;

    if (target != NULL) {
        int32_t dist = ow_proj_dist_approx(target, pos);
        if (dist < 2)
            dist = 2;
        for (k = 0; k < 3; k++) {
            int32_t d = (int32_t)((uint32_t)target[k] - (uint32_t)pos[k]);
            pos[k] = p_wadd(pos[k], (int32_t)((uint32_t)d * (uint32_t)step) / dist);
        }
    }
    for (k = 0; k < 3; k++)
        m->ang[k] = (int16_t)p_d_to_i32((double)m->ang[k] +
                                        ((double)m->spin[k] * (double)dt) * 60.0);
    p_ahead(m->ang, (step * 3) >> 3, stray);
    for (k = 0; k < 3; k++)
        pos[k] = p_wadd(pos[k], stray[k]);
    if ((p_rand15(rng, user) & 31) == 0)
        for (k = 0; k < 3; k++)
            m->spin[k] = (int16_t)((p_rand15(rng, user) & 127) - 64);
    for (k = 0; k < 3; k++)
        m->vel[k] = (float)(((double)pos[k] - (double)old[k]) / (double)dt);
}

void ow_proj_fly(ow_proj_motion *m, int32_t pos[3], const int32_t *target, float dt,
                 ow_proj_rand15_fn rng, void *user)
{
    if (!isfinite(dt) || dt <= 0.0f)
        return;
    switch (m->mover) {
    case OW_PROJ_MOVER_LINEAR:
        fly_straight(m, pos, dt);
        break;
    case OW_PROJ_MOVER_MISSILE:
        fly_missile(m, pos, target, dt, rng, user);
        break;
    case OW_PROJ_MOVER_MINE:
        fly_mine(m, pos, dt);
        break;
    case OW_PROJ_MOVER_SEEKER:
        fly_seeker(m, pos, target, dt, rng, user);
        break;
    default:
        break;
    }
}

/* ---------------------------------------------------------------------------
 * Where a shot meets something: the second half of proj_collide_step
 * (0x4A8D28)
 * --------------------------------------------------------------------------- */

int ow_proj_notices(int weapon, int32_t ttl, const ow_proj_party *from, const ow_proj_party *who,
                    int network, int team_game)
{
    const int prox = weapon == 7 || weapon == 8;
    const int friends = from->side == who->side;

    if (weapon == 6 || weapon == 9 || (prox && ttl >= OW_PROJ_MINE_ARMED))
        return 0;
    if (weapon == 19 && ttl < 1800) /* the ball: anybody's to catch after two seconds */
        return 1;
    if (who->place == from->place)
        return 0;
    if (from->type >= 1000)
        return who->type != from->type;
    if (network)
        return !(prox && team_game && friends);
    /* 0x4A8EF7: of his side it spares only the player. His marines it hits,
     * and they notice (0x4A1B54). */
    return !(friends && (who->player || prox));
}

/* Four fifths of a speed, in the original's order of operations */
static float p_slower(float v)
{
    return (v * 4.0f) * 0.2f;
}

int ow_proj_land(ow_proj_motion *m, int weapon, int32_t pos[3], int32_t ground_z)
{
    const ow_proj_kind *kind = ow_proj_kind_of(weapon);
    if (kind != NULL && kind->form == OW_PROJ_FORM_MINE) {
        memset(m->vel, 0, sizeof m->vel); /* 0x451724 */
        m->rests = 1;
        pos[2] = ground_z;
        return 0;
    }
    switch (weapon) {
    case 2:
    case 10:
    case 11:
    case 19:
    case 31:
        m->vel[0] = p_slower(m->vel[0]);
        m->vel[1] = p_slower(m->vel[1]);
        m->vel[2] = -(m->vel[2] * 3.0f) * 0.25f;
        pos[2] = p_wadd(ground_z, (int32_t)(((uint32_t)ground_z - (uint32_t)pos[2]) * 5u) / 6);
        /* once it no longer leaves the ground it goes off, but for the ball */
        return weapon != 19 && !(m->vel[2] >= 1.0f);
    default:
        return 1;
    }
}

int ow_proj_hit_wall(ow_proj_motion *m, int weapon, int32_t pos[3], const int32_t prev[3],
                     int32_t ground_z)
{
    const ow_proj_kind *kind = ow_proj_kind_of(weapon);
    if (kind != NULL && kind->form == OW_PROJ_FORM_MINE) {
        if (ground_z >= pos[2])
            pos[2] = ground_z;
        else
            memcpy(pos, prev, 3 * sizeof *pos);
        m->rests = 1;
        return 0;
    }
    if (weapon != 10 && weapon != 19)
        return 1;
    m->vel[0] = p_slower(-m->vel[0]);
    m->vel[1] = p_slower(-m->vel[1]);
    memcpy(pos, prev, 3 * sizeof *pos);
    return 0;
}

void ow_proj_bounce_off(ow_proj_motion *m, int32_t pos[3], const int32_t prev[3])
{
    m->vel[0] = p_slower(-m->vel[0]);
    m->vel[1] = p_slower(-m->vel[1]);
    m->vel[2] = (float)(p_abs32(p_d_to_i32((double)m->vel[2])) * 4 / 5);
    memcpy(pos, prev, 3 * sizeof *pos);
}

/* ---------------------------------------------------------------------------
 * 0x477AA0: ow_actor_segment_hit (mission.c:20106-20231)
 * --------------------------------------------------------------------------- */

/* 0x477AA0. A rifle has zero projectile radius. Test the end first,
 * then the start, then the projected distance using the collision
 * routine's 1.5 times longest axis. Only the shell needs a model ray. */
int ow_proj_model_contact(const int32_t pos[3], const int32_t mat[9],
                          int32_t bound, int32_t extra, const ow_dpc_scene *model,
                          const ow_col_joint *joint, const ow_model_pose *pose,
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
    return ow_col_model_raycast(model, joint, pose, local_a, local_b, &hit);
}

int ow_proj_actor_segment_hit(const int32_t p0[3],
                              const int32_t p1[3],
                              int32_t proj_rad,
                              const int32_t actor_pos[3],
                              int32_t actor_rad)
{
    int64_t r = (actor_rad > 0) ? (int64_t)actor_rad : (int64_t)OW_PROJ_PLAYER_RADIUS;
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
 * 0x438070: the ground below. Its probe (0x438244) sits 320 units under the
 * shot, and does not know the player's slope limit.
 * --------------------------------------------------------------------------- */

int ow_proj_ground_below(const ow_dpc_scene *scene, const ow_ramps_world *ramps,
                         ow_col_ramp_query *asked, const int32_t pos[3], int32_t *z, ow_col_left *left)
{
    ow_col_part part = {0};
    ow_col_hit hits[OW_COL_MAX_PROBES];
    ow_col_ramp_ground ramp;
    int found = 0;
    if (ramps != NULL && ow_col_ramps_query(ramps, asked, pos, &ramp)) {
        *z = ramp.ground_z;
        found = 1;
    }
    memcpy(part.pos, pos, sizeof part.pos);
    part.rot[0] = part.rot[4] = part.rot[8] = 4096;
    part.probe_count = 1;
    part.probes[0][2] = -320;
    part.left = left;
    ow_col_part_collide_world(scene, &part, part.rot, pos, 1, hits);
    if (hits[0].hit && !hits[0].source_type && hits[0].normal[2] < -0x400) {
        int32_t push[3], mesh;
        ow_col_collide_push_vec(hits, push);
        mesh = p_wadd(p_wadd(pos[2], -320), push[2]);
        if (!found || mesh > *z)
            *z = mesh;
        found = 1;
    }
    return found;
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
    part.ray = 1;
    if (out != NULL) part.left = &out->left;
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

    /* 0x4A8C9E: also for a shot that has not moved. It can lie in the ground. */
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
            if (rh.hit && rh.dist > 0.0f) { /* it may have started on the ground it left */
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
 * 0x4AB374: whom a blast reaches
 * --------------------------------------------------------------------------- */

int ow_proj_splash_can_hit(const ow_dpc_scene *scene, int32_t blast[3],
                           const int32_t actor_pos[3], int32_t radius, int32_t actor_radius,
                           int mine)
{
    ow_col_ray_result ray;
    int64_t gap = 0;
    int k;

    if (blast == NULL || actor_pos == NULL || radius <= 0) return 0;
    for (k = 0; k < 3; k++) {
        int64_t d = (int64_t)actor_pos[k] - (int64_t)blast[k];
        if (d < 0) d = -d;
        if (d > gap) gap = d;
    }
    if (gap > (int64_t)actor_radius + (int64_t)radius)
        return 0;
    if (mine)
        blast[2] = p_wadd(blast[2], 0x20);
    return scene == NULL || scene->raw_data == NULL ||
           ow_col_hierarchy_raycast(scene, actor_pos, blast, 0, &ray) == 0;
}
