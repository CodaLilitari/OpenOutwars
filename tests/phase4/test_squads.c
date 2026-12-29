/* test_squads.c - squads inside the game: the player's marines, the
 * campaign's and the Hydrans. test_marines.c, test_unit_actors.c and others
 * compare what each member does with outwars.exe; this is about how the rest
 * of the game treats them: whom a shot meets, what the player's squad thinks
 * of his, what the mission's script does to them, who sees whom, and what is
 * shown and heard. It needs no game files, except for the last test, which
 * looks for the squadmates' lines among them. */
#include "platform/ow_dik_map.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_game.h"
#include "standalone/ow_marine.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_structures.h"
#include "vfs/ow_vfs.h"

#include "../phase3/ow_test.h"
#include "flat_level.h"

#include <math.h>
#include <stdlib.h>

enum { SUIT = 2, PLAYERS = 0 }; /* the player's .MIS unit is the first */

typedef struct level {
    ow_mis_mission *mis;
    ow_sim         *sim;
    ow_dpc_scene   *flat;
    uint8_t         raw[FLAT_LEVEL_BYTES];
} level;

/* A mission with up to two squadmates (-1: none) on flat ground. */
static void level_new(level *l, int32_t mate, int32_t other)
{
    memset(l, 0, sizeof *l);
    l->mis  = (ow_mis_mission *)calloc(1u, sizeof *l->mis);
    l->sim  = (ow_sim *)calloc(1u, sizeof *l->sim);
    l->flat = (ow_dpc_scene *)calloc(1u, sizeof *l->flat);
    OW_ASSERT(l->mis != NULL && l->sim != NULL && l->flat != NULL);
    init_empty_mission(l->mis);
    make_flat_level(l->raw, l->flat);
    l->mis->suit = SUIT;
    l->mis->squadmates[0] = mate;
    l->mis->squadmates[1] = other;
    l->mis->squadmates[2] = -1;
}

static void level_start(level *l)
{
    uint32_t i;
    ow_sim_init(l->sim);
    OW_ASSERT_EQ_INT(ow_sim_load(l->sim, "squads", l->mis, l->flat, NULL, 7u), 0);
    /* bounds as units.ff gives them. Without a model a shot has to come within half of one. */
    l->sim->suit_radius[0] = l->sim->suit_radius[1] = 400;
    for (i = 0u; i < l->sim->unit_count; i++)
        l->sim->actor_radius[i] = 400;
    l->sim->player.hp = l->sim->player.max_hp = 5000;
    ow_sim_sync_local_player_to_slot(l->sim);
}

static void level_free(level *l)
{
    ow_sim_destroy(l->sim);
    free(l->mis);
    free(l->flat);
    free(l->sim);
}

static void steps(level *l, int n)
{
    while (n-- > 0)
        ow_sim_step(l->sim, 33u);
}

static ow_ai_member_view look(const level *l, uint32_t ui, int member)
{
    ow_ai_member_view v;
    memset(&v, 0, sizeof v);
    (void)ow_ai_member_get(l->sim, ui, member, &v);
    return v;
}

/* One coordinate of his place. (MSVC reads no element of an array in a
 * struct that a function has returned.) */
static int32_t place(const level *l, uint32_t ui, int member, int axis)
{
    const ow_ai_member_view v = look(l, ui, member);
    return v.pos[axis];
}

/* A shot at that place from close by. by: a member of squad, or the player
 * with squad -1. Returns whether something stopped it. */
static int shoot(level *l, int32_t squad, int32_t by, int32_t weapon, const int32_t at[3])
{
    ow_combat_shot shot;
    int i;
    memset(&shot, 0, sizeof shot);
    shot.weapon = weapon;
    shot.owner_unit = squad;
    shot.owner_member = by;
    shot.owner_player_slot = squad < 0 ? l->sim->local_player_slot : -1;
    memcpy(shot.from, at, sizeof shot.from);
    shot.from[1] -= 250;
    i = ow_combat_launch(l->sim, &shot);
    if (i < 0) return -1;
    (void)ow_combat_step_world_pre(l->sim, 33u);
    if (!l->sim->projectiles[i].active) return 1;
    l->sim->projectiles[i].active = 0;
    return 0;
}

/* One of the player's rockets goes off there. */
static void explode(level *l, const int32_t at[3])
{
    ow_combat_shot shot;
    int i;
    memset(&shot, 0, sizeof shot);
    shot.weapon = OW_WEAP_ROCKET_POD;
    shot.owner_unit = shot.owner_member = -1;
    shot.owner_player_slot = l->sim->local_player_slot;
    memcpy(shot.from, at, sizeof shot.from);
    i = ow_combat_launch(l->sim, &shot);
    if (i < 0) return;
    memcpy(l->sim->projectiles[i].pos, at, sizeof shot.from);
    ow_combat_detonate(l->sim, i);
}

/* The first weapon is a rifle, which only hurts whom it touches. */
enum { RIFLE = OW_WEAP_PULSE_RIFLE };

/* ---- the squad ------------------------------------------------------------ */

static void test_the_squad_comes_along(void)
{
    level l;
    ow_ai_member_view a, b;
    level_new(&l, 0, 2);
    level_start(&l);
    steps(&l, 40);
    OW_ASSERT_EQ_INT(ow_ai_member_count(l.sim, PLAYERS), 2);
    OW_ASSERT_EQ_INT(ow_ai_is_mates(l.sim, PLAYERS), 1);
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, PLAYERS), 0);
    a = look(&l, PLAYERS, 0);
    b = look(&l, PLAYERS, 1);
    OW_ASSERT(a.alive && a.shown && a.marine && b.alive && b.shown && b.marine);
    OW_ASSERT(a.number == 0 && !a.female && a.hp == 50);
    OW_ASSERT(b.number == 1 && b.female && b.hp == 50); /* number 2 is Snowflake */
    OW_ASSERT(a.pos[2] > 90 && a.pos[2] < 104 && abs(a.pos[0]) < 1500 && abs(a.pos[1]) < 1500);
    OW_ASSERT(abs(a.pos[0] - b.pos[0]) + abs(a.pos[1] - b.pos[1]) > 100);
    OW_ASSERT_EQ_INT(ow_ai_member_get(l.sim, PLAYERS, 2, &a), 0);
    level_free(&l);

    /* Nobody comes along: the player's unit is no squad. */
    level_new(&l, -1, -1);
    level_start(&l);
    steps(&l, 3);
    OW_ASSERT_EQ_INT(ow_ai_member_count(l.sim, PLAYERS), 0);
    OW_ASSERT_EQ_INT(ow_ai_is_mates(l.sim, PLAYERS), 0);
    level_free(&l);
}

/* ---- shots ---------------------------------------------------------------- */

static void test_a_shot_meets_one_of_them(void)
{
    level l;
    uint32_t others;
    ow_ai_member_view a, b;
    level_new(&l, 0, 1);
    others = add_unit(l.mis, "Others", 200, 0, 2u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 20);

    /* the player's own shot at the second one, who feels it alone */
    b = look(&l, PLAYERS, 1);
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, b.pos), 1);
    a = look(&l, PLAYERS, 0);
    b = look(&l, PLAYERS, 1);
    OW_ASSERT(a.hp == 50 && b.hp < 50);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].hp, a.hp + b.hp);

    /* the first one's shot passes through himself, not through the other */
    OW_ASSERT_EQ_INT(shoot(&l, PLAYERS, 0, RIFLE, a.pos), 0);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, 0).hp, 50);
    OW_ASSERT_EQ_INT(shoot(&l, PLAYERS, 0, RIFLE, b.pos), 1);
    OW_ASSERT(look(&l, PLAYERS, 1).hp < b.hp);

    /* and so in a squad of the campaign */
    a = look(&l, others, 0);
    OW_ASSERT_EQ_INT(shoot(&l, (int32_t)others, 0, RIFLE, a.pos), 0);
    OW_ASSERT_EQ_INT(shoot(&l, (int32_t)others, 1, RIFLE, a.pos), 1);
    OW_ASSERT_EQ_INT(look(&l, others, 0).hp, a.hp - 1); /* 3, his armour 3, and at least 1 */
    OW_ASSERT_EQ_INT(shoot(&l, (int32_t)others, 1, 37, a.pos), 1);
    OW_ASSERT_EQ_INT(look(&l, others, 0).hp, a.hp - 1 - 12); /* 15 less 3 */
    level_free(&l);
}

/* The squads stand before the player in the list of actors: where a shot
 * touches both, it is the squadmate's. */
static void test_a_squadmate_before_the_player(void)
{
    level l;
    uint32_t foe;
    int32_t hp;
    ow_ai_member_view a;
    level_new(&l, 0, -1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 20);
    a = look(&l, PLAYERS, 0);
    memcpy(l.sim->player.pos, a.pos, sizeof a.pos);
    memcpy(l.sim->players[l.sim->local_player_slot].pos, a.pos, sizeof a.pos);
    hp = l.sim->players[l.sim->local_player_slot].hp;
    OW_ASSERT_EQ_INT(shoot(&l, (int32_t)foe, 0, RIFLE, a.pos), 1);
    OW_ASSERT(look(&l, PLAYERS, 0).hp < 50);
    OW_ASSERT_EQ_INT(l.sim->players[l.sim->local_player_slot].hp, hp);
    /* without the squadmate it is the player's */
    level_free(&l);
    level_new(&l, -1, -1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 20);
    hp = l.sim->players[l.sim->local_player_slot].hp;
    OW_ASSERT_EQ_INT(shoot(&l, (int32_t)foe, 0, RIFLE, l.sim->players[l.sim->local_player_slot].pos), 1);
    OW_ASSERT(l.sim->players[l.sim->local_player_slot].hp < hp);
    level_free(&l);
}

/* A blast hurts each of them whom it reaches. */
static void test_a_blast_reaches_them_all(void)
{
    level l;
    uint32_t foe;
    int32_t at[3], blast[3];
    ow_ai_hit hit;
    level_new(&l, -1, -1);
    foe = add_unit(l.mis, "Foe", 100, 1, 3u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 10);
    memset(&hit, 0, sizeof hit);
    hit.damage = hit.least = 10;
    memcpy(at, look(&l, foe, 1).pos, sizeof at);
    memcpy(blast, at, sizeof blast);
    OW_ASSERT_EQ_INT(ow_ai_blast(l.sim, foe, blast, 100, OW_AI_BLAST_SHOT, &hit), 1);
    OW_ASSERT(look(&l, foe, 0).hp == 40 && look(&l, foe, 1).hp == 40 && look(&l, foe, 2).hp == 40);
    /* the outer ones stand 256 to each side, and a blast reaches as far as
     * its radius and theirs together */
    memcpy(blast, at, sizeof blast);
    blast[0] = 2 * place(&l, foe, 0, 0) - at[0];
    OW_ASSERT_EQ_INT(ow_ai_blast(l.sim, foe, blast, 60, OW_AI_BLAST_STRUCTURE, &hit), 1);
    OW_ASSERT(look(&l, foe, 0).hp == 30 && look(&l, foe, 2).hp == 40);
    /* A shot's blast is a cube, a structure's is round. */
    memcpy(blast, look(&l, foe, 0).pos, sizeof blast);
    blast[0] += place(&l, foe, 0, 0) > at[0] ? 400 : -400;
    blast[1] += 400;
    memcpy(at, blast, sizeof at);
    OW_ASSERT_EQ_INT(ow_ai_blast(l.sim, foe, blast, 60, OW_AI_BLAST_STRUCTURE, &hit), 1);
    OW_ASSERT_EQ_INT(look(&l, foe, 0).hp, 30);
    memcpy(blast, at, sizeof blast);
    OW_ASSERT_EQ_INT(ow_ai_blast(l.sim, foe, blast, 60, OW_AI_BLAST_SHOT, &hit), 1);
    OW_ASSERT_EQ_INT(look(&l, foe, 0).hp, 20);
    level_free(&l);
}

/* ---- friendly fire -------------------------------------------------------- */

static void test_the_squad_turns_on_the_player(void)
{
    level l;
    int i, hits, hp;
    level_new(&l, 0, 1);
    level_start(&l);
    steps(&l, 20);
    l.sim->units[PLAYERS].invulnerable = 1;

    /* rockets that go off beside them are no insult, however many */
    for (i = 0; i < 12; i++) explode(&l, look(&l, PLAYERS, 0).pos);
    steps(&l, 1);
    OW_ASSERT_EQ_INT(ow_ai_is_mates(l.sim, PLAYERS), 1);

    /* The other's temper is his own. */
    for (i = 0; i < 6; i++)
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, look(&l, PLAYERS, 1).pos), 1);
    OW_ASSERT_EQ_INT(ow_ai_is_mates(l.sim, PLAYERS), 1);

    /* The seventh hit in a row is one too many. A rocket that meets a man is one
     * like any shot (0x4A9312). */
    for (hits = 0; hits < 20 && ow_ai_is_mates(l.sim, PLAYERS); hits++)
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, hits % 2 ? OW_WEAP_ROCKET_POD : RIFLE, look(&l, PLAYERS, 0).pos), 1);
    OW_ASSERT_EQ_INT(hits, 7);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].side, 2);
    /* They look for a target at once, and he is one. */
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].target_player, l.sim->local_player_slot);
    OW_ASSERT(look(&l, PLAYERS, 0).alive && look(&l, PLAYERS, 1).alive);
    hp = l.sim->player.hp;
    steps(&l, 200);
    OW_ASSERT(l.sim->player.hp < hp);
    OW_ASSERT(l.sim->units[PLAYERS].hp > 0);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].ai_state, OW_ORD_ATTACK);
    level_free(&l);
}

/* 0x43883C: the bolt of weapon 34 brings a man along to where it has left, and
 * hurts him there. The one beside him stays. */
static void a_bolt_pulls(int whom)
{
    level l;
    ow_combat_shot shot;
    const ow_sim_projectile *pr;
    ow_ai_member_view he, other;
    int32_t hp;
    int i, bolt;
    level_new(&l, 0, 1);
    level_start(&l);
    steps(&l, 20);
    he    = look(&l, PLAYERS, whom);
    other = look(&l, PLAYERS, !whom);
    memset(&shot, 0, sizeof shot);
    shot.weapon     = 34;
    shot.owner_unit = shot.owner_member = shot.owner_player_slot = -1;
    memcpy(shot.from, he.pos, sizeof shot.from);
    shot.from[1] -= 1500;
    bolt = ow_combat_launch(l.sim, &shot);
    OW_ASSERT(bolt >= 0);
    pr = &l.sim->projectiles[bolt];
    for (i = 0; i < 120 && !pr->has; i++) (void)ow_combat_step_world_pre(l.sim, 33u);
    OW_ASSERT(pr->active && pr->back);
    OW_ASSERT_EQ_INT(pr->has, 1);
    OW_ASSERT_EQ_INT(pr->has_player, -1);
    OW_ASSERT_EQ_INT(pr->has_squad, PLAYERS);
    OW_ASSERT_EQ_INT(pr->has_member, whom);
    OW_ASSERT_EQ_INT(place(&l, PLAYERS, whom, 1), he.pos[1]);
    hp = look(&l, PLAYERS, whom).hp;
    (void)ow_combat_step_world_pre(l.sim, 33u);
    OW_ASSERT(place(&l, PLAYERS, whom, 1) < he.pos[1] - 300 && place(&l, PLAYERS, whom, 1) > shot.from[1]);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, whom).hp, hp);
    OW_ASSERT_EQ_INT(pr->ttl, 15);
    for (i = 0; i < 20 && pr->active && pr->ttl != 1; i++) (void)ow_combat_step_world_pre(l.sim, 33u);
    OW_ASSERT(i > 0 && i < 8);
    OW_ASSERT_EQ_INT(place(&l, PLAYERS, whom, 0), shot.from[0]);
    OW_ASSERT_EQ_INT(place(&l, PLAYERS, whom, 1), shot.from[1]);
    OW_ASSERT_EQ_INT(place(&l, PLAYERS, whom, 2), shot.from[2]);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, whom).hp, hp - 20);
    OW_ASSERT_EQ_INT(place(&l, PLAYERS, !whom, 1), other.pos[1]);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, !whom).hp, other.hp);
    level_free(&l);
}

static void test_a_bolt_pulls_a_man(void)
{
    a_bolt_pulls(0);
    a_bolt_pulls(1);
}

/* With time between the shots each counts double, for he bears a grudge. */
static void test_a_grudge(void)
{
    level l;
    int hits;
    level_new(&l, 0, -1);
    level_start(&l);
    steps(&l, 20);
    l.sim->units[PLAYERS].invulnerable = 1;
    for (hits = 0; hits < 20 && ow_ai_is_mates(l.sim, PLAYERS); hits++) {
        steps(&l, 60);
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, look(&l, PLAYERS, 0).pos), 1);
    }
    OW_ASSERT_EQ_INT(hits, 4);
    level_free(&l);
}

static int heard(const ow_sim *sim, int32_t id)
{
    uint32_t i;
    int n = 0;
    for (i = 0u; i < sim->audio_event_count; i++)
        n += sim->audio_events[i].op == OW_SOUND_BEGINS && sim->audio_events[i].sfx_id == id;
    return n;
}

static void forget(level *l) { l->sim->audio_event_count = l->sim->fx_event_count = 0u; }

/* ---- the player's commands ------------------------------------------------ */

static void hold_key(level *l, uint8_t key, int down)
{
    l->sim->input.has_dik = 1;
    l->sim->input.dik_keys[key] = down ? 0x80u : 0u;
}

/* The player presses a key: it is down for one step, and up for the next. */
static void press(level *l, uint8_t key)
{
    hold_key(l, key, 1);
    steps(l, 1);
    hold_key(l, key, 0);
    l->sim->input.actions = 0u;
    steps(l, 1);
}

/* How often somebody has said that, in any of its three wordings */
static int says(const level *l, int32_t speaker, int32_t line)
{
    const int32_t id = OW_MARINE_LINES + 1000 * speaker + 10 * line;
    return heard(l->sim, id) + heard(l->sim, id + 1) + heard(l->sim, id + 2);
}

static int32_t wish(const level *l) { return ow_ai_squad_wish(l->sim, NULL); }

static int holds_fire(const level *l)
{
    int cease_fire;
    (void)ow_ai_squad_wish(l->sim, &cease_fire);
    return cease_fire;
}

/* Every command by its letter in the menu and by its action */
static void test_the_menu_of_commands(void)
{
    static const struct { uint8_t key; uint32_t act; int32_t order, line; int cease_fire; } cases[8] = {
        {OW_DIK_H, OW_SIM_ACT_SQUAD_HOLD, OW_ORD_HOLD, OW_MARINE_LINE_HOLD, 0},
        {OW_DIK_F, OW_SIM_ACT_SQUAD_FIRE, OW_ORD_HOLD, OW_MARINE_LINE_CEASE, 1},
        {OW_DIK_W, OW_SIM_ACT_SQUAD_WITHDRAW, OW_ORD_FLEE, OW_MARINE_LINE_WITHDRAW, 1},
        {OW_DIK_F, OW_SIM_ACT_SQUAD_FIRE, OW_ORD_FLEE, OW_MARINE_LINE_FIRE, 0},
        {OW_DIK_F, OW_SIM_ACT_SQUAD_FIRE, OW_ORD_FLEE, OW_MARINE_LINE_CEASE, 1},
        {OW_DIK_E, OW_SIM_ACT_SQUAD_HUNT, OW_ORD_HUNT, OW_MARINE_LINE_HUNT, 0},
        {OW_DIK_R, OW_SIM_ACT_SQUAD_REJOIN, OW_ORD_ESCORT, OW_MARINE_LINE_REJOIN, 0},
        {OW_DIK_A, OW_SIM_ACT_SQUAD_ATTACK, OW_ORD_HUNT, OW_MARINE_LINE_HUNT, 0} /* he has no target */
    };
    level l;
    uint32_t foe;
    int i, by_key;
    for (by_key = 0; by_key < 2; by_key++) {
        level_new(&l, 0, 1);
        foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 4500, 1500, 100); /* somebody to withdraw from */
        add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
        level_start(&l);
        l.sim->units[foe].invulnerable = 1;
        steps(&l, 20);
        OW_ASSERT(wish(&l) == OW_ORD_ESCORT && !holds_fire(&l));
        for (i = 0; i < 8; i++) {
            forget(&l);
            if (by_key) {
                press(&l, OW_DIK_C);
                OW_ASSERT_EQ_INT(l.sim->squad_menu, 1);
                press(&l, cases[i].key);
            } else {
                l.sim->input.actions = cases[i].act;
                steps(&l, 5); /* once, however long it is held */
                l.sim->input.actions = 0u;
                steps(&l, 1);
            }
            OW_ASSERT_EQ_INT(l.sim->squad_menu, 0);
            OW_ASSERT_EQ_INT(wish(&l), cases[i].order);
            OW_ASSERT_EQ_INT(holds_fire(&l), cases[i].cease_fire);
            OW_ASSERT_EQ_INT(says(&l, OW_MARINE_PLAYER, cases[i].line), 1);
            OW_ASSERT_EQ_INT(says(&l, 0, cases[i].line), 1);
        }
        level_free(&l);
    }
}

