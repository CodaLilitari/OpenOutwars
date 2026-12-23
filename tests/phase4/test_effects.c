/* test_effects.c - what a mission's script sets going besides orders and
 * texts, the towers that fall, and the machine that goes round. The levels are
 * small ones of our own (small_level.h), so this needs no game files. In the
 * game's own missions all of it is the same as in the original, update by
 * update (tests/phase4/test_recordings.c). */
#include "../phase3/ow_test.h"

#include "stage.h"
#include "standalone/ow_script_fx.h"
#include "standalone/ow_structures.h"

enum { NUKE, DESTROY_ALL, TOWER = 5, BOMBS, LIGHTNING, FIELDS, NO_MINES = 10, COMETS, NO_JETS };

/* For two seconds nothing hurts him yet. Then it does, and two seconds later
 * the mission is lost. */
static void test_a_nuke(void)
{
    stage *s = stage_new();
    int32_t before;
    stage_open(s, 0, 0, 100);
    stage_run(s, 30, 0u);
    before = s->sim->player.hp;
    ow_script_effect(s->sim, NUKE);
    ow_script_effect(s->sim, NUKE); /* the second does not begin it again */
    while (s->sim->script_fx.nuke <= 120) stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sim->player.hp, before);
    OW_ASSERT_EQ_INT(s->sim->script_fx.nuke, 121);
    OW_ASSERT_EQ_INT((int)s->sim->mission_result, (int)OW_MISSION_RUNNING);
    OW_ASSERT_EQ_INT(s->sim->script_fx.nuke_level, 119 / 4 + 1 > 28 ? 28 : 119 / 4 + 1);
    OW_ASSERT(s->sounds[0x54] > 0);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(s->sim->player.hp, before - 4);
    OW_ASSERT_EQ_INT((int)s->sim->mission_result, (int)OW_MISSION_FAILED);
    stage_run(s, 200, 0u);
    OW_ASSERT(s->sim->player.hp <= 0);
    OW_ASSERT_EQ_INT(s->sim->script_fx.nuke_level, -2); /* and it is dark */
    stage_free(s);
}

/* Three seconds of them, and only an update with a bomb moves the clock. */
static void test_the_bombs(void)
{
    stage *s = stage_new();
    int updates = 0, with = 0;
    stage_open(s, 0, 0, 100);
    ow_script_effect(s->sim, BOMBS);
    OW_ASSERT_EQ_INT(s->sim->script_fx.bombs, 1);
    while (s->sim->script_fx.bombs > 0 && updates < 1000) {
        const int32_t was = s->sim->script_fx.bombs;
        stage_step(s, 0u);
        updates++;
        with += s->sim->script_fx.bombs != was;
        OW_ASSERT(s->sim->script_fx.bombs == was || s->sim->script_fx.bombs == was + 2 || s->sim->script_fx.bombs == 0);
    }
    OW_ASSERT_EQ_INT(with, 90);
    OW_ASSERT(updates > 95 && updates < 160); /* three updates in four */
    OW_ASSERT(s->sounds[0x4F] + s->sounds[0x4E] + s->sounds[0x54] > 30);
    OW_ASSERT_EQ_INT((int)s->sim->mission_result, (int)OW_MISSION_RUNNING);
    stage_free(s);
}

static int bolt_is_whole(const ow_script_bolt *b)
{
    int k;
    for (k = 0; k < 3; k++)
        if (b->points[0][k] != b->from[k] || b->points[OW_SCRIPT_BOLT_POINTS - 1][k] != b->to[k]) return 0;
    return 1;
}

