/* ow_hy_ground_rules.c - the rules of the berzerkers (1150 and 1160), the
 * spawn (1190), the hopper (1230), the shredder (1250) and the royal guard
 * (1260): their Hold, their fights, and what their ticks add. The orders, the
 * targeting and the tick are the laborer's (ow_hy_rules.c). */
#include "ow_hy_rules_int.h"

#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_effects.h"
#include "ow_proj_core.h"

#include <string.h>

/* ---- shared ------------------------------------------------------------- */

static void g_push(ow_hy_rule_ctx *c, int32_t state, int32_t prio, int32_t tag, const ow_hy_entry *e)
{
    ow_hy_behavior_push(&c->a->brain, state, prio, tag, e);
}

/* A stand (state 1) that brakes at rate */
static void g_stand(ow_hy_rule_ctx *c, int32_t tag, int32_t rate)
{
    ow_hy_entry e;
    ow_hy_entry_clear(&e);
    e.rate = rate;
    g_push(c, 1, 0x69, tag, &e);
}

/* The damage slot (vtable +0x08) of somebody in the list of actors */
static void g_strike(ow_hy_rule_ctx *c, int32_t actor, int32_t damage, int32_t least)
{
    if (c->w->strike != NULL)
        c->w->strike(c->w, actor, damage, least);
}

/* Whom the squad's record names (+0xDC) */
static int32_t g_squad_target(const ow_hy_rule_ctx *c)
{
    return c->w->target_index != NULL ? *c->w->target_index : -1;
}

/* A hit shows there: a red cloud of any of five sizes */
static void g_cloud(ow_hy_rule_ctx *c, const int32_t at[3])
{
    const int32_t size = 0x40 + 32 * (int32_t)(hyr_rand(c) % 5u);
    (void)ow_fx_cloud_new(c->w->effects, at, size, OW_CLOUD_BLOOD);
}

/* 0x410060 */
static int32_t g_either_way(ow_hy_rule_ctx *c) { return hyr_rand(c) % 4096u < 2048u ? -1 : 1; }

/* 0x47E3D8, the Hold of these classes. At the current location (target type
 * 5) one stands still, turned to a target within its close range. At a point
 * it goes for a target in range that has come within the point's deviation
 * radius, or to three quarters of that radius on the side of one that has
 * not, and without a target back to the point. */
static int g_hold_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    const ow_hy_world *w = c->w;
    int32_t t[3];
    const int has = hyr_target_pos(c, t);
    const int32_t *point;
    uint32_t radius;
    uint8_t nav;

    l->facing_target = 0;
    l->en17c = 1;
    if (w->order.target == 5u) {
        ow_hy_entry e;
        int16_t yaw;
        l->f168 = 0;
        ow_hy_steer_reset(&l->steer);
        l->en184 = 0;
        l->en180 = 0;
        if (!has || ow_proj_dist_approx(t, a->pos) > l->close_range)
            return 1;
        (void)hyr_aim_check(c);
        ow_hy_entry_clear(&e);
        if (hyr_yaw_to(a, t, &yaw) == 0) {
            e.rate = 0xA;
            e.duration = 28 + 28 * (int32_t)(hyr_rand(c) % 2u);
            g_push(c, hyr_rand(c) % 0x400u > 0x80u ? 1 : 9, 0x64, 0x14, &e);
        } else {
            e.ang[0] = a->ang[0];
            e.ang[1] = a->ang[1];
            e.ang[2] = yaw;
            e.turn_rate = l->turn_rate;
            g_push(c, 7, 0x64, 0xA, &e);
        }
        return 1;
    }
    nav = w->order.nav[0];
    if (nav >= w->nav_count || w->nav_pos == NULL || w->nav_deviation == NULL)
        return 1;
    point = w->nav_pos[nav];
    radius = (uint32_t)w->nav_deviation[nav];
    l->f168 = 1;
    l->steer.active = 1;
    l->en180 = 1;
    (void)hyr_aim_check(c);
    if (!has || ow_proj_dist_approx(t, a->pos) > l->range) {
        l->steer_target = 2;
        l->steer_nav = nav;
        ow_hy_steer_set_mode(&l->steer, 0);
    } else if ((uint32_t)ow_proj_dist_approx(t, point) <= radius) {
        hyr_steer_at_target(c, l->target, l->target_actor, 0);
    } else {
        int32_t d[3], local[3] = {0, 0, 0}, out[3], m[9];
        int16_t ang[3];
        int k;
        for (k = 0; k < 3; k++)
            d[k] = hyr_wsub(t[k], point[k]);
        ow_hy_vec3_to_angles(d, ow_proj_dist_approx(t, point), ang);
        ow_col_angles_to_matrix(ang, m);
        local[1] = (int32_t)((radius * 3u) >> 2);
        ow_col_mat3_mul_vec_t(m, local, out);
        l->hunt_point[0] = hyr_wadd(point[0], out[0]);
        l->hunt_point[1] = hyr_wadd(point[1], out[1]);
        l->hunt_point[2] = point[2];
        hyr_steer_at_hunt_point(c);
    }
    hyr_go(c, 0x38, l->turn_speed, l->drive_speed);
    return 1;
}

