/* Tests for the squads' member actors (ow_unit_actors.c) and the level of
 * detail selector that materializes them (ow_units_core_lod9_select_ops),
 * as decoded from outwars.exe (docs/reverse-engineering.md#unit-actors).
 * The synthetic tests need no game files. With OW_TEST_GAME_DIR set, the
 * selector is fed the original's recorded positions, and the recordings
 * are replayed to check all recorded gameplay fields and load seeds. */
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_fly_steer.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_units_core.h"
#include "standalone/ow_game.h"
#include "standalone/ow_trace_replay.h"
#include "vfs/ow_vfs.h"
#include "squad_ends_golden.h"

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

#define SCALE 20

static ow_unit_actors g_ua;

/* An empty pool with squads of the given sizes and first actor indices. */
static void pool_init(ow_unit_actors *ua, uint32_t n, const int32_t *sizes,
                      const int32_t *first)
{
    static const int32_t rifles[OW_MARINE_GUNS] = {OW_WEAP_PULSE_RIFLE, OW_WEAP_AUTO_RIFLE, -1, -1};
    static const int32_t nowhere[3] = {0, 0, 0};
    uint32_t s, k;
    memset(ua, 0, sizeof *ua);
    ow_marine_common_init(&ua->marines, NULL);
    for (k = 0u; k < OW_UA_VISUALS; k++)
        ua->vis_owner[k] = 0xFFu;
    for (k = 0u; k < OW_MIS_MAX_UNITS; k++)
        ua->by_mis[k] = -1;
    ua->squad_count = n;
    for (s = 0; s < n; s++) {
        ow_ua_squad *sq = &ua->squads[s];
        int32_t m;
        sq->mis_index = (int32_t)s;
        ua->by_mis[s] = (int32_t)s;
        sq->members = sq->living = sizes[s];
        sq->first_actor = first[s];
        sq->formation = 5;
        for (m = 0; m < sizes[s]; m++) {
            sq->m[m].exists = 1;
            sq->m[m].alive = 1;
            sq->m[m].visual = -1;
            sq->m[m].rank = m;
            ow_marine_init(&sq->m[m].marine, 100, nowhere, 0, rifles);
        }
    }
}

/* The owner bytes keep the low byte of a member's actor index, and a slot is
 * free while that byte is negative: from index 128 on a member's visual
 * stays free to the next member and is never given back. */
static void test_owner_bytes(void)
{
    static const int32_t sizes[2] = { 4, 1 };
    static const int32_t first[2] = { 126, 0 };
    static const int32_t pos[3] = { 0, 0, 0 };
    static const int16_t ang[3] = { 0, 0, 0 };
    ow_unit_actors *ua = &g_ua;
    int k, free_count = 0;

    pool_init(ua, 2u, sizes, first);
    CHECK(ow_ua_materialize(ua, 0u, pos, ang) == 1, "four members find visuals");
    CHECK(ua->squads[0].m[0].visual == 0 && ua->squads[0].m[1].visual == 1,
          "members 126 and 127 take the first two slots");
    CHECK(ua->vis_owner[0] == 126u && ua->vis_owner[1] == 127u, "their owner bytes are their indices");
    CHECK(ua->squads[0].m[2].visual == 2 && ua->squads[0].m[3].visual == 2,
          "128's slot reads free, so 129 takes it too");
    CHECK(ua->vis_owner[2] == 0x81u, "the shared slot keeps 129's low byte");
    CHECK(ua->squads[0].materialized == 1, "the squad is materialized");

    CHECK(ow_ua_materialize(ua, 1u, pos, ang) == 1 && ua->squads[1].m[0].visual == 2,
          "the next squad's member 0 takes the slot that reads free");
    CHECK(ua->vis_owner[2] == 0u, "and owns it");

    ow_ua_dematerialize(ua, 0u);
    CHECK(ua->vis_owner[0] == 0xFFu && ua->vis_owner[1] == 0xFFu,
          "giving back frees the slots that match 126 and 127");
    CHECK(ua->vis_owner[2] == 0u, "no byte matches 128 or 129: the shared slot stays the other's");
    CHECK(ua->squads[0].m[2].visual == -1 && ua->squads[0].materialized == 0,
          "the members let go of their visuals");
    ow_ua_dematerialize(ua, 1u);
    for (k = 0; k < OW_UA_VISUALS; k++)
        free_count += ((int8_t)ua->vis_owner[k] < 0) ? 1 : 0;
    CHECK(free_count == OW_UA_VISUALS, "every slot is free again");
}

/* squad_materialize returns early when a member finds no visual: the members
 * before it keep theirs and the squad stays unmaterialized. */
static void test_out_of_visuals(void)
{
    static const int32_t sizes[1] = { 2 };
    static const int32_t first[1] = { 60 };
    static const int32_t pos[3] = { 0, 0, 0 };
    static const int16_t ang[3] = { 0, 0, 0 };
    ow_unit_actors *ua = &g_ua;
    int k;

    pool_init(ua, 1u, sizes, first);
    for (k = 0; k < OW_UA_VISUALS - 1; k++)
        ua->vis_owner[k] = (uint8_t)k;
    CHECK(ow_ua_materialize(ua, 0u, pos, ang) == 0, "the second member finds no visual");
    CHECK(ua->squads[0].materialized == 0, "the squad stays unmaterialized");
    CHECK(ua->squads[0].m[0].visual == OW_UA_VISUALS - 1 && ua->vis_owner[OW_UA_VISUALS - 1] == 60u,
          "the first member keeps the last slot");
}

/* Live members stand at the squad's position plus their formation offset at
 * spacing 0x100, by rank among the live, with the squad's angles. */
static void test_placement(void)
{
    static const int32_t sizes[1] = { 3 };
    static const int32_t first[1] = { 0 };
    static const int32_t pos[3] = { 1000, 2000, 300 };
    static const int16_t ang[3] = { 0, 0, 1024 };
    ow_unit_actors *ua = &g_ua;
    int32_t mat[9], off[3], local[3], want[3];
    int k, ok = 1;

    pool_init(ua, 1u, sizes, first);
    ua->squads[0].m[0].alive = 0;
    CHECK(ow_ua_materialize(ua, 0u, pos, ang) == 1, "materializes");
    CHECK(ua->squads[0].m[0].visual == 0 && ua->squads[0].m[1].visual == 1,
          "a dead member takes a visual too");
    ow_col_angles_to_matrix(ang, mat);
    ow_units_core_formation_local(5u, 1u, OW_UA_SPACING, local);
    ow_col_mat3_mul_vec_t(mat, local, want);
    ow_ua_formation_world(5u, 1, OW_UA_SPACING, mat, off);
    for (k = 0; k < 3; k++) {
        ok &= (off[k] == want[k]);
        ok &= (ua->squads[0].m[1].hy.pos[k] == pos[k]); /* rank 0 */
        ok &= (ua->squads[0].m[2].hy.pos[k] == pos[k] + want[k]);
        ok &= (ua->squads[0].m[2].hy.ang[k] == ang[k]);
    }
    CHECK(ok, "the live members take ranks 0 and 1 of the turned formation");
    ow_ua_formation_world(8u, 1, OW_UA_SPACING, mat, off);
    CHECK(off[0] == 0 && off[1] == 0 && off[2] == 0, "past formation 7 the offset is zero");
}

static void test_mis_angles(void)
{
    static const int32_t a[3] = { -91, 0, 0 };
    static const int32_t b[3] = { 90, 45, -1 };
    int16_t w[3];
    ow_ua_mis_angles(a, w);
    CHECK(w[0] == 0 && w[1] == 0 && w[2] == 3060, "-91 degrees is heading 3060");
    ow_ua_mis_angles(b, w);
    CHECK(w[2] == 1024 && w[0] == 512 && w[1] == 4084, "pitch and roll come first, -1 is 359");
}

/* A synthetic ground that answers one height and keeps the probe point. */
typedef struct probe_ctx {
    int32_t asked[3];
    int calls;
} probe_ctx;

static void probe_fn(void *user, const int32_t pos[3], int32_t up, int32_t down,
                     ow_hy_ground *out)
{
    probe_ctx *p = (probe_ctx *)user;
    (void)up;
    (void)down;
    if (p->calls == 0) {
        p->asked[0] = pos[0];
        p->asked[1] = pos[1];
        p->asked[2] = pos[2];
    }
    p->calls++;
    memset(out, 0, sizeof *out);
    out->z = 0;
    out->n[2] = (int16_t)-0x1000;
}

static int blocked_route(void *user, const int32_t from[3], const int32_t to[3], int *id)
{
    int *calls = (int *)user;
    (void)from;
    (void)to;
    (*calls)++;
    *id = 0;
    return 1;
}

typedef struct marine_sight {
    int32_t eye[3];
    int blocked;
} marine_sight;

static int sight_ray(void *user, const int32_t from[3], const int32_t to[3], int *id)
{
    marine_sight *sight = (marine_sight *)user;
    *id = 0;
    if (to[0] > -3000) return 0; /* formation route */
    memcpy(sight->eye, from, sizeof sight->eye);
    return sight->blocked;
}

/* A shot of that weapon from there, and how it leaves */
static int shot_is(const ow_hy_shot *shot, int weapon, int x, int y, int z, int vx, int vy, int vz)
{
    static const int32_t still[3] = {0};
    ow_proj_motion m;
    ow_proj_start(&m, shot->weapon, ow_weapon_get(shot->weapon)->speed, shot->ang, still, NULL, NULL);
    return shot->weapon == weapon && shot->from[0] == x && shot->from[1] == y && shot->from[2] == z &&
           m.vel[0] == (float)vx && m.vel[1] == (float)vy && m.vel[2] == (float)vz;
}

/* One update of the player's squad while it escorts him */
static int escort(ow_hy_world *w, const int16_t player_ang[3], probe_ctx *pc, uint32_t *seed,
                  int32_t pos[3], int16_t ang[3])
{
    int32_t mat[9];
    ow_col_angles_to_matrix(player_ang, mat);
    w->order.command = OW_ORD_ESCORT;
    w->player_ang = player_ang;
    w->player_mat = mat;
    g_ua.squads[0].type = 100;
    g_ua.squads[0].escort = 1;
    return ow_ua_tick(&g_ua, 0, probe_fn, pc, SCALE, w, seed, pos, ang);
}

/* GOG 0x49EB14, 0x49F194, 0x4AC123. Repeat the stationary input
 * sequence from tools/emulate_rifle_hits.py, retaining both cooldowns. */
static void test_escort_rifles(void)
{
    static const int32_t sizes[2] = {1, 1}, first[2] = {0, 1};
    static const int32_t start[3] = {0, 0, 96}, target[3] = {0, 4000, 96};
    static const int16_t zero[3] = {0, 0, 0};
    int32_t player[3] = {-640, 640, 96}, pos[3];
    int16_t ang[3];
    ow_hy_world w = {0};
    probe_ctx pc = {{0}, 0};
    ow_marine *m;
    uint32_t seed;
    pool_init(&g_ua, 2, sizes, first);
    CHECK(ow_ua_materialize(&g_ua, 0, start, zero) &&
          ow_ua_materialize(&g_ua, 1, target, zero), "attach stationary targets");
    m = &g_ua.squads[0].m[0].marine;
    {
        const int32_t weapons[5] = {0, 2, 1, 0, 2};
        int32_t slots[3];
        ow_combat_escort_loadout(3, weapons, slots);
        CHECK(slots[0] == 0 && slots[1] == 4 && slots[2] == 5,
              "heavy escort inherits the mission flechette gun and rocket pod");
        ow_combat_escort_loadout(1, weapons, slots);
        CHECK(slots[1] == 4 && slots[2] == -1, "light suit omits the heavy slot");
        CHECK(ow_ua_runs_rules(1080) && ow_ua_runs_rules(1300) && ow_ua_runs_rules(100) &&
              ow_ua_runs_rules(1100) && ow_ua_runs_rules(5040) && ow_ua_runs_rules(1000) &&
              ow_ua_runs_rules(1140) && ow_ua_runs_rules(1170) && ow_ua_runs_rules(1270) &&
              !ow_ua_runs_rules(1999), "which classes run their rules");
    }
    m->mark.set = 1;
    m->mark.actor = 1;
    g_ua.squads[0].target_kind = 1;
    g_ua.squads[0].target_index = 1;
    w.actor_pos = ow_ua_actor_pos;
    w.actor_user = &g_ua;
    w.player_pos = player;
    w.dt_ticks = 2;
    seed = 0x26952a3bu;
    CHECK(escort(&w, zero, &pc, &seed, pos, ang) &&
          m->shots == 1 && m->in_use == 0 && m->burst_wait == 92 && seed == 0xe6433cedu &&
          m->clip == 0 && m->idle == 1,
          "pulse preference, spread and delay precede the stationary animation roll");
    CHECK(shot_is(&m->shot, OW_WEAP_PULSE_RIFLE, 16, 128, 112, -356, 7988, 220),
          "pulse shot uses the movement basis and spread separately");
    seed = 0xf569c83du;
    CHECK(escort(&w, zero, &pc, &seed, pos, ang) &&
          m->shots == 1 && m->in_use == 1 && m->burst_wait == 96 && seed == 0xb94b132cu,
          "switch to automatic while pulse cools");
    CHECK(shot_is(&m->shot, OW_WEAP_AUTO_RIFLE, 10, 128, 108, -491, 6378, -147),
          "automatic shot uses its own offset and speed");
    seed = 0x63b1cd32u;
    CHECK(escort(&w, zero, &pc, &seed, pos, ang) &&
          !m->shots && m->burst_wait == 94 && seed == 0xe7d4f439u,
          "neither rifle is ready and the previous shot is not repeated");
    w.cease_fire = 1;
    m->gun[0].cooldown = m->gun[1].cooldown = m->burst_wait = 0;
    seed = 1;
    CHECK(escort(&w, zero, &pc, &seed, pos, ang) &&
          m->mark.set && m->mark.actor == 1 && !m->shots && seed == 0x967eb0e7u,
          "told to cease fire he only makes the first weapon roll and the idle roll");
}

