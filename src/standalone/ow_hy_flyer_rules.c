/* ow_hy_flyer_rules.c - what the flyers do (GOG 1.0)
 *
 * Six classes fly: the flying berzerker (1040), the flying assassin (1060),
 * the Hydran dropship (1200) and strikecraft (1300), and the marines' dropship
 * (5012) and strikecraft (5028). They have flyer_setup (0x432C3C), flyer_tick
 * (0x433160), flyer_move (0x433090) and the behaviors 13 to 20 in common. What
 * differs is which orders they know, how they keep to a route and how they
 * hunt. Their guns, the dropship's turret among them, are in ow_hy_fire_tick. */
#include "ow_hy_rules_int.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_fly_steer.h"
#include "ow_marine.h"
#include "ow_proj_core.h"
#include "ow_unit_setup.h"

#include <string.h>

/* The brain's states that the rules push */
enum { FL_BRAKE = 1, FL_AHEAD = 13, FL_WAIT, FL_YAW, FL_STOP_YAW, FL_AHEAD_YAW, FL_PITCH, FL_STOP_PITCH, FL_AHEAD_PITCH };

static uint8_t fl_squad_target(const ow_hy_rule_ctx *c)
{
    return c->w->target_kind != NULL ? *c->w->target_kind : 0u;
}

/* The way from the actor to p, as angles, and how far that is */
static int32_t fl_angles_to(const ow_hy_actor *a, const int32_t p[3], int16_t ang[3])
{
    const int32_t dist = ow_proj_dist_approx(p, a->pos);
    int32_t d[3];
    int k;
    for (k = 0; k < 3; k++) d[k] = hyr_wsub(p[k], a->pos[k]);
    ow_hy_vec3_to_angles(d, dist, ang);
    return dist;
}

/* 0x47FDA8: the target is within 284 (25 degrees) of the heading */
static void fl_aim(ow_hy_rule_ctx *c)
{
    int32_t t[3], yaw;
    int16_t to;
    if (!hyr_target_pos(c, t))
        return;
    yaw = hyr_yaw_to(c->a, t, &to);
    c->l->facing_target = yaw >= -284 && yaw <= 284;
}

/* Turned where to says in yaw and pitch, unless a turn is on: standing still
 * for it when it is more than 341 (30 degrees), and on the way when it is
 * less. And always ahead. */
static void fl_fly(ow_hy_rule_ctx *c, const int16_t to[3], int32_t speed, int32_t turn_rate)
{
    ow_hy_actor *a = c->a;
    const int32_t top = hyr_top(a);
    ow_hy_entry e;
    if (top != FL_STOP_YAW && top != FL_AHEAD_YAW && top != FL_STOP_PITCH && top != FL_AHEAD_PITCH) {
        const int32_t yaw = ow_hy_angle_wrap((int32_t)to[2] - a->ang[2]);
        const int32_t pitch = ow_hy_angle_wrap((int32_t)to[0] - a->ang[0]);
        ow_hy_entry_clear(&e);
        e.vel[1] = hyr_drive(c->w, speed);
        e.turn_rate = turn_rate;
        e.rate = 10;
        e.ang[0] = to[0];
        e.ang[2] = to[2];
        if (yaw != 0)
            ow_hy_behavior_push(&a->brain, yaw < -341 || yaw > 341 ? FL_STOP_YAW : FL_AHEAD_YAW, 0x69, 0x32, &e);
        if (pitch != 0)
            ow_hy_behavior_push(&a->brain, pitch <= -341 || pitch >= 341 ? FL_STOP_PITCH : FL_AHEAD_PITCH, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, speed);
    e.rate = 10;
    ow_hy_behavior_push(&a->brain, FL_AHEAD, 0x64, 0x3C, &e);
}

static void fl_steer(ow_hy_rule_ctx *c) { fl_fly(c, c->l->steer.heading, c->l->speed, c->l->turn_rate); }

/* ---- the orders --------------------------------------------------------- */

/* The nav point it is on the way to, which it keeps (+0x18C); within that
 * one's radius the next is due. flat: the height does not count. Returns -1
 * when there is none. */
static int fl_route(ow_hy_rule_ctx *c, int flat)
{
    const ow_hy_world *w = c->w;
    ow_hy_laborer *l = c->l;
    const uint8_t step = (uint8_t)l->route_step;
    int32_t from[3];
    uint8_t nav;
    if (w->nav_pos == NULL || step >= 13u || w->order.nav[step] >= w->nav_count)
        return -1;
    nav = w->order.nav[step];
    memcpy(l->nav_pos, w->nav_pos[nav], sizeof l->nav_pos);
    memcpy(from, c->a->pos, sizeof from);
    if (flat) from[2] = l->nav_pos[2];
    if (w->nav_radius != NULL && ow_proj_dist_approx(from, l->nav_pos) < w->nav_radius[nav] &&
        ++l->route_step >= w->order.len)
        l->route_step = 0;
    return nav;
}

/* To the nav point by the steering */
static void fl_go_route(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int nav = fl_route(c, 0);
    if (nav < 0)
        return;
    l->steer_target = 2;
    l->steer_nav = (uint8_t)nav;
    ow_hy_steer_set_mode(&l->steer, 0);
    fl_steer(c);
}

/* Patrol & Evade, 0x47FE64 (1040, 1060 and 5028) */
static int fl_evade_run(ow_hy_rule_ctx *c)
{
    c->l->steer.active = 1;
    c->l->en180 = 0;
    fl_go_route(c);
    return 1;
}

/* Patrol & Defend, 0x48014C (1060 and 5028): it looks at its target meanwhile,
 * three times in four */
static int fl_defend_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->steer.active = 1;
    l->en180 = 0;
    l->en17c = 1;
    l->facing_target = 0;
    if (l->target != 0 && hyr_rand(c) % 0x400u > 0x100u)
        fl_aim(c);
    fl_go_route(c);
    return 1;
}

