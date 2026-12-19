/* OpenOutwars: the body and the behavior stack of the Hydran actors,
 * ported from outwars.exe (GOG 1.00). See ow_hydran.h for the map. */

#include "ow_hydran.h"

#include "ow_body_core.h"
#include "ow_collide.h"

#include <stddef.h>
#include <string.h>

/* Wrapping arithmetic, as the original's 32- and 16-bit adds. */
static int32_t hy_add(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static int32_t hy_sub(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static int16_t hy_add16(int16_t a, int16_t b)
{
    return (int16_t)(uint16_t)((uint16_t)a + (uint16_t)b);
}

/* angle_wrap_i32 (0x4C63A4): -0xFFF while above 0x7FE, then +0xFFF while
 * below -0x7FF, so 0x7FF maps to itself (src/hook/vec.c). */
static int32_t hy_wrap(int32_t a)
{
    while (a > 0x7FE)
        a -= 0xFFF;
    while (a < -0x7FF)
        a += 0xFFF;
    return a;
}

static void hy_wrap3(int16_t a[3])
{
    int i;
    for (i = 0; i < 3; i++)
        a[i] = (int16_t)hy_wrap((int32_t)a[i]);
}

/* ---------------------------------------------------------------------------
 * Body (0x451E80, 0x451F30)
 * ------------------------------------------------------------------------- */

void ow_hy_body_reset(ow_hy_body *b)
{
    /* Zeroes everything but the saved position and angles (+0x14..+0x24). */
    if (b == NULL)
        return;
    b->vel[0] = b->vel[1] = b->vel[2] = 0;
    b->pos = NULL;
    b->ang = NULL;
    b->rate = 0;
    b->f2c = 0;
    b->world_vel[0] = b->world_vel[1] = b->world_vel[2] = 0;
    b->ang_vel[0] = b->ang_vel[1] = b->ang_vel[2] = 0;
    b->f44 = b->f48 = b->f4c = b->f50 = 0;
    b->f54 = 0;
    b->f58 = b->f5c = b->f60 = 0;
    b->f64 = -0x1000;
    b->f68 = 0;
    b->f6c = b->f70 = b->f74 = 0;
}

void ow_hy_body_tick(ow_hy_body *b)
{
    int32_t m[9];
    int i;
    if (b == NULL || b->pos == NULL || b->ang == NULL)
        return;
    for (i = 0; i < 3; i++) {
        b->prev_pos[i] = b->pos[i];
        b->prev_ang[i] = b->ang[i];
    }
    for (i = 0; i < 3; i++)
        b->ang[i] = hy_add16(b->ang[i], b->ang_vel[i]);
    ow_col_angles_to_matrix(b->ang, m);
    ow_col_mat3_mul_vec_t(m, b->vel, b->world_vel);
    for (i = 0; i < 3; i++)
        b->pos[i] = hy_add(b->pos[i], b->world_vel[i]);
}

/* ---------------------------------------------------------------------------
 * Behavior stack (0x451FCC, 0x417978, 0x417F98, 0x4179EC, 0x41792C, 0x417DB0)
 * ------------------------------------------------------------------------- */

void ow_hy_entry_clear(ow_hy_entry *e)
{
    if (e != NULL)
        memset(e, 0, sizeof *e);
}

/* 0x452018 copies every field (not the two padding bytes after ang). */
static void hy_entry_copy(ow_hy_entry *dst, const ow_hy_entry *src)
{
    int i;
    for (i = 0; i < 3; i++) {
        dst->vel[i] = src->vel[i];
        dst->ang[i] = src->ang[i];
    }
    dst->turn_rate = src->turn_rate;
    dst->rate = src->rate;
    dst->count = src->count;
    dst->duration = src->duration;
    dst->f24 = src->f24;
}

void ow_hy_brain_reset(ow_hy_brain *br)
{
    int i;
    if (br == NULL)
        return;
    for (i = 0; i < OW_HY_MAX_BEHAVIORS; i++) {
        br->state[i] = -1;
        br->priority[i] = -1;
        br->tag[i] = -1;
        ow_hy_entry_clear(&br->entry[i]);
    }
    for (i = 0; i < OW_HY_MAX_STATES; i++)
        br->handler[i] = NULL;
    br->count = 0;
    /* 0x417978 does not touch the animation ids (+0x2D0). */
}

void ow_hy_brain_set_behavior(ow_hy_brain *br, int32_t state, ow_hy_handler h,
                              int32_t anim)
{
    if (br == NULL || state < 0 || state >= OW_HY_MAX_STATES)
        return;
    br->handler[state] = h;
    br->anim[state] = anim;
}

void ow_hy_behavior_push(ow_hy_brain *br, int32_t state, int32_t priority,
                         int32_t tag, const ow_hy_entry *e)
{
    int32_t i, at;
    if (br == NULL || e == NULL)
        return;
    /* The same state, tag and priority already on the stack: nothing. */
    for (i = 0; i < br->count; i++) {
        if (br->state[i] == state && br->tag[i] == tag &&
            br->priority[i] == priority)
            return;
    }
    /* After every entry of equal or higher priority. */
    for (at = 0; at < br->count && priority <= br->priority[at]; at++) {
    }
    if (br->count >= OW_HY_MAX_BEHAVIORS) {
        /* Full: overwrite the entry at that place, or drop it. */
        if (at > br->count - 1)
            return;
    } else {
        for (i = br->count; i > at; i--) {
            br->state[i] = br->state[i - 1];
            br->priority[i] = br->priority[i - 1];
            br->tag[i] = br->tag[i - 1];
            hy_entry_copy(&br->entry[i], &br->entry[i - 1]);
        }
        br->count++;
    }
    br->state[at] = state;
    br->priority[at] = priority;
    br->tag[at] = tag;
    hy_entry_copy(&br->entry[at], e);
}

void ow_hy_behavior_push_replace(ow_hy_brain *br, int32_t state, int32_t priority,
                                 int32_t tag, const ow_hy_entry *e)
{
    int32_t i, at;
    if (br == NULL || e == NULL)
        return;
    /* The same state, tag and priority already on the stack: nothing. */
    for (i = 0; i < br->count; i++) {
        if (br->state[i] == state && br->tag[i] == tag &&
            br->priority[i] == priority)
            return;
    }
    /* The first entry of lower priority, or of the same priority and
     * state, is overwritten; past the last, the behavior is appended. */
    for (at = 0; at < br->count; at++) {
        if (priority > br->priority[at])
            break;
        if (priority == br->priority[at] && state == br->state[at])
            break;
    }
    if (at >= br->count) {
        if (br->count >= OW_HY_MAX_BEHAVIORS)
            return;
        br->count++;
    }
    br->state[at] = state;
    br->priority[at] = priority;
    br->tag[at] = tag;
    hy_entry_copy(&br->entry[at], e);
}

int32_t ow_hy_angle_wrap(int32_t a)
{
    return hy_wrap(a);
}

void ow_hy_behavior_clear_below_120(ow_hy_brain *br)
{
    int32_t i, n;
    if (br == NULL)
        return;
    n = br->count;
    for (i = 0; i < n; i++) {
        if (br->priority[i] < OW_HY_CLEAR_BELOW) {
            br->state[i] = -1;
            br->priority[i] = -1;
            br->tag[i] = -1;
            ow_hy_entry_clear(&br->entry[i]);
            br->count--;
        }
    }
}

void ow_hy_behavior_stack_tick(ow_hy_brain *br, ow_hy_body *b, int32_t scale)
{
    if (br == NULL || b == NULL)
        return;
    if (br->count != 0) {
        int32_t top = br->state[0];
        /* The original calls the table slot unchecked; an unset slot here
         * leaves the behavior on the stack. */
        ow_hy_handler h = (top >= 0 && top < OW_HY_MAX_STATES) ? br->handler[top] : NULL;
        if (h != NULL && h(b, &br->entry[0], scale) == 1) {
            int32_t i, last = br->count - 1;
            for (i = 0; i < last; i++) {
                br->state[i] = br->state[i + 1];
                br->priority[i] = br->priority[i + 1];
                br->tag[i] = br->tag[i + 1];
                hy_entry_copy(&br->entry[i], &br->entry[i + 1]);
            }
            br->state[last] = -1;
            br->priority[last] = -1;
            br->tag[last] = -1;
            ow_hy_entry_clear(&br->entry[last]);
            br->count--;
        }
    }
    ow_hy_body_tick(b);
}

/* ---------------------------------------------------------------------------
 * Handlers of behavior states 0 to 8 (0x4102FC .. 0x4109C0)
 * ------------------------------------------------------------------------- */

static int32_t hy_approach(int32_t cur, int32_t target, int32_t rate, int32_t scale)
{
    return ow_body_approach_i32(cur, target, rate, scale);
}

static void hy_ease_velocity(ow_hy_body *b, const int32_t target[3],
                             int32_t rate, int32_t scale)
{
    int i;
    for (i = 0; i < 3; i++)
        b->vel[i] = hy_approach(b->vel[i], target[i], rate, scale);
}

static void hy_stop_turning(ow_hy_body *b)
{
    b->ang_vel[0] = b->ang_vel[1] = b->ang_vel[2] = 0;
}

int ow_hy_beh_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = 0;
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    if (b->vel[0] == e->vel[0] && e->vel[1] == b->vel[1] &&
        e->vel[2] == b->vel[2] &&
        (int32_t)((uint32_t)e->duration - 1u) <= e->count) {
        done = 1;
    } else {
        hy_ease_velocity(b, e->vel, b->rate, scale);
        e->count = hy_add(e->count, 1);
    }
    hy_stop_turning(b);
    return done;
}

int ow_hy_beh_stop(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, zero, b->rate, scale);
    hy_stop_turning(b);
    e->count = hy_add(e->count, 1);
    return (e->count >= e->duration && b->vel[0] == 0 && b->vel[1] == 0 &&
            b->vel[2] == 0) ? 1 : 0;
}