/* 0x4241A0 with a fresh impact pool, raw damage 3, armour 1. */
static void test_defender_hits(void)
{
    static const int32_t size = 2, first = 0;
    static const uint32_t ends[3] = {0x967eb0e7u, 0xee2f92f1u, 0x46b80214u};
    static const int32_t z[3] = {3040, 3072, 2976};
    int32_t point[3] = {247, 0, 2912};
    ow_ua_squad *sq;
    ow_ua_member *mb;
    int i;
    pool_init(&g_ua, 1, &size, &first);
    sq = g_ua.squads;
    sq->type = 1030;
    sq->materialized = 1;
    mb = &sq->m[1];
    mb->visual = 1;
    mb->hy.model.pos[2] = 2912;
    CHECK(!ow_ua_member_contact(mb, 494, 0, NULL, NULL, point, point), "inner hit is strictly inside half the bound");
    {
        const int32_t from[3] = {100, 100, 3012};
        const int32_t across[3] = {-100, -100, 2812};
        const int32_t away[3] = {300, 300, 3212};
        /* Both endpoints outside, so 0x477D6D checks the projected sign. */
        CHECK(!ow_ua_member_contact(mb, 96, 0, NULL, NULL, from, across), "negative projection skipped");
        CHECK(ow_ua_member_contact(mb, 96, 0, NULL, NULL, from, away), "positive projection reaches inner bound");
    }
    {
        int32_t edge[3] = {412, 0, 2912};
        mb->hy.pos[2] = 3024;
        CHECK(!ow_ua_member_contact(mb, 633, 96, NULL, NULL, edge, edge),
              "rocket at the exact inner limit misses without a shell hit");
        --edge[0];
        CHECK(!ow_ua_member_contact(mb, 633, 0, NULL, NULL, edge, edge) &&
              ow_ua_member_contact(mb, 633, 96, NULL, NULL, edge, edge),
              "rocket width reaches the visual, wherever the body has been lifted to");
    }
    point[0]--;
    CHECK(ow_ua_member_contact(mb, 494, 0, NULL, NULL, point, point) &&
          !ow_ua_member_contact(&sq->m[0], 494, 0, NULL, NULL, point, point), "rifle tests the individual attached actor");
    for (i = 0; i < 3; ++i) {
        uint32_t seed = 1u + 2u * (uint32_t)i;
        memset(g_ua.impacts, 0, sizeof g_ua.impacts);
        mb->hy.pos[2] = 2912;
        mb->lab.hp = 18;
        CHECK(ow_ua_member_damage(&g_ua, 0, 1, 3, 1, 1, 0, &seed, NULL) == 2 &&
              mb->lab.hp == 16 && mb->hy.pos[2] == z[i] && seed == ends[i] &&
              mb->hy.model.pos[2] == 2912, "original damage, impact draws and body lift");
        CHECK(g_ua.impacts[0].life == (i ? 60 : 0) && g_ua.impacts[1].life == (i == 1 ? 60 : 0),
              "zero, two and one impacts respectively");
    }
    ow_ua_impact_step(&g_ua, 1);
    CHECK(g_ua.impacts[0].type == 1 && g_ua.impacts[0].life == 58 &&
          g_ua.impacts[0].pos[0] == -27 && g_ua.impacts[0].pos[1] == -15 &&
          g_ua.impacts[0].pos[2] == 2988 && g_ua.impacts[0].vel[2] == 72,
          "particle moves once and gravity uses at least two ticks");
    {
        uint32_t seed = 3u, expected = seed;
        for (i = 0; i < OW_UA_IMPACTS; ++i) g_ua.impacts[i].life = 60;
        for (i = 0; i < 4; ++i) (void)ow_unit_rand(&expected);
        CHECK(ow_ua_member_damage(&g_ua, 0, 1, 26, 1, 1, 0, &seed, NULL) == 16 &&
              seed == expected && !mb->alive && !ow_ua_member_contact(mb, 494, 0, NULL, NULL, point, point),
              "full pool skips velocity rolls, overkill stops at this member");
    }
}

/* The isolated GOG probes live in tools/emulate_rifle_hits.py. */
static int reject_projectile(const ow_hy_world *w, const ow_hy_shot *shot)
{
    (void)w;
    CHECK(shot->from[2] == 96 && shot->ang[0] == -26 && shot->ang[2] == 62,
          "first shot uses this tick's visual even when the pool rejects it");
    return 0;
}

static void test_turret_and_flyer(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = {0};
    static const int16_t ang[3] = {0, 0, 2048};
    int32_t target[3] = {0, 11200, 0};
    ow_hy_world w;
    ow_ua_member *mb;
    ow_hy_laborer *l;
    uint32_t seed = 1;
    int i;

    memset(&w, 0, sizeof w);
    mis.unit_count = 1;
    mis.units[0].squad_size = 1;
    mis.units[0].flags = 1;
    mis.units[0].type_id = 5012;
    (void)ow_ua_build(&g_ua, &mis, 0, &seed);
    CHECK(ow_ua_materialize(&g_ua, 0, pos, ang), "attach the turret");
    mb = g_ua.squads[0].m;
    l = &mb->lab;
    w.dt_ticks = 2;
    w.frame_count = 1;
    w.player_pos = target;
    l->en178 = 0;
    l->target = 1;
    l->sight = 1;
    l->facing_target = 0;
    seed = 1;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(!l->shot_signal && l->magazine == 12 && seed == 1, "turret excludes exact range");
    target[1]--;
    memset(mb->hy.model.mat, 0, sizeof mb->hy.model.mat);
    w.launch = reject_projectile;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(l->shot_signal && l->magazine == 12 && !l->cooldown && seed == 0x967EB0E7u &&
          mb->signature == 500, "full pool keeps ammo and consumes spread");
    w.launch = NULL;
    seed = 1;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(l->shot_signal && l->magazine == 11 && l->cooldown == 15 && seed == 0x967EB0E7u &&
          l->shot.ang[0] == -26 && l->shot.ang[2] == 62 && l->shot.from[2] == 96 &&
          mb->signature == 500, "turret shot has spread and signal without a facing roll");
    for (i = 0; i < 7; ++i)
        (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(!l->shot_signal && seed == 0x967EB0E7u && l->cooldown == 1 && mb->signature == 486,
          "cooldown blocks spread while the firing signal decays");
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(l->shot_signal && l->magazine == 10 && l->cooldown == 15, "turret is ready on update eight");

    mis.units[0].type_id = 1060;
    mis.units[0].side = 1;
    (void)ow_ua_build(&g_ua, &mis, 0, &seed);
    CHECK(ow_ua_materialize(&g_ua, 0, pos, ang), "attach flying assassin");
    mb = g_ua.squads[0].m;
    l = &mb->lab;
    l->en178 = 0;
    l->last_hp = l->hp;
    l->phase = 0;
    l->target = l->sight = l->facing_target = 1;
    l->growl_timer = 20;
    target[1] = 12800;
    seed = 1;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(l->shot_signal && l->magazine == 11 && l->cooldown == 30 && seed == 0x2781E494u &&
          l->shot.ang[0] == 30 && l->shot.ang[2] == -63 && l->shot.from[2] == 96,
          "flyer includes exact range and rolls before spread");
    seed = 1;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, 30, &w, &seed, NULL, NULL);
    CHECK(!l->shot_signal && l->fire_request && seed == 0x41C67EA6u && l->cooldown == 28,
          "flyer still rolls during cooldown");

    mis.units[0].type_id = 1090;
    for (i = 0; i < 3; ++i) {
        static const int weapon[] = {26, 23, 25}, rounds[] = {4, 2, 1};
        mis.units[0].ammunition_type = (uint8_t)i;
        (void)ow_ua_build(&g_ua, &mis, 0, &seed);
        l = &g_ua.squads[0].m[0].lab;
        CHECK(l->primary == weapon[i] && l->magazine == rounds[i] && l->capacity == rounds[i],
              "missile defender uses the mission ammunition selector");
    }
}

static int32_t abstract_roll(void *user)
{
    return ow_unit_rand((uint32_t *)user);
}

static int32_t abstract_flyer_hit(void *user, int32_t raw, int32_t minimum)
{
    CHECK(raw == 3 && minimum == 1, "hit floor precedes raw damage");
    return ow_ua_member_damage(&g_ua, 0, 0, raw, minimum, 1, 0, (uint32_t *)user, NULL);
}

static void test_abstract_impact(void)
{
    static const int32_t shooter[3] = {7768, 36520, 5472}, victim[3] = {4288, 30363, 9021};
    static const int32_t size = 2, first = 35;
    ow_ua_member *m;
    uint32_t seed = 0x4D7A8732u;
    int32_t damage, hits, cooldown;
    pool_init(&g_ua, 1, &size, &first);
    g_ua.squads[0].type = 1060;
    m = g_ua.squads[0].m;
    m[0].lab.hp = m[1].lab.hp = 22;
    CHECK(ow_units_core_abstract_exchange(1, shooter, victim, abstract_roll, &seed,
                                         abstract_flyer_hit, &seed, &damage, &hits, &cooldown),
          "an abstract shooter can hit an attached flyer");
    CHECK(damage == 2 && hits == 1 && m[0].lab.hp == 20 && m[1].lab.hp == 22 &&
          m[0].hy.pos[2] == 0 && g_ua.impacts[0].life == 60 && !g_ua.impacts[1].life &&
          seed == 0x0C892D18u && cooldown == 317, "impact before cooldown with no ground lift");
}

static void test_flyer_death(void)
{
    /* Mik01, tick 1229. Twelve fragment rolls precede the impact check. */
    static const int32_t size = 1, first = 0;
    int attached;
    for (attached = 0; attached <= 1; ++attached) {
        uint32_t seed = 0x4a10cef9u;
        ow_ua_member *m;
        pool_init(&g_ua, 1, &size, &first);
        g_ua.squads[0].type = 1060;
        m = &g_ua.squads[0].m[0];
        m->hy.has_model = attached;
        m->hy.model.dirty = 1;
        m->hy.model.pos[0] = 213;
        m->lab.hp = 1;
        CHECK(ow_ua_member_damage(&g_ua, 0, 0, 4, 1, 1, 0, &seed, NULL) == 1 && !m->alive,
              "flyer loses only remaining HP");
        CHECK(m->hy.pos[2] == (attached ? 160 : 0), "only an attached flyer raises the explosion origin");
        if (attached) {
            CHECK(g_ua.shatters[0].life == 42 && g_ua.shatters[0].origin[0] == 213 &&
                  g_ua.shatters[0].velocity[0][0] == 14 && g_ua.shatters[0].velocity[0][2] == 38,
                  "attached flyer shatters at its model");
            CHECK(seed == 0xbbfe138fu && g_ua.impacts[0].life == 60 && !g_ua.impacts[1].life,
                  "one impact follows the shatter");
        } else {
            uint32_t expected = 0x4a10cef9u;
            (void)ow_unit_rand(&expected);
            CHECK(seed == expected && !g_ua.shatters[0].life && !g_ua.impacts[0].life,
                  "detached flyer skips fragment allocation");
        }
    }
}

/* ---- how squads end and begin again (tools/emulate_squad_ends.py) -------- */

static const int32_t k_home[3] = {1000, 2000, 3000};

static uint32_t mixed(uint32_t h, const int32_t *v, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        h = (h ^ (uint32_t)v[i]) * 0x01000193u;
        h ^= h >> 15;
    }
    return h;
}

/* What has been heard and seen since the last time: the sounds, their number,
 * then the bursts */
static uint32_t heard(uint32_t *told)
{
    const ow_marine_common *c = &g_ua.marines;
    uint32_t h = 0x811C9DC5u, i;
    int32_t sounds = 0;
    for (i = *told; i != c->noises; i++) {
        const ow_actor_noise *n = &c->noise[i % OW_ACTOR_NOISES];
        if (n->id < 0) continue;
        h = mixed(mixed(h, &n->id, 1), n->pos, 3);
        sounds++;
    }
    h = mixed(h, &sounds, 1);
    for (i = *told; i != c->noises; i++) {
        const ow_actor_noise *n = &c->noise[i % OW_ACTOR_NOISES];
        if (n->burst != 0) h = mixed(mixed(h, &n->burst, 1), n->pos, 3);
    }
    *told = c->noises;
    return h;
}