/* How the fights begin. One goes for the target (kind 0), and the next time,
 * if it has come within 0xC80 of it and does not fall, for a point out in
 * front of the target (kind 1), up to so many degrees to either side. */
typedef struct g_hunt {
    uint8_t tilt, spread;  /* degrees up or down, and to a side */
    uint8_t steps;         /* of 32 units, beyond out */
    uint8_t level;         /* the point is as high as the target */
    int32_t out;
    uint8_t span, wait[2]; /* how many frames for each kind: 0 leaves them alone */
    uint8_t by_ticks;      /* they are ticks */
} g_hunt;

static int32_t g_degrees(ow_hy_rule_ctx *c, uint32_t most)
{
    const int32_t turn = (int32_t)(hyr_rand(c) % most) * 4096 / 360;
    return hyr_sign(c) * turn;
}

static int g_hunt_begin(ow_hy_rule_ctx *c, const g_hunt *h)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3], wait;
    int k;
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    if (l->hunt_kind == 0 && ow_proj_dist_approx(c->a->pos, t) <= 0xC80 && !c->a->falling) {
        int32_t local[3] = {0, 0, 0}, out[3], m[9];
        int16_t ang[3] = {0, 0, 0};
        (void)hyr_target_ang(c, ang);
        if (h->tilt != 0)
            ang[0] = (int16_t)(ang[0] + g_degrees(c, h->tilt));
        ang[2] = (int16_t)(ang[2] + g_degrees(c, h->spread));
        ow_col_angles_to_matrix(ang, m);
        local[1] = h->out + 32 * (int32_t)(hyr_rand(c) % h->steps);
        ow_col_mat3_mul_vec_t(m, local, out);
        if (h->level)
            out[2] = 0;
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = hyr_wadd(t[k], out[k]);
        l->hunt_kind = 1;
    } else {
        memcpy(l->hunt_point, t, sizeof t);
        l->hunt_kind = 0;
    }
    wait = h->wait[l->hunt_kind];
    if (wait != 0) {
        l->hunt_frames = 0;
        l->hunt_wait = (int32_t)(hyr_rand(c) % h->span) + wait;
        if (h->by_ticks)
            l->hunt_wait /= hyr_dt(c->w);
    }
    return 1;
}

/* Whether it has gone on for longer than it was meant to */
static int g_hunt_over(const ow_hy_laborer *l)
{
    return l->hunt_wait < l->hunt_frames;
}

/* 0x43A0B4 and 0x478E58: a turn to the target on the spot, and a stand once
 * it is straight ahead */
static void g_face(ow_hy_rule_ctx *c, const int32_t t[3])
{
    const ow_hy_actor *a = c->a;
    int32_t d[3];
    int16_t ang[3];
    ow_hy_entry e;
    int k;
    for (k = 0; k < 3; k++)
        d[k] = hyr_wsub(t[k], a->pos[k]);
    ow_hy_vec3_to_angles(d, ow_proj_dist_approx(t, a->pos), ang);
    if (ow_hy_angle_wrap((int32_t)ang[2] - (int32_t)a->ang[2]) == 0) {
        g_stand(c, 0x1E, 0x12);
        return;
    }
    ow_hy_entry_clear(&e);
    e.ang[0] = ang[0];
    e.ang[2] = ang[2];
    e.turn_rate = c->l->turn_rate;
    g_push(c, 7, 0x69, 0x32, &e);
}

/* The hopper and the shredder stop when the steering finds no way. */
static int g_no_way(ow_hy_rule_ctx *c, const int16_t h[3])
{
    if (h[0] != -1 || h[2] != -1)
        return 0;
    g_stand(c, 0x14, 0x3C);
    return 1;
}

/* ---- the berzerkers ----------------------------------------------------- */

/* 0x4503A4 "select weapon" (110): the second gun up close. The weapon slot
 * takes the first one again as long as that has rounds (0x44FCA3). */
static int bz_select_weapon(ow_hy_rule_ctx *c)
{
    int32_t t[3];
    if (hyr_target_pos(c, t))
        c->l->second_in_use = ow_proj_dist_approx(t, c->a->pos) <= c->l->close_range >> 1;
    return 0;
}

/* 0x4503E4 */
static int bz_chase_cond(ow_hy_rule_ctx *c)
{
    static const g_hunt chase = {0, 90, 100, 0, 0x2580, 100, {100, 100}, 1};
    return g_hunt_begin(c, &chase);
}

/* 0x4505E8. Within reach it strikes whomever its squad is after, for 2, on
 * one frame in ten ticks. The test for facing him (0x45071B) lets all angles
 * through. */