static void test_the_menus_letters(void)
{
    level l;
    const int32_t *aim;
    int32_t x, y, left;
    level_new(&l, 0, -1);
    level_start(&l);
    l.sim->player.combat.gender = 1;
    l.sim->players[l.sim->local_player_slot].combat.gender = 1;
    steps(&l, 20);

    /* The key opens it and closes it, and does nothing while it is held. */
    hold_key(&l, OW_DIK_C, 1);
    steps(&l, 9);
    OW_ASSERT_EQ_INT(l.sim->squad_menu, 1);
    hold_key(&l, OW_DIK_C, 0);
    steps(&l, 1);
    press(&l, OW_DIK_C);
    OW_ASSERT_EQ_INT(l.sim->squad_menu, 0);
    /* Without it the letters are no commands. */
    press(&l, OW_DIK_H);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_ESCORT);

    /* A letter that was down before goes on with what it did: he walks. */
    hold_key(&l, OW_DIK_W, 1);
    steps(&l, 10);
    press(&l, OW_DIK_C);
    y = l.sim->player.pos[1];
    steps(&l, 10);
    OW_ASSERT(l.sim->player.pos[1] > y + 100);
    OW_ASSERT(l.sim->squad_menu == 1 && wish(&l) == OW_ORD_ESCORT);
    hold_key(&l, OW_DIK_W, 0);
    steps(&l, 60);
    y = l.sim->player.pos[1];

    /* One that chooses does nothing else until he lets it go. */
    forget(&l);
    l.sim->input.dik_keys[OW_DIK_W] = 0x80u;
    steps(&l, 1);
    OW_ASSERT(l.sim->squad_menu == 0 && wish(&l) == OW_ORD_FLEE);
    OW_ASSERT_EQ_INT(says(&l, OW_MARINE_PLAYER + 1, OW_MARINE_LINE_WITHDRAW), 1); /* a woman's voice */
    for (x = 0; x < 20; x++) {
        l.sim->input.dik_keys[OW_DIK_W] = 0x80u; /* the caller passes the keys on in every step */
        steps(&l, 1);
    }
    OW_ASSERT(abs(l.sim->player.pos[1] - y) <= 2);
    hold_key(&l, OW_DIK_W, 0);
    steps(&l, 1);
    hold_key(&l, OW_DIK_W, 1);
    steps(&l, 20);
    OW_ASSERT(l.sim->player.pos[1] > y + 100);
    hold_key(&l, OW_DIK_W, 0);
    steps(&l, 30);

    /* E sets his aim straight again, but not from the menu, and A moves him aside. */
    aim = l.sim->players[0].combat.body.aim_off;
    l.sim->input.actions = OW_SIM_ACT_AIM_LEFT;
    steps(&l, 9);
    l.sim->input.actions = 0u;
    left = aim[2];
    OW_ASSERT(left < 0);
    x = l.sim->player.pos[0];
    press(&l, OW_DIK_C);
    press(&l, OW_DIK_E);
    press(&l, OW_DIK_C);
    press(&l, OW_DIK_A);
    OW_ASSERT_EQ_INT(aim[2], left);
    OW_ASSERT_EQ_INT(l.sim->player.pos[0], x);
    press(&l, OW_DIK_E);
    OW_ASSERT_EQ_INT(aim[2], 0);

    /* There are no squads in a network game. */
    press(&l, OW_DIK_C);
    press(&l, OW_DIK_R);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_ESCORT);
    l.sim->mission.multiplayer = 1;
    press(&l, OW_DIK_C);
    OW_ASSERT_EQ_INT(l.sim->squad_menu, 0);
    l.sim->input.actions = OW_SIM_ACT_SQUAD_HOLD;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_ESCORT);
    level_free(&l);

    /* When all are dead nobody answers, and nothing is said. */
    level_new(&l, 0, -1);
    level_start(&l);
    steps(&l, 20);
    while (look(&l, PLAYERS, 0).alive)
        explode(&l, look(&l, PLAYERS, 0).pos);
    steps(&l, 5);
    forget(&l);
    press(&l, OW_DIK_C);
    press(&l, OW_DIK_H);
    OW_ASSERT(l.sim->squad_menu == 0 && wish(&l) == OW_ORD_ESCORT);
    OW_ASSERT_EQ_INT(says(&l, OW_MARINE_PLAYER, OW_MARINE_LINE_HOLD), 0);
    /* and the menu is gone with the next mission */
    press(&l, OW_DIK_C);
    OW_ASSERT_EQ_INT(l.sim->squad_menu, 1);
    ow_sim_reset(l.sim, 7u);
    OW_ASSERT_EQ_INT(l.sim->squad_menu, 0);
    level_free(&l);
}

static int32_t from_player(const level *l, int member)
{
    const ow_ai_member_view v = look(l, PLAYERS, member);
    return abs(v.pos[0] - l->sim->player.pos[0]) + abs(v.pos[1] - l->sim->player.pos[1]);
}

/* How many shots of theirs are in the air */
static int shots_of_mates(const level *l)
{
    int i, n = 0;
    for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++)
        n += l->sim->projectiles[i].active && l->sim->projectiles[i].owner_unit == PLAYERS &&
             l->sim->projectiles[i].owner_player_slot < 0;
    return n;
}

static int they_shoot(level *l, int n)
{
    int shots = 0;
    while (n-- > 0) {
        steps(l, 1);
        shots += shots_of_mates(l);
    }
    return shots;
}

static void tell(level *l, uint32_t act)
{
    l->sim->input.actions = act;
    steps(l, 1);
    l->sim->input.actions = 0u;
}

static int32_t between(const level *l, uint32_t a, uint32_t b)
{
    return abs(place(l, a, 0, 0) - place(l, b, 0, 0)) + abs(place(l, a, 0, 1) - place(l, b, 0, 1));
}

/* and what they make of it */
static void test_the_squad_does_as_told(void)
{
    level l;
    uint32_t foe;
    ow_ai_member_view a;
    int32_t far_off;

    /* He goes away and they stay, and then they come after him. */
    level_new(&l, 0, 1);
    level_start(&l);
    steps(&l, 40);
    tell(&l, OW_SIM_ACT_SQUAD_HOLD);
    a = look(&l, PLAYERS, 1);
    l.sim->input.actions = OW_SIM_ACT_BACK;
    steps(&l, 200);
    OW_ASSERT(abs(place(&l, PLAYERS, 1, 0) - a.pos[0]) < 60 && abs(place(&l, PLAYERS, 1, 1) - a.pos[1]) < 60);
    OW_ASSERT(from_player(&l, 0) > 2500 && from_player(&l, 1) > 2500);
    tell(&l, OW_SIM_ACT_SQUAD_REJOIN);
    steps(&l, 150);
    OW_ASSERT(from_player(&l, 0) < 1500 && from_player(&l, 1) < 1500);
    /* There is nobody to hunt, nor to withdraw from: they come back at once. */
    forget(&l);
    tell(&l, OW_SIM_ACT_SQUAD_HUNT);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_HUNT);
    steps(&l, 5);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_ESCORT);
    tell(&l, OW_SIM_ACT_SQUAD_WITHDRAW);
    steps(&l, 5);
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_ESCORT);
    level_free(&l);

    /* They shoot at a foe whom they see, unless he forbids it. */
    level_new(&l, 0, 1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 3000, 4500, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    l.sim->units[foe].invulnerable = 1;
    steps(&l, 40);
    OW_ASSERT(they_shoot(&l, 100) > 20);
    tell(&l, OW_SIM_ACT_SQUAD_FIRE);
    steps(&l, 60); /* what was in the air */
    OW_ASSERT_EQ_INT(they_shoot(&l, 100), 0);
    tell(&l, OW_SIM_ACT_SQUAD_FIRE);
    OW_ASSERT(they_shoot(&l, 100) > 20);
    /* On a hunt they go for him, and withdrawing they go away from him. */
    far_off = between(&l, PLAYERS, foe);
    OW_ASSERT(from_player(&l, 0) < 1500 && far_off > 5000);
    tell(&l, OW_SIM_ACT_SQUAD_FIRE);
    tell(&l, OW_SIM_ACT_SQUAD_HUNT); /* and shoot */
    OW_ASSERT(they_shoot(&l, 200) > 20);
    OW_ASSERT(between(&l, PLAYERS, foe) < 3000 && from_player(&l, 0) > 2500);
    tell(&l, OW_SIM_ACT_SQUAD_WITHDRAW);
    steps(&l, 200);
    OW_ASSERT(between(&l, PLAYERS, foe) > far_off);
    level_free(&l);
}

/* ---- his target ----------------------------------------------------------- */

/* The unit that he has as his target, or -1 */
static int32_t target(const level *l)
{
    const ow_aim *t = &l->sim->player.combat.target;
    return t->kind == OW_AIM_ACTOR ? ow_ai_actor_unit(l->sim, t->index) : -1;
}

static void turn_to(level *l, float yaw)
{
    l->sim->player.yaw_deg = yaw;
    steps(l, 1);
}

static void test_the_target(void)
{
    level l;
    uint32_t ahead, aside, i;
    const ow_player_combat_ext *pc;
    static char text[16384];
    char want[160];
    int32_t hp;
    int shot = -1;
    level_new(&l, 0, 1);
    ahead = add_unit(l.mis, "Ahead", 1020, 1, 2u, 0u, 0, 6000, 100);
    add_order(&l.mis->units[ahead], OW_ORD_FREEZE, 5u, 0, 0, 0);
    aside = add_unit(l.mis, "Aside", 1020, 1, 1u, 0u, 4000, 5000, 100);
    add_order(&l.mis->units[aside], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    pc = &l.sim->player.combat;
    tell(&l, OW_SIM_ACT_SQUAD_HOLD); /* or they would go and shoot */
    tell(&l, OW_SIM_ACT_SQUAD_FIRE);
    steps(&l, 5);

    /* By itself he has whoever is ahead of him, and within a rifle's reach. */
    turn_to(&l, 0.0f);
    OW_ASSERT(target(&l) == (int32_t)ahead && !pc->lock.locked && pc->target_in_range);
    for (i = 0u; i < 3u; i++)
        OW_ASSERT_EQ_INT(pc->target.pos[i], place(&l, ahead, pc->target.index % 2, (int)i));
    turn_to(&l, 12.0f);
    OW_ASSERT(target(&l) < 0 && !pc->target_in_range);
    turn_to(&l, 37.0f);
    OW_ASSERT_EQ_INT(target(&l), aside);

    /* With the key it is whoever is nearest to the middle, and he keeps him. */
    turn_to(&l, 12.0f);
    forget(&l);
    press(&l, OW_DIK_RETURN);
    OW_ASSERT(target(&l) == (int32_t)ahead && pc->lock.locked);
    OW_ASSERT_EQ_INT(heard(l.sim, OW_LOCK_SOUND), 1);
    turn_to(&l, 37.0f);
    OW_ASSERT_EQ_INT(target(&l), ahead);
    turn_to(&l, 170.0f);
    OW_ASSERT_EQ_INT(target(&l), ahead);
    /* The key again is for whoever is nearest now. */
    turn_to(&l, 25.0f);
    press(&l, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(target(&l), aside);
    OW_ASSERT_EQ_INT(heard(l.sim, OW_LOCK_SOUND), 2);
    press(&l, OW_DIK_BACK);
    OW_ASSERT(target(&l) < 0 && !pc->lock.locked);
    OW_ASSERT_EQ_INT(heard(l.sim, OW_LOCK_SOUND_LOST), 1);

    /* A guided missile goes for it. */
    turn_to(&l, 25.0f);
    press(&l, OW_DIK_RETURN);
    l.sim->players[0].combat.weapon_ids[2] = l.sim->player.combat.weapon_ids[2] = OW_WEAP_GUIDED_MISSILE;
    l.sim->players[0].combat.weapon_ammo[2] = l.sim->player.combat.weapon_ammo[2] = 5;
    l.sim->players[0].combat.weapon_cd_ticks[2] = l.sim->player.combat.weapon_cd_ticks[2] = 0;
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(l.sim, 0, 2), 1);
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++)
        if (l.sim->projectiles[i].active && l.sim->projectiles[i].weapon_id == OW_WEAP_GUIDED_MISSILE) shot = (int)i;
    OW_ASSERT(shot >= 0 && l.sim->projectiles[shot].aim.kind == OW_AIM_ACTOR);
    OW_ASSERT_EQ_INT(l.sim->projectiles[shot].aim.index, pc->target.index);
    l.sim->projectiles[shot].active = 0;

    /* So do they when he tells them to, and for nobody else any more once they
     * have looked around again. */
    l.sim->units[aside].invulnerable = 1;
    forget(&l);
    press(&l, OW_DIK_C);
    press(&l, OW_DIK_A);
    OW_ASSERT(wish(&l) == OW_ORD_ATTACK && !holds_fire(&l));
    OW_ASSERT_EQ_INT(says(&l, OW_MARINE_PLAYER, OW_MARINE_LINE_ATTACK), 1);
    steps(&l, 60);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].target_unit, aside);
    hp = look(&l, ahead, 0).hp + look(&l, ahead, 1).hp;
    OW_ASSERT(they_shoot(&l, 140) > 20);
    OW_ASSERT(between(&l, PLAYERS, aside) < 2000 && between(&l, PLAYERS, ahead) > 4000);
    OW_ASSERT_EQ_INT(look(&l, ahead, 0).hp + look(&l, ahead, 1).hp, hp);

    /* Whoever plays by reading the state is told all that. */
    OW_ASSERT(ow_sim_serialize_state_json(l.sim, text, sizeof text) > 0);
    snprintf(want, sizeof want, "\"target\":{\"unit\":%d,\"player\":-1,\"pos\":[%d,%d,%d],\"locked\":true,",
             (int)aside, (int)pc->target.pos[0], (int)pc->target.pos[1], (int)pc->target.pos[2]);
    OW_ASSERT(strstr(text, want) != NULL);
    OW_ASSERT(strstr(text, "\"squad\":{\"members\":2,\"alive\":2,\"order\":\"attack\",\"cease_fire\":false,"
                           "\"menu\":false}") != NULL);

    /* He has nobody any more once the other is dead, */
    l.sim->units[aside].invulnerable = 0;
    forget(&l);
    while (look(&l, aside, 0).alive)
        explode(&l, look(&l, aside, 0).pos);
    steps(&l, 1);
    OW_ASSERT(target(&l) != (int32_t)aside && !pc->lock.locked);
    OW_ASSERT_EQ_INT(heard(l.sim, OW_LOCK_SOUND_LOST), 1);
    /* and never one of his own, */
    while (look(&l, ahead, 0).alive || look(&l, ahead, 1).alive)
        explode(&l, look(&l, ahead, look(&l, ahead, 1).alive).pos);
    turn_to(&l, 180.0f);
    memcpy(l.sim->player.pos, look(&l, PLAYERS, 0).pos, sizeof l.sim->player.pos);
    l.sim->player.pos[1] += 1500;
    press(&l, OW_DIK_RETURN);
    OW_ASSERT(target(&l) < 0);
    /* unless they have turned on him. */
    l.sim->units[PLAYERS].invulnerable = 1;
    while (ow_ai_is_mates(l.sim, PLAYERS))
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, look(&l, PLAYERS, 0).pos), 1);
    press(&l, OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(target(&l), PLAYERS);
    /* The dead find nobody any more (+0x4610). */
    press(&l, OW_DIK_BACK);
    turn_to(&l, 0.0f);
    OW_ASSERT(target(&l) < 0);
    l.sim->player.combat.body.death_timer_4610 = l.sim->players[0].combat.body.death_timer_4610 = 5000;
    turn_to(&l, 180.0f);
    press(&l, OW_DIK_RETURN);
    OW_ASSERT(target(&l) < 0);
    l.sim->player.combat.body.death_timer_4610 = l.sim->players[0].combat.body.death_timer_4610 = 0;
    turn_to(&l, 180.0f);
    OW_ASSERT_EQ_INT(target(&l), PLAYERS);
    level_free(&l);
}

/* How well somebody has to show, and who is there at all */
static void test_who_can_be_a_target(void)
{
    static ow_lock_actor who[OW_AI_LOCK_ACTORS];
    static char text[16384];
    level l;
    uint32_t foe, turret, thing;
    int i, there = 0;
    const ow_player_combat_ext *pc;
    ow_ai_member_view v;
    level_new(&l, 0, -1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 2u, 0u, 0, 24000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    turret = add_unit(l.mis, "Turret", 1100, 1, 1u, 0u, 20000, -20000, 100);
    thing = add_unit(l.mis, "Thing", 9000, 1, 1u, 0u, -6000, 0, 100);
    add_order(&l.mis->units[thing], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    pc = &l.sim->player.combat;
    tell(&l, OW_SIM_ACT_SQUAD_HOLD);
    steps(&l, 5);

    /* The foes are straight ahead, but do not show so far off, unless he has
     * the pickup for the sensors or the mission makes everybody show. */
    turn_to(&l, 0.0f);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING && 32 * look(&l, foe, 0).signature < 24000);
    l.sim->player.combat.sensor_shield_ticks = l.sim->players[0].combat.sensor_shield_ticks = 100;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(target(&l), foe);
    l.sim->player.combat.sensor_shield_ticks = l.sim->players[0].combat.sensor_shield_ticks = 0;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING);
    l.sim->mission.atmo_raw.sensor_degradation = 1000u;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(target(&l), foe);
    /* Closer by it does as it is, and not where the sensors are bad. */
    l.sim->player.pos[1] = 9000;
    l.sim->mission.atmo_raw.sensor_degradation = 0u;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(target(&l), foe);
    l.sim->mission.atmo_raw.sensor_degradation = 10u;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING);
    l.sim->mission.atmo_raw.sensor_degradation = 100u;

    /* Each has his place in the table of actors: the squadmate, the two and
     * the turret. The thing has one as well, but nobody is there. */
    ow_ai_lock_actors(l.sim, 0, who, OW_AI_LOCK_ACTORS);
    for (i = 0; i < OW_AI_LOCK_ACTORS; i++) there += who[i].there;
    OW_ASSERT_EQ_INT(there, 4);
    OW_ASSERT(who[0].friendly && !who[1].friendly && !who[2].friendly && !who[3].friendly);
    OW_ASSERT(!who[0].turret && !who[1].turret && !who[2].turret && who[3].turret);
    OW_ASSERT(ow_ai_actor_unit(l.sim, 2) == (int32_t)foe && ow_ai_actor_unit(l.sim, 3) == (int32_t)turret);
    OW_ASSERT(ow_ai_actor_unit(l.sim, 5) < 0 && ow_ai_actor_unit(l.sim, -1) < 0);
    v = look(&l, foe, 1);
    OW_ASSERT(who[2].signature == v.signature && memcmp(who[2].pos, v.pos, sizeof v.pos) == 0);
    explode(&l, v.pos);
    while (look(&l, foe, 1).alive) explode(&l, look(&l, foe, 1).pos);
    who[2].signature = -77;
    ow_ai_lock_actors(l.sim, 1, who, 2);
    OW_ASSERT(!who[0].friendly && who[1].friendly && who[2].signature == -77);
    ow_ai_lock_actors(l.sim, 1, who, 3);
    OW_ASSERT(who[0].there && !who[2].there);

    /* A unit of a kind that the original does not have is a target as a whole. */
    l.sim->player.pos[1] = 0;
    turn_to(&l, -90.0f);
    OW_ASSERT(pc->target.kind == OW_AIM_SQUAD && pc->target.index == (int32_t)thing);
    OW_ASSERT_EQ_INT(pc->target.pos[0], l.sim->units[thing].pos[0]);
    OW_ASSERT(ow_sim_serialize_state_json(l.sim, text, sizeof text) > 0 &&
              strstr(text, "\"target\":{\"unit\":3,") != NULL);
    /* He loses it when there is something in between, here the ground. */
    press(&l, OW_DIK_RETURN);
    OW_ASSERT(pc->lock.locked);
    l.sim->units[thing].pos[2] = -2500;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING && !pc->lock.locked);
    l.sim->units[thing].pos[2] = 100;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_SQUAD && !pc->lock.locked);
    tell(&l, OW_SIM_ACT_SQUAD_ATTACK); /* but they cannot be sent for it */
    OW_ASSERT_EQ_INT(wish(&l), OW_ORD_HUNT);
    l.sim->units[thing].side = 0;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING);
    l.sim->units[thing].side = 1;
    l.sim->units[thing].alive = 0;
    steps(&l, 1);
    OW_ASSERT(pc->target.kind == OW_AIM_NOTHING);

    /* Whoever begins anew, or in another suit, has no target. */
    l.sim->units[thing].alive = 1;
    for (i = 0; i < 2; i++) {
        l.sim->player.pos[0] = l.sim->player.pos[1] = 0;
        turn_to(&l, -90.0f);
        press(&l, OW_DIK_RETURN);
        pc = &l.sim->players[0].combat;
        OW_ASSERT(pc->lock.locked && pc->target.kind == OW_AIM_SQUAD && pc->target_in_range);
        if (i == 0) ow_combat_respawn_player(l.sim, 0);
        else ow_combat_apply_suit_loadout(l.sim, 0, 3, 0, l.mis->weapons);
        OW_ASSERT(pc->lock.actor == -1 && !pc->lock.locked && !pc->target_in_range);
        OW_ASSERT(pc->target.kind == OW_AIM_NOTHING && pc->target.pos[0] == 0);
    }
    ow_sim_reset(l.sim, 7u);
    OW_ASSERT_EQ_INT(l.sim->player.combat.lock.actor, -1);
    level_free(&l);
}