/* Search & Destroy, 0x48048C (1060 and 5028): on its route until its target
 * has seen it */
static int fl_search_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->en17c = 1;
    l->steer.active = 1;
    l->en180 = l->target != 0 && l->threatened == 1;
    if (!l->en180)
        fl_go_route(c);
    return 1;
}

/* Attack, 0x4807AC (all six): about, until there is a target to hunt */
static int fl_attack_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->en17c = 1;
    l->en180 = l->target != 0;
    if (!l->en180) {
        l->steer.active = 1;
        ow_hy_steer_set_mode(&l->steer, 1);
        fl_steer(c);
    }
    return 1;
}

/* The dropship's Patrol & Evade, 0x428698: straight from point to point */
static int fl_ferry_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int16_t to[3];
    l->steer.active = 1;
    l->en180 = 0;
    if (fl_route(c, 0) < 0)
        return 1;
    (void)fl_angles_to(c->a, l->nav_pos, to);
    ow_body_angles_wrap_i16(to);
    fl_fly(c, to, l->speed, l->turn_rate);
    return 1;
}

/* The Hydran craft glide from point to point in any direction (0x49D5B8 and
 * 0x43ABA0, which are alike) and turn to the next one. On Patrol & Defend
 * (0x43AED0) the strikecraft turns to its target instead. */
static int fl_glide(ow_hy_rule_ctx *c, int defends)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int32_t way[3], dir[3], mat[9], look_at[3], t[3], speed, diff;
    int16_t to[3];
    int k, far_off;
    ow_hy_steer_reset(&l->steer);
    l->en180 = 0;
    l->en17c = 1;
    if (fl_route(c, 1) < 0)
        return 1;
    far_off = ow_proj_dist_approx(l->nav_pos, a->pos) >= 0x7D00;
    for (k = 0; k < 3; k++) {
        way[k] = hyr_wsub(l->nav_pos[k], a->pos[k]);
        if (far_off) way[k] >>= 3;
    }
    ow_hy_vec3_normalize(way, dir);
    speed = hyr_drive(c->w, l->turn_speed);
    for (k = 0; k < 3; k++) way[k] = hyr_wmul(dir[k], speed) >> 12;
    ow_hy_entry_clear(&e);
    ow_col_angles_to_matrix(a->ang, mat);
    ow_col_mat3_mul_vec(mat, way, e.vel);
    e.rate = 0x3C;
    ow_hy_behavior_push_replace(&a->brain, FL_AHEAD, 0x69, (int32_t)(hyr_rand(c) % 0x1000u), &e);

    memcpy(look_at, l->nav_pos, sizeof look_at);
    if (defends && hyr_target_pos(c, t) && ow_proj_dist_approx(t, a->pos) <= l->range)
        memcpy(look_at, t, sizeof look_at);
    (void)fl_angles_to(a, look_at, to);
    ow_body_angles_wrap_i16(to);
    ow_body_angles_wrap_i16(a->ang);
    diff = (int32_t)to[2] - a->ang[2];
    diff = ow_hy_angle_wrap(diff < 0 ? -diff : diff);
    if (diff <= -0xE3 || diff >= 0xE3) {
        ow_hy_entry_clear(&e);
        e.turn_rate = l->turn_rate;
        e.ang[0] = a->ang[0];
        e.ang[1] = a->ang[1];
        e.ang[2] = to[2];
        ow_hy_behavior_push(&a->brain, FL_YAW, 0x69, 0x1E, &e);
    }
    if (defends)
        fl_aim(c);
    return 1;
}