static int bz_chase_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    l->facing_target = 0;
    if (l->hunt_kind == 0) {
        l->hunt_point[0] = t[0];
        l->hunt_point[1] = t[1];
        l->hunt_point[2] = a->pos[2];
        if (ow_proj_dist_approx(a->pos, l->hunt_point) <= 0x280) {
            if (ow_proj_dist_approx(t, a->pos) <= (int32_t)a->height * 32 + 0xA0) {
                ow_hy_entry e;
                ow_hy_entry_clear(&e);
                e.rate = 0xA;
                g_push(c, 9, 0x6E, 0x14, &e);
                if ((int32_t)c->w->frame_count % (10 / hyr_dt(c->w) + 1) == 0) {
                    hyr_sound(c, 0x1B);
                    g_strike(c, g_squad_target(c), 2, 1);
                }
            }
            l->hunt_frames++;
        } else if ((hyr_rand(c) & 1u) != 0u) {
            (void)hyr_aim_check(c);
        }
    } else {
        l->hunt_frames++;
    }
    hyr_steer_at_hunt_point(c);
    hyr_go(c, 0xE3, l->drive_speed, l->drive_speed);
    return 1;
}

/* 0x45099C */
static int bz_chase_end(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 1;
    if (!g_hunt_over(l) && !l->damaged &&
        (l->hunt_kind == 0 || ow_proj_dist_approx(c->a->pos, t) < 0x1900))
        return 0;
    l->hunt_wait = 0;
    l->hunt_frames = 0;
    return 1;
}

/* Whether the gun in use has rounds, and is ready (0x4753BC) */
static int bz_gun(const ow_hy_laborer *l, int *ready)
{
    const int32_t rounds = l->second_in_use ? l->second.magazine : l->magazine;
    const int32_t cooldown = l->second_in_use ? l->second.cooldown : l->cooldown;
    *ready = rounds > 0 && cooldown < 1;
    return rounds != 0;
}

/* 0x44FEB4: at the target while the gun is ready, wandering until it is */
static int bz_hunt_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    int ready, rounds;
    if (!hyr_target_pos(c, t))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    rounds = bz_gun(l, &ready);
    l->hunt_kind = !ready && rounds;
    l->hunt_frames = 0;
    l->hunt_wait = ((int32_t)(hyr_rand(c) % 100u) + 100) / hyr_dt(c->w);
    return 1;
}

/* 0x44FFA0 */
static int bz_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    l->facing_target = 0;
    if (l->hunt_kind == 0) {
        if ((hyr_rand(c) & 1u) != 0u)
            (void)hyr_aim_check(c);
        memcpy(l->hunt_point, t, sizeof t);
        hyr_steer_at_hunt_point(c);
    } else {
        ow_hy_steer_set_mode(&l->steer, 1);
    }
    l->hunt_frames++;
    hyr_go(c, 0xE3, l->drive_speed, l->drive_speed);
    return 1;
}

/* 0x450210 */
static int bz_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3], d;
    int ready;
    if (!hyr_target_pos(c, t) || g_hunt_over(l) || l->damaged)
        return 1;
    d = ow_proj_dist_approx(c->a->pos, t);
    if (l->hunt_kind != 0)
        return d >= 0x12C0;
    (void)bz_gun(l, &ready);
    return d <= 0x3C0 || !ready;
}

/* 0x450A54 */
static int bz_hide_cond(ow_hy_rule_ctx *c)
{
    if (c->l->target == 0)
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    c->l->hunt_kind = c->l->sight != 0;
    return 1;
}

/* 0x450A98: out of sight it stands and gets a hit point back on one frame in
 * fifty ticks; seen it makes off */
static int bz_hide_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    l->facing_target = 0;
    if (l->hunt_kind == 0) {
        g_stand(c, 0x1E, 0x12);
        if (l->hp < l->max_hp && (int32_t)c->w->frame_count % (50 / hyr_dt(c->w) + 1) == 0)
            l->hp++;
        return 1;
    }
    if ((hyr_rand(c) & 1u) != 0u)
        (void)hyr_aim_check(c);
    hyr_steer_at_target(c, l->target, l->target_actor, 3);
    hyr_go(c, 0xE3, l->drive_speed, l->drive_speed);
    return 1;
}

/* 0x450D1C */
static int bz_hide_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    if (l->target == 0)
        return 1;
    return l->hunt_kind == 0 ? l->damaged || l->sight : !l->sight;
}

/* 0x4502C0 "choose attack plan" (100): each time that its rage has changed,
 * one of the three */
static int bz_attack_plan(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    if (!l->rage_changed)
        return 0;
    memset(&l->o184, 0, sizeof l->o184);
    if (l->rage < 2)
        (void)ow_hy_order_add(&l->o184, "chase", bz_chase_cond, bz_chase_run, bz_chase_end);
    else if (l->rage == 2)
        (void)ow_hy_order_add(&l->o184, "hunt", bz_hunt_cond, bz_hunt_run, bz_hunt_end);
    else
        (void)ow_hy_order_add(&l->o184, "hide", bz_hide_cond, bz_hide_run, bz_hide_end);
    return 0;
}

