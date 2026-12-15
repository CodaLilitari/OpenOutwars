#ifndef OW_HYDRAN_H
#define OW_HYDRAN_H

/* OpenOutwars: the body and the behavior stack of the Hydran ground actors,
 * ported from outwars.exe (GOG 1.00). docs/reverse-engineering.md, "Hydran
 * brain and body", describes the original.
 *
 *   - ow_hy_body_reset          <- body_reset (0x451E80)
 *   - ow_hy_body_tick           <- body_tick (0x451F30)
 *   - ow_hy_entry_clear         <- 0x451FCC
 *   - ow_hy_brain_reset         <- 0x417978
 *   - ow_hy_brain_set_behavior  <- table10c_2d0_set_417f98 (0x417F98)
 *   - ow_hy_behavior_push       <- behavior_push (0x4179EC)
 *   - ow_hy_behavior_clear_below_120 <- 0x41792C
 *   - ow_hy_behavior_stack_tick <- behavior_stack_tick (0x417DB0)
 *   - ow_hy_beh_*               <- the handlers of behavior states 0 to 8
 *                                  (beh_drive 0x4102FC .. beh_stop_turn 0x4109C0)
 *   - ow_hy_laborer_behaviors   <- the table laborer_setup (0x444A50) registers
 *
 * The body moves its actor: each tick it adds an angular velocity to the
 * actor's angles, rotates a local velocity by them and adds that to the
 * position. Behaviors set those two velocities. The brain keeps at most five
 * behaviors in descending order of priority and runs the top one's handler;
 * a handler that returns 1 is done and its behavior is popped.
 *
 * "scale" is the frame scale approach_i32 (0x4C650C) divides by ([0x52CEC4]
 * in the original), as in ow_body_approach_i32. Not ported yet: state 21's
 * handler (0x4115EC) and the AI rules that push behaviors. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_HY_MAX_BEHAVIORS 5
#define OW_HY_MAX_STATES    25   /* handler table +0x10C .. +0x16C */
#define OW_HY_CLEAR_BELOW   120  /* 0x41792C keeps priorities of 0x78 and up */

/* A behavior's entry (0x28 bytes in the original). */
typedef struct ow_hy_entry {
    int32_t vel[3];     /* +0x00 target local velocity */
    int32_t turn_rate;  /* +0x0C */
    int32_t rate;       /* +0x10 easing rate */
    int16_t ang[3];     /* +0x14 target angles; the handlers use the yaw, ang[2] */
    int32_t count;      /* +0x1C frames counted */
    int32_t duration;   /* +0x20 */
    int32_t f24;        /* +0x24 read by state 21 */
} ow_hy_entry;

/* The body (actor +0xCC). pos and ang point at the actor (hydran_bind_body,
 * 0x447E9C: +0x24 and +0x30). */
typedef struct ow_hy_body {
    int32_t  vel[3];       /* +0x00 local velocity */
    int32_t *pos;          /* +0x0C */
    int16_t *ang;          /* +0x10 */
    int32_t  prev_pos[3];  /* +0x14 */
    int16_t  prev_ang[3];  /* +0x20 */
    int32_t  rate;         /* +0x28 current easing rate */
    int32_t  f2c;          /* +0x2C */
    int32_t  world_vel[3]; /* +0x30 */
    int16_t  ang_vel[3];   /* +0x3C */
    int32_t  f44, f48, f4c;
    int32_t  f50;          /* +0x50: state 21 sets it, beh_stop_turn clears it */
    uint8_t  f54;
    int32_t  f58, f5c, f60;
    int32_t  f64;          /* +0x64: -0x1000 after a reset */
    uint8_t  f68;
    int32_t  f6c, f70, f74;
} ow_hy_body;

typedef int (*ow_hy_handler)(ow_hy_body *b, ow_hy_entry *e, int32_t scale);

/* The behavior stack of the brain (actor +0x188). */
typedef struct ow_hy_brain {
    int32_t       count;                          /* +0x04 */
    int32_t       state[OW_HY_MAX_BEHAVIORS];     /* +0x08 */
    int32_t       priority[OW_HY_MAX_BEHAVIORS];  /* +0x1C */
    int32_t       tag[OW_HY_MAX_BEHAVIORS];       /* +0x30 */
    ow_hy_entry   entry[OW_HY_MAX_BEHAVIORS];     /* +0x44 */
    ow_hy_handler handler[OW_HY_MAX_STATES];      /* +0x10C */
    int32_t       anim[OW_HY_MAX_STATES];         /* +0x2D0 */
} ow_hy_brain;

void ow_hy_body_reset(ow_hy_body *b);
void ow_hy_body_tick(ow_hy_body *b);

void ow_hy_entry_clear(ow_hy_entry *e);
void ow_hy_brain_reset(ow_hy_brain *br);
void ow_hy_brain_set_behavior(ow_hy_brain *br, int32_t state, ow_hy_handler h,
                              int32_t anim);
void ow_hy_behavior_push(ow_hy_brain *br, int32_t state, int32_t priority,
                         int32_t tag, const ow_hy_entry *e);
void ow_hy_behavior_clear_below_120(ow_hy_brain *br);
void ow_hy_behavior_stack_tick(ow_hy_brain *br, ow_hy_body *b, int32_t scale);

int ow_hy_beh_drive(ow_hy_body *b, ow_hy_entry *e, int32_t scale);           /* state 0 */
int ow_hy_beh_stop(ow_hy_body *b, ow_hy_entry *e, int32_t scale);            /* states 1, 9 */
int ow_hy_beh_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale);      /* state 2 */
int ow_hy_beh_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale);       /* state 3 */
int ow_hy_beh_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);            /* state 4 */
int ow_hy_beh_stop_turn_right(ow_hy_body *b, ow_hy_entry *e, int32_t scale); /* state 5 */
int ow_hy_beh_stop_turn_left(ow_hy_body *b, ow_hy_entry *e, int32_t scale);  /* state 6 */
int ow_hy_beh_stop_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);       /* state 7 */
int ow_hy_beh_drive_turn(ow_hy_body *b, ow_hy_entry *e, int32_t scale);      /* state 8 */

/* laborer_setup's registrations, after ow_hy_brain_reset (state 21 is left
 * unset until its handler is ported). */
void ow_hy_laborer_behaviors(ow_hy_brain *br);

#ifdef __cplusplus
}
#endif

#endif /* OW_HYDRAN_H */