static int fl_glide_run(ow_hy_rule_ctx *c) { return fl_glide(c, 0); }
static int fl_glide_defend_run(ow_hy_rule_ctx *c) { return fl_glide(c, 1); }

/* The Hydran strikecraft's first patrol begins with a start (0x43A8E0 and
 * 0x43AA40): slowly ahead, a moment's wait, and level */
static int fl_started(ow_hy_rule_ctx *c)
{
    ow_hy_entry e;
    if (c->l->started)
        return 1;
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, 10);
    e.rate = 6;
    ow_hy_behavior_push(&c->a->brain, FL_AHEAD, 0x69, 0x50, &e);
    ow_hy_entry_clear(&e);
    e.duration = 10 + (int32_t)(hyr_rand(c) % 10u);
    ow_hy_behavior_push(&c->a->brain, FL_WAIT, 0x69, 0x1E, &e);
    ow_hy_entry_clear(&e);
    e.turn_rate = 0x38;
    ow_hy_behavior_push(&c->a->brain, FL_PITCH, 0x69, 0x1E, &e);
    c->l->started = 1;
    return 1;
}

static int fl_start_evade_cond(ow_hy_rule_ctx *c) { return hyr_evade_cond(c) && fl_started(c); }
static int fl_start_defend_cond(ow_hy_rule_ctx *c) { return hyr_defend_cond(c) && fl_started(c); }

/* Up and down and about, each at its own time */
static void fl_hover(ow_hy_rule_ctx *c)
{
    static const struct { int axis, step; } ways[3] = {{2, 8}, {0, 2}, {1, 2}};
    int k;
    for (k = 0; k < 3; k++) {
        int32_t *p = &c->a->pos[ways[k].axis];
        *p = hyr_wadd(*p, ways[k].step * hyr_hover_step(c, &c->l->hover[k]));
    }
}

static void fl_brake(ow_hy_rule_ctx *c)
{
    const int32_t *v = c->a->body.vel;
    ow_hy_entry e;
    if (v[0] == 0 && v[1] == 0 && v[2] == 0)
        return;
    ow_hy_entry_clear(&e);
    e.rate = 10;
    ow_hy_behavior_push(&c->a->brain, FL_BRAKE, 0x69, 0x1E, &e);
}

static void fl_level(ow_hy_rule_ctx *c, int axis)
{
    c->a->ang[axis] = (int16_t)ow_body_approach_i32(c->a->ang[axis], 0, 6, c->scale);
}

/* Hold, 0x480A24 (all but 1040 and 1060) */
static int fl_hold_run(ow_hy_rule_ctx *c)
{
    c->l->facing_target = 0;
    fl_aim(c);
    fl_brake(c);
    c->l->en17c = 1;
    fl_level(c, 1);
    fl_level(c, 0);
    fl_hover(c);
    return 1;
}

/* Fire On, 0x480B8C (all but 1040 and 1060): from where it is, at the nav point */
static int fl_fire_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    ow_hy_entry e;
    int32_t t[3], yaw, pitch;
    int16_t to[3];
    l->facing_target = 0;
    l->en17c = 0;
    if (l->target != 4) {
        l->ang_target = l->target;
        l->ang_actor = l->target_actor;
    }
    l->target = 4;
    l->target_actor = c->w->order.nav[0];
    if (!hyr_target_pos(c, t)) {
        l->target = 0;
        return 1;
    }
    fl_aim(c);
    (void)fl_angles_to(a, t, to);
    yaw = ow_hy_angle_wrap((int32_t)to[2] - a->ang[2]);
    pitch = ow_hy_angle_wrap((int32_t)to[0] - a->ang[0]);
    fl_brake(c);
    ow_hy_entry_clear(&e);
    e.turn_rate = l->turn_rate;
    e.ang[0] = to[0];
    e.ang[2] = to[2];
    if (yaw <= -0x71 || yaw >= 0x71)
        ow_hy_behavior_push(&a->brain, FL_STOP_YAW, 0x69, 0x32, &e);
    else
        fl_level(c, 1);
    if (pitch <= -0xE3 || pitch >= 0xE3)
        ow_hy_behavior_push(&a->brain, FL_STOP_PITCH, 0x69, 0x32, &e);
    fl_hover(c);
    return 1;
}

/* ---- the hunt ------------------------------------------------------------ */

/* 320 above the target */
static void fl_follow(ow_hy_laborer *l, const int32_t t[3])
{
    memcpy(l->hunt_point, t, sizeof l->hunt_point);
    l->hunt_point[2] = hyr_wadd(t[2], 0x140);
}