/* In a network game the targets are other players: anybody where each is for
 * himself, the other team where there are teams, and where all count as one
 * side only whom he chooses with the key. */
static void test_a_player_as_the_target(void)
{
    static const struct { uint8_t mode; int32_t team; int by_itself, by_key; } cases[7] = {
        {OW_MP_MODE_FFA, 0, 1, 1},         {OW_MP_MODE_ASSASSIN, 1, 0, 1}, {OW_MP_MODE_SMEAR_CYBORG, 1, 0, 1},
        {OW_MP_MODE_TEAM_WAR, 0, 0, 0},    {OW_MP_MODE_TEAM_WAR, 1, 1, 1}, {OW_MP_MODE_CTF, 1, 1, 1},
        {OW_MP_MODE_RUGBY, 0, 0, 0}
    };
    level l;
    int i;
    for (i = 0; i < 7; i++) {
        const ow_player_combat_ext *pc;
        ow_sim_remote_player *other;
        level_new(&l, -1, -1);
        level_start(&l);
        pc = &l.sim->player.combat;
        steps(&l, 5);
        other = &l.sim->players[1];
        *other = l.sim->players[0];
        other->combat.team = cases[i].team;
        other->pos[1] += 5000;
        l.sim->mission.multiplayer = 1;
        l.sim->mp_mode = cases[i].mode;
        steps(&l, 1);
        OW_ASSERT_EQ_INT(pc->target.kind, cases[i].by_itself ? OW_AIM_PLAYER : OW_AIM_NOTHING);
        tell(&l, OW_SIM_ACT_LOCK);
        steps(&l, 1);
        OW_ASSERT_EQ_INT(pc->target.kind, cases[i].by_key ? OW_AIM_PLAYER : OW_AIM_NOTHING);
        OW_ASSERT_EQ_INT(pc->lock.locked, cases[i].by_key);
        if (cases[i].by_key) {
            OW_ASSERT(pc->target.index == 1 && pc->target.pos[1] == other->pos[1]);
            /* The other can have him as well, which is not heard here. */
            other->yaw_deg = 180.0f;
            other->last_input.actions = OW_SIM_ACT_LOCK;
            forget(&l);
            steps(&l, 2);
            other->last_input.actions = 0u;
            OW_ASSERT(other->combat.target.kind == OW_AIM_PLAYER && other->combat.target.index == 0);
            OW_ASSERT_EQ_INT(heard(l.sim, OW_LOCK_SOUND), 0);
            other->combat.cloak_ticks = 100; /* he cannot be seen now */
            steps(&l, 2);
            OW_ASSERT_EQ_INT(pc->target.kind, OW_AIM_NOTHING);
            other->combat.cloak_ticks = 0;
            steps(&l, 1);
            tell(&l, OW_SIM_ACT_LOCK);
            OW_ASSERT_EQ_INT(pc->target.kind, OW_AIM_PLAYER);
            other->active = 0; /* he has left */
            steps(&l, 1);
            OW_ASSERT_EQ_INT(pc->target.kind, OW_AIM_NOTHING);
        }
        level_free(&l);
    }
}

/* ---- in the way ------------------------------------------------------------ */

/* A model that is one box, so far to every side of its middle */
#define BOX_BYTES 0x100u
static void box_model(uint8_t raw[BOX_BYTES], ow_dpc_scene *model, uint16_t type, int32_t half)
{
    static const uint32_t base = 0x80010000u;
    memset(raw, 0, BOX_BYTES);
    memcpy(raw, "DCPM", 4u);
    wr_le32(raw + 0x04u, 0x43u);
    wr_le32(raw + 0x0Cu, base);
    wr_le32(raw + 0x10u, 5u);
    wr_le32(raw + 0x14u, base + 0x20u);
    wr_le32(raw + 0x20u, 1u);
    wr_le32(raw + 0x24u, base + 0x40u);
    raw[0x40u] = 1u;
    wr_le16(raw + 0x42u, type);
    wr_le32(raw + 0x50u, (uint32_t)(2 * half));
    raw[0x54u] = 1u;
    wr_le32(raw + 0x58u, base + 0x80u);
    write_op8_aabb(raw, 0x80u, -1, -half, half, -half, half, -half, half);
    OW_ASSERT_EQ_INT(ow_dpc_parse(raw, BOX_BYTES, NULL, model), 0);
}

/* He walks straight on for so long, or for less when he is that far. Returns
 * how near he has come to the place, along the ground. */
static float walks_by(level *l, int slot, int n, int32_t until, int32_t x, int32_t y)
{
    const ow_sim_remote_player *who = &l->sim->players[slot];
    ow_sim_input in;
    float nearest = 1e9f;
    memset(&in, 0, sizeof in);
    in.actions = OW_SIM_ACT_FORWARD;
    if (slot == l->sim->local_player_slot) ow_sim_set_input(l->sim, &in);
    else l->sim->players[slot].last_input.actions = OW_SIM_ACT_FORWARD;
    while (n-- > 0 && who->pos[1] < until) {
        float dx, dy;
        steps(l, 1);
        dx = (float)(who->pos[0] - x);
        dy = (float)(who->pos[1] - y);
        if (sqrtf(dx * dx + dy * dy) < nearest) nearest = sqrtf(dx * dx + dy * dy);
    }
    in.actions = 0u;
    if (slot == l->sim->local_player_slot) ow_sim_set_input(l->sim, &in);
    return nearest;
}

/* A laborer who stands there stops the player's body: he slides along it and
 * goes past, as along a wall. So does everybody else of the network game whose
 * computer this one is the host of. When it is dead he walks over the place, as
 * he does when nobody knows how it is made, or when its squad is out of sight. */
static void test_somebody_in_the_way(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, -1, 0};
    enum { HALF = 200, ALIVE = 0, HIS_GUEST, DEAD, NO_MODEL, OUT_OF_SIGHT, CASES };
    static uint8_t raw[BOX_BYTES];
    static ow_dpc_scene box;
    int i;
    box_model(raw, &box, 1020, HALF);
    for (i = 0; i < CASES; i++) {
        const int slot = i == HIS_GUEST ? 1 : 0;
        level l;
        uint32_t foe;
        float near_by;
        level_new(&l, -1, -1);
        foe = add_unit(l.mis, "Foe", 1020, 0, 1u, 0u, 0, 2000, 100);
        add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
        level_start(&l);
        l.sim->units[foe].unarmed = 1;
        if (i != NO_MODEL) l.sim->actor_model[foe] = &box;
        steps(&l, 5);
        OW_ASSERT_EQ_INT(l.sim->crowd.count, i != NO_MODEL);
        if (i == HIS_GUEST) {
            l.sim->players[1] = l.sim->players[0];
            l.sim->player.pos[0] = 9000;
            ow_sim_sync_local_player_to_slot(l.sim);
        } else if (i == DEAD) {
            ow_ai_hurt(l.sim, foe, 0, &deadly);
            OW_ASSERT_EQ_INT(l.sim->crowd.count, 0); /* from that moment on, and not from the next update */
        } else if (i == OUT_OF_SIGHT) {
            level_free(&l); /* once more, with nine squads nearer to him */
            level_new(&l, -1, -1);
            foe = add_unit(l.mis, "Foe", 1020, 0, 1u, 0u, 0, 2000, 100);
            while (l.mis->unit_count < 11u)
                add_order(&l.mis->units[add_unit(l.mis, "Near", 1020, 0, 1u, 0u, 500, 0, 100)], OW_ORD_FREEZE, 5u, 0, 0, 0);
            level_start(&l);
            l.sim->actor_model[foe] = &box;
            steps(&l, 1);
            OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, foe), 1);
            OW_ASSERT_EQ_INT(l.sim->crowd.count, 0);
            level_free(&l);
            continue;
        }
        near_by = walks_by(&l, slot, 150, 3000, 0, 2000);
        if (i == ALIVE || i == HIS_GUEST) {
            OW_ASSERT(near_by > HALF && near_by < HALF + 200);
            OW_ASSERT(abs(l.sim->players[slot].pos[0]) > HALF && l.sim->players[slot].pos[1] > 2000);
        } else {
            OW_ASSERT(near_by < 60 && l.sim->players[slot].pos[1] >= 3000);
        }
        OW_ASSERT_EQ_INT(place(&l, foe, 0, 0), 0); /* and nobody pushes it away */
        OW_ASSERT_EQ_INT(place(&l, foe, 0, 1), 2000);
        level_free(&l);
    }
    { /* Of two each is where he is. The one who got his visual last comes first. */
        level l;
        uint32_t foes;
        level_new(&l, -1, -1);
        foes = add_unit(l.mis, "Foes", 1020, 0, 2u, 1u, 0, 2000, 100);
        add_order(&l.mis->units[foes], OW_ORD_FREEZE, 5u, 0, 0, 0);
        level_start(&l);
        l.sim->units[foes].unarmed = 1;
        l.sim->actor_model[foes] = &box;
        steps(&l, 5);
        OW_ASSERT_EQ_INT(l.sim->crowd.count, 2);
        OW_ASSERT(place(&l, foes, 0, 0) != place(&l, foes, 1, 0) || place(&l, foes, 0, 1) != place(&l, foes, 1, 1));
        for (i = 0; i < 2; i++) {
            const ow_ai_member_view v = look(&l, foes, i);
            OW_ASSERT(memcmp(l.sim->crowd.visuals[1 - i].pos, v.visual_pos, sizeof v.visual_pos) == 0);
        }
        { /* and when that one dies, the other stays */
            const ow_ai_member_view v = look(&l, foes, 0);
            ow_ai_hurt(l.sim, foes, 1, &deadly);
            OW_ASSERT_EQ_INT(l.sim->crowd.count, 1);
            OW_ASSERT(memcmp(l.sim->crowd.visuals[0].pos, v.visual_pos, sizeof v.visual_pos) == 0);
        }
        level_free(&l);
    }
    ow_dpc_free(&box);
}

/* How many of the points of a player's body somebody would stop there */
static int touched(const ow_sim *sim, int32_t x, int32_t y, int32_t z)
{
    static const int16_t upright[3] = {0, 0, 0};
    const int32_t at[3] = {x, y, z};
    ow_col_part part;
    ow_col_hit hits[OW_COL_MAX_PROBES];
    int k, n = 0;
    memset(hits, 0, sizeof hits);
    ow_col_setup_player_part(&part, at, upright, 0);
    ow_col_collide_crowd(&sim->crowd, 0, &part, part.rot, part.pos, hits);
    for (k = 0; k < (int)OW_COL_PLAYER_PROBES; k++)
        n += hits[k].hit != 0;
    return n;
}

/* The same in a cube of places around one, seven to a side */
static int touched_about(const ow_sim *sim, const int32_t at[3], int32_t up, int32_t step)
{
    int i, n = 0;
    for (i = 0; i < 343; i++)
        n += touched(sim, at[0] + (i % 7 - 3) * step, at[1] + (i / 7 % 7 - 3) * step, at[2] + up + (i / 49 - 3) * step);
    return n;
}

/* With the game's files. A squadmate is in the way as she stands, but not after
 * she has fallen. (A man would go by the player's pose, who wears the same
 * suit.) Of the two turrets the one of ANUB03 is a picture only, and
 * nobody bumps into it. */
static void test_comrades_and_turrets_in_the_way(void)
{
    static const char *const missions[2] = {"Anub02", "ANUB03"};
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 0, 1};
    const char *dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    const ow_sim *sim;
    const ow_col_visual *mate;
    ow_ai_member_view v;
    level l;
    int i, k;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "rag02", NULL, 1u), 0);
    sim = ow_game_sim(game);
    level_new(&l, 2, -1);
    level_start(&l);
    for (i = 0; i < 2; i++) {
        l.sim->suit_model[i] = sim->suit_model[i];
        l.sim->suit_radius[i] = sim->suit_radius[i];
        l.sim->suit_motion[i] = sim->suit_motion[i];
    }
    steps(&l, 30);
    mate = &l.sim->crowd.visuals[0];
    OW_ASSERT(l.sim->crowd.count == 1 && mate->suit);
    OW_ASSERT(touched_about(l.sim, mate->pos, 190, 20) > 0);
    v = look(&l, PLAYERS, 0);
    steps(&l, 1);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, 0).clip_time, v.clip_time + l.sim->clock.dt_ticks);
    ow_ai_hurt(l.sim, PLAYERS, 0, &deadly);
    steps(&l, 60);
    OW_ASSERT(look(&l, PLAYERS, 0).shown); /* she is still there to be seen, */
    OW_ASSERT_EQ_INT(l.sim->crowd.count, 0);
    OW_ASSERT_EQ_INT(touched_about(l.sim, v.visual_pos, 0, 60) + touched_about(l.sim, v.visual_pos, 190, 20), 0);
    level_free(&l);

    for (i = 0; i < 2; i++) {
        int turrets = 0;
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, missions[i], NULL, 1u), 0);
        sim = ow_game_sim(game);
        OW_ASSERT_EQ_INT(sim->crowd.count, 0); /* nobody of the last mission */
        for (k = 0; k < 10; k++)
            OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        for (k = 0; k < sim->crowd.count; k++) {
            if (sim->crowd.visuals[k].pose.type != 1100) continue;
            turrets++;
            OW_ASSERT_EQ_INT(touched_about(sim, sim->crowd.visuals[k].pos, 0, 400) > 0, i == 0);
        }
        OW_ASSERT(turrets > 1);
    }
    ow_game_destroy(game);
}

/* ---- the dead ------------------------------------------------------------- */

static int bursts(const ow_sim *sim)
{
    uint32_t i;
    int n = 0;
    for (i = 0u; i < sim->fx_event_count; i++)
        n += sim->fx_events[i].kind == OW_FX_EVT_EXPLOSION && sim->fx_events[i].weapon_id < 0; /* no shot's */
    return n;
}

static void test_the_fallen(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 0, 1};
    level l;
    uint32_t others;
    ow_ai_member_view a;
    level_new(&l, 0, 1);
    others = add_unit(l.mis, "Others", 250, 0, 1u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 20);
    a = look(&l, PLAYERS, 0);
    l.sim->audio_event_count = l.sim->fx_event_count = 0u;
    ow_ai_hurt(l.sim, PLAYERS, 0, &deadly);
    steps(&l, 1);
    /* He dies on his feet: his body stays, his suit bursts, and he has a last
     * line but no scream. */
    OW_ASSERT(!look(&l, PLAYERS, 0).alive && look(&l, PLAYERS, 0).shown);
    OW_ASSERT_EQ_INT(look(&l, PLAYERS, 0).clip, OW_MARINE_CLIP_DEAD);
    OW_ASSERT_EQ_INT(bursts(l.sim), 1);
    OW_ASSERT(heard(l.sim, 0x4F) == 1 && heard(l.sim, 0x4E) == 1 && !heard(l.sim, 0x33) && !heard(l.sim, 0x32));
    OW_ASSERT_EQ_INT(heard(l.sim, OW_MARINE_LINES + 10 * OW_MARINE_LINE_LAST) +
                     heard(l.sim, OW_MARINE_LINES + 10 * OW_MARINE_LINE_LAST + 1) +
                     heard(l.sim, OW_MARINE_LINES + 10 * OW_MARINE_LINE_LAST + 2), 1);
    /* The other one is still there, and so the squad. */
    OW_ASSERT(look(&l, PLAYERS, 1).alive && l.sim->units[PLAYERS].alive);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].hp, 50);
    steps(&l, 30);
    /* His place sinks, his body stays, and shots pass it (0x45451D). */
    OW_ASSERT(place(&l, PLAYERS, 0, 2) < a.pos[2]);
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, look(&l, PLAYERS, 0).visual_pos), 0);
    OW_ASSERT_EQ_INT(l.sim->units[PLAYERS].hp, 50);

    /* A woman of another squad cries out, and screams when she dies. */
    {
        const ow_ai_hit wound = {30, 30, RIFLE, 1, 0}, scratch = {24, 24, RIFLE, 1, 0};
        l.sim->audio_event_count = l.sim->fx_event_count = 0u;
        ow_ai_hurt(l.sim, others, 0, &wound);
        steps(&l, 1);
        OW_ASSERT(look(&l, others, 0).hp == 20 && heard(l.sim, 0x30) == 1 && !heard(l.sim, 0x31));
        l.sim->audio_event_count = 0u;
        ow_ai_hurt(l.sim, others, 0, &scratch);
        steps(&l, 1);
        OW_ASSERT(!look(&l, others, 0).alive && heard(l.sim, 0x32) == 1 && !heard(l.sim, 0x33) && !heard(l.sim, 0x30));
    }
    level_free(&l);
}

/* ---- the script ----------------------------------------------------------- */

/* When that happens to the unit, the script does this to another. */
static void when(level *l, uint32_t ui, int32_t event, uint32_t target, int32_t action)
{
    const uint32_t t = l->mis->trigger_count++, a = l->mis->action_count++;
    l->mis->triggers[t].kind = 1u;
    l->mis->triggers[t].params[0] = (int32_t)ui;
    l->mis->triggers[t].params[1] = event;
    l->mis->actions[a].trigger_index = (int32_t)t;
    l->mis->actions[a].kind = 2u;
    l->mis->actions[a].params[0] = (int32_t)target;
    l->mis->actions[a].params[1] = action;
}

/* A counter goes up by one when that happens to the unit. */
static void count_when(level *l, uint32_t ui, int32_t event, int32_t counter)
{
    const uint32_t a = l->mis->action_count;
    when(l, ui, event, 0u, 4);
    l->mis->actions[a].kind = 4u;
    l->mis->actions[a].params[0] = counter;
    l->mis->actions[a].params[2] = 1;
}

enum { APPEARS = 0, DAMAGED = 2, DESTROYED = 3 };       /* what can happen to a unit */
enum { INITIALIZE = 0, ELIMINATE = 1, JOIN_PLAYER = 6 }; /* what a script can do to one */

static void test_the_script_kills(void)
{
    level l;
    uint32_t cue, near_by, queen, ship, far_off, i;
    int m;
    level_new(&l, -1, -1);
    cue = add_unit(l.mis, "Cue", 1020, 1, 1u, 0u, 3000, -4000, 100);
    near_by = add_unit(l.mis, "Near", 1030, 1, 3u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[near_by], OW_ORD_FREEZE, 5u, 0, 0, 0);
    queen = add_unit(l.mis, "Queen", 1170, 1, 1u, 0u, -3000, 4000, 100);
    ship = add_unit(l.mis, "Ship", 5012, 0, 1u, 0u, 0, 5000, 2000);
    add_order(&l.mis->units[ship], OW_ORD_HOLD, 5u, 0, 0, 0);
    for (i = 0u; i < 5u; i++) (void)add_unit(l.mis, "Crowd", 1020, 0, 1u, 0u, 1000 * (int32_t)i, -3000, 100);
    far_off = add_unit(l.mis, "Far", 1030, 1, 2u, 0u, 20000, 20000, 100);
    when(&l, cue, DAMAGED, near_by, ELIMINATE);
    when(&l, cue, DAMAGED, queen, ELIMINATE);
    when(&l, cue, DAMAGED, ship, ELIMINATE);
    when(&l, cue, DAMAGED, far_off, ELIMINATE);
    count_when(&l, near_by, DAMAGED, 0);
    count_when(&l, near_by, DESTROYED, 1);
    count_when(&l, queen, DESTROYED, 2);
    count_when(&l, ship, DESTROYED, 3);
    count_when(&l, far_off, DESTROYED, 4);
    level_start(&l);
    steps(&l, 5);
    OW_ASSERT(!ow_ai_out_of_sight(l.sim, near_by) && !ow_ai_out_of_sight(l.sim, queen) &&
              !ow_ai_out_of_sight(l.sim, ship) && ow_ai_out_of_sight(l.sim, far_off));
    OW_ASSERT(look(&l, queen, 0).shown && look(&l, ship, 0).shown);
    l.sim->fx_event_count = l.sim->audio_event_count = 0u;
    ow_sim_damage_unit(l.sim, cue, 1);

    /* All of them are dead at once, and each squad's end is posted once. */
    for (m = 0; m < 3; m++)
        OW_ASSERT(!look(&l, near_by, m).alive && !look(&l, near_by, m).shown && look(&l, near_by, m).hp == 0);
    OW_ASSERT(!l.sim->units[near_by].alive && l.sim->units[near_by].active && l.sim->units[near_by].hp == 0);
    OW_ASSERT(!l.sim->units[queen].alive && !l.sim->units[far_off].alive && !look(&l, far_off, 1).alive);
    for (i = 0u; i < 5u; i++) OW_ASSERT_EQ_INT(l.sim->counters[i], 1);
    /* What is left of the queen stays to be seen. */
    OW_ASSERT(!look(&l, queen, 0).alive && look(&l, queen, 0).shown);
    /* The dropship is still in its squad's count until the next update. */
    OW_ASSERT(l.sim->units[ship].alive && l.sim->units[ship].hp == 0 && !look(&l, ship, 0).shown);
    ow_sim_damage_unit(l.sim, cue, 1);
    ow_sim_damage_unit(l.sim, ship, 5);
    for (i = 0u; i < 5u; i++) OW_ASSERT_EQ_INT(l.sim->counters[i], 1);

    /* What the player could see has burst: three defenders, a queen, a ship. */
    steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->units[ship].alive, 0);
    OW_ASSERT_EQ_INT(bursts(l.sim), 5);
    OW_ASSERT_EQ_INT(heard(l.sim, 0x48), 4);
    OW_ASSERT_EQ_INT(heard(l.sim, 0xA3), 1);
    for (i = 0u; i < l.sim->fx_event_count; i++) {
        const ow_sim_fx_event *fx = &l.sim->fx_events[i];
        if (fx->kind != OW_FX_EVT_EXPLOSION) continue;
        OW_ASSERT(fx->radius == (fx->pos[2] > 1500 ? 1920.0f : fx->pos[0] == -3000 ? 5120.0f : 384.0f));
        OW_ASSERT(abs(fx->pos[1] - 4500) < 1500);
    }
    level_free(&l);
}