/* 0x4104CC, the berzerkers' states 1 and 9: done at once when the body is
 * at rest; otherwise eases toward rest at the eased rate. It stops turning
 * either way and counts no frames. */
int ow_hy_beh_halt(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    int done;
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    done = (b->vel[0] == 0 && b->vel[1] == 0 && b->vel[2] == 0);
    if (!done)
        hy_ease_velocity(b, zero, b->rate, scale);
    hy_stop_turning(b);
    return done;
}

/* The turn-left body of 0x410648 and 0x410838: wraps the actor's angles and
 * the entry's in place, then eases the yaw rate toward the turn rate. */
static int hy_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t diff;
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    diff = ((int32_t)e->ang[2] - (int32_t)b->ang[2] + 0x1000) % 0x1000;
    if (diff == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    b->ang_vel[2] = (int16_t)hy_approach((int32_t)b->ang_vel[2], e->turn_rate, 6, scale);
    if (diff < e->turn_rate)
        b->ang_vel[2] = (int16_t)diff;
    return 0;
}

static int hy_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t diff;
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    diff = ((int32_t)b->ang[2] - (int32_t)e->ang[2] + 0x1000) % 0x1000;
    if (diff == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    b->ang_vel[2] = (int16_t)hy_approach((int32_t)b->ang_vel[2], -e->turn_rate, 6, scale);
    if (diff < e->turn_rate)
        b->ang_vel[2] = (int16_t)(-diff);
    return 0;
}