/* A number of degrees below most, to either side */
static int32_t fl_degrees(ow_hy_rule_ctx *c, int32_t least, uint32_t range)
{
    const int32_t turn = (least + (int32_t)(hyr_rand(c) % range)) * 4096 / 360;
    return turn * hyr_sign(c);
}

/* A point so far ahead of the target, by the angles */
static void fl_ahead_of(const int16_t ang[3], int32_t dist, int32_t out[3])
{
    const int32_t ahead[3] = {0, dist, 0};
    int32_t mat[9];
    ow_col_angles_to_matrix(ang, mat);
    ow_col_mat3_mul_vec_t(mat, ahead, out);
}

/* 0x480E1C (all but 1040). At the target, and when it has got there past it,
 * to a point that lies ahead of it, for a new approach. The first hunt begins
 * with an approach, since hunt_kind starts at 1. */
static int fl_hunt_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3], offset[3];
    int16_t ang[3] = {0, 0, 0};
    int k;
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (l->hunt_kind == 0 && ow_proj_dist_approx(t, c->a->pos) <= 0xC80) {
        (void)hyr_target_ang(c, ang);
        ang[0] = (int16_t)(ang[0] - (int32_t)(hyr_rand(c) % 25u) * 4096 / 360);
        ang[2] = (int16_t)(ang[2] + fl_degrees(c, 0, 50u));
        fl_ahead_of(ang, 0x1F40 + (int32_t)(hyr_rand(c) % 50u) * 32, offset);
        for (k = 0; k < 3; k++) l->hunt_point[k] = hyr_wadd(t[k], offset[k]);
        l->hunt_kind = 1;
        l->hunt_frames = 0;
        l->hunt_wait = 120 + (int32_t)(hyr_rand(c) % 50u);
    } else {
        l->hunt_kind = 0;
        fl_follow(l, t);
    }
    return 1;
}

/* 0x480FF0: by the heading that the last probe left, and the goal for the next */
static int fl_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    fl_aim(c);
    if (l->hunt_kind == 0)
        fl_follow(l, t);
    else
        l->hunt_frames++;
    hyr_steer_at_hunt_point(c);
    if (l->steer.heading[0] == -1 && l->steer.heading[2] == -1) {
        ow_hy_entry e;
        ow_hy_entry_clear(&e);
        e.rate = 0x3C;
        ow_hy_behavior_push(&c->a->brain, FL_BRAKE, 0x78, 0x14, &e);
    } else {
        fl_steer(c);
    }
    return 1;
}

/* 0x4812E8 */
static int fl_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3], dist;
    if (!hyr_target_pos(c, t))
        return 1;
    dist = ow_proj_dist_approx(t, c->a->pos);
    if (l->hunt_kind != 0)
        return dist >= 0x1900 || l->hunt_wait < l->hunt_frames;
    return dist <= 0x3C0 + c->a->height * 32 || l->damaged;
}

/* ---- the flying assassin after a glider ----------------------------------- */

/* 0x481A80. Far off or after it: at the glider. Else to a point beside its
 * way, which moves along with it; hurt to half its hit points: away. */
static int fl_chase_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (ow_proj_dist_approx(t, c->a->pos) >= l->close_range + 0xC80) {
        l->hunt_kind = 0;
        return 1;
    }
    if (l->low_hp) {
        l->hunt_kind = 3;
        return 1;
    }
    if (l->hunt_kind != 1 && (hyr_rand(c) & 1u) != 0u) {
        l->hunt_kind = 1;
    } else {
        const int32_t arc = l->hunt_kind == 1 ? 50 : 30;
        int16_t ang[3] = {0, 0, 0};
        l->hunt_kind = 2;
        l->circling = 0;
        (void)hyr_target_ang(c, ang);
        ang[0] = (int16_t)(ang[0] + fl_degrees(c, 0, 5u));
        ang[2] = (int16_t)(ang[2] + fl_degrees(c, arc, (uint32_t)arc));
        fl_ahead_of(ang, 0x2580 + (int32_t)(hyr_rand(c) % 150u) * 32, l->nav_pos);
    }
    l->hunt_frames = 0;
    l->hunt_wait = (250 + (int32_t)(hyr_rand(c) % 50u)) * (int16_t)c->w->dt_ticks / 5;
    return 1;
}