/* Lightning between the pylons, by the first counter of the mission how often */
static void test_the_lightning(void)
{
    int often;
    for (often = 0; often < 2; often++) {
        stage *s = stage_new();
        int i, k, begun = 0, level = 0, along = 0;
        stage_open(s, 0, 0, 100);
        s->sim->counters[0] = often ? 0 : 20;
        ow_script_effect(s->sim, LIGHTNING);
        for (i = 0; i < 300; i++) {
            const int32_t next = s->sim->script_fx.next;
            stage_step(s, 0u);
            for (k = 0; k < OW_SCRIPT_BOLTS; k++) {
                const ow_script_bolt *b = &s->sim->script_fx.bolts[k];
                if (!b->active) continue;
                OW_ASSERT(b->ticks > 0 && b->ticks <= 120);
                if (b->ticks < 120) OW_ASSERT(bolt_is_whole(b));
            }
            if (s->sim->script_fx.next != next) {
                const ow_script_bolt *b = &s->sim->script_fx.bolts[next];
                begun++;
                OW_ASSERT_EQ_INT(b->ticks, 120);
                OW_ASSERT_EQ_INT(b->width, 0x200);
                for (k = 0; k < 3; k++) OW_ASSERT_EQ_INT(b->points[0][k], b->to[k]);
                if (b->from[2] == b->to[2])
                    level++;
                else
                    along++;
            }
        }
        OW_ASSERT(often ? begun > 50 : begun >= 3 && begun <= 5);
        if (often) OW_ASSERT(level > 10 && along > 10);
        stage_free(s);
    }
}

/* Arcs across the first field of the shaft that is not a hundred meters below
 * him yet and whose counter says that it holds */
static void test_the_force_fields(void)
{
    stage *s = stage_new();
    int i, k, field;
    static const int32_t HEIGHTS[6] = {5605, 4583, 3560, 2537, 1515, 492};
    const ow_sim_audio_event *const heard = &s->sim->audio_events[0];
    stage_open(s, 0, 0, 100);
    ow_script_effect(s->sim, FIELDS);
    s->sim->ear[0] = 11;
    s->sim->ear[1] = -22;
    s->sim->ear[2] = 33;
    for (field = 0; field <= 6; field++) {
        int seen = 0, crackles = 0;
        for (i = 0; i < 6; i++) s->sim->counters[i] = i < field ? 2 : 1;
        for (k = 0; k < OW_SCRIPT_BOLTS; k++) s->sim->script_fx.bolts[k].active = 0;
        s->sim->script_fx.wait = 0;
        for (i = 0; i < 40; i++) {
            /* he is held 80 meters under the one that is meant */
            s->sim->players[0].pos[2] = s->sim->player.pos[2] = ((field < 6 ? HEIGHTS[field] : 0) - 80) * 32;
            s->sim->players[0].hp = s->sim->player.hp = 50;
            s->sim->audio_event_count = 0u;
            ow_script_fx_step(s->sim);
            /* it crackles as long as there was an arc before this one */
            OW_ASSERT_EQ_U32(s->sim->audio_event_count, seen > 0 || (i == 0 && field > 0) ? 1u : 0u);
            if (s->sim->audio_event_count > 0u) {
                OW_ASSERT_EQ_INT(heard->sfx_id, 0x99);
                OW_ASSERT_EQ_INT((int)heard->op, seen > 0 ? (int)OW_SOUND_BEGINS : (int)OW_SOUND_ENDS);
            }
            if (seen > 0) {
                crackles++;
                OW_ASSERT_EQ_INT(heard->who, 1);
                OW_ASSERT_EQ_INT(heard->pos[0], 11);
                OW_ASSERT_EQ_INT(heard->pos[1], -22);
                OW_ASSERT_EQ_INT(heard->pos[2], HEIGHTS[field] * 32);
            }
            for (k = 0; k < OW_SCRIPT_BOLTS; k++) {
                const ow_script_bolt *b = &s->sim->script_fx.bolts[k];
                if (!b->active) continue;
                seen++;
                OW_ASSERT_EQ_INT(b->from[2], HEIGHTS[field] * 32);
                OW_ASSERT_EQ_INT(b->to[2], HEIGHTS[field] * 32);
                OW_ASSERT(b->from[0] != b->to[0]); /* never from a post to itself */
            }
        }
        OW_ASSERT(field < 6 ? seen > 20 : seen == 0);
        OW_ASSERT(field < 6 ? crackles > 20 : crackles == 0);
    }
    /* An arc that is left when the last of them is gone crackles as many meters up
     * as there have been frames, and after 301 it begins again. */
    for (i = 0; i < 4; i++) {
        static const struct { uint32_t tick; int32_t meters; } gone[4] = {{2u, 1}, {177u, 176}, {302u, 301}, {303u, 1}};
        s->sim->tick = gone[i].tick;
        s->sim->script_fx.bolts[0].active = 1;
        s->sim->script_fx.bolts[0].ticks  = 50;
        s->sim->audio_event_count = 0u;
        ow_script_fx_step(s->sim);
        OW_ASSERT_EQ_INT((int)heard->op, (int)OW_SOUND_BEGINS);
        OW_ASSERT_EQ_INT(heard->pos[2], 32 * gone[i].meters);
    }
    stage_free(s);
}