/* The short way to the entry's yaw (angle_wrap_i32 of the difference). */
static int32_t hy_yaw_diff(const ow_hy_body *b, const ow_hy_entry *e)
{
    return hy_wrap((int32_t)e->ang[2] - (int32_t)b->ang[2]);
}

int ow_hy_beh_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_turn_left(b, e, scale);
}

int ow_hy_beh_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_turn_right(b, e, scale);
}

int ow_hy_beh_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    if (d == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    return (d > 0) ? hy_turn_left(b, e, scale) : hy_turn_right(b, e, scale);
}

int ow_hy_beh_drive_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    int done;
    if (d == 0) {
        done = 1;
        b->ang_vel[2] = 0;
    } else {
        done = (d > 0) ? hy_turn_left(b, e, scale) : hy_turn_right(b, e, scale);
    }
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

int ow_hy_beh_stop_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    hy_ease_velocity(b, zero, 60, scale);
    return hy_turn_left(b, e, scale);
}

int ow_hy_beh_stop_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    static const int32_t zero[3] = {0, 0, 0};
    hy_ease_velocity(b, zero, 60, scale);
    return hy_turn_right(b, e, scale);
}

int ow_hy_beh_stop_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int32_t d = hy_yaw_diff(b, e);
    b->f50 = 0;
    if (d == 0) {
        b->ang_vel[2] = 0;
        return 1;
    }
    return (d > 0) ? ow_hy_beh_stop_turn_left(b, e, scale)
                   : ow_hy_beh_stop_turn_right(b, e, scale);
}