/* 0x48201B to 0x482120: the little bursts that a hurt one leaves behind */
static void fl_smoke(ow_hy_rule_ctx *c)
{
    const int32_t *at = c->a->pos;
    const int32_t pitch = (int32_t)(hyr_rand(c) % 360u) * 4096 / 360;
    const int32_t yaw = (int32_t)(hyr_rand(c) % 180u) * 4096 / 360;
    const int32_t d = (320 * ow_col_cos_4c5230(pitch)) >> 12;
    const int32_t pos[3] = {hyr_wadd(at[0], (d * ow_col_cos_4c5230(yaw)) >> 12),
                            hyr_wadd(at[1], (d * ow_col_sin_4c51c4(yaw)) >> 12),
                            hyr_wadd(at[2], (160 * ow_col_sin_4c51c4(pitch)) >> 12)};
    const int32_t light = 10 + (int32_t)(hyr_rand(c) % 10u);
    const int32_t size = 64 + 32 * (int32_t)(hyr_rand(c) & 1u);
    if (c->w->puff != NULL)
        c->w->puff(c->w->puff_user, pos, size, light);
}

/* 0x481D80. The speeds go by the frame's ticks, which fl_fly takes once more. */
static int fl_chase_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const int32_t dt = (int16_t)c->w->dt_ticks;
    int32_t t[3], speed;
    int k;
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    if ((hyr_rand(c) & 1u) != 0u)
        fl_aim(c);
    switch (l->hunt_kind) {
    case 0:
    case 1:
        memcpy(l->hunt_point, t, sizeof l->hunt_point);
        hyr_steer_at_hunt_point(c);
        speed = l->hunt_kind == 0 ? 120 : 60;
        if (l->hunt_kind == 1)
            l->hunt_frames++;
        break;
    case 2:
        for (k = 0; k < 3; k++) l->hunt_point[k] = hyr_wadd(t[k], l->nav_pos[k]);
        if (!l->circling && ow_proj_dist_approx(c->a->pos, l->hunt_point) >= 0x12C0) {
            hyr_steer_at_hunt_point(c);
            speed = 80;
        } else {
            l->circling = 1;
            hyr_steer_at_target(c, l->target, l->target_actor, 2);
            speed = 60;
        }
        l->hunt_frames++;
        break;
    default:
        if ((ow_proj_dist_approx(c->a->pos, t) >= l->range / 2 || !l->sight) &&
            dt > 0 && c->w->frame_count % (uint32_t)(50 / dt + 1) == 0u)
            l->hp++;
        fl_smoke(c);
        hyr_steer_at_target(c, l->target, l->target_actor, 3);
        speed = 50;
        break;
    }
    fl_fly(c, l->steer.heading, speed * dt, 284 * dt / 5);
    return 1;
}

/* 0x4823E0 goes by the present goal, the point beside the glider too. */
static int fl_chase_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t dist;
    if (l->target == 0)
        return 1;
    dist = ow_proj_dist_approx(c->a->pos, l->hunt_point);
    switch (l->hunt_kind) {
    case 0: return dist <= l->close_range - 0xC80;
    case 1: return l->low_hp || dist <= 0x12C0 || l->damaged;
    case 2: return l->low_hp || l->hunt_wait < l->hunt_frames || l->damaged;
    case 3: return l->hp >= 3 * (int64_t)l->max_hp / 4;
    default: return 0;
    }
}

static void fl_set_hunt(ow_hy_laborer *l, int air)
{
    l->air_hunt = air != 0;
    memset(&l->o180, 0, sizeof l->o180);
    if (air)
        (void)ow_hy_order_add(&l->o180, "air attack", fl_chase_cond, fl_chase_run, fl_chase_end);
    else
        (void)ow_hy_order_add(&l->o180, "special attack", fl_hunt_cond, fl_hunt_run, fl_hunt_end);
}

/* 0x432A14: which of the two hunts, by whether the player's glider is out */
static int fl_choose_plan(ow_hy_rule_ctx *c)
{
    if (fl_squad_target(c) == 2u && c->l->air_hunt != (c->w->player_gliding != 0))
        fl_set_hunt(c->l, c->w->player_gliding);
    return 0;
}

/* ---- the flying berzerker's grip ------------------------------------------ */

/* Whether somebody already has the squad's target: 0x41D1B5 */
static int fl_target_is_free(const ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    const uint8_t kind = fl_squad_target(c);
    if (kind == 2u)
        return w->captive != NULL && !w->captive->held;
    return kind == 1u && w->grip != NULL && w->target_index != NULL &&
           w->grip(w->actor_user, *w->target_index, -1) == 0;
}

/* It goes by the kind of its squad's present target whether it lets go of the
 * player or of the other it has seized. */
static void fl_let_go(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    const uint8_t kind = fl_squad_target(c);
    if (kind == 2u && w->captive != NULL)
        w->captive->held = 0; /* 0x46E4AC */
    else if (kind == 1u && w->grip != NULL)
        (void)w->grip(w->actor_user, c->l->captive, 0);
    c->l->holding = 0;
}

/* 0x41D158. At the target; there it seizes it, unless it is hurt to half its
 * hit points, and is off with it for a while. */