static void test_a_squad_comes_back(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 1, 0};
    level l;
    uint32_t again, late, striker;
    int m, round;
    level_new(&l, -1, -1);
    again = add_unit(l.mis, "Again", 1030, 1, 3u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[again], OW_ORD_SEARCH_DESTROY, 2u, 0, (int32_t)add_nav(l.mis, "There", -9000, 4000, 100), 0);
    late = add_unit(l.mis, "Late", 1020, 1, 2u, 0u, -3000, 4000, 100);
    add_order(&l.mis->units[late], OW_ORD_FREEZE, 5u, 0, 0, 0);
    l.mis->units[late].flags = 0u;
    striker = add_unit(l.mis, "Striker", 5028, 0, 1u, 0u, 0, -4000, 100);
    l.mis->units[striker].flags = 0x10u;
    when(&l, again, DESTROYED, again, INITIALIZE);
    when(&l, again, DESTROYED, late, INITIALIZE);
    when(&l, again, DESTROYED, striker, INITIALIZE);
    when(&l, again, DESTROYED, PLAYERS, INITIALIZE);
    count_when(&l, late, APPEARS, 0);
    count_when(&l, again, DESTROYED, 1);
    level_start(&l);
    l.sim->player.hp = 4000; /* of 5000 */
    ow_sim_sync_local_player_to_slot(l.sim);
    for (round = 1; round <= 3; round++) {
        steps(&l, 60);
        OW_ASSERT(!ow_ai_out_of_sight(l.sim, again) && l.sim->units[again].hp == 54);
        OW_ASSERT(l.sim->units[again].pos[0] < 2900); /* on its way */
        if (round == 1) OW_ASSERT(!l.sim->units[late].active && ow_ai_out_of_sight(l.sim, late));
        for (m = 0; m < 3; m++) {
            OW_ASSERT(look(&l, again, m).alive && look(&l, again, m).shown);
            ow_ai_hurt(l.sim, again, m, &deadly);
        }
        /* In that very moment it is back where it began, but not yet to be seen. */
        OW_ASSERT_EQ_INT(l.sim->counters[1], round);
        OW_ASSERT(l.sim->units[again].alive && l.sim->units[again].hp == 54);
        OW_ASSERT(ow_ai_out_of_sight(l.sim, again) && !look(&l, again, 0).shown);
        for (m = 0; m < 3; m++) {
            const ow_ai_member_view v = look(&l, again, m);
            OW_ASSERT(v.alive && v.hp == 18 && abs(v.pos[0] - 3000) + abs(v.pos[1] - 4000) < 5000);
        }
        OW_ASSERT(place(&l, again, 0, 0) == 3000 && place(&l, again, 0, 1) == 4000);
        OW_ASSERT(l.sim->units[late].active && l.sim->units[late].alive);
        /* Nothing of this for a player without a squad, nor for the striker. */
        OW_ASSERT(l.sim->units[PLAYERS].hp == l.sim->player.hp && !l.sim->units[striker].active);
    }
    steps(&l, 5);
    OW_ASSERT(look(&l, late, 0).shown && look(&l, late, 1).shown);
    OW_ASSERT_EQ_INT(l.sim->counters[0], 0); /* to appear is no event */
    level_free(&l);
}

/* As Mik01 does with its defenders: they fall out of the world, and with the
 * last one the script calls them back, while he is still at his update. No
 * mission does it with marines, who would use their jets; these begin below
 * the world. */
static void test_a_squad_falls_and_comes_back(void)
{
    static const struct { int16_t type; int32_t z; } kinds[2] = {{1030, 100}, {200, -7000}};
    level l;
    int k;
    for (k = 0; k < 2; k++) {
        uint32_t ui;
        int32_t full, falls = 0;
        int i, m;
        level_new(&l, -1, -1);
        l.mis->bounds[5].value = -200; /* 6400 below */
        l.mis->bounds[5].type = 2u;
        ui = add_unit(l.mis, "Falls", kinds[k].type, 1, 3u, 0u, 0, 31000, kinds[k].z); /* past the ground's edge */
        add_order(&l.mis->units[ui], OW_ORD_FREEZE, 5u, 0, 0, 0);
        when(&l, ui, DESTROYED, ui, INITIALIZE);
        count_when(&l, ui, DESTROYED, 1);
        level_start(&l);
        full = l.sim->units[ui].hp;
        for (i = 0; i < 500 && falls < 3; i++) {
            steps(&l, 1);
            OW_ASSERT(l.sim->units[ui].alive && l.sim->units[ui].active && l.sim->units[ui].hp == full);
            if (l.sim->counters[1] == falls) continue;
            falls = l.sim->counters[1];
            OW_ASSERT(ow_ai_out_of_sight(l.sim, ui));
            for (m = 0; m < 3; m++) {
                const ow_ai_member_view v = look(&l, ui, m);
                OW_ASSERT(v.alive && !v.shown && v.hp == full / 3 && v.pos[2] == kinds[k].z);
            }
            OW_ASSERT(place(&l, ui, 0, 0) == 0 && place(&l, ui, 0, 1) == 31000);
        }
        OW_ASSERT_EQ_INT(falls, 3);
        level_free(&l);
    }
}

static void test_somebody_joins(void)
{
    level l;
    uint32_t cue, she;
    int32_t ui = -1, from;
    int member = -1, i;
    ow_ai_member_view v;
    level_new(&l, -1, -1);
    cue = add_unit(l.mis, "Cue", 1020, 1, 1u, 0u, 3000, -4000, 100);
    she = add_unit(l.mis, "She", 350, 0, 1u, 0u, 1000, 5000, 100);
    add_order(&l.mis->units[she], OW_ORD_FREEZE, 5u, 0, 0, 0);
    when(&l, cue, DAMAGED, she, JOIN_PLAYER);
    level_start(&l);
    steps(&l, 60);
    v = look(&l, she, 0);
    from = abs(v.pos[1]);
    OW_ASSERT(from > 4900 && v.id == -1 && !ow_ai_is_mates(l.sim, she) && !ow_ai_next_mate(l.sim, &ui, &member, &v));

    ow_sim_damage_unit(l.sim, cue, 1);
    ui = member = -1;
    OW_ASSERT(ow_ai_is_mates(l.sim, she) && ow_ai_next_mate(l.sim, &ui, &member, &v));
    OW_ASSERT(ui == (int32_t)she && member == 0 && v.id == 4 && v.female && v.number == 0);
    OW_ASSERT_EQ_INT(ow_ai_next_mate(l.sim, &ui, &member, &v), 0);
    steps(&l, 150);
    v = look(&l, she, 0);
    OW_ASSERT(abs(v.pos[0]) + abs(v.pos[1]) < 2000); /* she has come to him */
    OW_ASSERT(l.sim->units[she].side == 0 && l.sim->units[she].alive);

    /* And like the others she bears with his shots only so long. */
    for (i = 0; i < 12 && ow_ai_is_mates(l.sim, she); i++) {
        l.sim->units[she].invulnerable = 1;
        (void)shoot(&l, -1, -1, RIFLE, look(&l, she, 0).pos);
    }
    OW_ASSERT(i > 2 && !ow_ai_is_mates(l.sim, she) && l.sim->units[she].side == 2);
    level_free(&l);
}

/* ---- who sees whom -------------------------------------------------------- */

static void test_the_player_as_a_target(void)
{
    level l;
    uint32_t foe, decoy;
    level_new(&l, -1, -1);
    foe = add_unit(l.mis, "Foe", 200, 1, 1u, 0u, 0, 3000, 100);
    add_order(&l.mis->units[foe], OW_ORD_HOLD, 5u, 0, 0, 0);
    decoy = add_unit(l.mis, "Decoy", 1020, 0, 1u, 0u, 0, 24000, 100);
    add_order(&l.mis->units[decoy], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 90);
    OW_ASSERT_EQ_INT(l.sim->units[foe].target_player, l.sim->local_player_slot);
    OW_ASSERT_EQ_INT(l.sim->units[foe].target_unit, -1);

    /* His signature: that of his suit, 300 more after a shot, which wears off
     * by the tick, and none in a cloak. */
    OW_ASSERT_EQ_INT(l.sim->player.combat.radar_sig, 400);
    l.sim->player.hp = l.sim->player.max_hp = 5000;
    l.sim->input.actions = OW_SIM_ACT_FIRE_PRIMARY;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->player.combat.radar_sig, 700);
    l.sim->input.actions = 0u;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->player.combat.radar_sig, 698);
    steps(&l, 160);
    OW_ASSERT_EQ_INT(l.sim->player.combat.radar_sig, 400);
    l.sim->player.combat.cloak_ticks = 5000;
    steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->player.combat.radar_sig, 0);
    steps(&l, 90);
    OW_ASSERT(l.sim->units[foe].target_player < 0);
    level_free(&l);
}

/* Only the nine nearest squads are more than a mark on the map. */
static void test_out_of_sight(void)
{
    level l;
    uint32_t i, near_by, far_off;
    level_new(&l, 0, -1);
    near_by = add_unit(l.mis, "Near", 100, 1, 1u, 0u, 2000, 2000, 100);
    for (i = 0u; i < 8u; i++)
        (void)add_unit(l.mis, "Crowd", 1020, 1, 1u, 0u, 4000 + 1000 * (int32_t)i, 3000, 100);
    far_off = add_unit(l.mis, "Far", 100, 1, 2u, 0u, 20000, 20000, 100);
    level_start(&l);
    steps(&l, 3);
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, near_by), 0);
    OW_ASSERT_EQ_INT(ow_ai_member_count(l.sim, near_by), 1);
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, far_off), 1);
    OW_ASSERT_EQ_INT(ow_ai_member_count(l.sim, far_off), 0);
    /* The best of sensors do not show them to the player. */
    l.sim->player.combat.sensor_shield_ticks = l.sim->players[0].combat.sensor_shield_ticks = 1000;
    turn_to(&l, 45.0f);
    OW_ASSERT_EQ_INT(target(&l), near_by);
    l.sim->units[near_by].side = 0;
    ow_ai_squad_command(l.sim, OW_ORD_HOLD);
    l.sim->player.pos[0] = l.sim->player.pos[1] = 12000;
    turn_to(&l, 45.0f);
    OW_ASSERT_EQ_INT(l.sim->player.combat.target.kind, OW_AIM_NOTHING);
    l.sim->player.pos[0] = l.sim->player.pos[1] = 0;
    l.sim->units[near_by].side = 1;
    /* Explosions do nothing to them: a structure's, and a shot's */
    {
        int32_t at[3];
        memcpy(at, look(&l, near_by, 0).pos, sizeof at);
        ow_struct_blast(l.sim, at, 100, 10);
        OW_ASSERT_EQ_INT(look(&l, near_by, 0).hp, 42); /* his armour takes 2 */
        ow_struct_blast(l.sim, at, 100, 2);
        OW_ASSERT_EQ_INT(look(&l, near_by, 0).hp, 41); /* but never all */
        explode(&l, at);
        OW_ASSERT(look(&l, near_by, 0).hp < 41);
        memcpy(at, l.sim->units[far_off].pos, sizeof at);
        ow_struct_blast(l.sim, at, 100, 10);
        explode(&l, at);
        OW_ASSERT_EQ_INT(l.sim->units[far_off].hp, l.sim->units[far_off].max_hp);
    }
    level_free(&l);
}

/* What five marines of whom some are dead do to a rail car, or to a squad of
 * small defenders, when both are out of sight. There they fight by the dice
 * (squad_abstract_combat, 0x4119C4). most: in one step */
static void far_fight(int dead, int16_t type, int32_t *loss, int32_t *most)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 0, 1};
    level l;
    uint32_t us, them, i;
    level_new(&l, -1, -1);
    us = add_unit(l.mis, "Us", 300, 0, 5u, 0u, 2000, 2000, 100);
    them = add_unit(l.mis, "Them", type, 1, type == 1140 ? 1u : 5u, 0u, 26000, 25000, 100);
    add_order(&l.mis->units[us], OW_ORD_ATTACK, 0u, (int32_t)them, 0, 0);
    add_order(&l.mis->units[them], OW_ORD_FREEZE, 5u, 0, 0, 0);
    for (i = 0u; i < 9u; i++)
        (void)add_unit(l.mis, "Crowd", 1020, 0, 1u, 0u, 1000 + 500 * (int32_t)i, -1000, 100);
    level_start(&l);
    steps(&l, 1);
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, us), 0);
    for (i = 0u; i < (uint32_t)dead; i++)
        ow_ai_hurt(l.sim, us, (int)i, &deadly);
    l.sim->units[us].pos[0] = l.sim->units[us].pos[1] = 25000;
    for (i = 0u, *most = 0; i < 25000u; i++) { /* some 170 exchanges */
        const int32_t hp = l.sim->units[them].hp;
        steps(&l, 1);
        if (hp - l.sim->units[them].hp > *most) *most = hp - l.sim->units[them].hp;
    }
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, us), 1);
    OW_ASSERT(type != 1140 || l.sim->units[them].alive);
    *loss = l.sim->units[them].max_hp - l.sim->units[them].hp;
    level_free(&l);
}

static void test_a_fight_out_of_sight(void)
{
    int32_t all = 0, one = 0, most = 0;
    far_fight(0, 1140, &all, &most);
    far_fight(4, 1140, &one, &most);
    /* As many shoot as live. */
    OW_ASSERT(one > 0);
    OW_ASSERT(all > 3 * one && all < 8 * one);
    /* A shot does 1 to 5, less the armour, but at least 0 to 3. */
    OW_ASSERT_EQ_INT(most, 3);
    far_fight(4, 1110, &one, &most);
    OW_ASSERT_EQ_INT(most, 5);
}

/* ---- teeth and claws ------------------------------------------------------ */

/* A squad on Attack against a unit, without its weapons and not to be hurt */
static uint32_t biter(level *l, int16_t type, uint32_t unit, int32_t x, int32_t y)
{
    const uint32_t ui = add_unit(l->mis, "Biter", type, 1, 1u, 0u, x, y, 100);
    add_order(&l->mis->units[ui], OW_ORD_ATTACK, 0u, (int32_t)unit, 0, 0);
    return ui;
}

static void only_teeth(level *l, uint32_t ui)
{
    l->sim->units[ui].unarmed = 1;
    l->sim->units[ui].invulnerable = 1;
    steps(l, 1); /* everybody is there */
}

/* Close to its target a shredder takes 2 from whomever its squad is after,
 * with every update. */
static void test_a_shredder(void)
{
    level l;
    uint32_t foe, others;
    int32_t hp;
    int i;
    level_new(&l, -1, -1); /* the player */
    foe = biter(&l, 1250, PLAYERS, 0, 2000);
    level_start(&l);
    only_teeth(&l, foe);
    for (i = 0; i < 300 && l.sim->player.hp == 5000; i++) steps(&l, 1);
    OW_ASSERT(i > 3 && i < 300);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 4998);
    steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 4996);
    level_free(&l);

    level_new(&l, -1, -1); /* a marine, whom it kills */
    (void)add_unit(l.mis, "Crowd", 1020, 1, 1u, 0u, 9000, 3000, 100);
    others = add_unit(l.mis, "Others", 200, 0, 1u, 0u, 3000, 3000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    foe = biter(&l, 1250, others, 3000, 5000);
    level_start(&l);
    only_teeth(&l, foe);
    for (i = 0; i < 300 && look(&l, others, 0).hp == 50; i++) steps(&l, 1);
    OW_ASSERT_EQ_INT(look(&l, others, 0).hp, 48);
    for (i = 0; i < 600 && l.sim->units[others].alive; i++) steps(&l, 1);
    OW_ASSERT(i < 600 && !look(&l, others, 0).alive);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 5000);
    level_free(&l);

    level_new(&l, -1, -1); /* and a truck */
    others = add_unit(l.mis, "Truck", 5040, 0, 1u, 0u, 3000, 3000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    foe = biter(&l, 1250, others, 3000, 5000);
    level_start(&l);
    only_teeth(&l, foe);
    hp = l.sim->units[others].hp;
    for (i = 0; i < 300 && l.sim->units[others].hp == hp; i++) steps(&l, 1);
    OW_ASSERT_EQ_INT(l.sim->units[others].hp, hp - 2);
    level_free(&l);

    /* A berzerker's claws take 2 as well, but armour stops one of them. */
    for (i = 0; i < 2; i++) {
        int k;
        level_new(&l, -1, -1);
        others = add_unit(l.mis, "Others", i == 0 ? 1110 : 200, 0, 1u, 0u, 3000, 3000, 100);
        add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
        foe = biter(&l, 1150, others, 3000, 5000);
        level_start(&l);
        only_teeth(&l, foe);
        l.sim->units[others].unarmed = 1;
        hp = l.sim->units[others].hp;
        for (k = 0; k < 600 && l.sim->units[others].hp == hp; k++) steps(&l, 1);
        OW_ASSERT_EQ_INT(l.sim->units[others].hp, hp - (i == 0 ? 2 : 1));
        level_free(&l);
    }
}

/* A spawn's bite hurts the player, whomever it bites (0x48FC1D). It bites from
 * 0x100 on and reaches 0xE0, so whoever stands still while it walks up to him
 * is safe. */
static void test_a_spawns_bite(void)
{
    level l;
    int trial;
    for (trial = 0; trial < 2; trial++) {
        uint32_t foe, others;
        int i;
        level_new(&l, -1, -1);
        others = add_unit(l.mis, "Others", 200, 0, 1u, 0u, 3000, 3000, 100);
        add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
        foe = biter(&l, 1190, others, 3000, trial == 0 ? 2800 : 2600);
        level_start(&l);
        only_teeth(&l, foe);
        for (i = 0; i < 300 && l.sim->player.hp == 5000; i++) steps(&l, 1);
        OW_ASSERT_EQ_INT(l.sim->player.hp, trial == 0 ? 4999 : 5000);
        OW_ASSERT_EQ_INT(look(&l, others, 0).hp, 50);
        OW_ASSERT_EQ_INT(look(&l, foe, 0).motion, 6);
        level_free(&l);
    }
}

static int32_t apart(const level *l, uint32_t ui, int member, int32_t x, int32_t y)
{
    return abs(place(l, ui, member, 0) - x) + abs(place(l, ui, member, 1) - y);
}

/* Two royal guards on Defend: without a target they keep to their ward, and
 * with one the first of them stands between the two. */
static void test_the_royal_guards(void)
{
    level l;
    uint32_t guards, ward;
    int i, near_by = 0, between = 0;
    level_new(&l, -1, -1);
    ward = add_unit(l.mis, "Ward", 1020, 1, 1u, 0u, 24000, 24000, 100);
    add_order(&l.mis->units[ward], OW_ORD_FREEZE, 5u, 0, 0, 0);
    guards = add_unit(l.mis, "Guards", 1260, 1, 2u, 0u, 24000, 16000, 100);
    add_order(&l.mis->units[guards], OW_ORD_DEFEND, 0u, (int32_t)ward, 0, 0);
    level_start(&l);
    steps(&l, 600);
    for (i = 0; i < 300; i++) {
        steps(&l, 1);
        near_by += apart(&l, guards, 0, 24000, 24000) < 4000 && apart(&l, guards, 1, 24000, 24000) < 4000;
    }
    OW_ASSERT_EQ_INT(near_by, 300);
    level_free(&l);

    level_new(&l, -1, -1);
    ward = add_unit(l.mis, "Ward", 1020, 1, 1u, 0u, 2000, 2000, 100);
    add_order(&l.mis->units[ward], OW_ORD_FREEZE, 5u, 0, 0, 0);
    guards = add_unit(l.mis, "Guards", 1260, 1, 2u, 0u, 2000, 4000, 100);
    add_order(&l.mis->units[guards], OW_ORD_DEFEND, 0u, (int32_t)ward, 0, 0);
    level_start(&l);
    l.sim->units[guards].unarmed = l.sim->units[ward].unarmed = 1;
    steps(&l, 300);
    for (i = 0; i < 300; i++) {
        steps(&l, 1);
        between += apart(&l, guards, 0, 1000, 1000) < 400 && apart(&l, guards, 1, 1000, 1000) > 400;
    }
    OW_ASSERT(between > 200);
    level_free(&l);
}