void ow_hy_laborer_behaviors(ow_hy_brain *br)
{
    /* laborer_setup (0x444A50): state, handler, animation, in its order. */
    ow_hy_brain_set_behavior(br, 0, ow_hy_beh_drive, 1);
    ow_hy_brain_set_behavior(br, 1, ow_hy_beh_stop, 0);
    ow_hy_brain_set_behavior(br, 2, ow_hy_beh_turn_right, 1);
    ow_hy_brain_set_behavior(br, 3, ow_hy_beh_turn_left, 1);
    ow_hy_brain_set_behavior(br, 4, ow_hy_beh_turn, 1);
    ow_hy_brain_set_behavior(br, 5, ow_hy_beh_stop_turn_right, 3);
    ow_hy_brain_set_behavior(br, 6, ow_hy_beh_stop_turn_left, 3);
    ow_hy_brain_set_behavior(br, 7, ow_hy_beh_stop_turn, 3);
    ow_hy_brain_set_behavior(br, 9, ow_hy_beh_stop, 0);
    ow_hy_brain_set_behavior(br, 8, ow_hy_beh_drive_turn, 1);
    /* state 21: 0x4115EC with animation 1, not ported yet */
    ow_hy_brain_set_behavior(br, 21, NULL, 1);
}

void ow_hy_berzerker_behaviors(ow_hy_brain *br)
{
    /* walking_berzerker_setup (0x44F3B0): state, handler, animation. The
     * laborer's handlers but for states 1 and 9 (0x4104CC); 21 (0x4115EC)
     * is not ported. */
    ow_hy_brain_set_behavior(br, 0, ow_hy_beh_drive, 1);
    ow_hy_brain_set_behavior(br, 1, ow_hy_beh_halt, 0);
    ow_hy_brain_set_behavior(br, 2, ow_hy_beh_turn_right, 1);
    ow_hy_brain_set_behavior(br, 3, ow_hy_beh_turn_left, 1);
    ow_hy_brain_set_behavior(br, 4, ow_hy_beh_turn, 1);
    ow_hy_brain_set_behavior(br, 5, ow_hy_beh_stop_turn_right, 1);
    ow_hy_brain_set_behavior(br, 6, ow_hy_beh_stop_turn_left, 1);
    ow_hy_brain_set_behavior(br, 7, ow_hy_beh_stop_turn, 1);
    ow_hy_brain_set_behavior(br, 8, ow_hy_beh_drive_turn, 1);
    ow_hy_brain_set_behavior(br, 9, ow_hy_beh_halt, 6);
    ow_hy_brain_set_behavior(br, 21, NULL, 1);
}