/* A squad at home, in sight of the player */
static void squad_in_sight(int32_t type, int32_t members, int32_t formation)
{
    static ow_mis_mission mis;
    static const int16_t ang[3] = {0, 0, 0};
    uint32_t seed = 1u;
    int32_t m;
    memset(&mis, 0, sizeof mis);
    mis.unit_count = 1u;
    mis.units[0].type_id = (int16_t)type;
    mis.units[0].squad_size = (uint8_t)members;
    mis.units[0].formation = (uint8_t)formation;
    mis.units[0].side = 1;
    memcpy(mis.units[0].world_pos, k_home, sizeof k_home);
    (void)ow_ua_build(&g_ua, &mis, 0, &seed);
    CHECK(ow_ua_materialize(&g_ua, 0, k_home, ang), "it is in sight");
    for (m = 0; m < members; m++) g_ua.squads[0].m[m].hy.model.dirty = 1;
}

/* A world with nothing but a ground, which can be a terrain of nine rows, the
 * fifth of them below him, and with something in the way of a look or not */
typedef struct bare_world {
    int terrain, hides, looks;
} bare_world;

static void bare_ground(void *user, const int32_t pos[3], int32_t up, int32_t down, ow_hy_ground *out)
{
    const bare_world *b = (const bare_world *)user;
    (void)up;
    (void)down;
    memset(out, 0, sizeof *out);
    out->z = pos[2] - 96;
    out->n[2] = (int16_t)-0x1000;
    out->rows = b->terrain ? 9 : 0;
    out->row = b->terrain ? 4 : 0;
}

static int bare_ray(void *user, const int32_t from[3], const int32_t to[3], int *id)
{
    bare_world *b = (bare_world *)user;
    (void)from;
    (void)to;
    *id = 0;
    b->looks++;
    return b->hides;
}

/* What an update of one of them leaves on the stack, where a marine in his jet
 * may find it (docs/reverse-engineering.md#marines, "Steps without a divisor") */
static void test_what_they_leave(void)
{
    enum { ADDRESS = OW_MARINE_LEFT_ADDRESS, HIS_Y = -1, AS_IT_WAS = -2, NOT_TRIED = -3, BEFORE = 77 };
    static const struct {
        int32_t type, first, look, growl;
    } who[] = {
        {1020, ADDRESS, 1, ADDRESS}, {1030, ADDRESS, 1, NOT_TRIED}, {1090, ADDRESS, 1, NOT_TRIED},
        {1110, ADDRESS, 1, NOT_TRIED}, {1150, ADDRESS, 1, NOT_TRIED}, {1190, ADDRESS, 1, NOT_TRIED},
        {1000, 0, ADDRESS, NOT_TRIED}, {1230, 0, ADDRESS, NOT_TRIED},
        {1070, HIS_Y, ADDRESS, 1}, {1080, HIS_Y, ADDRESS, 1}, {1210, HIS_Y, ADDRESS, 1},
        {1060, 4, ADDRESS, ADDRESS}, {5012, 4, ADDRESS, NOT_TRIED}, {5028, 4, ADDRESS, NOT_TRIED},
        {5040, 9, NOT_TRIED, NOT_TRIED}, {5050, 9, NOT_TRIED, NOT_TRIED},
        {1100, AS_IT_WAS, NOT_TRIED, NOT_TRIED}, {1240, AS_IT_WAS, NOT_TRIED, NOT_TRIED},
    };
    int i, k, fails = g_fail;
    for (i = 0; i < (int)(sizeof who / sizeof who[0]); i++) {
        const int flies = who[i].type == 1060 || who[i].type == 5012 || who[i].type == 5028;
        const int drives = who[i].type >= 5040;
        for (k = 0; k < 6; k++) { /* a moment without a look, two with one, a growl, no terrain, and dead */
            const int looks = k >= 1 && k <= 3;
            const int32_t want = k == 5 ? AS_IT_WAS : k == 4 ? (flies || drives ? ADDRESS : who[i].first)
                               : k == 3 ? who[i].growl : looks ? who[i].look : who[i].first;
            bare_world b = {k != 4, k == 2, 0};
            int32_t target[3];
            ow_hy_world w;
            ow_ua_member *mb;
            uint32_t seed = 3u;
            if (want == NOT_TRIED) continue;
            squad_in_sight(who[i].type, 1, 0);
            mb = &g_ua.squads[0].m[0];
            mb->lab.en178 = mb->lab.en17c = mb->lab.en180 = mb->lab.en184 = 0;
            mb->lab.phase = 0;
            mb->lab.target = 1;
            mb->lab.last_hp = mb->lab.hp;
            mb->lab.growl_timer = k == 3 ? 0 : 1000;
            memcpy(target, mb->hy.pos, sizeof target);
            target[1] -= 2000;
            memset(&w, 0, sizeof w);
            w.dt_ticks = 2;
            w.frame_count = looks ? 5u : 6u;
            w.player_pos = target;
            w.unarmed = 1;
            w.ray_hit = bare_ray;
            w.ray_user = &b;
            if (k == 5) ow_ua_member_die(&g_ua, 0u, 0, &seed);
            g_ua.marines.left = BEFORE;
            (void)ow_ua_tick(&g_ua, 0u, bare_ground, &b, SCALE, &w, &seed, NULL, NULL);
            if (looks) CHECK(b.looks == 1, "he looks for his target once");
            CHECK(g_ua.marines.left == (want == HIS_Y ? mb->hy.pos[1] : want == AS_IT_WAS ? BEFORE : want),
                  "what his update leaves behind");
            if (g_fail > fails) fprintf(stderr, "  type %d, moment %d: %d\n", (int)who[i].type, k, (int)g_ua.marines.left);
            fails = g_fail;
        }
    }
}

static void test_squad_ends(void)
{
    size_t r;
    int m, i;
    for (r = 0; r < sizeof k_ends / sizeof k_ends[0]; r++) {
        const ow_ua_squad *sq = &g_ua.squads[0];
        const int stays = k_ends[r].type == 5012; /* in the count until the squad's next update */
        uint32_t told = 0u, before, seed;
        int ok = 1;
        squad_in_sight(k_ends[r].type, 2, 0);
        for (m = 0; m < 2; m++) {
            seed = 7u + (uint32_t)m;
            for (i = 0; i < 4 * m; i++) g_ua.shatters[i].life = 2; /* no fragments for the second one */
            ow_ua_member_die(&g_ua, 0, m, &seed);
            ok = ok && !sq->m[m].alive && sq->living == (stays ? 2 : 1 - m) && sq->over == (m == 1 && !stays) &&
                 seed == k_ends[r].seed[m] &&
                 sq->m[m].hy.pos[2] - k_home[2] == k_ends[r].rise[m];
        }
        CHECK(ok, "whoever dies draws and rises as in the original");
        CHECK(heard(&told) == k_ends[r].heard, "his end sounds and looks like it");
        before = g_ua.marines.noises;
        seed = 5u;
        ow_ua_member_die(&g_ua, 0, 0, &seed);
        CHECK(seed == 5u && g_ua.marines.noises == before && sq->living == (stays ? 2 : 0), "nobody dies twice");
    }
}

static int32_t g_events, g_last_target;

static void on_target(void *user, int32_t index)
{
    (void)user;
    g_last_target = index;
}

static void on_hit(void *user, int32_t lost)
{
    (void)user;
    g_events = 10 * g_events + (lost > 0 ? 2 : 1);
}

static void on_death(void *user)
{
    const ow_ua_squad *sq = (const ow_ua_squad *)user;
    if (sq->over) g_events = 10 * g_events + 3;
}

static void test_squad_hits(void)
{
    size_t r;
    int i;
    for (r = 0; r < sizeof k_hits / sizeof k_hits[0]; r++) {
        ow_ua_squad *sq = &g_ua.squads[0];
        const ow_ua_witness told = {on_hit, on_death, sq, NULL};
        const int32_t armor = ow_units_core_stats_get((uint16_t)k_hits[r].type).armor;
        uint32_t seed = 99u, from = 0u;
        CHECK(ow_ua_member_hits(k_hits[r].type), "its members are hit one by one");
        squad_in_sight(k_hits[r].type, 2, 0);
        g_events = 0;
        for (i = 0; i < HITS; i++) {
            const ow_ua_member *mb = &sq->m[k_shots[i].member];
            const int32_t *hp = ow_marine_type(sq->type) ? &mb->marine.hp : &mb->lab.hp, before = *hp;
            const int32_t lost = ow_ua_member_damage(&g_ua, 0, k_shots[i].member, k_shots[i].raw, 1, armor, 0,
                                                     &seed, &told);
            CHECK(lost == before - *hp && *hp == k_hits[r].left[i][0] &&
                  mb->hy.pos[2] - k_home[2] == k_hits[r].left[i][1], "what a hit leaves of him, and where");
        }
        CHECK(g_events == k_hits[r].events, "every hit is posted, then the death of the last one");
        CHECK(seed == k_hits[r].seed && heard(&from) == k_hits[r].heard, "the same draws, sounds and bursts");
    }
    /* nothing hurts the invulnerable or is posted of them, but the ground Hydrans jump all the same */
    for (r = 0; r < 3u; r++) {
        static const int32_t type[3] = {1030, 1060, 100}, lift[3] = {160, 0, 0};
        const ow_ua_squad *sq = &g_ua.squads[0];
        const ow_ua_witness told = {on_hit, on_death, &g_ua.squads[0], on_target};
        uint32_t seed = 1u;
        squad_in_sight(type[r], 1, 0);
        g_last_target = -1;
        g_events = 0;
        CHECK(ow_ua_member_damage(&g_ua, 0, 0, 21, 1, 1, 1, &seed, &told) == 0 && g_events == 0 && sq->living == 1 &&
              (sq->m[0].hy.pos[2] - k_home[2]) / 160 * 160 == lift[r], "invulnerable");
        CHECK(g_last_target == sq->first_actor && g_last_target >= 0, "the HUD sees a hit before immunity");
        g_ua.squads[0].escort = 1;
        g_last_target = -1;
        (void)ow_ua_member_damage(&g_ua, 0, 0, 21, 1, 1, 1, &seed, &told);
        CHECK(g_last_target == -1, "escort hits do not add a target bar");
    }
}

static void test_squad_returns(void)
{
    size_t r;
    int32_t m;
    for (r = 0; r < sizeof k_returns / sizeof k_returns[0]; r++) {
        ow_ua_squad *sq = &g_ua.squads[0];
        uint32_t seed = 1u, told = 0u, h = 0x811C9DC5u;
        int ok = 1, k, taken = 0;
        squad_in_sight(k_returns[r].type, k_returns[r].members, k_returns[r].formation);
        for (m = 0; m < sq->members; m++) ow_ua_member_die(&g_ua, 0, m, &seed);
        CHECK(sq->living == 0 && seed == k_returns[r].seed && heard(&told) == k_returns[r].killed,
              "the script kills all of them");
        sq->faced[2] = (int16_t)k_returns[r].yaw;
        ow_ua_revive(&g_ua, 0, k_home, ow_units_core_stats_get((uint16_t)sq->type).max_hp);
        for (m = 0; m < sq->members; m++) {
            const ow_ua_member *mb = &sq->m[m];
            ok = ok && mb->alive && mb->visual < 0 &&
                 (ow_marine_type(sq->type) ? mb->marine.hp : mb->lab.hp) == k_returns[r].hp;
            h = mixed(h, mb->hy.pos, 3);
        }
        for (k = 0; k < OW_UA_VISUALS; k++) taken += g_ua.vis_owner[k] != 0xFFu;
        CHECK(ok && sq->living == sq->members && !sq->materialized && taken == 0, "and all are back, out of sight");
        CHECK(h == k_returns[r].places && heard(&told) == k_returns[r].heard, "around the place where it began");
    }
}

static void test_actor_bound(void)
{
    uint8_t dpc[64] = { 'D', 'C', 'P', 'M', 0x43 };
    dpc[20] = 24;
    dpc[24] = 1;
    dpc[28] = 32;
    dpc[32] = 1;
    dpc[34] = 6;
    dpc[35] = 4;
    dpc[48] = 0xee;
    dpc[49] = 1;
    CHECK(ow_dpc_actor_radius(dpc, sizeof dpc, 1030) == 494, "matching unit model bound");
    CHECK(!ow_dpc_actor_radius(dpc, 51, 1030) &&
          !ow_dpc_actor_radius(dpc, sizeof dpc, 1020), "truncated or mismatched root");
    dpc[32] = 0;
    CHECK(!ow_dpc_actor_radius(dpc, sizeof dpc, 1030), "long root needs the alternate offset");
    dpc[28] = 64;
    CHECK(!ow_dpc_actor_radius(dpc, sizeof dpc, 1030), "root outside DPC");
    dpc[20] = 60;
    CHECK(!ow_dpc_actor_radius(dpc, sizeof dpc, 1030), "short root table");
}