/* 0x44F957. The rage is how many quarters of its hit points it has lost. */
static void bz_tail(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[4] = {17, 11, 16, 10}; /* 0x527E54 */
    ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    const int32_t quarter = l->max_hp >> 2;
    const int32_t left = quarter > 0 ? (l->hp + quarter - 1) / quarter : 0;
    l->rage = (uint8_t)(left < 4 ? 4 - left : 0);
    l->rage_changed = l->rage != l->rage_was;
    l->rage_was = l->rage;
    if (!a->has_model)
        return;
    if (a->motion.now == 6 && a->motion.frame == 1) {
        l->growl_sound = l->growl_sound == 0;
        hyr_sound(c, sounds[l->growl_sound]);
    }
    if ((c->w->order.command == 3u || c->w->order.command == 2u) && l->hunt_kind <= 1) {
        if (l->growl_timer != 0) {
            l->growl_timer--;
        } else {
            l->growl_other = l->growl_other == 2 ? 3 : 2;
            hyr_sound(c, sounds[l->growl_other]);
            l->growl_timer = (int32_t)(hyr_rand(c) & 63u) + 20;
        }
    }
    hyr_sounds_go(c, sounds, 4);
}

/* ---- the spawn ---------------------------------------------------------- */

/* 0x48FA10: it wanders about while the target is far, and it leaves the
 * behaviors alone */
static int sp_chase_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    uint32_t wait;
    if (!hyr_target_pos(c, t))
        return 0;
    l->hunt_kind = ow_proj_dist_approx(t, c->a->pos) >= 0x640;
    wait = l->hunt_kind ? 100u : 300u;
    l->hunt_frames = 0;
    l->hunt_wait = (int32_t)(hyr_rand(c) % wait + wait);
    return 1;
}

/* 0x48FA9C. It bites on frame 15 of the attack's motion, and whoever its
 * target is, the player is hurt (0x48FC1D). */
static int sp_chase_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    l->facing_target = 0;
    if (l->hunt_kind == 0) {
        l->hunt_point[0] = t[0];
        l->hunt_point[1] = t[1];
        l->hunt_point[2] = a->pos[2];
        if (ow_proj_dist_approx(l->hunt_point, a->pos) <= 0x100) {
            ow_hy_entry e;
            ow_hy_entry_clear(&e);
            e.rate = 0xA;
            e.duration = 16 + 16 * (int32_t)(hyr_rand(c) % 2u);
            g_push(c, 9, 0x6E, 0x14, &e);
            if (a->motion.now == 6 && a->motion.frame == 15) {
                static const int32_t ahead[3] = {0, 0x60, 0};
                int32_t m[9], mouth[3];
                ow_col_angles_to_matrix(a->ang, m);
                ow_col_mat3_mul_vec_t(m, ahead, mouth);
                mouth[0] = hyr_wadd(mouth[0], a->pos[0]);
                mouth[1] = hyr_wadd(mouth[1], a->pos[1]);
                mouth[2] = t[2];
                if (ow_proj_dist_approx(t, mouth) <= 0x80) {
                    g_strike(c, c->w->player_actor, 1, 1);
                    g_cloud(c, mouth);
                }
            }
        } else {
            l->hunt_frames++;
        }
        hyr_steer_at_hunt_point(c);
    } else {
        l->hunt_frames++;
        ow_hy_steer_set_mode(&l->steer, 1);
    }
    hyr_go(c, 0xE3, l->turn_speed, l->drive_speed);
    return 1;
}

/* 0x48FE30 */
static int sp_chase_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3], d;
    if (!hyr_target_pos(c, t) || g_hunt_over(l))
        return 1;
    d = ow_proj_dist_approx(c->a->pos, t);
    return l->hunt_kind == 0 ? l->damaged || d > 0x640 : d < 0x3C0;
}

/* 0x48F88A. On Attack, close to its target, it chirps now and then. */
static void sp_tail(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_motion *m = &c->a->motion;
    if (hyr_listener_dist(c) < l->close_range && c->w->order.command == 3u && l->hunt_kind == 0 &&
        c->a->has_model && m->now != 6) {
        if (l->growl_timer != 0) {
            l->growl_timer--;
        } else {
            hyr_sound(c, 0);
            l->growl_timer = (int32_t)(hyr_rand(c) & 63u) + 70;
        }
    }
    hyr_voice(c, l->hp >= 1 ? OW_HY_GOES : OW_HY_ENDS, 0, c->a->pos);
    if (m->now == 6 && m->frame == 1)
        hyr_sound(c, 1);
    else
        hyr_voice(c, l->hp >= 1 ? OW_HY_GOES : OW_HY_ENDS, 1, c->a->pos);
}