void ow_hy_assassin_behaviors(ow_hy_brain *br)
{
    /* walking_assassin_setup (0x419A70): state, handler, animation, in its
     * order; 11 (0x4103A0), 10 (0x410EF4) and 21 (0x4115EC) are not
     * ported. */
    ow_hy_brain_set_behavior(br, 0, ow_hy_beh_drive, 1);
    ow_hy_brain_set_behavior(br, 1, ow_hy_beh_stop, 0);
    ow_hy_brain_set_behavior(br, 2, ow_hy_beh_turn_right, 1);
    ow_hy_brain_set_behavior(br, 3, ow_hy_beh_turn_left, 1);
    ow_hy_brain_set_behavior(br, 4, ow_hy_beh_turn, 1);
    ow_hy_brain_set_behavior(br, 5, ow_hy_beh_stop_turn_right, 1);
    ow_hy_brain_set_behavior(br, 6, ow_hy_beh_stop_turn_left, 1);
    ow_hy_brain_set_behavior(br, 7, ow_hy_beh_stop_turn, 1);
    ow_hy_brain_set_behavior(br, 9, ow_hy_beh_stop, 5);
    ow_hy_brain_set_behavior(br, 11, NULL, 4);
    ow_hy_brain_set_behavior(br, 10, NULL, 6);
    ow_hy_brain_set_behavior(br, 8, ow_hy_beh_drive_turn, 1);
    ow_hy_brain_set_behavior(br, 21, NULL, 1);
}

/* ---------------------------------------------------------------------------
 * Flyer (type 1060). The handlers change roll directly, leaving its angular
 * velocity for body_tick. Turns change only the selected axis's velocity.
 * ------------------------------------------------------------------------- */

static void hy_fly_level(ow_hy_body *b, int32_t rate, int32_t scale)
{
    b->ang[1] = (int16_t)hy_approach(b->ang[1], 0, rate, scale);
}

/* 0x4110B4. Test arrival before easing velocity. Both roll updates run even
 * when the target velocity has already been reached. */
static int hy_fly_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done;
    hy_fly_level(b, 10, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    done = b->vel[0] == e->vel[0] && b->vel[1] == e->vel[1] && b->vel[2] == e->vel[2];
    if (!done)
        hy_ease_velocity(b, e->vel, b->rate, scale);
    hy_fly_level(b, 6, scale);
    return done;
}

/* 0x411168 */
static int hy_fly_wait(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    (void)b;
    (void)scale;
    e->count = hy_add(e->count, 1);
    return e->count >= e->duration;
}

/* Yaw (0x4113A4/0x41143C, braking 0x411184/0x411268) and pitch
 * (0x410C14/0x410C8C, braking 0x410A1C/0x410AD8). The sign test wraps by
 * 4095, but the distance remaining in that direction uses a 4096 circle.
 * A short final turn skips banking and finishes on the next call. */
static int hy_fly_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale, int axis, int brake)
{
    static const int32_t zero[3] = {0, 0, 0};
    int32_t d = hy_wrap((int32_t)e->ang[axis] - (int32_t)b->ang[axis]);
    int32_t remaining, speed;
    if (axis == 0)
        hy_fly_level(b, 10, scale);
    if (d == 0) {
        b->ang_vel[axis] = 0;
        return 1;
    }
    if (brake)
        hy_ease_velocity(b, zero, 10, scale);
    hy_wrap3(b->ang);
    hy_wrap3(e->ang);
    remaining = (int32_t)e->ang[axis] - (int32_t)b->ang[axis];
    remaining = ((d > 0 ? remaining : -remaining) + 0x1000) % 0x1000;
    if (remaining == 0) {
        b->ang_vel[axis] = 0;
        return 1;
    }
    if (remaining < e->turn_rate) {
        b->ang_vel[axis] = (int16_t)(d > 0 ? remaining : -remaining);
        return 0;
    }
    speed = d > 0 ? e->turn_rate : hy_sub(0, e->turn_rate);
    b->ang_vel[axis] = (int16_t)hy_approach(b->ang_vel[axis], speed, 6, scale);
    if (axis == 2) {
        int32_t bank = hy_sub(0, hy_add(speed, speed));
        b->ang[1] = (int16_t)hy_approach(b->ang[1], bank, 6, scale);
    }
    return 0;
}