static void test_waypoint_history(void)
{
    static const int32_t size = 2, first = 0, nav[3] = {0, 0, 0};
    ow_ua_squad *sq;
    uint32_t mask = 0;
    pool_init(&g_ua, 1, &size, &first);
    sq = g_ua.squads;
    sq->m[0].hy.pos[0] = 320;
    sq->m[1].hy.pos[0] = 321;
    CHECK(!ow_ua_waypoint_arrivals(sq, nav, 320, &mask) && mask == 1,
          "remember the first arrival on the radius boundary");
    sq->m[0].hy.pos[0] = 400;
    sq->m[1].hy.pos[0] = 300;
    CHECK(ow_ua_waypoint_arrivals(sq, nav, 320, &mask) && mask == 3,
          "the first member has left before the second arrives");
    mask = 0;
    CHECK(!ow_ua_waypoint_arrivals(sq, nav, 320, &mask) && mask == 2,
          "the next waypoint starts with no arrival history");
    ow_ua_resume_route(sq, 3);
    CHECK(sq->m[0].lab.route_step == 3 && sq->m[1].lab.route_step == 3,
          "members resume the abstract route step on materialization");
}

static void test_escort_sight(void)
{
    static const int32_t sizes[2] = {1, 1}, first[2] = {0, 1};
    static const int32_t start[3] = {0, 0, 96}, target[3] = {-4000, 0, 96};
    static const int16_t zero[3] = {0, 0, 0};
    ow_hy_world w;
    probe_ctx pc;
    marine_sight sight = {{0, 0, 0}, 0};
    ow_ua_member *mb;
    int32_t out[3], player[3] = {0, 0, 96};
    int16_t ang[3];
    uint32_t seed = 777u, expected = seed;
    memset(&w, 0, sizeof w);
    memset(&pc, 0, sizeof pc);
    pool_init(&g_ua, 2, sizes, first);
    CHECK(ow_ua_materialize(&g_ua, 0, start, zero) &&
          ow_ua_materialize(&g_ua, 1, target, zero), "attach escort and enemy");
    mb = &g_ua.squads[0].m[0];
    g_ua.squads[0].target_kind = 1;
    g_ua.squads[0].target_index = 1;
    w.actor_pos = ow_ua_actor_pos;
    w.actor_user = &g_ua;
    w.ray_hit = sight_ray;
    w.ray_user = &sight;
    w.player_pos = player;
    w.dt_ticks = 2;
    CHECK(escort(&w, zero, &pc, &seed, out, ang),
          "move while acquiring a target");
    (void)ow_unit_rand(&expected);
    CHECK(sight.eye[0] == 0 && sight.eye[1] == 0 && sight.eye[2] == 192 &&
          mb->marine.mark.set && mb->marine.mark.actor == 1 && ang[2] == 48 && seed == expected,
          "sight uses pre-movement position, weapon uses new target");
    sight.blocked = 1;
    CHECK(escort(&w, zero, &pc, &seed, out, ang),
          "lose sight of the target");
    CHECK(ang[2] == 0 && g_ua.vis_ang[mb->visual][2] == 48 &&
          !mb->marine.mark.set && seed == expected && !mb->marine.shots,
          "previous aim turns the escort, blocked sight prevents a new roll");
    CHECK(mb->marine.goal[0] == 640 && mb->marine.goal[1] == -640,
          "aiming preserves the formation destination");
}

/* Numeric checks of 0x49F378 / 0x4A0CE4 with an unobstructed route.
 * At a glider start, the next update uses the previous bank and the
 * current frame delta. The two ANUB03 recordings take different deltas. */
static void test_marine_escort(void)
{
    static const int32_t sizes[1] = {1}, first[1] = {0};
    static const int32_t start[3] = {0, -96000, 38400};
    static const int16_t zero[3] = {0, 0, 0};
    static const int32_t unarmed[OW_MARINE_GUNS] = {-1, -1, -1, -1};
    int32_t player[3] = {0, -96000, 38496}, out[3];
    int16_t ang[3];
    ow_hy_world w;
    probe_ctx pc;
    uint32_t seed = 1u;
    int dt, rays = 0;
    memset(&w, 0, sizeof w);
    memset(&pc, 0, sizeof pc);
    w.player_pos = player;
    for (dt = 2; dt <= 3; dt++) {
        ow_ua_member *mb;
        pool_init(&g_ua, 1, sizes, first);
        g_ua.squads[0].drop = 1;
        mb = &g_ua.squads[0].m[0];
        ow_marine_init(&mb->marine, 100, start, 1, unarmed);
        player[1] = -96000;
        w.dt_ticks = 2;
        CHECK(escort(&w, zero, &pc, &seed, out, ang) && !out[0] && !out[1] && !out[2],
              "a detached marine stays where he is");
        CHECK(ow_ua_materialize(&g_ua, 0, start, zero), "attach the marine at rank zero");
        CHECK(escort(&w, zero, &pc, &seed, out, ang),
              "first marine update");
        CHECK(out[0] == 0 && out[1] == -96002 && out[2] == 38399 &&
              ang[0] == -40 && ang[1] == -40 && ang[2] == 0,
              "glider banks and pitches before projecting local movement");
        CHECK(mb->marine.goal[0] == 640 && mb->marine.goal[1] == -96640 &&
              mb->marine.goal[2] == 38496, "formation target reserves rank zero for the player");
        player[1] += 35;
        w.dt_ticks = dt;
        CHECK(escort(&w, zero, &pc, &seed, out, ang),
              "second marine update");
        CHECK(out[0] == -1 && out[1] == -96004 - dt && out[2] == 38399 &&
              ang[2] == dt, "bank, velocity and the new frame delta drive the second update");
    }
    pool_init(&g_ua, 1, sizes, first);
    CHECK(ow_ua_materialize(&g_ua, 0, start, zero), "attach a fresh walking marine");
    w.dt_ticks = 1;
    w.ray_hit = blocked_route;
    w.ray_user = &rays;
    CHECK(escort(&w, zero, &pc, &seed, out, ang),
          "a blocked first route starts an avoidance search");
    CHECK(rays == 2 && g_ua.squads[0].m[0].marine.divisor == 1 &&
          g_ua.squads[0].m[0].marine.offset == 0,
          "probe one alternate and advance the search after both rays hit");
}

/* A visual's angles outlive its owner: a member that takes it makes its
 * first probe along the heading the last owner left there. */
static void test_inherited_angles(void)
{
    static const int32_t sizes[2] = { 1, 1 };
    static const int32_t first[2] = { 0, 1 };
    static const int32_t pos[3] = { 0, 0, 4000 };
    static const int16_t zero[3] = { 0, 0, 0 };
    static const int16_t turned[3] = { 0, 0, 1024 };
    ow_unit_actors *ua = &g_ua;
    probe_ctx pc;
    int32_t out[3];
    int16_t oang[3];
    uint32_t s;

    pool_init(ua, 2u, sizes, first);
    for (s = 0; s < 2u; s++) {
        ow_ua_member *mb = &ua->squads[s].m[0];
        ua->squads[s].type = 1020;
        ua->squads[s].hydran = 1;
        ow_hy_body_reset(&mb->hy.body);
        ow_hy_bind_body(&mb->hy);
        ow_hy_brain_reset(&mb->hy.brain);
        mb->hy.height = 4;
        mb->hy.speed = 6;
        mb->hy.body.neg_normal[2] = -0x1000;
    }
    /* squad 0 stands facing 1024; its tick leaves that heading on the visual */
    CHECK(ow_ua_materialize(ua, 0u, pos, turned) == 1, "squad 0 materializes");
    memset(&pc, 0, sizeof pc);
    CHECK(ow_ua_tick(ua, 0u, probe_fn, &pc, SCALE, NULL, NULL, out, oang) == 1, "squad 0 ticks");
    CHECK(pc.asked[0] == 0 && pc.asked[1] == 6 * 32, "a fresh visual's first probe is straight ahead of heading 0");
    CHECK(ua->vis_ang[0][2] == 1024, "the tick leaves the actor's heading on the visual");
    ow_ua_dematerialize(ua, 0u);

    /* squad 1 faces 0 but takes the same visual */
    CHECK(ow_ua_materialize(ua, 1u, pos, zero) == 1 && ua->squads[1].m[0].visual == 0,
          "squad 1 takes the same visual");
    memset(&pc, 0, sizeof pc);
    CHECK(ow_ua_tick(ua, 1u, probe_fn, &pc, SCALE, NULL, NULL, out, oang) == 1, "squad 1 ticks");
    CHECK(pc.asked[1] == 0 && (pc.asked[0] == 6 * 32 || pc.asked[0] == -6 * 32),
          "its first probe follows the heading the visual kept");
    CHECK(ua->vis_ang[0][2] == 0, "then the visual takes its own heading");

    /* The squad faces where its first member does. */
    ua->squads[1].m[0].hy.ang[2] = 77;
    CHECK(ow_ua_tick(ua, 1u, probe_fn, &pc, SCALE, NULL, NULL, out, oang) == 1 && oang[2] == 77 &&
          ua->squads[1].ang[2] == 77, "the squad turns with its first member");
    memset(oang, 0, sizeof oang);
    CHECK(ow_ua_actor_ang(ua, 1, oang) && oang[2] == 77 && !ow_ua_actor_ang(ua, 2, oang),
          "the angles of an actor by his index");
}

/* Exercise the actual member dispatch on a flat floor. The recordings
 * contain no materialized laborers on Attack or Flee. */
/* 0x423EA8 and 0x48F7CC both start with hydran_actor_tick. The mortar
 * then rolls for sound even without a player or other target. */