static void test_what_is_taken_from_him(void)
{
    stage *s = stage_new();
    ow_sim_remote_player *rp;
    stage_open(s, 0, 0, 100);
    stage_run(s, 20, 0u);
    rp = &s->sim->players[0];
    OW_ASSERT(rp->jet_fuel > 0);
    ow_script_effect(s->sim, NO_JETS);
    OW_ASSERT_EQ_INT(rp->jet_fuel, 0); /* at once, and he gets none again */
    stage_run(s, 60, 0u);
    OW_ASSERT_EQ_INT(rp->jet_fuel, 0);
    stage_run(s, 30, OW_SIM_ACT_JUMP);
    OW_ASSERT(rp->pos[2] < 400);
    ow_script_effect(s->sim, NO_MINES);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ids[4], 6);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ammo[4], 0);
    OW_ASSERT_EQ_INT(rp->combat.weapon_ids[5], -1);
    ow_script_effect(s->sim, COMETS); /* a minute, and then for ever: test_levels.c has one of them */
    OW_ASSERT_EQ_INT(s->sim->script_fx.comets, 3600);
    s->sim->script_fx.comets = 2;
    stage_run(s, 3, 0u);
    OW_ASSERT_EQ_INT(s->sim->script_fx.comets, 1);
    stage_free(s);
}

/* ---- towers --------------------------------------------------------------- */

/* A structure with that id: a switch whose pictures are a box and then nothing */
static uint32_t put_structure(small_level *l, uint16_t id, uint8_t count, small_box b)
{
    uint32_t pictures[4], node;
    uint8_t k;
    pictures[0] = small_solid(l, 0u, b);
    for (k = 1u; k < count; k++) pictures[k] = small_nothing(l);
    node = small_switch(l, id, 0u, count, pictures);
    small_hang(l, SMALL_THINGS, node);
    return node;
}

static void test_everything_falls(void)
{
    const small_box a = {1000, 1200, 2000, 2200, 0, 300}, b = {-1200, -1000, 2000, 2200, 0, 300};
    stage *s = stage_new();
    const uint32_t one = put_structure(&s->level, 0x1010u, 2u, a), two = put_structure(&s->level, 0xFA0u, 3u, b);
    stage_open(s, 0, -2000, 100);
    stage_run(s, 5, 0u);
    OW_ASSERT_EQ_INT(s->sim->structures.count, 2);
    ow_script_effect(s->sim, DESTROY_ALL);
    OW_ASSERT_EQ_INT(picture(s, one), 1);
    OW_ASSERT_EQ_INT(picture(s, two), 2);
    OW_ASSERT_EQ_INT(s->sim->structures.slots[0].hp, 0);
    OW_ASSERT_EQ_INT(s->sim->structures.slots[1].hp, 0);
    stage_free(s);
}

/* Anub02's: its foot has a picture for standing, one for the fall and one for
 * afterwards. It takes 60 updates, whatever the time. Then the tower breaks
 * into pieces, and what moves by itself in it goes on, though he does not look
 * there. */