static int fl_snatch_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_world *w = c->w;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (ow_proj_dist_approx(t, c->a->pos) > 0x1E0 || l->hunt_kind != 0 || !fl_target_is_free(c) || l->holding) {
        l->hunt_kind = 0;
        return 1;
    }
    if (l->hp >= 25) {
        l->has_player = fl_squad_target(c) == 2u;
        if (l->has_player) {
            int k;
            w->captive->held = 1; /* 0x46E46C */
            for (k = 0; k < 3; k++) w->captive->vel[k] = w->captive->ang_vel[k] = 0;
        } else {
            l->captive = *w->target_index;
            (void)w->grip(w->actor_user, l->captive, 1);
        }
        l->holding = 1;
    }
    l->hunt_kind = 1;
    l->hunt_frames = 0;
    l->hunt_wait = 120 + (int32_t)(hyr_rand(c) % 50u);
    return 1;
}

/* 0x41D28C. It lets go after half the time, when it is hurt, or when the
 * player's jetpack comes on. */
static int fl_snatch_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    fl_aim(c);
    if (l->hunt_kind == 0) {
        memcpy(l->hunt_point, t, sizeof l->hunt_point);
        l->hunt_point[2] = hyr_wadd(t[2], 0xA0);
        hyr_steer_at_hunt_point(c);
    } else {
        ow_hy_steer_set_mode(&l->steer, 1);
        l->hunt_frames++;
        if (l->holding && ((c->w->captive != NULL && c->w->captive->jet) || l->damaged ||
                           l->hunt_wait >> 1 <= l->hunt_frames))
            fl_let_go(c);
    }
    fl_steer(c);
    return 1;
}

/* 0x41D5C4 */
static int fl_snatch_end(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 1;
    if (l->hunt_kind == 0)
        return ow_proj_dist_approx(t, c->a->pos) <= 0x280 || l->damaged;
    if (l->hunt_wait >= l->hunt_frames)
        return 0;
    if (l->holding)
        fl_let_go(c);
    return 1;
}

/* 0x41D674: whom it has stays the target, when that is the player */
static int fl_keep_captive(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    if (!l->holding || l->captive != -1)
        return 0;
    hyr_take_player(c);
    return 1;
}

/* 0x41CD82, after its move: whom it has hangs below it, turned as it is. */
static void fl_carry(ow_hy_rule_ctx *c)
{
    static const int32_t below[3] = {0, 0x40, -0x80};
    ow_hy_world *w = c->w;
    const ow_hy_actor *a = c->a;
    ow_hy_laborer *l = c->l;
    ow_hy_captive *p = w->captive;
    int32_t mat[9], at[3];
    int k;
    if (!l->holding)
        return;
    ow_col_angles_to_matrix(a->ang, mat);
    ow_col_mat3_mul_vec_t(mat, below, at);
    for (k = 0; k < 3; k++) at[k] = hyr_wadd(at[k], a->pos[k]);
    if (fl_squad_target(c) == 2u) {
        if (p != NULL && p->held == 1) {
            for (k = 0; k < 3; k++) p->vel[k] = p->ang_vel[k] = 0;
            memcpy(p->pos, at, sizeof p->pos);
            memcpy(p->ang, a->ang, sizeof p->ang);
            return;
        }
    } else if (l->captive != -1 && w->grip != NULL && w->grip(w->actor_user, l->captive, -1) == 1) {
        if (w->carry != NULL) {
            w->carry(w->actor_user, l->captive, at, a->ang);
            if (l->captive == w->mate_actor)
                memcpy(w->mate_pos, at, sizeof w->mate_pos); /* for whoever comes next */
        }
        return;
    }
    l->holding = 0;
}

/* ---- the tick ------------------------------------------------------------ */

/* 0x433278, in every fifth frame: a target within 0x7D00 that nothing solid
 * hides is seen: the ground does not hide it (0x4332C7). When it is near or
 * ahead, that posts "unit is threatened" and alarms the squad. */
static void fl_look(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_world *w = c->w;
    int32_t t[3], dist, off;
    int16_t to[3];
    int id;
    if ((w->frame_count + (uint32_t)l->phase) % 5u != 0u)
        return;
    if (!hyr_target_pos(c, t) || ow_proj_dist_approx(t, c->a->pos) > 0x7D00) {
        l->sees_target = 0;
        l->threatened = 0;
        l->threat_frames = 0;
        l->sight = 0;
        return;
    }
    l->sight = w->ray_hit == NULL || w->ray_hit(w->ray_user, c->a->pos, t, &id) != 1;
    w->left = OW_MARINE_LEFT_ADDRESS; /* where the last box or patch is from there: far enough */
    l->sees_target = (uint8_t)l->sight;
    dist = fl_angles_to(c->a, t, to);
    off = ow_hy_angle_wrap((int32_t)to[2] - c->a->ang[2]);
    if (l->sight && (dist <= 0x280 || (dist <= l->range && off >= -0x200 && off <= 0x200))) {
        l->threat_frames = 0;
        if (w->post_event != NULL)
            w->post_event(w, 1, w->unit_id, 1, 0, 0);
        if (w->alarm != NULL)
            w->alarm(w->die_user);
        else
            l->threatened = 1;
    } else if (l->threatened == 1) {
        l->threat_frames++;
    }
    if (l->threat_frames > 300) {
        l->threatened = 0;
        l->threat_frames = 300;
    }
}