static void test_route_members(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = {0, 0, 160};
    static const int16_t ang[3] = {0, 0, 0};
    static const int32_t nav[1][3] = {{5000, 0, 160}};
    int mortar;

    mis.unit_count = 1u;
    mis.units[0].squad_size = 1u;
    mis.units[0].side = 1;
    mis.units[0].flags = 1u;
    for (mortar = 0; mortar <= 1; ++mortar) {
        uint32_t seed = 77u, expect;
        int32_t roll = 0;
        ow_hy_laborer *l = &g_ua.squads[0].m[0].lab;
        probe_ctx pc;
        ow_hy_world w;

        mis.units[0].type_id = mortar ? 1030 : 1190;
        (void)ow_ua_build(&g_ua, &mis, 0, &seed);
        CHECK(ow_ua_materialize(&g_ua, 0u, pos, ang), "route member attaches");
        memset(&pc, 0, sizeof pc);
        memset(&w, 0, sizeof w);
        w.dt_ticks = 2;
        w.order.command = mortar ? OW_ORD_SEARCH_DESTROY : OW_ORD_PATROL_EVADE;
        w.order.target = 3u;
        w.order.len = 1u;
        w.nav_count = 1u;
        w.nav_pos = nav;
        CHECK(l->hp == (mortar ? 18 : 2) && l->last_hp == 25, "route member HP setup");
        CHECK(l->steer.probe == (mortar ? 640 : 960), "class-specific route probe");
        expect = seed;
        (void)ow_unit_rand(&expect); /* initial HP drop */
        for (w.frame_count = 0; w.frame_count < 2; ++w.frame_count) {
            if (mortar)
                roll = ow_unit_rand(&expect) & 63;
            (void)ow_ua_tick(&g_ua, 0u, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
            CHECK(seed == expect && (!mortar || l->growl_timer == roll),
                  "the mortar sound follows the conditional HP roll");
        }
        CHECK(l->orders.active && l->orders.frames == 1 && l->last_hp == l->hp,
              "the route starts before the first movement action");
    }
}

/* 0x419248 with an empty world or one reported obstacle. */
static void flight_probe(void *user, const int32_t a[3], const int32_t b[3],
                         int32_t width, ow_hy_ray *hit)
{
    (void)a;
    (void)b;
    CHECK(width == 224, "flight clearance width");
    *hit = *(const ow_hy_ray *)user;
}

static void test_flight_steering(void)
{
    static const int32_t xyz[3][3] = {{1024, 2048, 3096}, {0, 0, 0}, {0, 0, 0}};
    static const int32_t target[3][3] = {{0, 0, 0}, {1800, 2400, 100}, {0, 0, 10240}};
    static const int32_t wander[3][3] = {{5952, 9536, 3192}, {1928, 9888, 196}, {-4725, 8925, 3654}};
    static const int32_t endpoint[3][3] = {{4522, 7401, 3125}, {1207, 6281, 98}, {-2852, 5428, 1810}};
    static const int16_t heading[3][3] = {{-4, 0, 377}, {-11, 0, 124}, {-188, 0, -316}};
    static const int32_t duration[3] = {71, 106, 61};
    static const int32_t origin[3] = {0, 0, 0};
    int32_t goal[3] = {0, 2000, 0};
    ow_hy_steer st;
    ow_hy_world w;
    ow_hy_ray ray;
    uint32_t seed;
    int32_t draws;
    int i;
    memset(&w, 0, sizeof w);
    for (i = 0; i < 3; ++i) {
        seed = 0x2468ACE1u;
        draws = 0;
        ow_fly_steer_init(&st);
        st.active = 1;
        ow_hy_steer_set_mode(&st, (int8_t)(i + 1));
        w.dt_ticks = i == 0 ? 2 : 3;
        if (!i) {
            ow_fly_steer_tick(&st, xyz[i], 0, NULL, &w, &seed, &draws);
            CHECK(!draws && st.frames == 1 && st.duration == 1 &&
                  st.heading[0] == 400 && st.heading[2] == -1747,
                  "first flight probe uses the previous point without a draw");
        }
        ow_fly_steer_tick(&st, xyz[i], 0, i ? target[i] : NULL, &w, &seed, &draws);
        CHECK(draws == (i == 2 ? 4 : 7) && seed == (i == 2 ? 0x6A62361Du : 0xEA5AB660u),
              "flight wander random state");
        CHECK(!memcmp(st.wander, wander[i], sizeof st.wander) && st.duration == duration[i],
              "flight wander point and duration");
        CHECK(!memcmp(st.heading, heading[i], sizeof st.heading) &&
              !memcmp(st.point, endpoint[i], sizeof st.point), "flight wander angles and ray");
    }
    ow_fly_steer_init(&st);
    st.active = 1;
    memset(&ray, 0, sizeof ray);
    w.probe = flight_probe;
    w.probe_user = &ray;
    ray.flags = 1;
    ray.pos[1] = 1000;
    draws = 0;
    ow_fly_steer_tick(&st, origin, 0, goal, &w, &seed, &draws);
    CHECK(st.state == 2 && st.probe == 2000 && st.avoid == 170 &&
          st.side == -1 && st.pitch_offset == 113, "blocked probe turns and climbs");
    goal[1] = 5000;
    ray.flags = 5;
    ray.normal[2] = -1024;
    ow_fly_steer_tick(&st, origin, 0, goal, &w, &seed, &draws);
    CHECK(st.state == 0 && st.probe == 6400 && st.side == 1 &&
          !st.avoid && !st.pitch_offset && !draws, "clear heightfield resets the probe");
    CHECK(st.heading[0] == -113 && st.heading[2] == -170 &&
          st.point[0] == -506 && st.point[1] == 1903 && st.point[2] == 341,
          "the shortened probe is used before it resets");
}

/* Isolated 0x432870 updates of the second ANUB03 glider attacker.
 * The fixture starts with the post-load seed and no other actors. */
static void test_glider_pursuit(void)
{
    static const int16_t ang[3] = {113, 0, 1934}, player_ang[3] = {0};
    static const int32_t pos[3] = {-16896, -73728, 40000};
    static const int32_t offset[3] = {-11557, 3331, -203};
    static const int32_t goal[3] = {-11557, -92569, 38293};
    static const int32_t player_y[4] = {-96000, -95958, -95929, -95900};
    static const int32_t scale[4] = {20, 21, 31, 31};
    int32_t player[3] = {0, 0, 38496};
    ow_hy_actor a;
    ow_unit_setup_vals vals;
    ow_hy_laborer l;
    ow_hy_world w;
    uint8_t kind = 0;
    uint32_t seed = 0xF33A4E10u;
    memset(&a, 0, sizeof a);
    memset(&vals, 0, sizeof vals);
    memset(&w, 0, sizeof w);
    vals.f1e4 = 194; vals.f1e8 = 221; vals.f1ec = 318; vals.f1f0 = 1;
    vals.f1f8 = 49; vals.f1fc = 19;
    memcpy(a.pos, pos, sizeof pos);
    memcpy(a.ang, ang, sizeof ang);
    a.height = 10;
    a.has_model = 1;
    ow_hy_body_reset(&a.body);
    ow_hy_bind_body(&a);
    ow_hy_brain_reset(&a.brain);
    ow_hy_flyer_behaviors(&a.brain);
    ow_hy_flyer_init(&l, &vals, 1, 22, 1060);
    w.order.command = OW_ORD_ATTACK;
    w.order_unit_is_player = 1;
    w.player_gliding = 1;
    w.player_pos = player;
    w.player_ang = player_ang;
    w.target_kind = &kind;
    for (w.frame_count = 0; w.frame_count < 4; ++w.frame_count) {
        player[1] = player_y[w.frame_count];
        w.dt_ticks = w.frame_count == 1 ? 3 : 2;
        ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, scale[w.frame_count]);
        CHECK(!memcmp(a.pos, pos, sizeof pos), "the second flyer turns in place");
        if (w.frame_count == 0)
            CHECK(seed == 0xC3FC4D09u && !kind && l.last_hp == 22 && !l.damaged,
                  "order selection then health roll");
        else if (w.frame_count == 1)
            CHECK(l.draws == 1 && kind == 2 && !l.air_hunt && l.steer.heading[2] == 146,
                  "acquire the player after choosing the initial wander");
        else if (w.frame_count == 2)
            CHECK(seed == 0xF9983272u && l.draws == 14 && l.air_hunt && l.hunt_kind == 2 &&
                  l.hunt_wait == 116 && !memcmp(l.nav_pos, offset, sizeof offset) &&
                  l.steer.heading[0] == -35 && l.steer.heading[2] == 1399 && !a.brain.count,
                  "six flank draws precede the seven steering draws");
        else
            CHECK(seed == 0x9B5866C3u && !memcmp(l.hunt_point, goal, sizeof goal) &&
                  a.ang[0] == 113 && a.ang[1] == 43 && a.ang[2] == 1877,
                  "follow the moving glider with the stored offset");
    }
    w.player_gliding = 0;
    ow_hy_flyer_tick(&l, &a, &w, &seed, NULL, NULL, 31);
    CHECK(!l.air_hunt && l.o180.active && !l.o180.frames && l.hunt_point[2] == player[2] + 320,
          "folding the wings restarts regular pursuit");
}

/* Hold updates the visual before turning. 0x49E8D0 only runs on
 * stationary updates. A new target reaches the turn on the next one. */