static void test_a_tower(void)
{
    const small_box foot = {1000, 1200, 2000, 2200, 0, 300};
    stage *s = stage_new();
    const uint32_t node = put_structure(&s->level, 0xFA2u, 3u, foot), nothing = small_nothing(&s->level);
    const uint32_t shapes[3] = {nothing, nothing, nothing}, moves = small_moving(&s->level, 0u, 3u, shapes);
    int i;
    small_hang(&s->level, SMALL_THINGS, small_group(&s->level, 0, -3900, 300, 100u,
                                                    small_place(&s->level, 0xFA9u, 0, -3900, 300, moves)));
    stage_open(s, 0, -2000, 100);
    stage_run(s, 5, 0u);
    ow_struct_damage(s->sim, 0, 39); /* 30 points and armour 10: one short of it */
    OW_ASSERT_EQ_INT(picture(s, node), 0);
    ow_struct_damage(s->sim, 0, 11);
    OW_ASSERT_EQ_INT(picture(s, node), 1);
    OW_ASSERT_EQ_INT((int)s->sim->structures.tower_falling, 1);
    for (i = 0; i < 59; i++) {
        stage_step(s, 0u);
        OW_ASSERT_EQ_INT(picture(s, node), 1);
        OW_ASSERT_EQ_INT(s->sim->dpc.raw_data[moves + 0x0Cu], 0);
    }
    OW_ASSERT_EQ_INT(s->sounds[0x69], 1);
    OW_ASSERT(s->sounds[0x4F] > 3);
    stage_step(s, 0u);
    OW_ASSERT_EQ_INT(picture(s, node), 2);
    OW_ASSERT_EQ_INT(s->sim->dpc.raw_data[moves + 0x0Cu], 1);
    OW_ASSERT_EQ_INT((int)s->sim->structures.tower_falling, 0);
    stage_free(s);
}

/* oasis6's comes down in nine pieces, five seconds long */
static void test_the_big_tower(void)
{
    const small_box block = {-40, 40, -40, 40, -40, 40};
    stage *s = stage_new();
    uint32_t pieces[9], all, pictures[3];
    int32_t from[9][3], at[3];
    int i, k;
    for (i = 0; i < 9; i++)
        pieces[i] = small_turn(&s->level, (uint16_t)(0x1B80 + i), -1344, 27008, 4000 + i * 100, small_solid(&s->level, 0u, block));
    all = small_node(&s->level, 0x18u + 9u * 4u); /* a group with all of them */
    s->level.raw[all] = 1u;
    s->level.raw[all + 0x14u] = 9u;
    wr_le32(s->level.raw + all + 0x10u, 0x10000u);
    for (i = 0; i < 9; i++) wr_le32(s->level.raw + all + 0x18u + (uint32_t)i * 4u, small_ptr(pieces[i]));
    pictures[0] = small_nothing(&s->level);
    pictures[1] = all;
    pictures[2] = small_nothing(&s->level);
    pictures[0] = small_switch(&s->level, 0x1B89u, 0u, 3u, pictures);
    small_hang(&s->level, SMALL_THINGS, pictures[0]);
    stage_open(s, 0, 0, 100);
    for (i = 0; i < 9; i++) OW_ASSERT_EQ_INT(ow_dpc_node_place(&s->sim->dpc, pieces[i], from[i]), 1);
    ow_script_effect(s->sim, TOWER);
    OW_ASSERT_EQ_INT(picture(s, pictures[0]), 0);
    stage_run(s, 50, 0u); /* 100 ticks: only the upper three have moved */
    OW_ASSERT_EQ_INT(picture(s, pictures[0]), 1);
    for (i = 0; i < 9; i++) {
        (void)ow_dpc_node_place(&s->sim->dpc, pieces[i], at);
        OW_ASSERT_EQ_INT(memcmp(at, from[i], sizeof at) != 0, i >= 3 && i <= 5);
    }
    (void)ow_dpc_node_place(&s->sim->dpc, pieces[3], at); /* they fly apart */
    OW_ASSERT(at[0] < from[3][0] && at[1] < from[3][1]);
    (void)ow_dpc_node_place(&s->sim->dpc, pieces[5], at);
    OW_ASSERT(at[0] > from[5][0] && at[1] > from[5][1]);
    for (k = 0; k < 200 && picture(s, pictures[0]) == 1; k++) stage_step(s, 0u);
    OW_ASSERT_EQ_INT(k, 100); /* 300 ticks in all */
    OW_ASSERT_EQ_INT(picture(s, pictures[0]), 2);
    for (i = 1; i < 9; i++) {
        (void)ow_dpc_node_place(&s->sim->dpc, pieces[i], at);
        OW_ASSERT(at[2] < from[i][2]);
        if (i >= 3 && i <= 5) OW_ASSERT(at[2] <= 0x280 && at[2] > 0x280 - 300 * 3); /* these three lie now */
    }
    OW_ASSERT_EQ_INT((int)s->sim->structures.tower2_falling, 0);
    OW_ASSERT_EQ_INT(s->sounds[0x69], 1);
    stage_free(s);
}