/* ---- those who fly -------------------------------------------------------- */

/* A flying berzerker on Attack, close to its target at once */
static uint32_t snatcher(level *l, uint32_t unit, int32_t x, int32_t y)
{
    const uint32_t ui = biter(l, 1040, unit, x, y + 3000);
    level_start(l);
    only_teeth(l, ui);
    return ui;
}

static int player_held(const level *l) { return l->sim->player.combat.body.held != 0u; }

/* Whom it has hangs 64 ahead of its middle and 128 below, turned as it is. */
static int hangs(const level *l, uint32_t ui, const int32_t at[3])
{
    const ow_ai_member_view v = look(l, ui, 0);
    const int32_t x = at[0] - v.pos[0], y = at[1] - v.pos[1], z = at[2] - v.pos[2];
    const int32_t square = x * x + y * y + z * z;
    return square > 141 * 141 && square < 145 * 145 && z < -90;
}

/* It carries the player off and drops him after half a minute's tenth and
 * more, or when his jets come on, or when somebody shoots it. */
static void test_a_flying_berzerker(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, -1, 0};
    int trial;
    for (trial = 0; trial < 3; trial++) {
        ow_sim_input in;
        level l;
        uint32_t foe;
        int32_t from[3], down[3];
        int i, n;
        memset(&in, 0, sizeof in);
        level_new(&l, -1, -1);
        foe = snatcher(&l, PLAYERS, 0, 0);
        for (i = 0; i < 300 && !player_held(&l); i++) steps(&l, 1);
        OW_ASSERT(i < 300);
        memcpy(from, l.sim->player.pos, sizeof from);
        for (n = 1; n < 45; n++) {
            const ow_ai_member_view v = look(&l, foe, 0);
            const ow_body_state *body = &l.sim->player.combat.body;
            int32_t put[3];
            /* His body (+0x298) hangs there at once. What everybody else sees
             * of him (+0x24) follows at his next update. */
            OW_ASSERT(player_held(&l) && body->carried && hangs(&l, foe, body->carried_to));
            OW_ASSERT(memcmp(body->carried_ang, v.visual_ang, sizeof v.visual_ang) == 0);
            memcpy(put, body->carried_to, sizeof put);
            steps(&l, 1);
            /* He sinks a little, more the higher he is, until the ground is
             * out of his reach. From there he only falls. */
            OW_ASSERT(abs(l.sim->player.pos[0] - put[0]) <= 1 && abs(l.sim->player.pos[1] - put[1]) <= 1);
            OW_ASSERT(l.sim->player.pos[2] <= put[2] && l.sim->player.pos[2] > put[2] - 30);
        }
        OW_ASSERT(abs(l.sim->player.pos[0] - from[0]) + abs(l.sim->player.pos[1] - from[1]) > 900);
        if (trial == 0) {
            for (; n < 200 && player_held(&l); n++) steps(&l, 1);
            OW_ASSERT(n >= 60 && n <= 85); /* half of the 120 to 169 ticks that it is off with him */
        } else if (trial == 1) {
            in.actions = OW_SIM_ACT_JUMP;
            ow_sim_set_input(l.sim, &in);
            steps(&l, 1);
            in.actions = 0u;
        } else {
            l.sim->units[foe].invulnerable = 0;
            ow_ai_hurt(l.sim, foe, 0, &deadly);
        }
        OW_ASSERT(!player_held(&l));
        OW_ASSERT_EQ_INT(l.sim->player.hp, 5000); /* that does not hurt */
        ow_sim_set_input(l.sim, &in);
        steps(&l, 60);
        memcpy(down, l.sim->player.pos, sizeof down);
        OW_ASSERT(down[2] > 90 && down[2] < 104);
        in.actions = OW_SIM_ACT_FORWARD; /* and he is his own man again */
        ow_sim_set_input(l.sim, &in);
        steps(&l, 10);
        OW_ASSERT(abs(l.sim->player.pos[0] - down[0]) + abs(l.sim->player.pos[1] - down[1]) > 200);
        level_free(&l);
    }
}

/* An assassin carries him up without turning him. */
static void test_an_assassins_grab(void)
{
    static const int16_t looks[3] = {100, 0, 1000};
    level l;
    uint32_t foe;
    int32_t z;
    int i;
    level_new(&l, -1, -1);
    foe = biter(&l, 1070, PLAYERS, 0, 2500);
    level_start(&l);
    only_teeth(&l, foe);
    memcpy(l.sim->player.combat.body.angles, looks, sizeof looks);
    ow_sim_sync_local_player_to_slot(l.sim);
    for (i = 0; i < 600 && !player_held(&l); i++) steps(&l, 1);
    OW_ASSERT(i < 600);
    z = l.sim->player.pos[2];
    for (i = 0; i < 8; i++) {
        OW_ASSERT(player_held(&l));
        OW_ASSERT_EQ_INT(l.sim->player.combat.body.angles[2], looks[2]);
        steps(&l, 1);
    }
    OW_ASSERT(l.sim->player.pos[2] > z);
    level_free(&l);
}

/* It takes others too: a marine, who goes back to his place, and a laborer,
 * who does not hang in the air when it is shot dead. Whoever it has had
 * before, it is the player who comes free when it dies with him. */
static void test_whom_it_takes(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, -1, 0};
    static const int16_t types[2] = {200, 1020};
    level l;
    uint32_t foe, others;
    int trial, i, n;
    for (trial = 0; trial < 2; trial++) {
        int32_t up;
        level_new(&l, -1, -1);
        others = add_unit(l.mis, "Others", types[trial], 0, 1u, 0u, 5000, 5000, 100);
        add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
        foe = snatcher(&l, others, 5000, 5000);
        for (i = 0; i < 300 && place(&l, others, 0, 2) < 150; i++) steps(&l, 1);
        OW_ASSERT(i < 300);
        for (n = 0; n < 40; n++) {
            const ow_ai_member_view carrier = look(&l, foe, 0);
            ow_ai_member_view v;
            steps(&l, 1);
            v = look(&l, others, 0);
            OW_ASSERT(abs(place(&l, others, 0, 0) - place(&l, foe, 0, 0)) < 200 &&
                      abs(place(&l, others, 0, 1) - place(&l, foe, 0, 1)) < 200 && place(&l, others, 0, 2) > 130);
            /* he is turned as it was, and a marine turns himself */
            if (trial == 1 && n > 0) OW_ASSERT(memcmp(v.visual_ang, carrier.visual_ang, sizeof v.visual_ang) == 0);
        }
        OW_ASSERT(apart(&l, others, 0, 5000, 5000) > 700);
        OW_ASSERT(!player_held(&l));
        up = place(&l, others, 0, 2);
        l.sim->units[foe].invulnerable = 0;
        ow_ai_hurt(l.sim, foe, 0, &deadly);
        steps(&l, 200);
        OW_ASSERT(look(&l, others, 0).alive && place(&l, others, 0, 2) < up - 30);
        if (trial == 0) OW_ASSERT(apart(&l, others, 0, 5000, 5000) < 200);
        level_free(&l);
    }

    level_new(&l, -1, -1);
    others = add_unit(l.mis, "Others", 200, 0, 1u, 0u, 3000, 3000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    foe = biter(&l, 1040, others, 3000, 6000);
    add_order(&l.mis->units[foe], OW_ORD_ATTACK, 0u, PLAYERS, 0, 0);
    level_start(&l);
    only_teeth(&l, foe);
    for (i = 0; i < 600 && apart(&l, others, 0, 3000, 3000) < 700; i++) steps(&l, 1);
    OW_ASSERT(i < 600);
    l.sim->units[foe].active_order = 1; /* the player now */
    for (i = 0; i < 2000 && !player_held(&l); i++) steps(&l, 1);
    OW_ASSERT(i < 2000);
    steps(&l, 5);
    OW_ASSERT(player_held(&l));
    l.sim->units[foe].invulnerable = 0;
    ow_ai_hurt(l.sim, foe, 0, &deadly);
    OW_ASSERT(!player_held(&l));
    level_free(&l);
}

/* The crafts: on Fire On they shoot from where they are, going up and down a
 * little. A shot meets one of them, not the squad. */
static void test_the_crafts(void)
{
    const ow_ai_hit light = {5, 5, RIFLE, 0, 0};
    static const int16_t types[3] = {1200, 1300, 5028};
    int trial, i, k;
    for (trial = 0; trial < 3; trial++) {
        level l;
        uint32_t craft;
        int32_t at[3], hp;
        int shots = 0, near_by = 0;
        level_new(&l, -1, -1);
        l.mis->nav_count = 1u;
        l.mis->nav_points[0].world_pos[0] = 6000;
        l.mis->nav_points[0].world_pos[1] = 2000;
        l.mis->nav_points[0].world_pos[2] = 100;
        craft = add_unit(l.mis, "Crafts", types[trial], 1, 2u, 0u, 3000, 9000, 2500);
        add_order(&l.mis->units[craft], OW_ORD_FIRE_ON, 2u, 1, 0, 0);
        level_start(&l);
        steps(&l, 1);
        for (k = 0; k < 3; k++) at[k] = place(&l, craft, 1, k);
        for (i = 0; i < 300; i++) {
            steps(&l, 1);
            for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++)
                shots += l.sim->projectiles[k].active && l.sim->projectiles[k].owner_unit == (int32_t)craft;
            near_by += apart(&l, craft, 1, at[0], at[1]) < 300 && abs(place(&l, craft, 1, 2) - at[2]) < 1000;
        }
        OW_ASSERT(shots > 20);
        OW_ASSERT_EQ_INT(near_by, 300);
        hp = look(&l, craft, 1).hp;
        OW_ASSERT_EQ_INT(look(&l, craft, 0).hp, hp);
        ow_ai_hurt(l.sim, craft, 1, &light);
        OW_ASSERT_EQ_INT(look(&l, craft, 0).hp, hp);
        OW_ASSERT_EQ_INT(look(&l, craft, 1).hp, hp - 5);
        for (k = 0; k < 3; k++) at[k] = place(&l, craft, 0, k);
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, at), 1);
        OW_ASSERT(look(&l, craft, 0).hp < hp);
        OW_ASSERT_EQ_INT(look(&l, craft, 1).hp, hp - 5);
        level_free(&l);
    }
}

/* A dropship of the marines that goes down stays in its squad's count until
 * the squad's next update (0x453EED). So the script hears of the squad's end
 * when they go down one after the other, and not when they do it at once. */
static void test_dropships_go_down(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 1, 0};
    int at_once;
    for (at_once = 0; at_once < 2; at_once++) {
        level l;
        uint32_t ships;
        level_new(&l, -1, -1);
        ships = add_unit(l.mis, "Ships", 5012, 0, 2u, 0u, 3000, 9000, 2500);
        add_order(&l.mis->units[ships], OW_ORD_HOLD, 5u, 0, 0, 0);
        count_when(&l, ships, DESTROYED, 3);
        level_start(&l);
        steps(&l, 5);
        ow_ai_hurt(l.sim, ships, 0, &deadly);
        if (!at_once) steps(&l, 1);
        OW_ASSERT(l.sim->units[ships].alive);
        ow_ai_hurt(l.sim, ships, 1, &deadly);
        steps(&l, 2);
        OW_ASSERT_EQ_INT(l.sim->counters[3], at_once ? 0 : 1);
        OW_ASSERT(!l.sim->units[ships].alive && l.sim->units[ships].hp == 0);
        level_free(&l);
    }
}

/* ---- turrets and vehicles -------------------------------------------------- */

/* How many shots of theirs are in the air, and with which weapon */
static int shots_of(const level *l, uint32_t ui, int32_t weapon)
{
    int k, n = 0;
    for (k = 0; k < (int)OW_SIM_MAX_PROJECTILES; k++)
        n += l->sim->projectiles[k].active && l->sim->projectiles[k].owner_unit == (int32_t)ui &&
             l->sim->projectiles[k].weapon_id == weapon;
    return n;
}

static int32_t turned(const level *l, uint32_t ui)
{
    const ow_ai_member_view v = look(l, ui, 0);
    return v.visual_ang[2];
}

/* A turret turns to the player by 8 a tick, two ticks a step, and shoots from
 * the first step on, straight ahead. A hit does not throw it up. */
static void test_a_turret(void)
{
    const ow_ai_hit light = {5, 5, RIFLE, 0, 0};
    level l;
    uint32_t turret;
    int32_t was, at[3];
    int i, k, early = 0, late = 0, hp;
    level_new(&l, -1, -1);
    turret = add_unit(l.mis, "Turret", 1100, 1, 1u, 0u, 0, 4000, 100);
    add_order(&l.mis->units[turret], OW_ORD_HOLD, 5u, 0, 0, 0);
    level_start(&l);
    l.sim->units[turret].unarmed = 0;
    steps(&l, 1);
    for (i = 0; i < 40 && l.sim->units[turret].target_player < 0; i++) steps(&l, 1);
    OW_ASSERT(l.sim->units[turret].target_player >= 0);
    was = turned(&l, turret);
    for (i = 0; i < 60; i++) {
        steps(&l, 1);
        OW_ASSERT_EQ_INT(abs(turned(&l, turret) - was), 16);
        was = turned(&l, turret);
        early += shots_of(&l, turret, 24) > 0;
    }
    OW_ASSERT(early > 0);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 5000); /* they all went another way */
    for (i = 0; i < 300; i++) {
        steps(&l, 1);
        late += shots_of(&l, turret, 24) > 0;
    }
    OW_ASSERT(abs(turned(&l, turret)) > 2040); /* due south */
    OW_ASSERT(late > 0 && l.sim->player.hp < 5000);
    hp = look(&l, turret, 0).hp;
    for (k = 0; k < 3; k++) at[k] = place(&l, turret, 0, k);
    ow_ai_hurt(l.sim, turret, 0, &light);
    OW_ASSERT_EQ_INT(look(&l, turret, 0).hp, hp - 5);
    OW_ASSERT_EQ_INT(place(&l, turret, 0, 2), at[2]);
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, OW_WEAP_ROCKET_POD, at), 1);
    OW_ASSERT(look(&l, turret, 0).hp < hp - 5);
    OW_ASSERT(at[0] == 0 && at[1] == 4000 && at[2] == 100);
    level_free(&l);
}

/* An infighting hopper stays as it was put, seen and hit there, and its shots
 * find the player by themselves. */
static void test_an_infighting_hopper(void)
{
    level l;
    uint32_t hoppers;
    ow_ai_member_view v;
    int i, k, shots = 0;
    int32_t at[3];
    level_new(&l, -1, -1);
    hoppers = add_unit(l.mis, "Hoppers", 1240, 1, 2u, 0u, 0, 4000, 100);
    add_order(&l.mis->units[hoppers], OW_ORD_ATTACK, 0u, PLAYERS, 0, 0);
    level_start(&l);
    steps(&l, 1);
    v = look(&l, hoppers, 1);
    memcpy(at, v.pos, sizeof at);
    OW_ASSERT(v.shown && memcmp(v.visual_pos, v.pos, sizeof v.pos) == 0);
    OW_ASSERT(v.signature < 600); /* it has not come from anywhere */
    for (i = 0; i < 400; i++) {
        steps(&l, 1);
        shots += shots_of(&l, hoppers, 22) > 0;
    }
    v = look(&l, hoppers, 1);
    OW_ASSERT(v.shown && memcmp(v.pos, at, sizeof at) == 0 && v.visual_ang[2] == 0);
    OW_ASSERT(shots > 0 && l.sim->player.hp < 5000);
    for (k = 0; k < 3; k++) at[k] = v.pos[k];
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, OW_WEAP_ROCKET_POD, at), 1);
    OW_ASSERT(look(&l, hoppers, 1).hp < v.hp);
    level_free(&l);
}

/* A truck goes from nav point to nav point, slowly, and turns on the way. */
static void test_a_truck_on_its_way(void)
{
    level l;
    uint32_t truck;
    int32_t was[2], way = 0;
    int i, k, arrived[2] = {0, 0};
    level_new(&l, -1, -1);
    l.mis->nav_count = 2u;
    for (k = 0; k < 2; k++) {
        l.mis->nav_points[k].world_pos[0] = 2000 + 1000 * k;
        l.mis->nav_points[k].world_pos[1] = 3000 - 1000 * k;
        l.mis->nav_points[k].world_pos[2] = 100; /* one on the ground would be out of its sight */
        l.mis->nav_points[k].acceptance_radius = 5;
    }
    truck = add_unit(l.mis, "Truck", 5040, 0, 1u, 0u, 2000, 2000, 60);
    add_order(&l.mis->units[truck], OW_ORD_PATROL_EVADE, 3u, 2, 0, 1);
    level_start(&l);
    steps(&l, 1);
    for (i = 0; i < 1500; i++) {
        for (k = 0; k < 2; k++) was[k] = place(&l, truck, 0, k);
        steps(&l, 1);
        way = abs(place(&l, truck, 0, 0) - was[0]) + abs(place(&l, truck, 0, 1) - was[1]);
        OW_ASSERT(way < 12);
        for (k = 0; k < 2; k++)
            arrived[k] |= apart(&l, truck, 0, 2000 + 1000 * k, 3000 - 1000 * k) < 200;
    }
    OW_ASSERT(arrived[0] && arrived[1]);
    OW_ASSERT(way > 0);
    OW_ASSERT_EQ_INT(place(&l, truck, 0, 2), 60); /* up onto the ground, but never down to it */
    OW_ASSERT(look(&l, truck, 0).shown);
    level_free(&l);
}

/* The launcher has nothing for whoever is on the ground, but a missile for a
 * craft above. */
static void test_a_launcher(void)
{
    int above;
    for (above = 0; above < 2; above++) {
        level l;
        uint32_t launcher, foe;
        int i, shots = 0;
        int32_t hp;
        level_new(&l, -1, -1);
        launcher = add_unit(l.mis, "Launcher", 5050, 1, 1u, 0u, 0, 5000, 60);
        add_order(&l.mis->units[launcher], OW_ORD_HOLD, 5u, 0, 0, 0);
        foe = add_unit(l.mis, "Foe", above ? 5012 : 1030, 0, 1u, 0u, 0, 6000, above ? 3000 : 100);
        add_order(&l.mis->units[foe], above ? OW_ORD_HOLD : OW_ORD_FREEZE, 5u, 0, 0, 0);
        level_start(&l);
        l.sim->units[foe].unarmed = 1;
        steps(&l, 1);
        hp = look(&l, foe, 0).hp;
        for (i = 0; i < 400; i++) {
            steps(&l, 1);
            shots += shots_of(&l, launcher, 33) > 0;
        }
        OW_ASSERT_EQ_INT(shots > 0, above);
        OW_ASSERT_EQ_INT(look(&l, foe, 0).hp < hp, above);
        level_free(&l);
    }
}

/* A tank on Search & Destroy goes on its way with its guns on the player, and
 * the second one never runs out. */
static void test_a_tank(void)
{
    level l;
    uint32_t tank;
    int32_t from;
    int i, big = 0, small = 0;
    level_new(&l, -1, -1);
    l.mis->nav_count = 1u;
    l.mis->nav_points[0].world_pos[0] = 8000;
    l.mis->nav_points[0].world_pos[1] = 5000;
    tank = add_unit(l.mis, "Tank", 5060, 1, 1u, 0u, 0, 5000, 60);
    add_order(&l.mis->units[tank], OW_ORD_SEARCH_DESTROY, 2u, 0, 0, 0);
    level_start(&l);
    steps(&l, 1);
    from = place(&l, tank, 0, 0);
    for (i = 0; i < 900; i++) {
        steps(&l, 1);
        big += shots_of(&l, tank, 32) > 0;
        small += shots_of(&l, tank, 1) > 0;
    }
    OW_ASSERT(big > 0 && small > 0);
    OW_ASSERT(l.sim->player.hp < 5000);
    OW_ASSERT(abs(turned(&l, tank)) > 1024);  /* it faces him, */
    OW_ASSERT(place(&l, tank, 0, 0) - from < 8000);
    level_free(&l);
}

/* Two tanks on Patrol & Defend. The first one has got there, so it stands and
 * shoots whether it is its turn or not. The other one does not get there: so
 * near the first one its way is the one away from him, which is not where it
 * looks. */
static void test_tanks_take_turns(void)
{
    level l;
    uint32_t tanks;
    int i, shots = 0;
    level_new(&l, -1, -1);
    l.mis->nav_count = 1u;
    l.mis->nav_points[0].world_pos[0] = 3000;
    l.mis->nav_points[0].world_pos[1] = 5000;
    l.mis->nav_points[0].world_pos[2] = 100;
    l.mis->nav_points[0].acceptance_radius = 5;
    tanks = add_unit(l.mis, "Tanks", 5060, 1, 2u, 0u, 2900, 5000, 60);
    add_order(&l.mis->units[tanks], OW_ORD_PATROL_DEFEND, 2u, 0, 0, 0);
    level_start(&l);
    for (i = 0; i < 1500; i++) {
        steps(&l, 1);
        OW_ASSERT(apart(&l, tanks, 0, 2900, 5000) < 16);
        shots += shots_of(&l, tanks, 1) + shots_of(&l, tanks, 32) > 0;
    }
    OW_ASSERT_EQ_INT(l.sim->units[tanks].target_player, 0);
    OW_ASSERT(shots > 100 && shots < 1400);
    OW_ASSERT(apart(&l, tanks, 1, 2900, 5000) < 300);
    level_free(&l);
}