/* ---- the hopper --------------------------------------------------------- */

/* 0x439DA8 */
static int hp_attack_cond(ow_hy_rule_ctx *c)
{
    static const g_hunt attack = {0, 50, 20, 1, 0x1900, 20, {40, 100}, 0};
    return g_hunt_begin(c, &attack);
}

/* 0x4102AC: how fast to go up to come from a to b at speed, falling by g a
 * frame each frame */
static int32_t hp_jump(const int32_t a[3], const int32_t b[3], int32_t speed, int32_t g)
{
    int32_t level[3], n;
    level[0] = b[0];
    level[1] = b[1];
    level[2] = a[2];
    n = ow_proj_dist_approx(a, level) / speed;
    return (hyr_wadd(hyr_wsub(b[2], a[2]), g * n * n) >> 1) / n;
}

/* 0x43A2CF: three behaviors one after another, the crouch, the leap and the
 * landing */
static void hp_leap(ow_hy_rule_ctx *c)
{
    const int32_t speed = hyr_drive(c->w, c->l->leap_speed);
    ow_hy_entry e;
    ow_hy_entry_clear(&e);
    e.vel[1] = speed;
    e.rate = 0xA;
    e.duration = 10;
    g_push(c, 11, 0x69, 0xA, &e);
    ow_hy_entry_clear(&e);
    e.vel[1] = speed;
    e.vel[2] = speed != 0 ? hp_jump(c->a->pos, c->l->hunt_point, speed, 6) : 0;
    e.rate = 0xA;
    g_push(c, 10, 0x69, 0xA, &e);
    ow_hy_entry_clear(&e);
    e.rate = 0xA;
    e.duration = 12;
    g_push(c, 12, 0x69, 0xA, &e);
}

/* 0x439F88. Near the target and in its sight it faces it. On its way, headed
 * straight for a point 0x640 to 0xC80 off, one time in four it leaps there. */
static int hp_attack_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const int16_t *h;
    ow_hy_entry e;
    int32_t t[3], diff, d, top;
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    (void)hyr_aim_check(c);
    if (l->hunt_kind == 0) {
        memcpy(l->hunt_point, t, sizeof t);
        if (ow_proj_dist_approx(t, a->pos) <= 0x500 && l->sight) {
            l->hunt_frames++;
            g_face(c, t);
            return 1;
        }
    } else {
        l->hunt_frames++;
    }
    hyr_steer_at_hunt_point(c);
    h = ow_hy_steer_heading(&l->steer, a->pos);
    if (g_no_way(c, h))
        return 1;
    diff = ow_hy_angle_wrap((int32_t)h[2] - (int32_t)a->ang[2]);
    top = hyr_top(a);
    if (top != 7 && top != 8 && !(top >= 10 && top <= 12)) {
        ow_hy_entry_clear(&e);
        e.ang[0] = h[0];
        e.ang[2] = h[2];
        d = ow_proj_dist_approx(a->pos, l->hunt_point);
        if (diff < -0x155 || diff > 0x155) {
            e.turn_rate = l->turn_rate;
            g_push(c, 7, 0x69, 0x32, &e);
        } else if (diff >= -0x71 && diff <= 0x71 && d >= 0x640 && d <= 0xC80 &&
                   hyr_rand(c) % 0x1000u < 0x400u) {
            hp_leap(c);
        } else if (diff != 0) {
            e.turn_rate = 0x11C;
            g_push(c, 8, 0x69, 0xA, &e);
        }
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, l->drive_speed);
    e.rate = 6;
    g_push(c, 0, 0x64, 0xA, &e);
    return 1;
}

/* 0x43A500 */
static int hp_attack_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t) || c->a->falling || g_hunt_over(l))
        return 1;
    return l->hunt_kind == 0 ? l->damaged : ow_proj_dist_approx(c->a->pos, t) >= 0x1680;
}

/* 0x439B65: the leap's and the landing's sounds, two of each in turn */
static void hp_tail(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[4] = {22, 28, 23, 29}; /* 0x527C4C */
    ow_hy_laborer *l = c->l;
    const ow_hy_motion *m = &c->a->motion;
    if (!c->a->has_model)
        return;
    if (m->now == 5 && m->frame == 1) {
        hyr_sound(c, sounds[l->growl_timer != 0]);
        l->growl_timer = l->growl_timer != 1;
    } else if (m->now == 7 && m->frame == 1) {
        hyr_sound(c, sounds[2 + (l->growl_sound != 0)]);
        l->growl_sound = l->growl_sound != 1;
        hyr_voice(c, OW_HY_THERE, 0x21, c->a->pos);
    }
    hyr_sounds_go(c, sounds, 4);
}

/* ---- the shredder ------------------------------------------------------- */