static int hy_fly_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 2, 0);
}

static int hy_fly_brake_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 2, 1);
}

static int hy_fly_drive_yaw(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = hy_fly_yaw(b, e, scale);
    if (done)
        hy_fly_level(b, 10, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

static int hy_fly_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 0, 0);
}

static int hy_fly_brake_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    return hy_fly_turn(b, e, scale, 0, 1);
}

static int hy_fly_drive_pitch(ow_hy_body *b, ow_hy_entry *e, int32_t scale)
{
    int done = hy_fly_pitch(b, e, scale);
    b->rate = hy_approach(b->rate, e->rate, 10, scale);
    hy_ease_velocity(b, e->vel, b->rate, scale);
    return done;
}

void ow_hy_flyer_behaviors(ow_hy_brain *br)
{
    /* 0x4324B0..0x43256D calls 0x417EFC, which writes only the handlers. */
    if (br == NULL)
        return;
    br->handler[1]  = ow_hy_beh_halt;      /* 0x4104CC */
    br->handler[13] = hy_fly_drive;        /* 0x4110B4 */
    br->handler[14] = hy_fly_wait;         /* 0x411168 */
    br->handler[15] = hy_fly_yaw;          /* 0x4114DC */
    br->handler[16] = hy_fly_brake_yaw;    /* 0x411350 */
    br->handler[17] = hy_fly_drive_yaw;    /* 0x411530 */
    br->handler[18] = hy_fly_pitch;        /* 0x410D0C */
    br->handler[19] = hy_fly_brake_pitch;  /* 0x410BA0 */
    br->handler[20] = hy_fly_drive_pitch;  /* 0x410D80 */
}

/* ---------------------------------------------------------------------------
 * Ground following (0x447E9C, 0x437F04, 0x4481A8)
 * ------------------------------------------------------------------------- */

void ow_hy_bind_body(ow_hy_actor *a)
{
    if (a == NULL)
        return;
    a->body.pos = a->pos;
    a->body.ang = a->ang;
}

void ow_hy_ground_test(void *user, const int32_t pos[3], int32_t up_tiles,
                       int32_t down_tiles, ow_hy_ground *out)
{
    ow_hy_ground_ctx *ctx = (ow_hy_ground_ctx *)user;
    ow_col_ramp_ground rg;
    ow_col_ray_result ray;
    int32_t hi[3], lo[3];
    int found = 0, i;

    if (out == NULL)
        return;
    memset(out, 0, sizeof *out);
    if (pos == NULL)
        return;
    hi[0] = lo[0] = pos[0];
    hi[1] = lo[1] = pos[1];
    hi[2] = hy_add(pos[2], (int32_t)((uint32_t)up_tiles << 5));
    lo[2] = hy_add(pos[2], -(int32_t)((uint32_t)down_tiles << 5));

    /* terrain_height_at (0x4EBFB4) on the shared query, which keeps the
     * previous point. The original keeps only its x and y when the last
     * query was swept (+0x25); that rule is not ported. */
    memset(&rg, 0, sizeof rg);
    if (ctx != NULL && ctx->ramps != NULL) {
        found = ow_col_ramps_ground_at(ctx->ramps, pos,
                                       ctx->has_query ? ctx->query_point : NULL,
                                       &rg);
    }
    if (ctx != NULL) {
        for (i = 0; i < 3; i++)
            ctx->query_point[i] = pos[i];
        ctx->has_query = 1;
    }

    /* world_raycast (0x4C8F38) straight down, filter 0x4D2 and both flags 0:
     * no search of other instances, no stop at the first hit. */
    memset(&ray, 0, sizeof ray);
    if (ctx != NULL && ctx->scene != NULL)
        (void)ow_col_hierarchy_raycast(ctx->scene, hi, lo, 0, &ray);

    out->heightfield = ((ray.hit & 5) == 5) ? 1 : 0;
    if (ray.hit != 0) {
        out->z = ray.hit_pos[2];
        for (i = 0; i < 3; i++)
            out->n[i] = (int16_t)ray.normal[i];
    } else if (found) {
        out->z = rg.ground_z;
        for (i = 0; i < 3; i++)
            out->n[i] = rg.normal[i];
        out->terrain = 1;
    } else {
        out->n[2] = -4095;
        out->z = -320000; /* 0xFFFB1E00 */
    }
}