/* A truck on Escort goes after a squad, and after the player while his marines
 * live; with nobody to go after it stays. It takes the order for one about a
 * unit whatever its target is. */
static void test_a_truck_on_escort(void)
{
    int trial;
    for (trial = 0; trial < 4; trial++) {
        level l;
        uint32_t truck, others;
        int32_t off;
        level_new(&l, trial & 1 ? 0 : -1, -1);
        others = add_unit(l.mis, "Others", 1030, 0, 1u, 0u, 2000, 3000, 100);
        add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
        truck = add_unit(l.mis, "Truck", 5040, 0, 1u, 0u, 2000, 1500, 60);
        add_order(&l.mis->units[truck], OW_ORD_ESCORT, trial == 3 ? 5u : 0u,
                  trial == 0 ? (int32_t)others : PLAYERS, 0, 0);
        level_start(&l);
        steps(&l, 900);
        off = trial == 0 ? apart(&l, truck, 0, 2000, 3000)
            : trial & 1  ? apart(&l, truck, 0, l.sim->player.pos[0], l.sim->player.pos[1])
                         : apart(&l, truck, 0, 2000, 1500);
        OW_ASSERT(off < 100);
        level_free(&l);
    }
}

/* ---- the bosses ----------------------------------------------------------- */

static void hurt(level *l, uint32_t ui, int32_t damage)
{
    const ow_ai_hit hit = {damage, 1, RIFLE, 1, 0};
    ow_ai_hurt(l->sim, ui, 0, &hit);
}

/* The master stands and turns about now and then. It cries when it is hurt for
 * the first time, and later three times in eight. On its way it walks. */
static void test_the_master(void)
{
    level l;
    uint32_t master;
    int32_t was;
    int i, turns = 0, cries = 0;
    level_new(&l, -1, -1);
    master = add_unit(l.mis, "Master", 1000, 1, 1u, 0u, 0, 4000, 100);
    add_order(&l.mis->units[master], OW_ORD_FREEZE, 5u, 0, 0, 0);
    add_order(&l.mis->units[master], OW_ORD_PATROL_EVADE, 2u, 0, (int32_t)add_nav(l.mis, "There", 9000, 4000, 100), 0);
    l.mis->units[master].orders[1].trigger_index = 90; /* there is none: the test gives the order */
    level_start(&l);
    steps(&l, 1);
    for (i = 0; i < 1500; i++) {
        was = turned(&l, master);
        steps(&l, 1);
        turns += turned(&l, master) != was;
        OW_ASSERT_EQ_INT(apart(&l, master, 0, 0, 4000), 0);
    }
    OW_ASSERT(turns > 20 && turns < 700);
    for (i = 0; i < 16; i++) { /* of each of these it feels one */
        forget(&l);
        hurt(&l, master, 3);
        steps(&l, 1);
        OW_ASSERT(i > 0 || heard(l.sim, 4) == 1);
        cries += heard(l.sim, 4);
    }
    OW_ASSERT_EQ_INT(look(&l, master, 0).hp, 4);
    OW_ASSERT(cries > 2 && cries < 14);
    l.sim->units[master].active_order = 1;
    steps(&l, 600);
    OW_ASSERT(place(&l, master, 0, 0) > 1500 && abs(place(&l, master, 0, 1) - 4000) < 300);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 5000); /* it has no weapon */
    level_free(&l);
}

/* The rail car roars at the player and shoots with all of its guns but the last
 * one, which it has only for its way. With a quarter of its hit points left it
 * burns, flees, and mends by twos until it has half of them. */
static void test_the_rail_car(void)
{
    static const int32_t guns[5] = {23, 37, 38, 39, 35};
    int way;
    for (way = 0; way < 2; way++) {
        int i, k, shots[5] = {0, 0, 0, 0, 0}, roars = 0, smoke = 0, best = 0;
        level l;
        uint32_t car;
        level_new(&l, -1, -1);
        car = add_unit(l.mis, "Car", 1140, 1, 1u, 0u, 2000, 12000, 1500);
        if (way == 0)
            add_order(&l.mis->units[car], OW_ORD_ATTACK, 0u, PLAYERS, 0, 0);
        else
            add_order(&l.mis->units[car], OW_ORD_PATROL_DEFEND, 3u, 2, (int32_t)add_nav(l.mis, "Here", 9000, 9000, 1500),
                      (int32_t)add_nav(l.mis, "There", -9000, 9000, 1500));
        level_start(&l);
        OW_ASSERT(!l.sim->sounds.sting);
        steps(&l, 1); /* for the music it is a last fight as soon as it has come */
        OW_ASSERT(l.sim->sounds.sting && heard(l.sim, 0x93) + heard(l.sim, 0x94) == 0);
        for (i = 0; i < 900; i++) {
            forget(&l);
            steps(&l, 1);
            for (k = 0; k < 5; k++) shots[k] += shots_of(&l, car, guns[k]) > 0;
            roars += heard(l.sim, 0x93) + heard(l.sim, 0x94);
        }
        OW_ASSERT(roars > 2 && shots[0] > 0 && shots[1] > 0 && shots[3] > 0);
        OW_ASSERT((way == 0) == (shots[4] == 0));
        OW_ASSERT(way == 1 || shots[2] > 0);
        OW_ASSERT(l.sim->player.hp < 5000);
        hurt(&l, car, 189);
        OW_ASSERT_EQ_INT(look(&l, car, 0).hp, 61);
        if (way == 0) {
            forget(&l);
            steps(&l, 5);
            OW_ASSERT_EQ_INT(bursts(l.sim), 0);
            hurt(&l, car, 11);
            for (i = 0; i < 3000; i++) {
                forget(&l);
                steps(&l, 1);
                k = look(&l, car, 0).hp;
                OW_ASSERT(k >= best && l.sim->units[car].hp == k);
                best = k;
                if (i < 20) smoke += bursts(l.sim);
            }
            OW_ASSERT_EQ_INT(best, 120);
            OW_ASSERT(smoke > 10);
        }
        /* It goes up in six bursts. */
        forget(&l);
        hurt(&l, car, 1000);
        steps(&l, 1);
        OW_ASSERT(!l.sim->units[car].alive && !look(&l, car, 0).shown);
        OW_ASSERT_EQ_INT(bursts(l.sim), 6);
        level_free(&l);
    }
}

/* A queen is shut, and only a quarter of a hit gets through to her. When she is
 * hurt, she opens, looks for the player and shoots. After a while she shuts
 * again. Below 30 hit points she burns, below 10 her shell is gone, and below 5
 * she bursts, and what is left of her sinks. Only then she is dead. */
static void a_queen(int16_t type, int32_t armor)
{
    enum { WHOLE = 0, BURNING = 1, BARE = 2, GONE = 3, OPEN = 9, DOWN = 0x400 };
    level l;
    uint32_t queen;
    ow_ai_member_view v;
    int32_t hp, at[3];
    int i, shots = 0, second = 0;
    level_new(&l, -1, -1);
    queen = add_unit(l.mis, "Queen", type, 1, 1u, 0u, 0, 5000, 4000);
    add_order(&l.mis->units[queen], OW_ORD_HOLD, 5u, 0, 0, 0);
    count_when(&l, queen, DESTROYED, 0);
    level_start(&l);
    steps(&l, 60);
    v = look(&l, queen, 0);
    hp = v.hp;
    memcpy(at, v.pos, sizeof at);
    OW_ASSERT(v.shown && v.motion == WHOLE && v.frame == 0 && v.gun[0] == DOWN && v.gun[2] == 0);
    OW_ASSERT_EQ_INT(hp, type == 1170 ? 120 : 180);
    OW_ASSERT_EQ_INT(l.sim->player.hp, 5000);
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, at), 1);
    hurt(&l, queen, 40);
    OW_ASSERT(look(&l, queen, 0).hp < hp - (10 - armor));
    hp = look(&l, queen, 0).hp;
    steps(&l, 5);
    v = look(&l, queen, 0);
    OW_ASSERT(v.frame > 1 && v.frame < OPEN && v.gun[0] == DOWN);
    steps(&l, 8);
    OW_ASSERT_EQ_INT(look(&l, queen, 0).frame, OPEN);
    hurt(&l, queen, 40);
    hp -= 40 - armor;
    OW_ASSERT_EQ_INT(look(&l, queen, 0).hp, hp);
    for (i = 0; i < 60; i++) {
        steps(&l, 1);
        shots += shots_of(&l, queen, 24) > 0; /* which her own look like */
        second += shots_of(&l, queen, 34) > 0;
    }
    v = look(&l, queen, 0);
    OW_ASSERT(shots > 0 && (type == 1270) == (second > 0) && l.sim->player.hp < 5000);
    OW_ASSERT(abs(v.gun[2]) > 1800 && v.gun[0] > 0 && v.gun[0] < DOWN); /* due south and down */
    for (i = 0; i < 400 && look(&l, queen, 0).frame > 0; i++) steps(&l, 1);
    v = look(&l, queen, 0);
    OW_ASSERT(i > 50 && v.frame == 0 && v.gun[0] == DOWN && v.gun[2] == 0);
    OW_ASSERT_EQ_INT(v.hp, hp);

    hurt(&l, queen, 4 * (hp - 29 + armor));
    for (i = 28; i >= 9; i--) {
        steps(&l, 1);
        OW_ASSERT_EQ_INT(look(&l, queen, 0).motion, BURNING);
        hurt(&l, queen, 1);
        OW_ASSERT_EQ_INT(look(&l, queen, 0).hp, i);
    }
    steps(&l, 1);
    OW_ASSERT_EQ_INT(look(&l, queen, 0).motion, BARE);
    hurt(&l, queen, 4 * (5 + armor));
    forget(&l);
    steps(&l, 1);
    v = look(&l, queen, 0);
    OW_ASSERT(v.hp == 4 && v.motion == GONE && v.sunk == 0 && bursts(l.sim) > 0);
    for (i = 1; i <= 41; i++) {
        steps(&l, 1);
        v = look(&l, queen, 0);
        OW_ASSERT(v.hp == 3 && v.sunk == -160 * i);
        if (i == 20) hurt(&l, queen, 1000 / (i * i)); /* it takes one, which does not matter */
    }
    for (i = 2; i >= 0; i--) {
        OW_ASSERT(look(&l, queen, 0).alive && l.sim->counters[0] == 0);
        steps(&l, 1);
        OW_ASSERT_EQ_INT(look(&l, queen, 0).hp, i);
        OW_ASSERT_EQ_INT(l.sim->units[queen].hp, i);
    }
    v = look(&l, queen, 0);
    OW_ASSERT(!v.alive && !l.sim->units[queen].alive && l.sim->counters[0] == 1);
    steps(&l, 60);
    v = look(&l, queen, 0);
    OW_ASSERT(v.shown && v.motion == GONE && l.sim->counters[0] == 1);
    OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, at), 0); /* one can look at her, and no more */
    level_free(&l);
}

static void test_the_queens(void)
{
    a_queen(1170, 4);
    a_queen(1270, 6);
}

/* ---- what is drawn -------------------------------------------------------- */

/* A renderer that only looks at the corners of what is drawn around one
 * place: how many there are, and how far they reach ahead, behind and down. */
static struct {
    int32_t at[3];
    float front[2], reach;
    int corners;
    float ahead, behind, down;
} g_seen;

static int see(ow_renderer *r, const ow_gpu_vertex *v, uint32_t n, const uint32_t *idx, uint32_t count,
               const ow_draw_state *st)
{
    (void)r; (void)idx; (void)count; (void)st;
    while (n-- > 0u) {
        const float x = v[n].x - (float)g_seen.at[0], y = v[n].y - (float)g_seen.at[1], z = v[n].z - (float)g_seen.at[2];
        const float ahead = x * g_seen.front[0] + y * g_seen.front[1];
        if (fabsf(x) > g_seen.reach || fabsf(y) > g_seen.reach || fabsf(z) > g_seen.reach) continue;
        g_seen.corners++;
        if (ahead > g_seen.ahead) g_seen.ahead = ahead;
        if (-ahead > g_seen.behind) g_seen.behind = -ahead;
        if (-z > g_seen.down) g_seen.down = -z;
    }
    return 0;
}

static int draw_and_see(ow_render_scene *scene, const ow_sim *sim, const int32_t at[3], const int16_t ang[3], float reach)
{
    static const ow_renderer_vtbl eyes = {.backend_name = "eyes", .draw_primitives = see};
    ow_renderer ren = {&eyes, NULL};
    static const float origin[3] = {0.0f, 0.0f, 0.0f}, north[3] = {0.0f, 1.0f, 0.0f};
    ow_camera cam;
    const float yaw = ang != NULL ? (float)ang[2] * 3.14159265f / 2048.0f : 0.0f;
    memset(&cam, 0, sizeof cam);
    ow_camera_aim(&cam, origin, north, NULL);
    memset(&g_seen, 0, sizeof g_seen);
    memcpy(g_seen.at, at, sizeof g_seen.at);
    g_seen.front[0] = sinf(yaw);
    g_seen.front[1] = cosf(yaw);
    g_seen.reach = reach;
    (void)ow_render_scene_draw_frame(scene, sim, &ren, &cam, 33u);
    return g_seen.corners;
}

static void test_everybody_is_drawn(void)
{
    const ow_ai_hit deadly = {1000, 1000, RIFLE, 1, 0};
    level l;
    ow_render_scene *scene = NULL;
    uint32_t others, whole, far_off, i;
    int m;
    level_new(&l, 0, 1);
    others = add_unit(l.mis, "Others", 1020, 1, 3u, 0u, 3000, 4000, 100);
    add_order(&l.mis->units[others], OW_ORD_FREEZE, 5u, 0, 0, 0);
    whole = add_unit(l.mis, "Whole", 1040, 1, 1u, 0u, -3000, 4000, 500);
    add_order(&l.mis->units[whole], OW_ORD_FREEZE, 5u, 0, 0, 0);
    for (i = 0u; i < 6u; i++)
        (void)add_unit(l.mis, "Crowd", 1020, 0, 1u, 0u, 1000 * (int32_t)i, -4000, 100);
    far_off = add_unit(l.mis, "Far", 1020, 1, 1u, 0u, 20000, 20000, 100);
    level_start(&l);
    steps(&l, 5);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, NULL, NULL), 0);
    for (m = 0; m < 2; m++)
        OW_ASSERT(draw_and_see(scene, l.sim, look(&l, PLAYERS, m).visual_pos, NULL, 120.0f) > 0);
    for (m = 0; m < 3; m++)
        OW_ASSERT(draw_and_see(scene, l.sim, look(&l, others, m).visual_pos, NULL, 120.0f) > 0);
    OW_ASSERT(draw_and_see(scene, l.sim, l.sim->units[whole].pos, NULL, 120.0f) > 0);
    OW_ASSERT_EQ_INT(ow_ai_out_of_sight(l.sim, far_off), 1);
    OW_ASSERT_EQ_INT(draw_and_see(scene, l.sim, l.sim->units[far_off].pos, NULL, 1000.0f), 0);
    /* The dead of the Hydrans are gone, a marine lies where he fell. */
    ow_ai_hurt(l.sim, others, 1, &deadly);
    ow_ai_hurt(l.sim, PLAYERS, 1, &deadly);
    steps(&l, 60); /* and the burst has passed */
    (void)draw_and_see(scene, l.sim, l.sim->player.pos, NULL, 1.0f);
    for (m = 0; m < 40; m++)
        (void)draw_and_see(scene, l.sim, l.sim->player.pos, NULL, 1.0f);
    OW_ASSERT_EQ_INT(draw_and_see(scene, l.sim, look(&l, others, 1).visual_pos, NULL, 100.0f), 0);
    OW_ASSERT(draw_and_see(scene, l.sim, look(&l, others, 0).visual_pos, NULL, 100.0f) > 0);
    OW_ASSERT(draw_and_see(scene, l.sim, look(&l, PLAYERS, 1).visual_pos, NULL, 200.0f) > 0);
    ow_render_scene_shutdown(scene);
    level_free(&l);
}

/* With the game's files: which way the models look, and that the marines
 * stand on the ground. */
static void test_the_models_stances(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    enum { MARINE = 2, FLYERS = 15, DROPSHIP = 16 };
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_render_scene *scene = NULL;
    ow_sim *sim;
    ow_ai_member_view v;
    int i;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    for (i = 0; i < 30; i++)
        OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
    sim = ow_game_sim(game);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, ow_game_vfs(game), ow_game_archives(game)), 0);
    /* The dropship's nose is four times as far from its middle as its tail. */
    OW_ASSERT_EQ_INT(ow_ai_member_get(sim, DROPSHIP, 0, &v), 1);
    OW_ASSERT(draw_and_see(scene, sim, v.visual_pos, v.visual_ang, 1500.0f) > 0);
    OW_ASSERT(g_seen.ahead > 1300.0f && g_seen.behind < 400.0f);
    /* A marine's feet are 96 below him. */
    OW_ASSERT_EQ_INT(ow_ai_member_get(sim, MARINE, 0, &v), 1);
    OW_ASSERT(draw_and_see(scene, sim, v.visual_pos, v.visual_ang, 200.0f) > 0);
    OW_ASSERT(g_seen.down > 85.0f && g_seen.down < 110.0f);
    /* The flyers have their wings out. */
    OW_ASSERT_EQ_INT(ow_ai_member_get(sim, FLYERS, 0, &v), 1);
    OW_ASSERT(v.shown && draw_and_see(scene, sim, v.visual_pos, v.visual_ang, 600.0f) > 100);
    ow_render_scene_shutdown(scene);
    ow_game_destroy(game);
}

/* A renderer that counts the faces with a texture around one place, and those
 * of them that look away from the camera. A face's corners go round its normal. */
static struct {
    float at[3], eye[3], reach;
    int faces, away;
} g_faces;

static int see_faces(ow_renderer *r, const ow_gpu_vertex *v, uint32_t n, const uint32_t *idx, uint32_t count,
                     const ow_draw_state *st)
{
    uint32_t i;
    (void)r; (void)n;
    for (i = 0u; i + 2u < count && st->texture_slot >= 0; i += 3u) {
        const ow_gpu_vertex *a = &v[idx[i]], *b = &v[idx[i + 1u]], *c = &v[idx[i + 2u]];
        const float p[3] = {b->x - a->x, b->y - a->y, b->z - a->z}, q[3] = {c->x - a->x, c->y - a->y, c->z - a->z};
        const float w[3] = {g_faces.eye[0] - a->x, g_faces.eye[1] - a->y, g_faces.eye[2] - a->z};
        const float across[3] = {p[1] * q[2] - p[2] * q[1], p[2] * q[0] - p[0] * q[2], p[0] * q[1] - p[1] * q[0]};
        const float size = sqrtf(across[0] * across[0] + across[1] * across[1] + across[2] * across[2]);
        const float away = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
        if (fabsf(a->x - g_faces.at[0]) > g_faces.reach || fabsf(a->y - g_faces.at[1]) > g_faces.reach ||
            fabsf(a->z - g_faces.at[2]) > g_faces.reach)
            continue;
        g_faces.faces++;
        if (across[0] * w[0] + across[1] * w[1] + across[2] * w[2] < -0.02f * size * away) g_faces.away++;
    }
    return 0;
}

static int draw_and_count(ow_render_scene *scene, const ow_sim *sim, const int32_t at[3], float reach, const float from[3])
{
    static const ow_renderer_vtbl eyes = {.backend_name = "eyes", .draw_primitives = see_faces};
    ow_renderer ren = {&eyes, NULL};
    ow_camera cam;
    int k;
    memset(&g_faces, 0, sizeof g_faces);
    memset(&cam, 0, sizeof cam);
    g_faces.reach = reach;
    for (k = 0; k < 3; k++) {
        g_faces.at[k] = (float)at[k];
        g_faces.eye[k] = (float)at[k] + from[k];
    }
    ow_camera_aim(&cam, g_faces.eye, g_faces.at, NULL);
    (void)ow_render_scene_draw_frame(scene, sim, &ren, &cam, 0u);
    return g_faces.faces;
}

/* With the game's files: only the faces of a figure that look at the camera
 * are drawn. From two opposite sides far away these are all of them. */