/* 0x433090 shows the actor where he is before the ground lifts him: half of
 * what he is short of his height above it. */
static void fl_move(const ow_hy_rule_ctx *c, ow_hy_ground_fn ground, void *user)
{
    ow_hy_actor *a = c->a;
    ow_hy_ground g;
    int32_t p[3], least;
    if (!a->has_model)
        return;
    ow_hy_show(a);
    if (a->placed || ground == NULL)
        return;
    memcpy(p, a->pos, sizeof p);
    p[2] = hyr_wsub(p[2], 64);
    memset(&g, 0, sizeof g);
    ground(user, p, 5, 60, &g);
    if (g.rows != 0) c->w->left = g.row; /* 0x4CA7A8 */
    least = hyr_wadd(g.z, a->height * 32);
    if (least > a->pos[2])
        a->pos[2] = hyr_wadd(least, a->pos[2]) >> 1;
}

/* The two crafts of the marines are heard when they begin to pull (0x428405
 * and 0x49DC2D), up to a certain speed. */
static void fl_engine(ow_hy_rule_ctx *c, int32_t sound)
{
    ow_hy_laborer *l = c->l;
    const int32_t speed = c->a->body.vel[1];
    if (!c->a->has_model)
        return;
    if (speed <= l->engine_was) {
        hyr_voice(c, OW_HY_GOES, sound, c->a->pos);
        if (speed < l->engine_was) l->engine_on = 0;
    } else if (speed > l->engine_was && !l->engine_on && l->engine_was < 70) {
        hyr_sound(c, sound);
        l->engine_on = 1;
    } else {
        hyr_voice(c, OW_HY_LEAVES, sound, c->a->pos);
    }
    l->engine_was = speed;
}

/* 0x41CFB3 and 0x43287F: two growls by turns. The assassin changes to the
 * other one before it growls, the berzerker after. */
static void fl_growl(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[2][2] = {{6, 7}, {19, 18}};
    ow_hy_laborer *l = c->l;
    const int assassin = l->type == 1060;
    const int32_t first = assassin ? 18 : 6;
    int near;
    if (l->hp < 1 || l->target == 0 || !c->a->has_model)
        return;
    near = hyr_listener_dist(c) < l->close_range;
    if (near && l->growl_timer != 0) {
        l->growl_timer--;
    } else if (near) {
        if (assassin)
            l->growl_sound = l->growl_sound == first + 1 ? first : first + 1;
        hyr_sound(c, l->growl_sound);
        if (!assassin)
            l->growl_sound = l->growl_sound == first ? first + 1 : first;
        l->growl_timer = 70 + (int32_t)(hyr_rand(c) & 63u);
        l->growl_timer += (int32_t)(hyr_rand(c) & 63u);
    }
    if (near || !assassin) hyr_sounds_go(c, sounds[assassin], 2);
}

/* flyer_tick, 0x433160 */
static void fl_tick(ow_hy_rule_ctx *c, ow_hy_ground_fn ground, void *ground_user)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    if (l->hp < 1)
        return;
    if (l->en178)
        (void)ow_hy_order_tick(&l->orders, c);
    if (l->en17c)
        (void)ow_hy_prio_tick(&l->targeting, c);
    if (l->en180) {
        (void)ow_hy_prio_tick(&l->p180, c);
        (void)ow_hy_order_tick(&l->o180, c);
    }
    ow_fly_steer_tick(&l->steer, a->pos, a->ang[2], hyr_steer_target(c), c->w, c->seed, &l->draws);
    if (!a->placed)
        ow_hy_behavior_stack_tick(&a->brain, &a->body, c->scale);
    if (!hyr_floor_death(c)) { /* actor_tick, 0x453C1C */
        fl_move(c, ground, ground_user);
        if (l->type == 1040)
            fl_carry(c);
        ow_hy_fire_tick(c);
        if (l->shot_signal && l->type != 5012) c->w->left = 0; /* 0x4AA086 */
        hyr_burns(c);
    }
    l->damaged = 0;
    if (l->hp < l->last_hp) {
        const uint32_t odds = l->last_hp - l->hp < 5 ? 0x100u : 0x380u;
        l->last_hp = l->hp;
        l->damaged = hyr_rand(c) % 0x400u < odds;
    }
    l->low_hp = l->hp < l->max_hp >> 1;
    if (!a->has_model)
        (void)hyr_rand(c); /* 0x433257: a number for the rays, else the visual's */
    fl_look(c);
}