uint32_t ow_hy_isqrt(uint32_t v)
{
    uint32_t num = v, root = 0u, bit = 0x40000000u;
    while (bit != 0u) {
        /* sub/jl twice: signed compares of num with bit, then of what is
         * left with the root */
        if ((int32_t)num >= (int32_t)bit &&
            (int32_t)(num - bit) >= (int32_t)root) {
            num = num - bit - root;
            root = (root >> 1) | bit;
        } else {
            root >>= 1;
        }
        bit >>= 2;
    }
    return root;
}

static int32_t hy_mul(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

/* sar: an arithmetic shift, whatever the compiler does with >> on
 * negative values */
static int32_t hy_sar(int32_t v, unsigned n)
{
    return (v < 0) ? (int32_t)~(~(uint32_t)v >> n) : (int32_t)((uint32_t)v >> n);
}

/* -atan2_fixed(y, isqrt(a*a + b*b) or 1), kept to 16 bits (neg, cwde) */
static int32_t hy_tilt_angle(int32_t a, int32_t b, int32_t y)
{
    uint32_t sq = (uint32_t)hy_mul(b, b) + (uint32_t)hy_mul(a, a);
    int32_t r = (int32_t)ow_hy_isqrt(sq);
    if (r == 0)
        r = 1;
    return (int32_t)(int16_t)(uint16_t)(0u - (uint32_t)ow_col_atan2_fixed(y, r));
}

void ow_hy_move(ow_hy_actor *a, ow_hy_ground_fn ground_fn, void *user, int32_t scale)
{
    ow_hy_ground gr;
    int32_t m0[9], probe[3];
    int32_t speed, down, nz_limit, drop, thresh, ground_z;
    int i;

    if (a == NULL || !a->has_model || ground_fn == NULL)
        return;
    if (a->placed) {
        for (i = 0; i < 3; i++)
            a->model.ang[i] = a->ang[i];
        ow_col_angles_to_matrix(a->model.ang, a->model.mat);
        a->model.dirty = 1;
        for (i = 0; i < 3; i++)
            a->model.pos[i] = a->pos[i];
        return;
    }

    /* The model's angles are the last update's. */
    ow_col_angles_to_matrix(a->model.ang, m0);
    if (a->neg_normal[2] > -0x800) {
        for (i = 0; i < 3; i++)
            probe[i] = a->pos[i];
        speed = 0;
    } else {
        /* the last ground faced down: probe speed * 32 ahead */
        int32_t v[3], r[3];
        speed = a->speed;
        v[0] = 0;
        v[1] = (int32_t)((uint32_t)speed << 5);
        v[2] = 0;
        ow_col_mat3_mul_vec_t(m0, v, r);
        for (i = 0; i < 3; i++)
            probe[i] = hy_add(a->pos[i], r[i]);
    }
    down = (a->mode == 0) ? 0x14 : 0x96;
    ground_fn(user, probe, 5, down, &gr);

    nz_limit = gr.heightfield ? -0x400 : -0x60E;
    drop = hy_sub(a->pos[2], gr.z);
    thresh = hy_add((int32_t)((uint32_t)(int32_t)a->height << 5), 0x2580);
    if (drop >= thresh) {
        /* falling */
        a->f134 = 1;
        a->falling = 1;
        for (i = 0; i < 3; i++)
            a->saved_pos[i] = a->pos[i];
        a->fall_frames = hy_add(a->fall_frames, 1);
        if (speed != 0)
            ground_fn(user, a->pos, 5, down, &gr);
        ground_z = gr.z;
    } else if ((int32_t)gr.n[2] > nz_limit) {
        /* too steep: treated as level */
        a->f134 = 1;
        a->falling = 1;
        for (i = 0; i < 3; i++)
            a->saved_pos[i] = a->pos[i];
        ground_z = gr.z;
        a->fall_frames = 0;
        gr.n[0] = 0;
        gr.n[1] = 0;
        gr.n[2] = (int16_t)(uint16_t)0xF000u;
    } else {
        int32_t s = ow_col_sin_4c51c4((int32_t)a->ang[0]);
        ground_z = hy_add(gr.z, hy_sar(hy_mul(s, (int32_t)((uint32_t)speed << 5)), 12));
        a->falling = 0;
        a->f134 = 0;
        a->fall_frames = 0;
    }
    a->fell_long = (a->fall_frames >= 0x2D) ? 1 : 0;
    a->neg_normal[0] = -(int32_t)gr.n[0];
    a->neg_normal[1] = -(int32_t)gr.n[1];
    a->ground_z = ground_z;
    a->neg_normal[2] = -(int32_t)gr.n[2];

    for (i = 0; i < 3; i++)
        a->model.ang[i] = a->ang[i];
    ow_col_angles_to_matrix(a->model.ang, a->model.mat);

    if (a->mode != 1) {
        /* pitch and roll toward the ground's slope */
        static const int32_t ahead[3] = {0, 10, 0};
        static const int32_t side[3] = {10, 0, 0};
        int32_t f[3], r[3], nx, ny, nz, tilt_fwd, tilt_side;
        ow_col_mat3_mul_vec_t(a->model.mat, ahead, f);
        ow_col_mat3_mul_vec_t(a->model.mat, side, r);
        nx = gr.n[0];
        ny = gr.n[1];
        nz = gr.n[2];
        tilt_fwd = hy_tilt_angle(hy_sub(hy_mul(f[1], nz), hy_mul(f[2], ny)),
                                 hy_sub(hy_mul(f[0], nz), hy_mul(f[2], nx)),
                                 hy_sub(hy_mul(f[0], ny), hy_mul(f[1], nx)));
        tilt_side = hy_tilt_angle(hy_sub(hy_mul(r[1], nz), hy_mul(r[2], ny)),
                                  hy_sub(hy_mul(r[0], nz), hy_mul(r[2], nx)),
                                  hy_sub(hy_mul(r[0], ny), hy_mul(r[1], nx)));
        tilt_fwd = hy_wrap(tilt_fwd);
        tilt_side = hy_wrap(tilt_side);
        a->ang[0] = (int16_t)ow_body_angle_approach_i16((int32_t)a->ang[0], tilt_side, 6, scale);
        a->ang[1] = (int16_t)ow_body_angle_approach_i16((int32_t)a->ang[1], tilt_fwd, 6, scale);
    }

    if (a->mode == 0) {
        int32_t target = hy_add((int32_t)((uint32_t)(int32_t)a->height << 5), ground_z);
        int32_t z = a->pos[2];
        if (target > z) {
            a->pos[2] = hy_sar(hy_add(target, z), 1);  /* halfway up */
        } else if (a->falling) {
            int32_t d = hy_sar(hy_mul(a->fall_frames, a->fall_frames), 3);
            if (d >= 0x100)
                d = 0x100;
            a->pos[2] = hy_sub(a->pos[2], d);
        } else if (target < z) {
            a->pos[2] = target;                         /* down at once */
        }
    }

    a->model.dirty = 1;
    for (i = 0; i < 3; i++)
        a->model.pos[i] = a->pos[i];
}