static void test_figures_have_no_inside(void)
{
    static const float from[6][3] = {
        {90000, 7000, 3000}, {-8000, 88000, 5000}, {6000, 4000, 90000},
        {50000, 47000, 9000}, {-53000, 50000, 11000}, {30000, 9000, -50000}};
    static const float above[3] = {300.0f, 200.0f, 3000.0f}, below[3] = {300.0f, 200.0f, -3000.0f};
    const char *dir = getenv("OW_TEST_GAME_DIR");
    level l;
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_render_scene *scene = NULL;
    ow_sim_input ahead;
    uint32_t who[3];
    int here, i, k, w;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, ow_game_vfs(game), ow_game_archives(game)), 0);
    level_new(&l, 0, 1);
    who[0] = PLAYERS; /* a marine: a figure with joints */
    who[1] = add_unit(l.mis, "Hopper", 1230, 1, 1u, 0u, 9000, 9000, 100);
    who[2] = biter(&l, 1040, PLAYERS, -9000, 12000); /* on its way down, and so not level */
    l.mis->units[who[2]].world_pos[2] = 6000;
    snprintf(l.mis->units[who[1]].unit_file, sizeof l.mis->units[who[1]].unit_file, "hopperfiresupport.dpc");
    snprintf(l.mis->units[who[2]].unit_file, sizeof l.mis->units[who[2]].unit_file, "flyingberzerker.dpc");
    add_order(&l.mis->units[who[1]], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    only_teeth(&l, who[2]);
    memset(&ahead, 0, sizeof ahead);
    ahead.actions = OW_SIM_ACT_FORWARD;
    ow_sim_set_input(l.sim, &ahead);
    steps(&l, 25); /* The marine runs after the player, */
    l.sim->camera.view = OW_VIEW_FIRST; /* who is not drawn. */
    for (w = 0; w < 3; w++) {
        ow_ai_member_view v = look(&l, who[w], 0);
        int all = 0;
        for (i = 0; w == 2 && v.visual_ang[0] < 0x80 && i < 200; i++) {
            steps(&l, 1);
            v = look(&l, who[w], 0);
        }
        OW_ASSERT(w != 2 || (v.visual_ang[0] >= 0x80 && v.visual_ang[2] != 0));
        for (i = 0; i < 6; i++) {
            float other[3];
            int there;
            for (k = 0; k < 3; k++) other[k] = -from[i][k];
            here = draw_and_count(scene, l.sim, v.visual_pos, w == 0 ? 150.0f : 1500.0f, from[i]);
            OW_ASSERT(g_faces.away <= (w == 2 ? 2 : 0)); /* the flyer's normals are not exact */
            there = draw_and_count(scene, l.sim, v.visual_pos, w == 0 ? 150.0f : 1500.0f, other);
            OW_ASSERT(g_faces.away <= (w == 2 ? 2 : 0)); /* the flyer's normals are not exact */
            if (i == 0) all = here + there;
            OW_ASSERT(abs(here + there - all) <= 2); /* one may be seen edge on */
            OW_ASSERT(here > all / 4 && there > all / 4 && all > 100);
        }
    }
    /* The same for a level, whose ground is seen from above only. */
    here = draw_and_count(scene, ow_game_sim(game), ow_game_sim(game)->player.pos, 4000.0f, above);
    OW_ASSERT(here > 100 && g_faces.away == 0);
    OW_ASSERT(draw_and_count(scene, ow_game_sim(game), ow_game_sim(game)->player.pos, 4000.0f, below) < here);
    OW_ASSERT_EQ_INT(g_faces.away, 0);
    ow_render_scene_shutdown(scene);
    ow_game_destroy(game);
    level_free(&l);
}

/* With the game's files: a hopper on its way to the player walks, sixteen
 * frames to a pair of steps, and its model has all of them. */
static void test_a_hopper_walks(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    enum { WALK = 1, FRAMES = 16 };
    level l;
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_render_scene *scene = NULL;
    ow_ai_member_view v;
    float ahead[FRAMES] = {0.0f};
    uint32_t hopper;
    int i, k, known = 0, looks = 0;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, ow_game_vfs(game), ow_game_archives(game)), 0);
    level_new(&l, -1, -1);
    hopper = biter(&l, 1230, PLAYERS, 0, 14000);
    snprintf(l.mis->units[hopper].unit_file, sizeof l.mis->units[hopper].unit_file, "hopperfiresupport.dpc");
    level_start(&l);
    only_teeth(&l, hopper);
    for (i = 0; i < 150; i++) {
        steps(&l, 1);
        v = look(&l, hopper, 0);
        if (v.motion != WALK || v.visual_ang[0] != 0) continue;
        OW_ASSERT(v.frame >= 0 && v.frame < FRAMES);
        OW_ASSERT(draw_and_see(scene, l.sim, v.visual_pos, v.visual_ang, 1000.0f) > 100);
        if (ahead[v.frame] == 0.0f) known++;
        else OW_ASSERT(fabsf(ahead[v.frame] - g_seen.ahead) < 2.0f); /* the same frame, the same look */
        ahead[v.frame] = g_seen.ahead;
    }
    OW_ASSERT_EQ_INT(known, FRAMES);
    for (i = 0; i < FRAMES; i++) {
        for (k = 0; k < i && fabsf(ahead[k] - ahead[i]) > 2.0f; k++) {}
        looks += k == i;
    }
    OW_ASSERT(looks > FRAMES / 2);
    ow_render_scene_shutdown(scene);
    ow_game_destroy(game);
    level_free(&l);
}

/* With the game's files: the wings of a flying berzerker and of a flying
 * assassin beat, ten frames that all look different, each seen three or four
 * times in a row, and every beat is heard. */
static void test_the_wings(void)
{
    static const struct { int16_t type; const char *file; } who[2] = {
        {1040, "flyingberzerker.dpc"}, {1060, "flyingassassin.dpc"}};
    const char *dir = getenv("OW_TEST_GAME_DIR");
    enum { BEAT = 1, GLIDE = 2, FRAMES = 10 };
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_render_scene *scene = NULL;
    int t;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, ow_game_vfs(game), ow_game_archives(game)), 0);
    for (t = 0; t < 2; t++) {
        static ow_dpc_skeleton bare;
        static ow_dpc_scene model;
        const uint8_t *data;
        float looks[FRAMES][3];
        ow_ai_member_view v;
        level l;
        uint32_t foe, length;
        int i, k, last = -1, beats = 0, changes = 0, seen = 0, glides = 0;
        memset(looks, 0, sizeof looks);
        OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(ow_game_archives(game)->units_ff, who[t].file, &data, &length), 1);
        OW_ASSERT_EQ_INT(ow_dpc_parse(data, length, NULL, &model), 0);
        ow_dpc_walk_actor_root(&model);
        /* As long as nobody has picked a motion, the model shows the beat. */
        OW_ASSERT_EQ_INT(ow_skeleton_load_ff(ow_game_archives(game)->units_ff, who[t].file, &bare), 0);
        OW_ASSERT(bare.node_count == 1u && bare.nodes[0].mesh_count > 0u);
        ow_skeleton_free(&bare);
        level_new(&l, -1, -1);
        foe = add_unit(l.mis, "Wings", who[t].type, 1, 1u, 0u, 0, 9000, 2000);
        add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0); /* it has no rule for that, and stays */
        snprintf(l.mis->units[foe].unit_file, sizeof l.mis->units[foe].unit_file, "%s", who[t].file);
        level_start(&l);
        l.sim->actor_model[foe] = &model;
        for (i = 0; i < 300; i++) {
            l.sim->audio_event_count = 0u;
            steps(&l, 1);
            v = look(&l, foe, 0);
            beats += heard(l.sim, 0x6B);
            OW_ASSERT_EQ_INT(bursts(l.sim), 0);
            OW_ASSERT(v.motion == BEAT && v.frame >= 0 && v.frame < FRAMES);
            OW_ASSERT(last < 0 || v.frame == last || v.frame == (last + 1) % FRAMES);
            changes += v.frame != last;
            last = v.frame;
            if (i >= 60) continue;
            OW_ASSERT(draw_and_see(scene, l.sim, v.visual_pos, v.visual_ang, 1000.0f) > 100);
            looks[v.frame][0] = g_seen.ahead;
            looks[v.frame][1] = g_seen.behind;
            looks[v.frame][2] = g_seen.down;
        }
        OW_ASSERT(changes > 75 && changes < 145); /* 300 steps of 2 or 3 ticks */
        OW_ASSERT(abs(beats - changes / FRAMES) <= 1);
        for (i = 0; i < FRAMES; i++) {
            for (k = 0; k < i && fabsf(looks[k][0] - looks[i][0]) + fabsf(looks[k][1] - looks[i][1]) +
                                 fabsf(looks[k][2] - looks[i][2]) > 1.0f; k++) {}
            seen += k == i;
        }
        OW_ASSERT(seen >= FRAMES - 2);

        /* They beat whether anybody sees them or not. */
        turn_to(&l, 180.0f);
        steps(&l, 60);
        for (i = changes = 0; i < 100; i++) {
            last = look(&l, foe, 0).frame;
            steps(&l, 1);
            changes += look(&l, foe, 0).frame != last;
        }
        OW_ASSERT(changes > 25 && changes < 50);
        level_free(&l);

        /* On its way down to somebody it glides. */
        level_new(&l, -1, -1);
        foe = biter(&l, who[t].type, PLAYERS, 0, 12000);
        l.mis->units[foe].world_pos[2] = 6000;
        snprintf(l.mis->units[foe].unit_file, sizeof l.mis->units[foe].unit_file, "%s", who[t].file);
        level_start(&l);
        l.sim->actor_model[foe] = &model;
        only_teeth(&l, foe);
        for (i = 0; i < 200; i++) {
            steps(&l, 1);
            v = look(&l, foe, 0);
            OW_ASSERT_EQ_INT(v.motion, v.visual_ang[0] >= 0x71 && v.visual_ang[0] <= 0x400 ? GLIDE : BEAT);
            glides += v.motion == GLIDE;
        }
        OW_ASSERT(glides > 30);
        OW_ASSERT(draw_and_see(scene, l.sim, v.visual_pos, v.visual_ang, 1000.0f) > 100);
        level_free(&l);
        ow_dpc_free(&model);
    }
    ow_render_scene_shutdown(scene);
    ow_game_destroy(game);
}

/* Where a queen is, and which way it is to the player */
static struct {
    uint32_t ui;
    int32_t at[3], way[2];
} g_queen;

/* A place so far from her, his way and up */
static void beside_her(int32_t at[3], int32_t ahead, int32_t up)
{
    at[0] = g_queen.at[0] + ahead * g_queen.way[0];
    at[1] = g_queen.at[1] + ahead * g_queen.way[1];
    at[2] = g_queen.at[2] + up;
}

/* How much of what is drawn is about that place */
static int about_her(ow_render_scene *scene, const level *l, int32_t ahead, int32_t up, float reach)
{
    int32_t at[3];
    beside_her(at, ahead, up);
    return draw_and_see(scene, l->sim, at, NULL, reach);
}

/* How many of eighteen shots from him, at where her head is when she looks at
 * him, something of her stops */
static int stops(const level *l)
{
    int32_t from[3], to[3], hit[3], ahead, down;
    int n = 0;
    for (ahead = 1500; ahead < 2100; ahead += 100)
        for (down = 2184; down <= 2784; down += 300) {
            beside_her(from, ahead + 500, -down);
            beside_her(to, ahead, -down);
            n += ow_ai_shot_contact(l->sim, g_queen.ui, -1, 0, from, to, hit) >= 0;
        }
    return n;
}

/* Whether something of her is in the way of a player's body about there */
static int in_the_way(const level *l, int32_t ahead, int32_t up)
{
    int32_t at[3];
    beside_her(at, ahead, up);
    return touched_about(l->sim, at, 0, 100) > 0;
}

/* With the game's files: a queen's head comes out below her when she opens, and
 * then looks at the player, and shots meet it where it is, and so does a body,
 * as long as she has her shell. In the end a dish
 * stays where she was. 1270's head can be seen as it goes down, 1170's cannot. */
static void test_a_queens_looks(void)
{
    static const struct {
        int16_t type;
        const char *file;
        int32_t armor, from[2]; /* she looks south, or west */
    } who[2] = {{1170, "queen.dpc", 4, {0, 9000}}, {1270, "queen_jug.dpc", 6, {9000, 0}}};
    const char *dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    ow_render_scene *scene = NULL;
    int t;
    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
    OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Mik01", NULL, 1u), 0);
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, ow_game_vfs(game), ow_game_archives(game)), 0);
    for (t = 0; t < 2; t++) {
        static ow_dpc_scene model;
        const uint8_t *data = NULL;
        uint32_t size = 0u;
        level l;
        uint32_t queen;
        ow_ai_member_view v;
        const int32_t armor = who[t].armor;
        int i, out = 0, whole, left;
        level_new(&l, -1, -1);
        queen = add_unit(l.mis, "Queen", who[t].type, 1, 1u, 0u, who[t].from[0], who[t].from[1], 6000);
        add_order(&l.mis->units[queen], OW_ORD_HOLD, 5u, 0, 0, 0);
        snprintf(l.mis->units[queen].unit_file, sizeof l.mis->units[queen].unit_file, "%s", who[t].file);
        level_start(&l);
        l.sim->units[queen].unarmed = 1; /* so that only she is there to be seen */
        OW_ASSERT_EQ_INT(ow_ff_vfs_get_slice(ow_game_archives(game)->units_ff, who[t].file, &data, &size), 1);
        OW_ASSERT_EQ_INT(ow_dpc_parse(data, size, NULL, &model), 0);
        ow_dpc_walk_actor_root(&model);
        l.sim->actor_model[queen] = &model;
        l.sim->actor_radius[queen] = ow_dpc_actor_radius(data, size, who[t].type);
        steps(&l, 5);
        v = look(&l, queen, 0);
        g_queen.ui = queen;
        memcpy(g_queen.at, v.visual_pos, sizeof g_queen.at);
        g_queen.way[0] = -who[t].from[0] / 9000;
        g_queen.way[1] = -who[t].from[1] / 9000;
        whole = about_her(scene, &l, 0, -1000, 3000.0f);
        OW_ASSERT(whole > 100);
        OW_ASSERT_EQ_INT(about_her(scene, &l, 0, -2900, 500.0f), 0);
        OW_ASSERT_EQ_INT(about_her(scene, &l, 1900, -2400, 500.0f), 0);
        OW_ASSERT_EQ_INT(stops(&l), 0);
        OW_ASSERT(in_the_way(&l, 0, 0) && !in_the_way(&l, 1900, -2400));
        hurt(&l, queen, 60);
        for (i = 0; i < 13; i++) { /* until it has begun to turn */
            steps(&l, 1);
            out += about_her(scene, &l, 0, -2900, 500.0f) > 0;
        }
        v = look(&l, queen, 0);
        OW_ASSERT(out > 2 && v.gun[0] < 0x400);
        OW_ASSERT_EQ_INT(about_her(scene, &l, 1900, -2400, 500.0f), 0);
        steps(&l, 40);
        OW_ASSERT(about_her(scene, &l, 1900, -2400, 500.0f) > 0);
        OW_ASSERT(stops(&l) > 8);
        OW_ASSERT(in_the_way(&l, 0, 0) && in_the_way(&l, 1900, -2400));
        OW_ASSERT_EQ_INT(about_her(scene, &l, 0, -2900, 500.0f), 0);
        OW_ASSERT_EQ_INT(about_her(scene, &l, -1900, -2400, 500.0f), 0);
        /* The same when she burns. Her head goes with the shell. */
        hurt(&l, queen, look(&l, queen, 0).hp - 25 + armor);
        steps(&l, 2);
        OW_ASSERT_EQ_INT(look(&l, queen, 0).motion, 1);
        OW_ASSERT(about_her(scene, &l, 1900, -2400, 500.0f) > 0);
        OW_ASSERT(stops(&l) > 8);
        OW_ASSERT(in_the_way(&l, 0, 0) && in_the_way(&l, 1900, -2400));
        hurt(&l, queen, 25 - 8 + armor);
        steps(&l, 2);
        OW_ASSERT_EQ_INT(look(&l, queen, 0).motion, 2);
        OW_ASSERT_EQ_INT(about_her(scene, &l, 1900, -2400, 500.0f), 0);
        OW_ASSERT_EQ_INT(stops(&l), 0);
        OW_ASSERT(!in_the_way(&l, 0, 0) && !in_the_way(&l, 1900, -2400));
        hurt(&l, queen, 4 * (4 + armor));
        OW_ASSERT_EQ_INT(look(&l, queen, 0).hp, 4);
        steps(&l, 10);
        (void)about_her(scene, &l, 0, 0, 1.0f); /* halfway down */
        steps(&l, 50);
        OW_ASSERT_EQ_INT(l.sim->units[queen].alive, 0);
        for (i = 0; i < 60; i++) /* until the last bursts are over */
            (void)about_her(scene, &l, 0, 0, 1.0f);
        left = about_her(scene, &l, 0, -1000, 3000.0f);
        OW_ASSERT(left > 0 && left < whole);
        OW_ASSERT((about_her(scene, &l, 0, -7500, 2500.0f) > 0) == (who[t].type == 1270));
        level_free(&l);
        ow_dpc_free(&model);
    }
    ow_render_scene_shutdown(scene);
    ow_game_destroy(game);
}

/* The same for the console, 640 by 480: where the green part of each of the
 * squad's two gauges begins, and the colours of the picture that goes over it */
static struct {
    int top[2];
    uint16_t picture[480][640];
} g_console;

static int see_packet(ow_renderer *r, const uint8_t *p, uint32_t bytes)
{
    const int x = p[8] | p[9] << 8, y = p[10] | p[11] << 8, green = p[5] == 0x8Cu;
    (void)r;
    if (bytes == 24u && p[7] == 0x28u && green && (x == 0x84 || x == 0x9C)) g_console.top[x == 0x9C] = y;
    return 0;
}

static void see_picture(ow_renderer *r, const uint16_t *px, int32_t w, int32_t h, int32_t pitch, int32_t see_through)
{
    int y;
    (void)r; (void)see_through;
    for (y = 0; y < 480 && y < h && w == 640; y++)
        memcpy(g_console.picture[y], (const uint8_t *)px + (size_t)y * (size_t)pitch, sizeof g_console.picture[y]);
}

static void see_console(ow_hud *hud, const ow_sim *sim)
{
    static const ow_renderer_vtbl eyes = {
        .backend_name = "eyes", .submit_d3d_packet = see_packet, .upload_2d_rgb565 = see_picture
    };
    ow_renderer ren = {&eyes, NULL};
    memset(&g_console, 0, sizeof g_console);
    (void)ow_hud_render(hud, sim, NULL, &ren, 640, 480);
}

static int dots(int y0, int y1, uint16_t color)
{
    int x, y, n = 0;
    for (y = y0; y < y1; y++)
        for (x = 0; x < 640; x++)
            n += g_console.picture[y][x] == color;
    return n;
}

enum { RED = 0xF800, GREEN = 0x07C0, SCOPE = 395 }; /* the radar is below that line */

static uint16_t rgb(int r, int g, int b) { return (uint16_t)((r & 0xF8) << 8 | (g & 0xFC) << 3 | b >> 3); }

/* The crosshair: how many dots of its colour there are above the radar, 4 in
 * each of its four strokes, and where its middle is */
static int crosshair(uint16_t color, int *mid_x, int *mid_y)
{
    int x, y, n = 0, lo[2] = {640, 480}, hi[2] = {0, 0};
    for (y = 0; y < SCOPE; y++)
        for (x = 0; x < 640; x++)
            if (g_console.picture[y][x] == color) {
                n++;
                if (x < lo[0]) lo[0] = x;
                if (x > hi[0]) hi[0] = x;
                if (y < lo[1]) lo[1] = y;
                if (y > hi[1]) hi[1] = y;
            }
    *mid_x = (lo[0] + hi[0]) / 2;
    *mid_y = (lo[1] + hi[1]) / 2;
    return n;
}

/* The keys for the views, as the reference card has them, and the action for
 * touch screens and agents, which goes round them. He does not see himself from
 * his own eyes. */
static void test_the_views(void)
{
    static const struct { uint8_t key; const char *view; } cases[] = {
        {OW_DIK_F7, "far"},   {OW_DIK_F3, "helicopter"}, {OW_DIK_F3, "drop"},  {OW_DIK_F3, "drop"},
        {OW_DIK_F4, "helicopter"}, {OW_DIK_F5, "first"}, {OW_DIK_F4, "first"}, {OW_DIK_F6, "near"},
        {OW_DIK_F4, "first"}, {OW_DIK_F8, "helicopter"}, {OW_DIK_F9, "drop"},  {OW_DIK_F6, "near"}
    };
    static const char *const round[] = {"far", "helicopter", "drop", "first", "near", "far"};
    static char text[16384];
    char want[40];
    level l;
    ow_render_scene *scene = NULL;
    size_t i;
    level_new(&l, 0, -1);
    level_start(&l);
    steps(&l, 5);
    for (i = 0u; i < sizeof cases / sizeof cases[0]; i++) {
        hold_key(&l, cases[i].key, 1);
        steps(&l, 5); /* once, however long it is held */
        hold_key(&l, cases[i].key, 0);
        steps(&l, 1);
        OW_ASSERT(ow_sim_serialize_state_json(l.sim, text, sizeof text) > 0);
        snprintf(want, sizeof want, "\"view\":\"%s\"", cases[i].view);
        OW_ASSERT(strstr(text, want) != NULL);
    }
    for (i = 0u; i < sizeof round / sizeof round[0]; i++) {
        l.sim->input.actions = OW_SIM_ACT_CAMERA_TOGGLE;
        steps(&l, 5);
        l.sim->input.actions = 0u;
        steps(&l, 1);
        OW_ASSERT(ow_sim_serialize_state_json(l.sim, text, sizeof text) > 0);
        snprintf(want, sizeof want, "\"view\":\"%s\"", round[i]);
        OW_ASSERT(strstr(text, want) != NULL);
    }
    OW_ASSERT_EQ_INT(ow_render_scene_init(&scene, NULL, NULL), 0);
    OW_ASSERT(draw_and_see(scene, l.sim, l.sim->player.pos, NULL, 120.0f) > 0);
    press(&l, OW_DIK_F5);
    OW_ASSERT_EQ_INT(draw_and_see(scene, l.sim, l.sim->player.pos, NULL, 120.0f), 0);
    ow_render_scene_shutdown(scene);
    level_free(&l);
}

