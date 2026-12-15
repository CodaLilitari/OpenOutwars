/* Synthetic tests for the Hydran body and behavior stack (ow_hydran.c), as
 * decoded from outwars.exe (docs/reverse-engineering.md, "Hydran brain and
 * body"). No game files needed. The expected values follow the decoded
 * routines; parity with the original is measured by the trace replays. */
#include "standalone/ow_hydran.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (cond) {                                                          \
            g_pass++;                                                        \
        } else {                                                             \
            fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg); \
            g_fail++;                                                        \
        }                                                                    \
    } while (0)

/* approach_i32 divides by the frame scale; at 20 a step is diff*rate/100. */
#define SCALE 20

typedef struct actor {
    int32_t pos[3];
    int16_t ang[3];
    ow_hy_body body;
    ow_hy_brain brain;
} actor;

static void actor_init(actor *a)
{
    memset(a, 0, sizeof *a);
    ow_hy_body_reset(&a->body);
    a->body.pos = a->pos;   /* hydran_bind_body (0x447E9C) */
    a->body.ang = a->ang;
    ow_hy_brain_reset(&a->brain);
    ow_hy_laborer_behaviors(&a->brain);
}

static ow_hy_entry entry(int32_t vy, int32_t turn_rate, int32_t rate,
                         int16_t yaw, int32_t duration)
{
    ow_hy_entry e;
    memset(&e, 0, sizeof e);
    e.vel[1] = vy;
    e.turn_rate = turn_rate;
    e.rate = rate;
    e.ang[2] = yaw;
    e.duration = duration;
    return e;
}

static void test_body(void)
{
    actor a;
    actor_init(&a);
    CHECK(a.body.f64 == -0x1000 && a.body.rate == 0 && a.body.vel[1] == 0,
          "body_reset: -0x1000 at +0x64, the rest zero");

    a.pos[0] = 1000; a.pos[1] = 2000; a.pos[2] = 300;
    a.body.vel[1] = 100;
    ow_hy_body_tick(&a.body);
    CHECK(a.body.prev_pos[0] == 1000 && a.body.prev_pos[1] == 2000 &&
          a.body.prev_pos[2] == 300, "body_tick saves the position first");
    CHECK(a.pos[0] == 1000 && a.pos[1] == 2100 && a.pos[2] == 300,
          "level angles: the local velocity moves along +y");

    a.body.ang_vel[2] = 1024; /* a quarter turn of yaw */
    ow_hy_body_tick(&a.body);
    CHECK(a.ang[2] == 1024 && a.body.prev_ang[2] == 0,
          "body_tick adds the angular velocity and keeps the old angles");
    CHECK((a.body.world_vel[0] == 100 || a.body.world_vel[0] == -100) &&
          a.body.world_vel[1] == 0 && a.body.world_vel[2] == 0,
          "after a quarter turn the velocity runs along x");

    a.ang[2] = 0x7FFF;
    a.body.ang_vel[2] = 1;
    a.body.vel[1] = 0;
    ow_hy_body_tick(&a.body);
    CHECK(a.ang[2] == (int16_t)-0x8000, "the angle add wraps in 16 bits");
}

static void test_push_order(void)
{
    actor a;
    ow_hy_entry e = entry(0, 0, 0, 0, 0);
    actor_init(&a);

    ow_hy_behavior_push(&a.brain, 1, 50, 0, &e);
    ow_hy_behavior_push(&a.brain, 2, 100, 0, &e);
    ow_hy_behavior_push(&a.brain, 3, 75, 0, &e);
    ow_hy_behavior_push(&a.brain, 4, 100, 7, &e);
    CHECK(a.brain.count == 4, "four behaviors pushed");
    CHECK(a.brain.state[0] == 2 && a.brain.state[1] == 4 &&
          a.brain.state[2] == 3 && a.brain.state[3] == 1,
          "descending priority, a new one after equal ones");
    CHECK(a.brain.tag[1] == 7 && a.brain.priority[2] == 75, "tags and priorities move with them");

    ow_hy_behavior_push(&a.brain, 3, 75, 0, &e);
    CHECK(a.brain.count == 4, "the same state, priority and tag again: nothing");

    ow_hy_behavior_push(&a.brain, 5, 60, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[3] == 5 && a.brain.state[4] == 1,
          "the fifth goes in its place");

    e.vel[1] = 99;
    ow_hy_behavior_push(&a.brain, 6, 80, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[2] == 6 && a.brain.entry[2].vel[1] == 99 &&
          a.brain.state[3] == 5 && a.brain.state[4] == 1,
          "full: overwrites the entry at its place without shifting");
    ow_hy_behavior_push(&a.brain, 7, 10, 0, &e);
    CHECK(a.brain.count == 5 && a.brain.state[4] == 1, "full: a lower priority is dropped");

    a.brain.priority[0] = 130;
    a.brain.priority[1] = 120;
    ow_hy_behavior_clear_below_120(&a.brain);
    CHECK(a.brain.count == 2 && a.brain.state[0] == 2 && a.brain.state[1] == 4 &&
          a.brain.state[2] == -1 && a.brain.priority[4] == -1,
          "0x41792C keeps priorities of 120 and up");
}