/* 0x48EBDC: before each run at the target a dash, unless it has just dashed */
static int sh_hunt_cond(ow_hy_rule_ctx *c)
{
    static const g_hunt hunt = {0, 100, 100, 0, 0xC80, 20, {30, 30}, 0};
    ow_hy_laborer *l = c->l;
    ow_hy_entry e;
    if (!g_hunt_begin(c, &hunt))
        return 0;
    if (l->hunt_kind == 1) {
        l->dashed = 0;
    } else if (!l->dashed) {
        ow_hy_entry_clear(&e);
        e.vel[1] = hyr_drive(c->w, l->turn_speed);
        e.rate = 0xA;
        e.duration = 9;
        g_push(c, 11, 0x6E, 0xA, &e);
        l->dashed = 1;
    }
    return 1;
}

/* 0x48EE88. It runs at the target on states of their own (13, 16 and 17) and
 * tears at whomever its squad is after on every frame that it is within
 * 0x280 of its target. */
static int sh_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    ow_hy_actor *a = c->a;
    const int16_t *h;
    ow_hy_entry e;
    int32_t t[3], diff, top;
    int runs;
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    l->facing_target = 0;
    runs = l->hunt_kind == 0;
    if (runs) {
        const int32_t d = ow_proj_dist_approx(a->pos, t);
        memcpy(l->hunt_point, t, sizeof t);
        if (d <= 0x3C0)
            l->hunt_frames++;
        if (d <= 0x280) { /* 0x48EF3A: somewhere around its target, but always on one side of it */
            int32_t at[3], aside = 32 * (int32_t)(hyr_rand(c) % 5u);
            at[0] = hyr_wadd(t[0], g_either_way(c) * aside);
            at[1] = hyr_wadd(t[1], 32 * (int32_t)(hyr_rand(c) % 5u) + 0x40);
            aside = 32 * (int32_t)(hyr_rand(c) % 5u);
            at[2] = hyr_wadd(t[2], g_either_way(c) * aside);
            g_strike(c, g_squad_target(c), 2, 2);
            g_cloud(c, at);
        }
    } else {
        l->hunt_frames++;
    }
    hyr_steer_at_hunt_point(c);
    h = ow_hy_steer_heading(&l->steer, a->pos);
    if (g_no_way(c, h))
        return 1;
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = hyr_drive(c->w, l->turn_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)h[2] - (int32_t)a->ang[2]);
    top = hyr_top(a);
    if (top != (runs ? 16 : 7) && top != (runs ? 17 : 8)) {
        if (diff < -0xE3 || diff > 0xE3)
            g_push(c, runs ? 16 : 7, 0x69, 0x32, &e);
        else if (diff != 0)
            g_push(c, runs ? 17 : 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, l->drive_speed);
    e.rate = 0xA;
    g_push(c, runs ? 13 : 0, 0x64, 0x3C, &e);
    return 1;
}

/* 0x48F26C */
static int sh_hunt_end(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3], d;
    if (!hyr_target_pos(c, t))
        return 1;
    d = ow_proj_dist_approx(c->a->pos, t);
    if (l->hunt_kind != 0)
        return d >= 0x12C0 || g_hunt_over(l);
    if (!l->damaged && (d > 0x3C0 || !g_hunt_over(l)))
        return 0;
    l->hunt_wait = 0;
    l->hunt_frames = 0;
    return 1;
}

/* 0x48E972: as the dash begins, as it stops after a run, and on the run */
static void sh_tail(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[2] = {9, 8};
    ow_hy_laborer *l = c->l;
    const ow_hy_motion *m = &c->a->motion;
    if (l->hp >= 1 && c->a->has_model && m->frame == 1) {
        if (m->now == 1)
            hyr_sound(c, 9);
        else if (m->now == 0 && l->motion_was == 2)
            hyr_sound(c, 8);
    }
    hyr_sounds_go(c, sounds, 2);
    if (m->now == 2 && l->hp >= 1 && c->a->has_model) hyr_voice(c, OW_HY_NEAR, 0x6F, c->a->pos);
    l->motion_was = (int8_t)m->now;
}

/* ---- the royal guard ---------------------------------------------------- */

/* 0x47F358 */
static int rg_hunt_cond(ow_hy_rule_ctx *c)
{
    static const g_hunt hunt = {5, 70, 20, 0, 0x12C0, 20, {0, 20}, 0};
    return g_hunt_begin(c, &hunt);
}

/* 0x47F53C */
static int rg_hunt_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3];
    if (!hyr_target_pos(c, t))
        return 0;
    l->steer.active = 1;
    (void)hyr_aim_check(c);
    if (l->hunt_kind == 0)
        memcpy(l->hunt_point, t, sizeof t);
    else
        l->hunt_frames++;
    hyr_steer_at_hunt_point(c);
    hyr_go(c, 0xE3, l->drive_speed, l->drive_speed);
    return 1;
}