/* The menu of the commands, the crosshair, which is red when the weapon reaches
 * the target, and the mark on one that he has chosen himself */
static void test_the_menu_and_the_reticle(void)
{
    const uint16_t yellow = rgb(222, 222, 0), red = rgb(248, 64, 56);
    const uint16_t gold = rgb(255, 220, 92), bright = rgb(255, 72, 64), pale = rgb(96, 255, 136);
    level l;
    ow_hud *hud = NULL;
    uint32_t foe;
    int i, no_fire, x, y;
    level_new(&l, 0, -1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 1500, 4000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    l.sim->units[foe].invulnerable = 1;
    tell(&l, OW_SIM_ACT_SQUAD_HOLD);
    steps(&l, 5);
    OW_ASSERT_EQ_INT(ow_hud_init(&hud, NULL), 0);
    ow_hud_set_style(hud, OW_HUD_STYLE_CLASSIC);

    see_console(hud, l.sim);
    OW_ASSERT_EQ_INT(dots(0, SCOPE, yellow), 0);
    press(&l, OW_DIK_C);
    see_console(hud, l.sim);
    for (i = 0; i < 6; i++)
        OW_ASSERT(dots(60 + 20 * i, 68 + 20 * i, yellow) > 60 && dots(68 + 20 * i, 80 + 20 * i, yellow) == 0);
    no_fire = dots(160, 168, yellow);
    press(&l, OW_DIK_F);
    press(&l, OW_DIK_C);
    see_console(hud, l.sim);
    OW_ASSERT(dots(160, 168, yellow) > no_fire); /* "Free fire" is longer than "No fire" */
    press(&l, OW_DIK_C);

    /* There is nobody in the middle, so the crosshair is green. The camera looks
     * 11 of the circle's 4096 parts further down than he does, from 160 above and
     * 480 behind him, and its picture's middle is in line 202. */
    steps(&l, 60);
    see_console(hud, l.sim);
    OW_ASSERT_EQ_INT(crosshair(GREEN, &x, &y), 16);
    OW_ASSERT(x == 320 && y == 196 && dots(0, SCOPE, RED) == 0);
    /* The camera comes after him when he turns. Until then he does not aim at
     * the middle of the picture. */
    hold_key(&l, OW_DIK_LEFT, 1);
    steps(&l, 10);
    see_console(hud, l.sim);
    OW_ASSERT(crosshair(GREEN, &x, &y) == 16 && x < 312);
    hold_key(&l, OW_DIK_LEFT, 0);
    steps(&l, 60);
    see_console(hud, l.sim);
    OW_ASSERT(crosshair(GREEN, &x, &y) == 16 && abs(x - 320) <= 1 && abs(y - 196) <= 1);
    turn_to(&l, 20.0f);
    OW_ASSERT_EQ_INT(target(&l), foe);
    see_console(hud, l.sim);
    OW_ASSERT(crosshair(RED, &x, &y) == 16 && dots(0, SCOPE, GREEN) == 0 && dots(0, SCOPE, red) == 0);
    press(&l, OW_DIK_RETURN);
    see_console(hud, l.sim);
    OW_ASSERT(dots(0, SCOPE, red) > 40);
    /* A flamethrower does not reach so far. */
    l.sim->players[0].combat.weapon_ids[0] = l.sim->player.combat.weapon_ids[0] = OW_WEAP_FLAMETHROWER;
    steps(&l, 1);
    see_console(hud, l.sim);
    OW_ASSERT(crosshair(GREEN, &x, &y) == 16 && dots(0, SCOPE, RED) == 0 && dots(0, SCOPE, red) > 40);

    /* The display takes the picture's camera, once. This one looks 10 degrees
     * further to the right. */
    {
        ow_camera cam;
        int32_t pos[3], axes[9], there = x;
        l.sim->player.combat.body.view[2] = (int16_t)(l.sim->player.combat.body.view[2] + 114);
        ow_sim_camera(l.sim, pos, axes);
        l.sim->player.combat.body.view[2] = (int16_t)(l.sim->player.combat.body.view[2] - 114);
        memset(&cam, 0, sizeof cam);
        ow_camera_take(&cam, pos, axes);
        ow_camera_lens(&cam, 640, 480, 0, OW_CAMERA_ABOVE_PANEL);
        ow_hud_set_camera(hud, &cam);
        see_console(hud, l.sim);
        OW_ASSERT(crosshair(GREEN, &x, &y) == 16 && x < there - 70);
        see_console(hud, l.sim);
        OW_ASSERT(crosshair(GREEN, &x, &y) == 16 && x == there);
    }

    /* The other display has brackets for both kinds of target. */
    ow_hud_set_style(hud, OW_HUD_STYLE_ENHANCED);
    see_console(hud, l.sim);
    OW_ASSERT(dots(100, 300, bright) > 100 && dots(224, 246, pale) > 0);
    i = dots(100, 300, bright);
    snprintf(l.sim->units[foe].name, sizeof l.sim->units[foe].name, "A longer name");
    see_console(hud, l.sim);
    OW_ASSERT(dots(100, 300, bright) > i + 60);
    i = dots(100, 300, bright);
    l.sim->units[foe].hp /= 2; /* the bar below him: 36 dots wide and 3 high when he is unhurt */
    see_console(hud, l.sim);
    OW_ASSERT(dots(100, 300, bright) < i - 40);
    press(&l, OW_DIK_BACK);
    see_console(hud, l.sim);
    OW_ASSERT(dots(100, 300, bright) == 0 && dots(100, 300, gold) > 100);
    turn_to(&l, 60.0f);
    see_console(hud, l.sim);
    i = dots(60, 180, gold);
    OW_ASSERT(dots(180, 300, gold) < 20);
    press(&l, OW_DIK_C);
    see_console(hud, l.sim);
    OW_ASSERT(dots(60, 180, gold) > i + 6 * 60);
    ow_hud_shutdown(hud);
    level_free(&l);
}

static void test_the_console(void)
{
    const ow_ai_hit wound = {25, 25, RIFLE, 0, 1};
    level l;
    ow_hud *hud = NULL;
    uint32_t foe;
    level_new(&l, 0, 1);
    foe = add_unit(l.mis, "Foe", 1020, 1, 1u, 0u, 0, 3000, 100);
    add_order(&l.mis->units[foe], OW_ORD_FREEZE, 5u, 0, 0, 0);
    level_start(&l);
    steps(&l, 5);
    OW_ASSERT_EQ_INT(ow_hud_init(&hud, NULL), 0);
    ow_hud_set_style(hud, OW_HUD_STYLE_CLASSIC);
    /* One is unhurt and the other has half of his fifty points. */
    ow_ai_hurt(l.sim, PLAYERS, 1, &wound);
    see_console(hud, l.sim);
    OW_ASSERT_EQ_INT(g_console.top[0], 417);
    OW_ASSERT_EQ_INT(g_console.top[1], 442);
    /* The radar shows the foe, 94 meters away, as red as the mates are green,
     * unless the mission takes the sensors down to a tenth. */
    OW_ASSERT(dots(SCOPE, 480, RED) > 0 && dots(SCOPE, 480, GREEN) > 0);
    l.sim->mission.atmo_raw.sensor_degradation = 10;
    see_console(hud, l.sim);
    OW_ASSERT(dots(SCOPE, 480, RED) == 0 && dots(SCOPE, 480, GREEN) > 0);
    /* The sensor pickup shows them all. */
    l.sim->player.combat.sensor_shield_ticks = 100;
    see_console(hud, l.sim);
    OW_ASSERT(dots(SCOPE, 480, RED) > 0);
    /* Once they have turned on the player, they are red themselves. */
    l.sim->units[foe].active = 0;
    see_console(hud, l.sim);
    OW_ASSERT_EQ_INT(dots(SCOPE, 480, RED), 0);
    l.sim->units[PLAYERS].invulnerable = 1;
    while (ow_ai_is_mates(l.sim, PLAYERS))
        OW_ASSERT_EQ_INT(shoot(&l, -1, -1, RIFLE, look(&l, PLAYERS, 0).pos), 1);
    see_console(hud, l.sim);
    OW_ASSERT(dots(SCOPE, 480, RED) > 0 && dots(SCOPE, 480, GREEN) == 0);
    ow_hud_shutdown(hud);
    level_free(&l);
}

/* ---- what is said --------------------------------------------------------- */

static void test_lines_on_the_screen(void)
{
    level l;
    char text[16];
    int i;
    level_new(&l, -1, -1);
    level_start(&l);
    l.sim->text_log_count = l.sim->text_gone = 0u;
    ow_sim_push_text_message(l.sim, "one");
    ow_sim_push_text_message(l.sim, "one"); /* the same again is dropped */
    ow_sim_push_text_message(l.sim, "two");
    OW_ASSERT_EQ_U32(l.sim->text_log_count, 2u);
    /* A frame of 33 ms has two ticks, and a line goes after more than 240. */
    steps(&l, 120);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 0u);
    steps(&l, 1);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 1u);
    steps(&l, 120);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 1u);
    steps(&l, 1);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 2u);
    steps(&l, 200);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 2u);
    ow_sim_push_text_message(l.sim, "two"); /* not while it is still there */
    OW_ASSERT_EQ_U32(l.sim->text_log_count, 3u);
    /* no more than eight can wait */
    for (i = 0; i < 12; i++) {
        snprintf(text, sizeof text, "line %d", i);
        ow_sim_push_text_message(l.sim, text);
    }
    OW_ASSERT_EQ_U32(l.sim->text_log_count - l.sim->text_gone, 8u);
    OW_ASSERT_STREQ(l.sim->text_log[l.sim->text_log_count - 1u], "line 6");
    /* The log keeps sixteen, and what is gone goes first. */
    steps(&l, 121 * 8);
    for (i = 0; i < 8; i++) {
        snprintf(text, sizeof text, "more %d", i);
        ow_sim_push_text_message(l.sim, text);
    }
    OW_ASSERT_EQ_U32(l.sim->text_log_count, 16u);
    OW_ASSERT_EQ_U32(l.sim->text_gone, 8u);
    OW_ASSERT_STREQ(l.sim->text_log[8], "more 0");
    level_free(&l);
}

static void test_the_lines_files(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    char file[OW_MARINE_LINE_FILE];
    int32_t strings[3] = {0, 0, 0};
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 3000 + 10 * OW_MARINE_LINE_WARNING + 2, file, strings), 1);
    OW_ASSERT_STREQ(file, "voices/teammate/bubff3.wav");
    OW_ASSERT(strings[0] == 213 && strings[1] == 185 && strings[2] == 23172);
    /* These two are only heard, and one of them has no other wordings. */
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 10 * OW_MARINE_LINE_LAST + 1, file, strings), 0);
    OW_ASSERT_STREQ(file, "voices/teammate/papiad.wav");
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 8000 + 10 * OW_MARINE_LINE_SHOOK + 1, file, strings), 0);
    OW_ASSERT_STREQ(file, "voices/teammate/coogrnt2.wav");
    /* the player's own, a man's and a woman's, and no line at all */
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 10000 + 10 * OW_MARINE_LINE_CEASE + 2, file, strings), 0);
    OW_ASSERT_STREQ(file, "voices/judd/judcf3.wav");
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 11000 + 10 * OW_MARINE_LINE_HUNT, file, strings), 0);
    OW_ASSERT_STREQ(file, "voices/jet/jetee1.wav");
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 12000, file, strings), 0);
    OW_ASSERT_STREQ(file, "");
    OW_ASSERT_EQ_INT(ow_marine_line_show(0x4F, file, strings), 0);
    OW_ASSERT_STREQ(file, "");
    OW_ASSERT_EQ_INT(ow_marine_line_show(OW_MARINE_LINES + 10 * OW_MARINE_LINE_NONE, file, strings), 0);
    OW_ASSERT_STREQ(file, "");

    if (dir == NULL || dir[0] == '\0') {
        printf("  (without the game's files)\n");
        return;
    }
    {
        ow_vfs *vfs = NULL;
        ow_pe_string_table *text = NULL;
        int32_t speaker, line, variant;
        OW_ASSERT_EQ_INT(ow_vfs_mount(&vfs, dir, NULL), OW_VFS_OK);
        OW_ASSERT_EQ_INT(ow_pe_string_table_load_vfs(vfs, "owres.dll", &text), 0);
        for (speaker = 0; speaker < 9; speaker++) {
            for (line = 0; line < OW_MARINE_LINE_NONE; line++) {
                /* a marine who feels a mine groans in one of two ways (0x4A1B80) */
                for (variant = 0; variant < (line == OW_MARINE_LINE_SHOOK ? 2 : 3); variant++) {
                    const int shown = ow_marine_line_show(OW_MARINE_LINES + 1000 * speaker + 10 * line + variant,
                                                          file, strings);
                    uint8_t *data = NULL;
                    size_t size = 0u;
                    OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, file, &data, &size), OW_VFS_OK);
                    ow_vfs_free(data);
                    OW_ASSERT(size > 1000u);
                    if (!shown) continue;
                    OW_ASSERT(ow_pe_string_table_get(text, (uint32_t)strings[0]) != NULL);
                    OW_ASSERT(ow_pe_string_table_get(text, (uint32_t)strings[1]) != NULL);
                    OW_ASSERT(ow_pe_string_table_get(text, (uint32_t)strings[2]) != NULL);
                }
            }
        }
        /* The player's commands, and the menu of them */
        for (speaker = OW_MARINE_PLAYER; speaker <= OW_MARINE_PLAYER + 1; speaker++) {
            for (line = 30 * OW_MARINE_LINE_ATTACK; line < 30 * OW_MARINE_LINE_FIRE + 3; line++) {
                uint8_t *data = NULL;
                size_t size = 0u;
                if (line % 30 > 2) continue;
                (void)ow_marine_line_show(OW_MARINE_LINES + 1000 * speaker + 10 * (line / 30) + line % 30, file, strings);
                OW_ASSERT_EQ_INT(ow_vfs_read_all(vfs, file, &data, &size), OW_VFS_OK);
                ow_vfs_free(data);
                OW_ASSERT(size > 1000u);
            }
        }
        for (line = 30200; line <= 30206; line++)
            OW_ASSERT(ow_pe_string_table_get(text, (uint32_t)line) != NULL);
        ow_pe_string_table_free(text);
        ow_vfs_unmount(vfs);
    }
    /* A squadmate who is hit says so on the screen, by his name. */
    {
        const ow_ai_hit wound = {30, 30, RIFLE, 0, 1};
        ow_game_config cfg;
        ow_game *game = NULL;
        ow_sim *sim;
        const char *name;
        uint32_t before;
        ow_game_config_defaults(&cfg);
        cfg.game_dir = dir;
        cfg.headless = 1;
        OW_ASSERT_EQ_INT(ow_game_create(&cfg, &game), 0);
        OW_ASSERT_EQ_INT(ow_game_load_mission(game, "Anub01", NULL, 1u), 0);
        sim = ow_game_sim(game);
        OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        before = sim->text_log_count;
        ow_ai_hurt(sim, (uint32_t)sim->player.unit_index, 0, &wound);
        OW_ASSERT_EQ_INT(ow_game_step(game, 33u), 0);
        OW_ASSERT_EQ_U32(sim->text_log_count, before + 1u);
        name = ow_game_get_res_string(game, 210u + (uint32_t)sim->mission.squadmates[0]);
        OW_ASSERT(name != NULL && strncmp(sim->text_log[before], name, strlen(name)) == 0);
        /* And it stands over his head when the player looks at him. */
        {
            ow_hud *hud = NULL;
            ow_ai_member_view v;
            float yaw;
            OW_ASSERT_EQ_INT(ow_ai_member_get(sim, (uint32_t)sim->player.unit_index, 0, &v), 1);
            yaw = atan2f((float)(v.pos[0] - sim->player.pos[0]), (float)(v.pos[1] - sim->player.pos[1]));
            OW_ASSERT_EQ_INT(ow_hud_init(&hud, ow_game_vfs(game)), 0);
            ow_hud_set_style(hud, OW_HUD_STYLE_CLASSIC);
            ow_hud_set_res_strings(hud, ow_game_res_strings(game));
            sim->player.yaw_deg = yaw * 180.0f / 3.14159265f;
            sim->player.combat.body.angles[2] = (int16_t)(yaw * 2048.0f / 3.14159265f);
            sim->player.combat.body.view[2] = sim->player.combat.body.angles[2];
            sim->camera.pos[0] = sim->player.pos[0] - (int32_t)(480.0f * sinf(yaw));
            sim->camera.pos[1] = sim->player.pos[1] - (int32_t)(480.0f * cosf(yaw));
            sim->camera.pos[2] = sim->player.pos[2] + 160;
            see_console(hud, sim);
            OW_ASSERT(dots(60, 352, GREEN) > 16 + 20);
            sim->player.yaw_deg += 180.0f;
            sim->player.combat.body.angles[2] = (int16_t)(sim->player.combat.body.angles[2] + 2048);
            sim->player.combat.body.view[2] = sim->player.combat.body.angles[2];
            see_console(hud, sim);
            OW_ASSERT_EQ_INT(dots(60, 352, GREEN), 16); /* the crosshair */
            ow_hud_shutdown(hud);
        }
        ow_game_destroy(game);
    }
}

int main(void)
{
    OW_RUN_TEST(test_the_squad_comes_along);
    OW_RUN_TEST(test_a_shot_meets_one_of_them);
    OW_RUN_TEST(test_a_squadmate_before_the_player);
    OW_RUN_TEST(test_a_blast_reaches_them_all);
    OW_RUN_TEST(test_the_squad_turns_on_the_player);
    OW_RUN_TEST(test_a_bolt_pulls_a_man);
    OW_RUN_TEST(test_a_grudge);
    OW_RUN_TEST(test_the_menu_of_commands);
    OW_RUN_TEST(test_the_menus_letters);
    OW_RUN_TEST(test_the_squad_does_as_told);
    OW_RUN_TEST(test_the_target);
    OW_RUN_TEST(test_who_can_be_a_target);
    OW_RUN_TEST(test_a_player_as_the_target);
    OW_RUN_TEST(test_somebody_in_the_way);
    OW_RUN_TEST(test_comrades_and_turrets_in_the_way);
    OW_RUN_TEST(test_the_fallen);
    OW_RUN_TEST(test_the_script_kills);
    OW_RUN_TEST(test_a_squad_comes_back);
    OW_RUN_TEST(test_a_squad_falls_and_comes_back);
    OW_RUN_TEST(test_somebody_joins);
    OW_RUN_TEST(test_the_player_as_a_target);
    OW_RUN_TEST(test_out_of_sight);
    OW_RUN_TEST(test_a_fight_out_of_sight);
    OW_RUN_TEST(test_a_shredder);
    OW_RUN_TEST(test_a_spawns_bite);
    OW_RUN_TEST(test_the_royal_guards);
    OW_RUN_TEST(test_a_flying_berzerker);
    OW_RUN_TEST(test_an_assassins_grab);
    OW_RUN_TEST(test_whom_it_takes);
    OW_RUN_TEST(test_the_crafts);
    OW_RUN_TEST(test_dropships_go_down);
    OW_RUN_TEST(test_a_turret);
    OW_RUN_TEST(test_an_infighting_hopper);
    OW_RUN_TEST(test_a_truck_on_its_way);
    OW_RUN_TEST(test_a_launcher);
    OW_RUN_TEST(test_a_tank);
    OW_RUN_TEST(test_tanks_take_turns);
    OW_RUN_TEST(test_a_truck_on_escort);
    OW_RUN_TEST(test_the_master);
    OW_RUN_TEST(test_the_rail_car);
    OW_RUN_TEST(test_the_queens);
    OW_RUN_TEST(test_everybody_is_drawn);
    OW_RUN_TEST(test_the_models_stances);
    OW_RUN_TEST(test_figures_have_no_inside);
    OW_RUN_TEST(test_a_hopper_walks);
    OW_RUN_TEST(test_the_wings);
    OW_RUN_TEST(test_a_queens_looks);
    OW_RUN_TEST(test_the_console);
    OW_RUN_TEST(test_the_views);
    OW_RUN_TEST(test_the_menu_and_the_reticle);
    OW_RUN_TEST(test_lines_on_the_screen);
    OW_RUN_TEST(test_the_lines_files);
    OW_TEST_FINISH("phase4_squads");
}