void ow_hy_flyer_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                      uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                      int32_t scale)
{
    ow_hy_rule_ctx c = {l, a, w, seed, scale};
    if (l == NULL || a == NULL || w == NULL || seed == NULL)
        return;
    l->shot_signal = l->fire_request = 0;
    a->body.ray_hit = w->ray_hit;
    a->body.ray_user = w->ray_user;
    a->body.seed = seed;
    if (l->type == 5012 || l->type == 5028)
        fl_engine(&c, l->type == 5012 ? 0x70 : 0x86);
    if (l->type != 1040 && l->type != 1060) /* the crafts are heard from afar */
        hyr_voice(&c, OW_HY_NEAR, l->type == 5012 ? 0x51 : l->type == 5028 ? 0x55 : l->type == 1200 ? 0x75 : 0x57, a->pos);
    fl_tick(&c, ground, ground_user);
    if (l->type == 1040 || l->type == 1060)
        fl_growl(&c);
}

/* ---- the setup ----------------------------------------------------------- */

/* flyer_setup (0x432C3C) and what the classes' own setups do after it */
void ow_hy_flyer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                      int32_t side, int32_t hp, int32_t type)
{
    const int craft = type != 1040 && type != 1060;
    int i;
    if (l == NULL)
        return;
    memset(l, 0, sizeof *l);
    l->type = type;
    l->flyer = 1;
    l->side = side;
    l->hp = l->max_hp = hp;
    l->last_hp = 49;
    l->range = 0xFA00;
    l->close_range = 0x7D00;
    l->hunt_kind = 1;
    l->captive = -1;
    l->en178 = 1;
    for (i = 0; i < 3; i++) l->hover[i].fresh = 1;
    ow_fly_steer_init(&l->steer);
    l->steer.margin = craft ? 0x1E0 : type == 1040 ? 0x140 : 0xE0;
    if (vals != NULL) {
        l->speed = vals->f1e4;
        l->turn_speed = vals->f1e8;
        l->turn_rate = vals->f1ec;
        l->phase = vals->f1f0;
        l->growl_timer = vals->f1f8;
        l->growl_sound = vals->f1fc;
    }
    if (type == 1040)
        l->growl_sound = 6; /* 0x41CBEF */

    hyr_targeting(l, "get target from script", hyr_script_target);
    if (type == 1040)
        (void)ow_hy_prio_add(&l->targeting, "stay with captured target", fl_keep_captive, 0x78);

    switch (type) {
    case 1040:
        (void)ow_hy_order_add(&l->o180, "hunt", fl_snatch_cond, fl_snatch_run, fl_snatch_end);
        break;
    case 1060:
        (void)ow_hy_prio_add(&l->p180, "choose attack plan", fl_choose_plan, 0x6E);
        fl_set_hunt(l, 0);
        break;
    default:
        (void)ow_hy_order_add(&l->o180, "hunt", fl_hunt_cond, fl_hunt_run, fl_hunt_end);
        break;
    }

    if (type == 1300) {
        (void)ow_hy_order_add(&l->orders, "patrol and evade", fl_start_evade_cond, fl_glide_run, hyr_evade_end);
        (void)ow_hy_order_add(&l->orders, "patrol_defend", fl_start_defend_cond, fl_glide_defend_run, hyr_defend_end);
    } else {
        (void)ow_hy_order_add(&l->orders, "patrol and evade", hyr_evade_cond,
                              type == 1200 ? fl_glide_run : type == 5012 ? fl_ferry_run : fl_evade_run, hyr_evade_end);
    }
    (void)ow_hy_order_add(&l->orders, "attack", hyr_attack_cond, fl_attack_run, hyr_attack_end);
    if (type == 1060 || type == 5028) {
        (void)ow_hy_order_add(&l->orders, "patrol and defend", hyr_defend_cond, fl_defend_run, hyr_defend_end);
        (void)ow_hy_order_add(&l->orders, "search_destroy", hyr_search_cond, fl_search_run, hyr_search_end);
    }
    if (craft) {
        (void)ow_hy_order_add(&l->orders, "hold", hyr_hold_cond, fl_hold_run, hyr_hold_end);
        (void)ow_hy_order_add(&l->orders, "fire", hyr_fire_cond, fl_fire_run, hyr_fire_end);
    }
}