/* OASIS2's machine goes round between four places, twenty seconds for each
 * part of its way, and shoves him aside. When it is shot it stops. */
static void test_the_machine(void)
{
    const small_box body = {-100, 100, -100, 100, -100, 100}, heart = {3000, 3100, 3000, 3100, 0, 100};
    static const int32_t WAY[4][3] = {{12173, -827, 4000}, {9137, -1954, 4000}, {12173, -827, 4000}, {14156, 1560, 4000}};
    stage *s = stage_new();
    const uint32_t machine = small_turn(&s->level, 0x100Bu, 0, 0, 300, small_solid(&s->level, 0u, body));
    int32_t at[3], *he;
    int leg, i, k;
    small_hang(&s->level, SMALL_THINGS, machine);
    (void)put_structure(&s->level, 0x100Du, 2u, heart);
    stage_open(s, 0, 0, 100);
    for (leg = 0; leg < 5; leg++) {
        for (i = 0; i < 303; i++) {
            ow_struct_mover_step(s->sim);
            s->sim->clock.seconds = 0.033f;
        }
        (void)ow_dpc_node_place(&s->sim->dpc, machine, at);
        for (k = 0; k < 3; k++) { /* half of it */
            const int32_t a = WAY[leg & 3][k], b = WAY[(leg + 1) & 3][k], apart = at[k] - (a + b) / 2;
            OW_ASSERT(apart > -20 && apart < 20);
        }
        while (s->sim->structures.mover_part > 0.0f) ow_struct_mover_step(s->sim);
    }
    he = s->sim->players[0].pos;
    (void)ow_dpc_node_place(&s->sim->dpc, machine, at);
    he[0] = at[0] - 100;
    he[1] = at[1] + 100;
    he[2] = at[2] + 0x61 + 5;
    ow_struct_mover_step(s->sim);
    OW_ASSERT_EQ_INT(he[0], at[0] - 100 - 0x40);
    OW_ASSERT_EQ_INT(he[1], at[1] + 100 + 0x40);
    OW_ASSERT_EQ_INT(he[2], at[2] + 0x61 + 5 + 0x40);
    he[0] = at[0] + 0x1C8;
    ow_struct_mover_step(s->sim);
    OW_ASSERT_EQ_INT(he[0], at[0] + 0x1C8);
    ow_struct_destroy(s->sim, s->sim->structures.slot_100d);
    (void)ow_dpc_node_place(&s->sim->dpc, machine, at);
    for (i = 0; i < 50; i++) ow_struct_mover_step(s->sim);
    {
        int32_t now[3];
        (void)ow_dpc_node_place(&s->sim->dpc, machine, now);
        OW_ASSERT_EQ_INT(memcmp(now, at, sizeof at), 0);
    }
    stage_free(s);
}

int main(void)
{
    OW_RUN_TEST(test_a_nuke);
    OW_RUN_TEST(test_the_bombs);
    OW_RUN_TEST(test_the_lightning);
    OW_RUN_TEST(test_the_force_fields);
    OW_RUN_TEST(test_what_is_taken_from_him);
    OW_RUN_TEST(test_everything_falls);
    OW_RUN_TEST(test_a_tower);
    OW_RUN_TEST(test_the_big_tower);
    OW_RUN_TEST(test_the_machine);
    OW_TEST_FINISH("effects");
}