/* 0x47F76C */
static int rg_hunt_end(ow_hy_rule_ctx *c)
{
    const ow_hy_laborer *l = c->l;
    int32_t t[3], d;
    if (!hyr_target_pos(c, t))
        return 1;
    d = ow_proj_dist_approx(c->a->pos, t);
    if (l->hunt_kind == 0)
        return d <= (int32_t)c->a->height * 32 + 0x3C0 || l->damaged;
    return d >= 0x12C0 || g_hunt_over(l);
}

static void rg_fight(ow_hy_laborer *l, const char *name, ow_hy_rule_fn cond, ow_hy_rule_fn run,
                     ow_hy_rule_fn end)
{
    memset(&l->o184, 0, sizeof l->o184);
    (void)ow_hy_order_add(&l->o184, name, cond, run, end);
}

/* Where the ward is (+0x1F4) */
static int rg_ward_pos(const ow_hy_rule_ctx *c, int32_t out[3])
{
    return hyr_target_pos_of(c, c->l->ward, c->l->ward_actor, out);
}

/* 0x478890, first of the targeting's rules on Defend: the ward is the first
 * member of the order's unit, living or not, or the player. A ward's target
 * is the guard's as well. */
static int rg_ward_target(ow_hy_rule_ctx *c)
{
    const ow_hy_world *w = c->w;
    ow_hy_laborer *l = c->l;
    ow_hy_ward ward;
    if (w->order.command != 4u)
        return 0;
    if (w->order_unit_is_player) {
        l->ward = 1;
        return 0;
    }
    if (w->ward == NULL || !w->ward(w->ward_user, w->order.nav[0], &ward) || ward.living < 1) {
        l->ward = 0;
        return 0;
    }
    l->ward = 3;
    l->ward_actor = ward.actor;
    if (ward.target == 0)
        return 0;
    l->target = ward.target;
    l->target_actor = ward.target_actor;
    if (w->target_kind != NULL)
        *w->target_kind = ward.squad_kind;
    if (w->target_index != NULL)
        *w->target_index = ward.squad_index;
    return 1;
}

/* 0x478C38: the one guard who stays with the ward */
static int rg_guard_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    int32_t t[3], ward[3];
    if (!hyr_target_pos(c, t) || !rg_ward_pos(c, ward))
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    l->hunt_kind = c->a->falling || ow_proj_dist_approx(ward, t) > 0xFA0;
    return 1;
}

/* 0x478CAC. While the target is near the ward he stands halfway between the
 * two and faces it, else he moves about the ward. */
static int rg_guard_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    const ow_hy_actor *a = c->a;
    const int16_t *h;
    ow_hy_entry e;
    int32_t t[3], ward[3], diff, top;
    int k;
    if (!hyr_target_pos(c, t) || !rg_ward_pos(c, ward))
        return 0;
    l->steer.active = 1;
    (void)hyr_aim_check(c);
    if (l->hunt_kind == 0) {
        for (k = 0; k < 3; k++)
            l->hunt_point[k] = hyr_wadd(t[k], ward[k]) >> 1;
        for (k = 0; k < 2; k++) {
            const int32_t off = 32 * (int32_t)(hyr_rand(c) % 3u);
            l->hunt_point[k] = hyr_wadd(l->hunt_point[k], hyr_sign(c) * off);
        }
        if (ow_proj_dist_approx(l->hunt_point, a->pos) <= 0xA0 && l->sight) {
            l->hunt_frames++;
            g_face(c, t);
            return 1;
        }
        hyr_steer_at_hunt_point(c);
    } else {
        hyr_steer_at_target(c, l->ward, l->ward_actor, 2);
    }
    h = ow_hy_steer_heading(&l->steer, a->pos);
    ow_hy_entry_clear(&e);
    e.ang[0] = h[0];
    e.ang[2] = h[2];
    e.turn_rate = l->turn_rate;
    e.vel[1] = hyr_drive(c->w, l->leap_speed);
    e.rate = 0xA;
    diff = ow_hy_angle_wrap((int32_t)h[2] - (int32_t)a->ang[2]);
    top = hyr_top(a);
    if (top != 7 && top != 8) {
        if (diff < -0x155 || diff > 0x155)
            g_push(c, 7, 0x69, 0x32, &e);
        else if (diff != 0)
            g_push(c, 8, 0x69, 0x32, &e);
    }
    ow_hy_entry_clear(&e);
    e.vel[1] = hyr_drive(c->w, l->drive_speed);
    e.rate = 0xA;
    g_push(c, 0, 0x64, 0x3C, &e);
    return 1;
}

/* 0x4790A4 */
static int rg_guard_end(ow_hy_rule_ctx *c)
{
    int32_t t[3], ward[3], d;
    if (!hyr_target_pos(c, t) || c->a->falling || !rg_ward_pos(c, ward))
        return 1;
    d = ow_proj_dist_approx(t, ward);
    return c->l->hunt_kind == 0 ? d > 0x12C0 : d < 0xC80;
}