static void test_marine_hold(void)
{
    static const int32_t sizes[2] = {1, 1}, first[2] = {1, 2};
    static const int32_t start[3] = {0, 0, 96}, target[3] = {-4000, -1000, 96};
    static const int16_t ang[3] = {0, 0, 3060};
    ow_hy_world w;
    ow_ua_member *mb;
    uint32_t seed = 777u, expected = seed;
    probe_ctx pc;
    memset(&w, 0, sizeof w);
    memset(&pc, 0, sizeof pc);
    pool_init(&g_ua, 2, sizes, first);
    g_ua.squads[0].type = 100;
    mb = &g_ua.squads[0].m[0];
    CHECK(ow_ua_materialize(&g_ua, 0, start, ang) &&
          ow_ua_materialize(&g_ua, 1, target, ang), "attach marine and target");
    w.order.command = OW_ORD_HOLD;
    w.order.target = 5;
    w.actor_pos = ow_ua_actor_pos;
    w.actor_user = &g_ua;
    w.dt_ticks = 2;
    (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
    CHECK(mb->hy.ang[2] == -1036 && mb->signature == 600 && seed == expected,
          "first update wraps yaw and includes displacement of the visual");
    g_ua.squads[0].target_kind = 1;
    g_ua.squads[0].target_index = 2;
    (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
    (void)ow_unit_rand(&expected); /* weapon on the new sight line */
    (void)ow_unit_rand(&expected); /* idle */
    CHECK(mb->marine.idle == 1 && mb->marine.clip == 0 && mb->signature == 598 &&
          mb->marine.mark.actor == 2 && seed == expected, "new sight line rolls weapon before idle");
    (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
    /* GOG 0x49EB14 with seed 0x9362BF2F rolls the gate, both
     * preferences, both spread angles and the burst wait. No idle roll. */
    CHECK(mb->hy.ang[2] == -1084 && g_ua.vis_ang[mb->visual][2] == -1036 &&
          seed == 0xb5880a41u && mb->marine.idle == 0, "target turn fires before idle");
    CHECK(mb->marine.shots == 1 && mb->marine.in_use == 0 && mb->marine.burst_wait == 115 &&
          mb->marine.shot.from[0] == -129 && mb->marine.shot.from[1] == 13 && mb->marine.shot.from[2] == 112,
          "Hold fires the pulse rifle from the pre-turn matrix");
    {
        int32_t at[3], before[3];
        static const int32_t nav[][3] = {{1000, 0, 96}, {2000, -500, 96}};
        memcpy(before, g_ua.squads[1].m[0].hy.pos, sizeof before);
        ow_ua_dematerialize(&g_ua, 1);
        CHECK(g_ua.squads[1].m[0].visual < 0 && ow_ua_actor_pos(&g_ua, 2, at) &&
              !memcmp(at, before, sizeof at), "detached live target retains its last position");
        g_ua.squads[1].m[0].alive = 0;
        memset(at, 0, sizeof at);
        CHECK(ow_ua_actor_pos(&g_ua, 2, at) && !memcmp(at, before, sizeof at),
              "a dead target stays where it fell until the next scan");
        w.nav_pos = nav;
        w.nav_count = 2;
        w.order.target = 2;
        w.order.nav[0] = 1;
        (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
        CHECK(!mb->marine.hold && !memcmp(mb->marine.goal, nav[1], sizeof at),
              "point Hold discards the previous destination");
        w.order.nav[0] = 0;
        (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
        CHECK(!memcmp(mb->marine.goal, nav[0], sizeof at), "point Hold follows a changed nav");
        w.order.target = 5;
        memcpy(before, mb->hy.pos, sizeof before);
        (void)ow_ua_tick(&g_ua, 0, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
        CHECK(mb->marine.hold && !memcmp(mb->marine.hold_pos, before, sizeof before),
              "Hold Here captures the fresh position on reentry");
    }
}

static void test_ground_member_floor(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = {400, 500, 96};
    static const int16_t angles[3] = {0};
    static const int32_t fragments[8][3] = {
        {6,30,13}, {6,-30,23}, {-6,30,23}, {-6,-30,39},
        {2,27,32}, {2,-27,34}, {-2,27,41}, {-2,-27,43}
    };
    ow_mis_bound bottom = {-100, 2};
    int trial;
    mis.unit_count = 1;
    mis.units[0].squad_size = 2;
    mis.units[0].side = 1;
    mis.units[0].flags = 1;
    mis.units[0].type_id = 1020;
    for (trial = 0; trial < 5; ++trial) {
        ow_hy_world w = {0};
        ow_ua_member *lead, *other;
        int32_t result[3];
        int k;
        uint32_t seed = 12;
        (void)ow_ua_build(&g_ua, &mis, 0, &seed);
        CHECK(ow_ua_materialize(&g_ua, 0, pos, angles), "attach both laborers");
        w.order.command = OW_ORD_HOLD;
        w.order.target = 5;
        w.dt_ticks = 2;
        bottom.type = trial == 1 ? 1u : 2u;
        w.bottom = &bottom;
        if (trial == 3)
            for (k = 0; k < OW_HY_SHATTERS; ++k) g_ua.shatters[k].life = 2;
        lead = &g_ua.squads[0].m[0];
        other = &g_ua.squads[0].m[1];
        lead->lab.last_hp = other->lab.last_hp = 8;
        other->hy.pos[2] = trial == 0 ? -3200 : -3436;
        other->hy.model.dirty = trial != 2;
        seed = 1u;
        CHECK(ow_ua_tick(&g_ua, 0, NULL, NULL, SCALE, &w, &seed, result, NULL) &&
              !memcmp(result, pos, sizeof result), "floor check preserves the surviving leader");
        if (trial < 2) {
            CHECK(other->alive && other->hy.pos[2] == -3200 && !w.hp_lost && seed == 1u,
                  "equal height survives and hard floor clamps");
            continue;
        }
        CHECK(!other->alive && !other->lab.hp && !other->lab.last_hp && w.hp_lost == 8 &&
              !other->signature && other->visual >= 0, "fallen member loses HP but retains pool slot");
        if (trial < 4) {
            CHECK(seed == 0x41c67ea6u, "a model that is not shown or a full fragment pool leaves only the HP-loss roll");
        } else {
            CHECK(seed == 0x237c228au && !memcmp(g_ua.shatters[0].velocity, fragments, sizeof fragments),
                  "shatter precedes HP roll and shares signed horizontal speeds");
            for (k = 0; k < 41; ++k) ow_ua_impact_step(&g_ua, 2);
            CHECK(g_ua.shatters[0].life == 1 && g_ua.shatters[0].offset[0][0] == 246,
                  "shatter frame 40 still occupies the slot");
            ow_ua_impact_step(&g_ua, 2);
            CHECK(g_ua.shatters[0].life == 0, "free after the frame counter exceeds 40");
        }
        (void)ow_ua_tick(&g_ua, 0, NULL, NULL, SCALE, &w, &seed, result, NULL);
        CHECK(!w.hp_lost, "the death is counted only once");
    }
}

/* Who dies in a fire has had his marker on the radar before (0x453E0F, 0x453E16) */
typedef struct burn_log {
    int32_t what[8]; /* the member for a marker, 10 more for the fire */
    int32_t signature;
    int count;
} burn_log;

static void burn_marker(ow_hy_world *w, const int32_t pos[3], int32_t signature, int32_t side)
{
    burn_log *log = (burn_log *)w->event_user;
    (void)pos;
    (void)side;
    log->what[log->count++] = w->member;
    log->signature = signature;
}

static int32_t burn_second(ow_hy_world *w)
{
    burn_log *log = (burn_log *)w->event_user;
    ow_ua_member *mb = &g_ua.squads[0].m[w->member];
    const int32_t hp = mb->lab.hp;
    log->what[log->count++] = 10 + w->member;
    if (w->member != 1) return 0;
    w->die(w->die_user);
    return hp;
}

static void test_who_burns(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = {400, 500, 96};
    static const int16_t angles[3] = {0};
    const ow_ua_member *other = &g_ua.squads[0].m[1];
    burn_log log = {{0}, 0, 0};
    ow_hy_world w = {0};
    uint32_t seed = 12;
    mis.unit_count = 1;
    mis.units[0].squad_size = 2;
    mis.units[0].side = 1;
    mis.units[0].flags = 1;
    mis.units[0].type_id = 1020;
    (void)ow_ua_build(&g_ua, &mis, 0, &seed);
    CHECK(ow_ua_materialize(&g_ua, 0, pos, angles), "attach both laborers");
    w.order.command = OW_ORD_HOLD;
    w.order.target = 5;
    w.dt_ticks = 2;
    w.event_user = &log;
    w.radar = burn_marker;
    w.burns = burn_second;
    CHECK(ow_ua_tick(&g_ua, 0, NULL, NULL, SCALE, &w, &seed, NULL, NULL), "one of them is left");
    CHECK(log.count == 4 && log.what[0] == 0 && log.what[1] == 10 && log.what[2] == 1 && log.what[3] == 11,
          "each has his marker, and then the fire");
    CHECK(log.signature >= 200 && !other->alive && !other->signature && !w.hp_lost,
          "the second was seen when he died, and what it cost has been told");
    log.count = 0;
    (void)ow_ua_tick(&g_ua, 0, NULL, NULL, SCALE, &w, &seed, NULL, NULL);
    CHECK(log.count == 2 && log.what[0] == 0 && log.what[1] == 10, "a dead one has none");
}

static void test_missile_hold(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = {0, 0, 160};
    static const int16_t ang[3] = {0};
    ow_hy_world w;
    uint32_t seed = 2468u, expected;
    ow_ua_member *mb;
    memset(&w, 0, sizeof w);
    mis.unit_count = 1;
    mis.units[0].squad_size = 2;
    mis.units[0].side = 1;
    mis.units[0].flags = 1;
    mis.units[0].type_id = 1090;
    (void)ow_ua_build(&g_ua, &mis, 0, &seed);
    CHECK(ow_ua_materialize(&g_ua, 0, pos, ang), "attach two missile defenders");
    mb = g_ua.squads[0].m;
    w.order.command = OW_ORD_HOLD;
    w.order.target = 5;
    w.dt_ticks = 2;
    expected = seed;
    for (w.frame_count = 0; w.frame_count < 3; ++w.frame_count) {
        int m;
        (void)ow_ua_tick(&g_ua, 0, NULL, NULL, SCALE, &w, &seed, NULL, NULL);
        for (m = 0; m < 2; ++m) {
            if (!w.frame_count)
                (void)ow_unit_rand(&expected);
            CHECK(mb[m].lab.growl_timer == (ow_unit_rand(&expected) & 63),
                  "each defender rolls its own sound after its damage check");
        }
        CHECK(seed == expected, "missile Hold rolls with no target");
    }
}

static void test_member_orders(void)
{
    static ow_mis_mission mis;
    static const int32_t pos[3] = { 0, 0, 128 };
    static const int16_t ang[3] = { 0, 0, 0 };
    static const int32_t nav[2][3] = { { 2000, 0, 128 }, { 4000, 0, 128 } };
    static const int32_t radius[2] = { 320, 320 };
    static const int32_t player[3] = { 0, 1000, 128 };
    static const uint8_t commands[] = { OW_ORD_ATTACK, OW_ORD_FLEE, OW_ORD_HOLD };
    size_t i;

    mis.unit_count = 1u;
    mis.units[0].squad_size = 1u;
    mis.units[0].side = 1;
    mis.units[0].flags = 1u;
    for (i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        uint8_t cmd = commands[i];
        uint32_t seed = 77u;
        ow_hy_laborer *l = &g_ua.squads[0].m[0].lab;
        ow_hy_world w;
        probe_ctx pc;
        mis.units[0].type_id = (cmd == OW_ORD_HOLD) ? 1070 : 1020;
        (void)ow_ua_build(&g_ua, &mis, 0, &seed);
        CHECK(ow_ua_materialize(&g_ua, 0u, pos, ang), "the member materializes");
        memset(&pc, 0, sizeof pc);
        memset(&w, 0, sizeof w);
        w.dt_ticks = 2;
        w.order.command = cmd;
        w.order.target = (cmd == OW_ORD_ATTACK) ? 3u : 5u;
        w.order.len = (cmd == OW_ORD_ATTACK) ? 2u : 1u;
        w.order.nav[1] = 1u;
        w.nav_count = 2u;
        w.nav_pos = nav;
        w.nav_radius = radius;
        w.nav_deviation = radius;
        for (w.frame_count = 0; w.frame_count < 2; w.frame_count++)
            (void)ow_ua_tick(&g_ua, 0u, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
        CHECK(l->orders.active && l->orders.frames == 1, "the member starts and runs the order");
        if (cmd == OW_ORD_HOLD) {
            w.order.command = OW_ORD_SEARCH_DESTROY;
            w.order.target = 2u;
            w.order.nav[0] = 1u;
            (void)ow_ua_tick(&g_ua, 0u, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
            CHECK(!l->orders.active && l->orders.frames == 2 && l->steer.active &&
                  l->steer_target == 2u && l->steer_nav == 1u,
                  "the assassin's final Hold tick takes the new nav before the rule ends");
            w.frame_count++;
            (void)ow_ua_tick(&g_ua, 0u, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
            CHECK(l->orders.active && l->orders.frames == 0,
                  "Search & Destroy starts on the next tick");
            continue;
        }
        CHECK(l->target == 0 && l->steer.active && l->steer.mode == 1,
              "without a target Attack and Flee wander, even with an Attack route");
        w.player_pos = player;
        for (; w.frame_count < 4; w.frame_count++)
            (void)ow_ua_tick(&g_ua, 0u, probe_fn, &pc, SCALE, &w, &seed, NULL, NULL);
        CHECK(l->target == 1 && g_ua.squads[0].target_kind == 2u, "the member finds the player");
        if (cmd == OW_ORD_ATTACK)
            CHECK(l->en184 && l->o184.active, "Attack starts hunting the target");
        else
            CHECK(l->steer.mode == 3 && l->steer_target == 3u && l->steer_tkind == 1,
                  "Flee steers relative to the player");
    }
}

/* The selector, with the original's transitions. */
typedef struct lod_log {
    char ev[64];
    int n;
    int refuse;      /* entry whose materialize fails, -1 for none */
} lod_log;

static int log_mat(void *user, uint32_t i)
{
    lod_log *l = (lod_log *)user;
    if (l->n < 62) {
        l->ev[l->n++] = 'M';
        l->ev[l->n++] = (char)('a' + (int)i);
    }
    return ((int)i == l->refuse) ? 0 : 1;
}

static void log_demat(void *user, uint32_t i)
{
    lod_log *l = (lod_log *)user;
    if (l->n < 62) {
        l->ev[l->n++] = 'D';
        l->ev[l->n++] = (char)('a' + (int)i);
    }
}

static void lod_entry(ow_units_lod_entry *e, int32_t x, int active, int alive, int mat)
{
    memset(e, 0, sizeof *e);
    e->pos[0] = x;
    e->active = active;
    e->alive = alive;
    e->eligible = 1;
    e->materialized = mat;
}

static void test_lod_select(void)
{
    static const int32_t focus[3] = { 0, 0, 0 };
    ow_units_lod_entry e[12];
    ow_units_lod_ops ops;
    lod_log log;
    int i, sel = 0;

    memset(&log, 0, sizeof log);
    log.refuse = -1;
    ops.materialize = log_mat;
    ops.dematerialize = log_demat;
    ops.user = &log;

    /* Ten squads: 0..8 near, 9 far; 9 materialized, 2 not */
    for (i = 0; i < 10; i++)
        lod_entry(&e[i], (i < 9) ? 100 * (i + 1) : 50000, 1, 1, i == 9);
    e[2].materialized = 0;
    ow_units_core_lod9_select_ops(e, 10u, focus, 1u, 2, &ops);
    log.ev[log.n] = '\0';
    CHECK(strcmp(log.ev, "DjMaMbMcMdMeMfMgMhMi") == 0, "dematerialize first, then materialize, in squad order");
    CHECK(e[9].materialized == 0 && e[9].lod_cd_ticks == 0x5A, "the far squad goes, with the cooldown");

    /* A dead squad among few stays a candidate and stays materialized */
    memset(&log, 0, sizeof log);
    log.refuse = -1;
    for (i = 0; i < 4; i++)
        lod_entry(&e[i], 100 * (i + 1), 1, i != 1, 1);
    ow_units_core_lod9_select_ops(e, 4u, focus, 1u, 2, &ops);
    CHECK(e[1].materialized == 1 && log.n == 0, "with fewer than nine others a dead squad is kept");

    /* ...but loses its place to a live one */
    for (i = 0; i < 10; i++)
        lod_entry(&e[i], 100 * (i + 1), 1, i != 1, i == 1);
    memset(&log, 0, sizeof log);
    log.refuse = -1;
    ow_units_core_lod9_select_ops(e, 10u, focus, 1u, 2, &ops);
    CHECK(e[1].materialized == 0 && e[9].materialized == 1, "a tenth live squad takes the dead one's place");

    /* An inactive squad that is selected is not materialized, and one that is
     * materialized stays */
    for (i = 0; i < 3; i++)
        lod_entry(&e[i], 100 * (i + 1), i == 0, 1, i == 1);
    e[1].active = 0;
    memset(&log, 0, sizeof log);
    log.refuse = -1;
    ow_units_core_lod9_select_ops(e, 3u, focus, 1u, 2, &ops);
    CHECK(e[0].materialized == 1 && e[1].materialized == 1 && e[2].materialized == 0,
          "selected: the active one comes, the inactive materialized one stays, the inactive one does not come");

    /* A refused materialization leaves the flag and the cooldown */
    lod_entry(&e[0], 100, 1, 1, 0);
    e[0].lod_cd_ticks = 10;
    memset(&log, 0, sizeof log);
    log.refuse = 0;
    ow_units_core_lod9_select_ops(e, 1u, focus, 1u, 2, &ops);
    CHECK(e[0].materialized == 0 && e[0].lod_cd_ticks == 8, "out of visuals: unmaterialized, cooldown only counted down");

    /* Ties: the first highest is the one replaced, so of ten equal squads
     * the first nine stay */
    for (i = 0; i < 10; i++)
        lod_entry(&e[i], 500, 1, 1, 0);
    ow_units_core_lod9_select(e, 10u, focus, 1u, 2);
    for (i = 0; i < 9; i++)
        sel += e[i].materialized;
    CHECK(sel == 9 && e[9].materialized == 0, "of ten equal squads the first nine are chosen");

    /* An ineligible entry (a lone player's unit) is no squad at all */
    for (i = 0; i < 10; i++)
        lod_entry(&e[i], 100 * (i + 1), 1, 1, 0);
    e[0].eligible = 0;
    ow_units_core_lod9_select(e, 10u, focus, 1u, 2);
    CHECK(e[0].materialized == 0 && e[9].materialized == 1, "an ineligible entry takes no place");
}

static const ow_trace_unit *frame_unit(const ow_trace_frame *fr, int32_t id)
{
    uint32_t k;
    for (k = 0u; k < fr->unit_count; k++) {
        if (fr->units[k].unit_id == id)
            return &fr->units[k];
    }
    return NULL;
}

#ifdef OW_TEST_TRACES_DIR
static const char *const k_traces[] = {
    "Anub01_combat_jet", "ANUB03_death", "ANUB03_glider", "ANUB05_idle",
    "Jug01_idle", "Mik01_route", "oasis6_idle", "rag02_idle"
};
#define TRACE_COUNT (sizeof k_traces / sizeof k_traces[0])
#endif

/* With game data: fed the original's own recorded positions, the selector
 * chooses what the original chose on every tick of every recording. The
 * selection runs in units_update_tick, after the player's tick and before
 * the squads': it sees the player where the tick leaves it, the squads where
 * the last tick left them, and a squad killed before it (it shows dead and
 * no longer materialized) as dead. */
static void test_traces_lod(void)
{
#ifdef OW_TEST_TRACES_DIR
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    ow_vfs *vfs = NULL;
    size_t n;
    uint32_t checked = 0u, differ = 0u;

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_traces_lod (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    if (ow_vfs_mount(&vfs, game_dir, NULL) != 0) {
        CHECK(0, "game data mounts");
        return;
    }
    for (n = 0u; n < TRACE_COUNT; n++) {
        static ow_mis_mission mis;
        static ow_unit_load L;
        static ow_units_lod_entry e[OW_MIS_MAX_UNITS];
        char path[1024], rel[160];
        ow_trace_file tf;
        uint32_t seed = 1u, t, u, k, nu, trace_differ = 0u;

        snprintf(path, sizeof path, "%s/%s.owtr", OW_TEST_TRACES_DIR, k_traces[n]);
        if (ow_trace_load_file(path, &tf) != 0) {
            CHECK(0, "trace loads");
            continue;
        }
        snprintf(rel, sizeof rel, "misn/%s.mis", tf.mission);
        if (ow_mis_load_vfs(vfs, rel, &mis) != 0) {
            CHECK(0, "the trace's mission loads");
            ow_trace_file_free(&tf);
            continue;
        }
        (void)ow_unit_load_draws(&mis, ow_unit_load_player_squad_size(&mis), &seed, &L);
        nu = (mis.unit_count < OW_MIS_MAX_UNITS) ? mis.unit_count : OW_MIS_MAX_UNITS;
        memset(e, 0, sizeof e);
        for (k = 0u; k < L.squad_count; k++) {
            if (L.squads[k].created && L.squads[k].mis_index >= 0 &&
                (uint32_t)L.squads[k].mis_index < nu)
                e[L.squads[k].mis_index].eligible = 1;
        }
        for (t = 0u; t < tf.frame_count; t++) {
            const ow_trace_frame *fr = &tf.frames[t];
            const ow_trace_frame *prev = (t > 0u) ? &tf.frames[t - 1u] : NULL;
            for (u = 0u; u < nu; u++) {
                const ow_trace_unit *now = frame_unit(fr, (int32_t)u);
                const ow_trace_unit *was = (prev != NULL) ? frame_unit(prev, (int32_t)u) : NULL;
                uint32_t fl;
                if (was != NULL) {
                    fl = was->state_flags;
                    for (k = 0u; k < 3u; k++)
                        e[u].pos[k] = was->pos[k];
                } else {
                    fl = (now != NULL) ? (now->state_flags & 0xBu) : 3u;
                    for (k = 0u; k < 3u; k++)
                        e[u].pos[k] = mis.units[u].world_pos[k];
                }
                if (now != NULL && was != NULL && (now->state_flags & 6u) == 0u &&
                    (was->state_flags & 4u) != 0u)
                    fl &= ~2u; /* killed before the selection */
                e[u].active = (fl & 1u) ? 1 : 0;
                e[u].alive = (fl & 2u) ? 1 : 0;
                e[u].is_player_squad = (fl & 8u) ? 1 : 0;
            }
            ow_units_core_lod9_select_ops(e, nu, fr->pos, 1u, fr->dt_ticks, NULL);
            for (k = 0u; k < fr->unit_count; k++) {
                const ow_trace_unit *tu = &fr->units[k];
                int want = (tu->state_flags & 4u) ? 1 : 0;
                if (tu->unit_id < 0 || (uint32_t)tu->unit_id >= nu)
                    continue;
                checked++;
                if (e[tu->unit_id].materialized != want) {
                    if (trace_differ == 0u)
                        printf("  %s tick %u unit %d: selector %d, original %d\n", k_traces[n],
                               (unsigned)t, (int)tu->unit_id, e[tu->unit_id].materialized, want);
                    trace_differ++;
                }
            }
        }
        differ += trace_differ;
        ow_trace_file_free(&tf);
    }
    ow_vfs_unmount(vfs);
    printf("  selector on the recorded positions: %u of %u unit-ticks differ from the original\n",
           (unsigned)differ, (unsigned)checked);
    CHECK(checked > 100000u, "the recordings have unit-ticks to check");
    CHECK(differ == 0u, "the selector chooses as the original on every unit-tick");
#endif
}

/* The order a recorded trigger gives unit mu (orders_on_trigger 0x41427C:
 * with two orders or more, the last one waiting on the trigger), or cur. */
static uint32_t order_after_trigger(const ow_mis_unit *mu, int32_t trig, uint32_t cur)
{
    uint32_t oi;
    if (mu->order_count < 2u)
        return cur;
    for (oi = mu->order_count; oi-- > 0u;)
        if (mu->orders[oi].trigger_index == trig)
            return oi;
    return cur;
}

/* With game data: replay each recording through the standalone and compare
 * the Hydran squads whose first order keeps them standing (none, Hold,
 * Freeze or Fire On), from the original's first materialized tick while
 * both materialize them alike, the original keeps them in place, and the
 * recorded triggers leave them an order that stands. */
static void test_traces_standing(void)
{
#ifdef OW_TEST_TRACES_DIR
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    const char *tmp = getenv("OW_TEST_TEMP_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t n;
    int squads = 0, perfect = 0, exact_lod_traces = 0;
    int patrols = 0, patrols_whole = 0;
    uint32_t ticks = 0u, matched = 0u, patrol_ticks = 0u;
    char dump[1024];

    if (game_dir == NULL || game_dir[0] == '\0') {
        printf("SKIP test_traces_standing (OW_TEST_GAME_DIR unset)\n");
        return;
    }
    if (tmp == NULL || tmp[0] == '\0')
        tmp = ".";
    snprintf(dump, sizeof dump, "%s/unit_actors_dump.owtr", tmp);
    ow_game_config_defaults(&cfg);
    cfg.game_dir      = game_dir;
    cfg.headless      = 1;
    cfg.offscreen     = 1;
    cfg.enable_audio  = 0;
    cfg.enable_input  = 0;
    cfg.renderer_name = "none";
    if (ow_game_create(&cfg, &game) != 0) {
        CHECK(0, "game created");
        return;
    }
    for (n = 0u; n < TRACE_COUNT; n++) {
        char path[1024];
        ow_trace_file tf, sf;
        ow_trace_diff_opts opts;
        ow_trace_diff_report rep;
        const ow_mis_mission *mis;
        int32_t player_unit;
        uint32_t u, t, lod_differ = 0u;

        snprintf(path, sizeof path, "%s/%s.owtr", OW_TEST_TRACES_DIR, k_traces[n]);
        if (ow_trace_load_file(path, &tf) != 0) {
            CHECK(0, "trace loads");
            continue;
        }
        if (ow_game_load_mission(game, tf.mission, NULL, 1u) != 0) {
            CHECK(0, "mission loads");
            ow_trace_file_free(&tf);
            continue;
        }
        ow_trace_diff_opts_defaults(&opts);
        opts.dump_path = dump;
        if (ow_trace_replay_diff(ow_game_sim(game), &tf, &opts, &rep) != 0 ||
            ow_trace_load_file(dump, &sf) != 0) {
            CHECK(0, "the recording replays");
            ow_trace_file_free(&tf);
            continue;
        }
        mis = &ow_game_sim_const(game)->mission;
        player_unit = ow_game_sim_const(game)->player.unit_index;

        if (tf.frame_count != sf.frame_count || rep.ticks_compared != tf.frame_count) {
            CHECK(0, "the dump and the report cover every recorded tick");
            ow_trace_file_free(&sf);
            ow_trace_file_free(&tf);
            continue;
        }
        CHECK(rep.matched && rep.first_div_tick == -1 && rep.load_rng == 1,
              "every recorded field and mission-load RNG match on all eight originals");
        for (t = 0u; t < tf.frame_count; t++) {
            uint32_t k;
            const ow_trace_frame *orig = &tf.frames[t], *sa = &sf.frames[t];
            if (orig->tick != sa->tick || orig->unit_count != sa->unit_count) {
                CHECK(0, "tick and squad count match");
                lod_differ++;
                continue;
            }
            /* Both rosters are sorted and unique by construction. */
            for (k = 0u; k < orig->unit_count; k++) {
                if (orig->units[k].unit_id != sa->units[k].unit_id) {
                    CHECK(0, "squad IDs match");
                    lod_differ++;
                    break;
                }
                if (strcmp(k_traces[n], "Mik01_route") == 0) {
                    CHECK(orig->units[k].state_flags == sa->units[k].state_flags,
                          "Mik01 squad flags match throughout, including dropship death");
                    CHECK(orig->units[k].hp == sa->units[k].hp, "Mik01 squad HP matches throughout");
                    CHECK(!memcmp(orig->units[k].pos, sa->units[k].pos, sizeof orig->units[k].pos),
                          "Mik01 squad movement matches throughout");
                }
                if (((orig->units[k].state_flags ^ sa->units[k].state_flags) & 4u) != 0u)
                    lod_differ++;
            }
        }
        if (ow_unit_load_player_squad_size(mis) > 0) {
            uint32_t prefix = 0;
            for (t = 0; t < tf.frame_count; t++) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], player_unit);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], player_unit);
                CHECK(o && a && o->hp == a->hp && o->state_flags == a->state_flags,
                      "wingman health and flags are independent of the player's");
                if (prefix == t && o && a && !memcmp(o->pos, a->pos, sizeof o->pos))
                    prefix++;
            }
            printf("  %s wingman position matches from start for %u ticks\n",
                   k_traces[n], (unsigned)prefix);
            if (strcmp(k_traces[n], "rag02_idle") == 0) {
                CHECK(tf.frame_count == 901u && prefix == tf.frame_count,
                      "rag02 escort matches throughout, including the short jet turn at tick 22");
                CHECK(rep.first_pos_tick == -1 && rep.first_vel_tick == -1,
                      "rag02 player matches both suit contacts at ticks 1 and 5 and all later motion");
                if (sf.frame_count == 901u) {
                    const ow_trace_unit *first = frame_unit(&sf.frames[52], 2);
                    const ow_trace_unit *rocket = frame_unit(&sf.frames[734], 3);
                    const ow_trace_unit *burst = frame_unit(&sf.frames[822], 3);
                    const ow_trace_unit *last = frame_unit(&sf.frames[839], 3);
                    CHECK(first && first->hp == 59 && rocket && rocket->hp == 13 &&
                          burst && burst->hp == 6, "rifle, accelerating rocket and three pellet hits");
                    CHECK(last && last->hp == 0 && last->state_flags == 1u,
                          "a lethal salvo removes the final member but keeps the active bit");
                    /* Synchronized GOG ends, before the presentation draws. */
                    CHECK(sf.frames[13].has_rng_end && sf.frames[13].rng_end == 0x18dff1f7u &&
                          sf.frames[267].has_rng_end && sf.frames[267].rng_end == 0xf4b22188u,
                          "Hold rolls and the female escort idle clip preserve the scan sequence");
                    CHECK(sf.frames[734].has_rng_end && sf.frames[734].rng_end == 0x97b0d32bu &&
                          sf.frames[822].has_rng_end && sf.frames[822].rng_end == 0x5ebfefbau &&
                          sf.frames[838].has_rng_end && sf.frames[838].rng_end == 0x14be444du,
                          "rocket splash, flechette spread and actor impacts preserve the draw order");
                    CHECK(sf.frames[839].has_rng_end && sf.frames[839].rng_end == 0x21ef1c46u &&
                          sf.frames[840].has_rng_end && sf.frames[840].rng_end == 0xcb658865u &&
                          sf.frames[900].has_rng_end && sf.frames[900].rng_end == 0x6e7096a0u,
                          "the escort tracks the struck actor through death and later reacquires");
                }
                CHECK(rep.load_rng == 1 && rep.load_draws == 470u, "rag02 load draws");
            } else if (strcmp(k_traces[n], "oasis6_idle") == 0) {
                CHECK(tf.frame_count == 901u && prefix == tf.frame_count,
                      "oasis6 escort matches the approach, target turn and stop");
            } else
                CHECK(prefix == tf.frame_count, "the Anubis wingman matches every tick");
        }
        if (strcmp(k_traces[n], "ANUB03_death") == 0 || strcmp(k_traces[n], "ANUB03_glider") == 0) {
            uint32_t length = strcmp(k_traces[n], "ANUB03_death") == 0 ? 346u : 500u;
            CHECK(tf.frame_count == length && rep.matched && rep.first_div_tick == -1,
                  "ANUB03 matches player, triggers and squads throughout");
            CHECK(rep.load_rng == 1 && rep.load_draws == 146u, "ANUB03 load draws");
        }
        if (strcmp(k_traces[n], "Jug01_idle") == 0) {
            CHECK(tf.frame_count == 900u && rep.matched && rep.first_div_tick == -1,
                  "Jug01 matches player, triggers and squads on all 900 ticks");
            CHECK(rep.load_rng == 1 && rep.load_draws == 267u,
                  "Jug01 reproduces the recorded load sequence");
        }
        if (strcmp(k_traces[n], "Anub01_combat_jet") == 0) {
            CHECK(tf.frame_count == 560u && rep.matched && rep.first_div_tick == -1,
                  "Anub01 matches player, triggers and squads on all 560 ticks");
            CHECK(rep.load_rng == 1 && rep.load_draws == 255u, "Anub01 load draws");
        }
        if (strcmp(k_traces[n], "ANUB05_idle") == 0) {
            CHECK(tf.frame_count == 900u && rep.matched && rep.first_div_tick == -1,
                  "ANUB05 matches player, triggers and squads on all 900 ticks");
            CHECK(rep.load_rng == 1 && rep.load_draws == 142u, "ANUB05 load draws");
        }
        if (strcmp(k_traces[n], "Mik01_route") == 0) {
            uint32_t same = 0;
            CHECK(tf.frame_count == 1874u && rep.matched && rep.first_div_tick == -1,
                  "Mik01 matches the entire route through victory");
            CHECK(rep.first_pos_tick == -1 && rep.first_heading_tick == -1 &&
                  rep.first_vel_tick == -1 && rep.first_hp_tick == -1 &&
                  rep.first_armour_tick == -1 && rep.first_fuel_tick == -1 &&
                  rep.first_weapon_tick == -1 && rep.first_grounded_tick == -1 &&
                  rep.first_mode_tick == -1 && rep.first_result_tick == -1 &&
                  rep.first_trigger_tick == -1 && rep.first_unit_flags_tick == -1,
                  "Mik01 player, result, triggers and squad flags match through the end");
            /* Synchronized GOG simulation ends, before presentation. Ground
             * probes on 55/65, terrain object 1 on 36 and a mortar on 318. */
            if (sf.frame_count > 318u) {
                CHECK(sf.frames[36].has_rng_end && sf.frames[36].rng_end == 0x47677c45u,
                      "rifle world impact retains the terrain object ID");
                CHECK(sf.frames[55].has_rng_end && sf.frames[55].rng_end == 0xb4be401cu &&
                      sf.frames[65].has_rng_end && sf.frames[65].rng_end == 0x0a75a718u,
                      "both ground impact rolls precede squad updates");
                CHECK(sf.frames[318].has_rng_end && sf.frames[318].rng_end == 0xea5dbbbdu,
                      "defender shell impact selects its particle before the next update");
            }
            if (sf.frame_count > 1229u)
                CHECK(sf.frames[1229].has_rng_end && sf.frames[1229].rng_end == 0x93fbf150u,
                      "lethal flyer hit preserves draws through the end of simulation");
            if (sf.frame_count == 1874u)
                CHECK(sf.frames[1500].has_rng_end && sf.frames[1500].rng_end == 0xeab1c6d9u &&
                      sf.frames[1502].has_rng_end && sf.frames[1502].rng_end == 0xb7ff8e88u &&
                      sf.frames[1873].has_rng_end && sf.frames[1873].rng_end == 0xab7e9d71u,
                      "the marine still selects a living flyer after its squad exits");
            if (sf.frame_count > 1133u) {
                CHECK(sf.frames[260].has_rng_end && sf.frames[260].rng_end == 0xd4873ec4u,
                      "landing impacts roll before the bubble test");
                CHECK(sf.frames[559].has_rng_end && sf.frames[559].rng_end == 0x0fcef0b5u &&
                      sf.frames[730].has_rng_end && sf.frames[730].rng_end == 0x271dce62u,
                      "scripted movement preserves both posture rolls after landing");
                CHECK(sf.frames[1111].has_rng_end && sf.frames[1111].rng_end == 0x9aa83ec5u &&
                      sf.frames[1133].has_rng_end && sf.frames[1133].rng_end == 0x1e0ea783u,
                      "mortar hits the slope before the escort selects its next shot");
            }
            for (t = 0; t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 16);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 16);
                CHECK(o && a && !memcmp(o->pos, a->pos, sizeof o->pos) && o->hp == a->hp,
                      "dropship hover and health match through destruction and aftermath");
            }
            for (t = 0; t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 2);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 2);
                if (o && a && o->hp == a->hp && o->state_flags == a->state_flags &&
                    !memcmp(o->pos, a->pos, sizeof o->pos))
                    ++same;
            }
            CHECK(same == tf.frame_count, "Hold marine and scripted elimination match throughout");
            for (t = 0; t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 3);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 3);
                CHECK(o && a && o->hp == a->hp, "all four hits including the shot still in flight");
            }
            for (t = 0; t < 550 && t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 15);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 15);
                CHECK(o && a && o->hp == a->hp, "flyer armor, abstract cooldown and first turret hit");
            }
            for (t = 124; t <= 131 && t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 7);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 7);
                CHECK(o && a && !memcmp(o->pos, a->pos, sizeof o->pos),
                      "mortar probes the slope with the marine's last visual yaw");
            }
        }
        if (strcmp(k_traces[n], "oasis6_idle") == 0) {
            uint32_t alike = 0;
            for (t = 0; t < tf.frame_count; ++t) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], 5);
                const ow_trace_unit *a = frame_unit(&sf.frames[t], 5);
                if (o && a && !memcmp(o->pos, a->pos, sizeof o->pos) &&
                    o->hp == a->hp && o->state_flags == a->state_flags)
                    ++alike;
            }
            CHECK(ow_game_sim_const(game)->actor_radius[1] == 494,
                  "the mortar bound comes from the attached model");
            for (t = 0; t < tf.frame_count; ++t) {
                int32_t key;
                for (key = 6; key <= 8; key += 2) {
                    const ow_trace_unit *o = frame_unit(&tf.frames[t], key);
                    const ow_trace_unit *a = frame_unit(&sf.frames[t], key);
                    CHECK(o && a && o->hp == a->hp && o->state_flags == a->state_flags &&
                          !memcmp(o->pos, a->pos, sizeof o->pos),
                          "laborers retain their route across both LOD transitions");
                }
            }
            CHECK(tf.frame_count == 901u && rep.matched && rep.first_div_tick == -1,
                  "oasis6 matches player, triggers and squads through mortar retreat and death");
            CHECK(rep.load_rng == 1 && rep.load_draws == 326u, "oasis6 load draws");
            CHECK(tf.frame_count == 901u && alike == tf.frame_count,
                  "oasis6 hopper squad matches position, health and flags throughout");
            CHECK(lod_differ == 0u, "all oasis6 visual attachments agree throughout");
        }
        if (lod_differ == 0u)
            exact_lod_traces++;
        printf("  %s: materialized alike on all but %u unit-ticks\n", k_traces[n], (unsigned)lod_differ);

        for (u = 0u; u < mis->unit_count && u < OW_MIS_MAX_UNITS; u++) {
            const ow_mis_unit *mu = &mis->units[u];
            uint8_t cmd = (mu->order_count > 0u) ? mu->orders[0].command : 5u;
            const ow_trace_unit *first = NULL;
            uint32_t t0 = 0u, cnt = 0u, ok = 0u, cur_order = 0u;
            int32_t miss = -1;
            if (!ow_ua_hydran_class((int32_t)mu->type_id, NULL, NULL))
                continue;
            if (cmd != 5u && cmd != 6u && cmd != 10u)
                continue;
            for (t = 0u; t < tf.frame_count; t++) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], (int32_t)u);
                if (o != NULL && (o->state_flags & 4u)) {
                    first = o;
                    t0 = t;
                    break;
                }
            }
            if (first == NULL)
                continue;
            for (t = 0u; t < t0; t++) {
                uint32_t k;
                for (k = 0u; k < tf.frames[t].trig_count; k++)
                    cur_order = order_after_trigger(mu, tf.frames[t].trigs[k], cur_order);
            }
            for (t = t0; t < tf.frame_count; t++) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], (int32_t)u);
                const ow_trace_unit *s = (t < sf.frame_count) ? frame_unit(&sf.frames[t], (int32_t)u) : NULL;
                uint32_t k;
                uint8_t c;
                int om, sm;
                if (o == NULL)
                    break;
                for (k = 0u; k < tf.frames[t].trig_count; k++)
                    cur_order = order_after_trigger(mu, tf.frames[t].trigs[k], cur_order);
                c = (mu->order_count > 0u) ? mu->orders[cur_order].command : 5u;
                if (c != 5u && c != 6u && c != 10u)
                    break; /* a trigger gave it an order that moves */
                om = (o->state_flags & 4u) ? 1 : 0;
                sm = (s != NULL && (s->state_flags & 4u)) ? 1 : 0;
                if (om != sm)
                    break; /* materialized differently from here on */
                if (!om)
                    continue;
                if (o->pos[0] != first->pos[0] || o->pos[1] != first->pos[1])
                    break; /* the original moves it */
                cnt++;
                if (s->pos[0] == o->pos[0] && s->pos[1] == o->pos[1] && s->pos[2] == o->pos[2])
                    ok++;
                else if (miss < 0)
                    miss = (int32_t)t;
            }
            if (cnt == 0u)
                continue;
            squads++;
            ticks += cnt;
            matched += ok;
            if (ok == cnt)
                perfect++;
            else
                printf("  %s unit %u (type %d): %u of %u ticks, first miss at %d\n", k_traces[n],
                       (unsigned)u, (int)mu->type_id, (unsigned)ok, (unsigned)cnt, (int)miss);
        }
        /* Squads materialized from tick 0 on the orders whose rules are
         * ported (ow_ua_runs_rules): the ticks they match the
         * original from the start, while both games materialize them alike
         * and the recorded triggers keep them on those orders */
        for (u = 0u; u < mis->unit_count && u < OW_MIS_MAX_UNITS; u++) {
            const ow_mis_unit *mu = &mis->units[u];
            const ow_trace_unit *o0 = (tf.frame_count > 0u) ? frame_unit(&tf.frames[0], (int32_t)u) : NULL;
            uint32_t n_ok = 0u, cur_order = 0u;
            int stopped = 0, left = 0, walked = 0;
            if ((mu->flags & 0x20u) != 0u || o0 == NULL || (o0->state_flags & 4u) == 0u)
                continue; /* not the player's unit, whose squad is its squadmates */
            for (t = 0u; t < tf.frame_count && t < sf.frame_count; t++) {
                const ow_trace_unit *o = frame_unit(&tf.frames[t], (int32_t)u);
                const ow_trace_unit *s = frame_unit(&sf.frames[t], (int32_t)u);
                uint32_t k;
                for (k = 0u; k < tf.frames[t].trig_count; k++)
                    cur_order = order_after_trigger(mu, tf.frames[t].trigs[k], cur_order);
                if (!ow_ua_runs_rules(mu->type_id)) {
                    left = 1;
                    break;
                }
                if (o == NULL || s == NULL || ((o->state_flags ^ s->state_flags) & 4u) != 0u)
                    break;
                if ((o->state_flags & 4u) == 0u)
                    continue;
                if (o->pos[0] != s->pos[0] || o->pos[1] != s->pos[1] || o->pos[2] != s->pos[2]) {
                    stopped = 1;
                    break;
                }
                if (o->pos[0] != o0->pos[0] || o->pos[1] != o0->pos[1])
                    walked = 1;
                n_ok++;
            }
            if (!walked && !stopped)
                continue; /* the standing squads are counted above */
            patrols++;
            patrol_ticks += n_ok;
            if (!stopped && !left && t == tf.frame_count)
                patrols_whole++;
            printf("  %s unit %u (type %d), moving on ported orders: %u ticks alike%s\n",
                   k_traces[n], (unsigned)u, (int)mu->type_id, (unsigned)n_ok,
                   (!stopped && !left && t == tf.frame_count) ? " (the whole recording)"
                   : left ? " (until an order not ported yet)"
                   : stopped ? "" : " (until materialized differently)");
        }
        ow_trace_file_free(&sf);
        ow_trace_file_free(&tf);
    }
    ow_game_destroy(game);
    (void)remove(dump);
    printf("  moving on ported orders: %d squads from tick 0, %d alike for the whole recording, "
           "%u ticks alike\n", patrols, patrols_whole, (unsigned)patrol_ticks);
    CHECK(patrols >= 24, "at least 24 squads move on ported orders from tick 0");
    CHECK(patrols_whole >= 18, "eighteen of them match the original for the whole recording");
    CHECK(patrol_ticks >= 14694u, "they match the original for at least 14,694 ticks");
    printf("  standing Hydran squads: %d of %d match on every tick (%u of %u squad-ticks); "
           "%d of %u recordings materialized alike throughout\n",
           perfect, squads, (unsigned)matched, (unsigned)ticks, exact_lod_traces,
           (unsigned)TRACE_COUNT);
    CHECK(squads >= 40 && ticks > 20000u, "the recordings have standing Hydran squads");
    CHECK(perfect == squads && matched == ticks, "all standing squads match on every eligible tick");
    CHECK(exact_lod_traces == (int)TRACE_COUNT, "all recordings materialize alike throughout");
#endif
}

int main(void)
{
    test_owner_bytes();
    test_out_of_visuals();
    test_placement();
    test_mis_angles();
    test_inherited_angles();
    test_marine_escort();
    test_escort_sight();
    test_escort_rifles();
    test_defender_hits();
    test_turret_and_flyer();
    test_abstract_impact();
    test_flyer_death();
    test_what_they_leave();
    test_squad_ends();
    test_squad_hits();
    test_squad_returns();
    test_actor_bound();
    test_waypoint_history();
    test_marine_hold();
    test_ground_member_floor();
    test_member_orders();
    test_route_members();
    test_flight_steering();
    test_glider_pursuit();
    test_who_burns();
    test_missile_hold();
    test_lod_select();
    test_traces_lod();
    test_traces_standing();
    printf("test_unit_actors: %d passed, %d failed\n", g_pass, g_fail);
    return (g_fail == 0) ? 0 : 1;
}