static void test_drive_and_pop(void)
{
    actor a;
    ow_hy_entry drive = entry(64, 0, 100, 0, 3);
    ow_hy_entry stop = entry(0, 0, 100, 0, 2);
    int32_t y0;
    int ticks = 0;
    actor_init(&a);
    ow_hy_behavior_push(&a.brain, 0, 100, 0, &drive);
    ow_hy_behavior_push(&a.brain, 1, 90, 0, &stop);

    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* rate: 0 -> 0 + (100*10)/100 = 10; vel: 0 -> 0 + (64*10)/100 = 6 */
    CHECK(a.body.rate == 10 && a.body.vel[1] == 6 && a.pos[1] == 6 &&
          a.brain.entry[0].count == 1, "first tick of drive: exact easing");

    y0 = a.pos[1];
    while (a.brain.count == 2 && ticks < 200) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        ticks++;
    }
    CHECK(a.brain.count == 1 && a.brain.state[0] == 1, "drive pops when reached, stop moves up");
    CHECK(a.body.vel[1] == 64 && a.pos[1] > y0, "drive reached its velocity");
    CHECK(a.brain.state[1] == -1 && a.brain.entry[1].vel[1] == 0, "the freed slot is cleared");

    ticks = 0;
    while (a.brain.count == 1 && ticks < 200) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        ticks++;
    }
    CHECK(a.brain.count == 0 && a.body.vel[1] == 0, "stop ends at rest");
    y0 = a.pos[1];
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.pos[1] == y0, "an empty stack still ticks the body, at rest");
}

static void test_turns(void)
{
    actor a;
    ow_hy_entry left = entry(0, 40, 0, 100, 0);
    ow_hy_entry right = entry(0, 40, 0, -100, 0);
    int ticks = 0, overshoot = 0;
    actor_init(&a);

    ow_hy_behavior_push(&a.brain, 4, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* yaw rate: 0 -> (40*6)/100 = 2, left (positive) */
    CHECK(a.body.ang_vel[2] == 2 && a.ang[2] == 2, "turn: the short way to +100 is left");
    while (a.brain.count == 1 && ticks < 500) {
        ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
        if (a.ang[2] > 100)
            overshoot = 1;
        ticks++;
    }
    CHECK(a.brain.count == 0 && a.ang[2] == 100 && !overshoot, "turn lands on the yaw without passing it");
    CHECK(a.body.ang_vel[2] == 0, "and stops turning");

    a.ang[2] = 0;
    ow_hy_behavior_push(&a.brain, 4, 100, 0, &right);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.body.ang_vel[2] < 0, "the short way to -100 is right");

    a.ang[2] = 2000;
    a.body.ang_vel[2] = 0;
    left.ang[2] = -2000;
    ow_hy_brain_reset(&a.brain);
    ow_hy_laborer_behaviors(&a.brain);
    ow_hy_behavior_push(&a.brain, 4, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    CHECK(a.body.ang_vel[2] > 0, "across the wrap the short way from 2000 to -2000 is left");

    a.ang[2] = 0;
    a.body.ang_vel[2] = 0;
    a.body.vel[1] = 50;
    left.ang[2] = 100;
    ow_hy_brain_reset(&a.brain);
    ow_hy_laborer_behaviors(&a.brain);
    a.body.f50 = 1;
    ow_hy_behavior_push(&a.brain, 7, 100, 0, &left);
    ow_hy_behavior_stack_tick(&a.brain, &a.body, SCALE);
    /* 50 -> 50 + (-50*60)/100 = 20 */
    CHECK(a.body.vel[1] == 20 && a.body.f50 == 0 && a.body.ang_vel[2] > 0,
          "stop_turn: eases to rest at rate 60, clears +0x50, turns the short way");
}

static void test_laborer_table(void)
{
    actor a;
    actor_init(&a);
    CHECK(a.brain.handler[0] == ow_hy_beh_drive && a.brain.anim[0] == 1, "state 0");
    CHECK(a.brain.handler[1] == ow_hy_beh_stop && a.brain.anim[1] == 0, "state 1");
    CHECK(a.brain.handler[9] == ow_hy_beh_stop && a.brain.anim[9] == 0, "state 9 is state 1's");
    CHECK(a.brain.handler[5] == ow_hy_beh_stop_turn_right && a.brain.anim[5] == 3, "state 5");
    CHECK(a.brain.handler[8] == ow_hy_beh_drive_turn && a.brain.anim[8] == 1, "state 8");
    CHECK(a.brain.handler[21] == NULL && a.brain.anim[21] == 1, "state 21 not ported yet");
    CHECK(a.brain.handler[10] == NULL && a.brain.count == 0, "unregistered states stay empty");
}

int main(void)
{
    test_body();
    test_push_order();
    test_drive_and_pop();
    test_turns();
    test_laborer_table();
    printf("test_hydran: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