/* 0x478698 */
static int rg_defend_cond(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    if (c->w->order.command != 4u)
        return 0;
    hyr_targeting(l, "the ward's target", rg_ward_target);
    if (l->first_guard)
        rg_fight(l, "guard", rg_guard_cond, rg_guard_run, rg_guard_end);
    else
        rg_fight(l, "hunt", rg_hunt_cond, rg_hunt_run, rg_hunt_end);
    return 1;
}

/* 0x4789F4: he fights as soon as he has a ward and a target, and keeps to
 * the ward or wanders until then */
static int rg_defend_run(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    l->en17c = 1;
    l->f168 = 1;
    l->en180 = 1;
    l->en184 = l->target != 0 && l->ward != 0;
    if (l->en184)
        return 1;
    l->steer.active = 1;
    if (l->ward != 0)
        hyr_steer_at_target(c, l->ward, l->ward_actor, 2);
    else
        ow_hy_steer_set_mode(&l->steer, 1);
    hyr_go(c, 0xE3, l->turn_speed, l->speed);
    return 1;
}

/* 0x4787A0: also when he has just become the first guard, to begin again as
 * such */
static int rg_defend_end(ow_hy_rule_ctx *c)
{
    ow_hy_laborer *l = c->l;
    if (c->w->order.command == 4u && !l->promoted)
        return 0;
    ow_hy_behavior_clear_below_120(&c->a->brain);
    hyr_targeting(l, "get target from script", hyr_script_target);
    rg_fight(l, "hunt", rg_hunt_cond, rg_hunt_run, rg_hunt_end);
    return 1;
}

/* 0x47841F */
static void rg_tail(ow_hy_rule_ctx *c)
{
    static const uint8_t sounds[2] = {16, 17}; /* 0x5299B0 */
    ow_hy_laborer *l = c->l;
    const uint8_t order = c->w->order.command;
    if (hyr_listener_dist(c) < l->close_range &&
        (order == 4u || (order == 3u && l->hunt_kind == 0) || (order == 2u && l->hunt_kind == 1 && c->a->has_model))) {
        if (l->growl_timer != 0) {
            l->growl_timer--;
        } else {
            l->growl_sound = l->growl_sound == 0;
            hyr_sound(c, sounds[l->growl_sound != 0]);
            l->growl_timer = (int32_t)(hyr_rand(c) & 63u) + 20;
        }
    }
    if (c->a->has_model) hyr_sounds_go(c, sounds, 2);
}

/* ---- setup -------------------------------------------------------------- */

void hyg_tail(ow_hy_rule_ctx *c)
{
    static const uint8_t masters[1] = {4};
    switch (c->l->type) {
    case 1000: /* 0x41E04E */
        hyr_sounds_go(c, masters, 1);
        break;
    case 1150:
    case 1160:
        bz_tail(c);
        break;
    case 1190:
        sp_tail(c);
        break;
    case 1230:
        hp_tail(c);
        break;
    case 1250:
        sh_tail(c);
        break;
    case 1260:
        rg_tail(c);
        break;
    default:
        break;
    }
}

void ow_hy_ground_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                       int32_t side, int32_t hp, int32_t type)
{
    if (l == NULL)
        return;
    hyr_ground_init(l, vals, side, hp, type, g_hold_run, type != 1190);
    l->range = 0x6400;
    l->close_range = 0x1900;
    ow_hy_steer_init(&l->steer, type == 1230 ? 0x80 : type == 1190 || type == 1250 ? 0x60 : 0xA0);
    switch (type) {
    case 1150:
    case 1160:
        l->steer.probe = l->steer.probe_base = 0x780; /* 0x418228 */
        l->rage_changed = 1;
        if (vals != NULL)
            l->growl_other = vals->f1fc;
        (void)ow_hy_prio_add(&l->p184, "select weapon", bz_select_weapon, 0x6E);
        (void)ow_hy_prio_add(&l->p184, "choose attack plan", bz_attack_plan, 0x64);
        (void)ow_hy_order_add(&l->o184, "chase", bz_chase_cond, bz_chase_run, bz_chase_end);
        break;
    case 1190:
        l->range = 0xC80;
        l->close_range = 0x640;
        (void)ow_hy_order_add(&l->o184, "chase", sp_chase_cond, sp_chase_run, sp_chase_end);
        break;
    case 1230:
        (void)ow_hy_order_add(&l->o184, "fixed attack", hp_attack_cond, hp_attack_run, hp_attack_end);
        break;
    case 1250:
        (void)ow_hy_order_add(&l->o184, "hunt", sh_hunt_cond, sh_hunt_run, sh_hunt_end);
        break;
    default:
        if (vals != NULL) {
            l->growl_timer = vals->f200;
            l->growl_sound = vals->f204;
        }
        (void)ow_hy_order_add(&l->orders, "defend", rg_defend_cond, rg_defend_run, rg_defend_end);
        rg_fight(l, "hunt", rg_hunt_cond, rg_hunt_run, rg_hunt_end);
        break;
    }
}
