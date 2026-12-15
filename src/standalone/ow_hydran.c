/* OpenOutwars: the body and the behavior stack of the Hydran ground actors,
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
