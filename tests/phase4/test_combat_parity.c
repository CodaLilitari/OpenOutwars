/* OpenOutwars Stage 2 Track 1/5: Comprehensive Phase 2 Combat Parity Test Suite.
 *
 * Covers:
 *   1. All 40 weapons (0..19 player + 20..39 enemy/turret verbatim 0x529364)
 *   2. All 5 marine suits, exact model ID formula (0x473325), per-suit loadouts
 *   3. Exact armor absorption, heavy hits, Anti-Jump (-4), Outball (-3), respawns
 *   4. Suit movement, jetpack drain/recharge, Effect 12, glider/stall/updraft, fall damage
 *   5. Weapons firing, cooldowns, Pulse regen, weapon switching, bouncing grenades,
 *      homing missiles, 5-salvo Swarm, Cluster split, Prox/Remote mines, Napalm burn
 *      pools, audio & FX ring buffers (how each weapon's shots fly and burst:
 *      test_projectiles.c)
 *   6. Authentic pickups (2500..2550 ammo, 2600 health, 2610 armor, 2630 cloak, 2640 shield)
 *   7. All 6 MP rulesets (FFA, Assassin, Smear-the-Cyborg, Team War, CTF, Battlesuit Rugby)
 *   8. Bit-exact determinism & OW_SIM_PHYSICS_LEGACY backward compatibility
 */

#include "standalone/ow_ai.h"
#include "standalone/ow_body_core.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_unit_setup.h"

#include "../phase3/ow_test.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------
 * Synthetic Mission & Flat Ground Helpers (zero external assets required)
 * --------------------------------------------------------------------------- */

static void build_test_mission(ow_mis_mission *mis, int multiplayer, int game_type, int suit)
{
    int i;
    memset(mis, 0, sizeof(*mis));
    snprintf(mis->version, sizeof(mis->version), "Mission Builder v1.9");
    snprintf(mis->title, sizeof(mis->title), "Combat Parity Arena");
    mis->is_v19      = 1;
    mis->multiplayer = multiplayer;
    mis->max_players = 8;
    mis->game_type   = game_type;
    mis->game_options = 0x1Fu;
    mis->tech_level  = 4;
    mis->suit        = suit;
    /* Heavy L=Rocket(0), Heavy R=Frag(1), Mine L=Timed(0), Mine R=Remote(2), Rifle=Auto(0) */
    mis->weapons[0]  = 0;
    mis->weapons[1]  = 1;
    mis->weapons[2]  = 0;
    mis->weapons[3]  = 2;
    mis->weapons[4]  = 0;

    /* Spacious bounds (-32000..+32000 file units = -1024000..+1024000 world) */
    for (i = 0; i < 6; i++) {
        mis->bounds[i].value = ((i % 2) == 0) ? 32000 : -32000;
        mis->bounds[i].type  = 0u;
    }

    /* Unit 0: Player at (0, 0, 96) facing +Y */
    mis->unit_count = 2u;
    snprintf(mis->units[0].name, sizeof(mis->units[0].name), "Vespera");
    mis->units[0].squad_size   = 1u;
    mis->units[0].type_id      = 100;
    mis->units[0].side         = 0;
    mis->units[0].world_pos[0] = 0;
    mis->units[0].world_pos[1] = 0;
    mis->units[0].world_pos[2] = 96;
    mis->units[0].flags        = 0x21u; /* active + player */

    /* Unit 1: Enemy target at (0, 1200, 96) */
    snprintf(mis->units[1].name, sizeof(mis->units[1].name), "TargetDummy");
    mis->units[1].squad_size   = 1u;
    mis->units[1].type_id      = 1020;
    mis->units[1].side         = 1;
    mis->units[1].world_pos[0] = 0;
    mis->units[1].world_pos[1] = 1200;
    mis->units[1].world_pos[2] = 96;
    mis->units[1].flags        = 0x01u;

    /* Two spawn objects (0xAF1) for MP respawn tests */
    mis->object_count = 2u;
    mis->objects[0].type_id      = 0xAF1;
    mis->objects[0].world_pos[0] = -2000;
    mis->objects[0].world_pos[1] = 0;
    mis->objects[0].world_pos[2] = 0;
    mis->objects[1].type_id      = 0xAF1;
    mis->objects[1].world_pos[0] = 2000;
    mis->objects[1].world_pos[1] = 0;
    mis->objects[1].world_pos[2] = 0;
}

/* Build a flat horizontal ramp plane at z = ground_z covering [-100000, +100000] */
static void build_flat_ramps(ow_ramps_world *rw, int32_t ground_z)
{
    int32_t xmin = -100000, xmax = 100000, ymin = -100000, ymax = 100000;
    int32_t zmin = ground_z - 500, zmax = ground_z + 500;
    uint8_t *g, *r;

    memset(rw, 0, sizeof(*rw));
    rw->loaded      = 1;
    rw->group_count = 1u;
    rw->ramp_count  = 1u;

    /* Group 0 (32B): xmin, ymin, zmin, xmax, ymax, zmax, start_ramp=0, count=1 */
    g = rw->groups;
    memcpy(g + 0,  &xmin, 4);
    memcpy(g + 4,  &ymin, 4);
    memcpy(g + 8,  &zmin, 4);
    memcpy(g + 12, &xmax, 4);
    memcpy(g + 16, &ymax, 4);
    memcpy(g + 20, &zmax, 4);
    {
        int32_t start = 0, cnt = 1;
        memcpy(g + 24, &start, 4);
        memcpy(g + 28, &cnt, 4);
    }

    /* Ramp 0 (40B): flat plane z = ground_z -> nx=0, ny=0, nz=4096, d = -ground_z*4096?
     * Let's match ow_ramps_ground_at exact layout in ow_formats.c! */
    r = rw->ramps;
    memcpy(r + 0,  &xmin, 4);
    memcpy(r + 4,  &ymin, 4);
    memcpy(r + 8,  &xmax, 4);
    memcpy(r + 12, &ymax, 4);
    /* Flat surface: z00, z10, z01, z11 or plane A,B,C,D. Let's check with ow_ramps_ground_at! */
    memcpy(r + 16, &ground_z, 4);
    memcpy(r + 20, &ground_z, 4);
    {
        float fz = (float)ground_z;
        float zero = 0.0f;
        memcpy(r + 24, &zero, 4);
        memcpy(r + 28, &zero, 4);
        memcpy(r + 32, &fz, 4);
        memcpy(r + 36, &zero, 4);
    }
}

/* Build a flat DPC heightfield (1 cell covering [-65536..+65536] at Z = ground_z) */
static void build_flat_dpc(ow_dpc_scene *dpc, int32_t ground_z, int with_updraft)
{
    ow_dpc_heightfield *hf;
    int16_t a = 0, b = 0, c = 4096; /* normal = (0, 0, +1.0) in 4.12 fixed */
    int16_t d = (int16_t)(-ground_z);
    uint8_t *cell;

    memset(dpc, 0, sizeof(*dpc));
    dpc->root_shift        = 5u;
    dpc->heightfield_count = 1u;
    hf                     = &dpc->heightfields[0];
    hf->node_shift         = 5;
    hf->root_shift         = 5;
    hf->origin[0]          = -32768;
    hf->origin[1]          = -32768;
    hf->origin[2]          = ground_z;
    hf->extent[0]          = 65536;
    hf->extent[1]          = 65536;
    hf->cell_shift_x       = 16u; /* 1 cell = 65536 wide */
    hf->sub_shift_x        = 15u;
    hf->cell_shift_y       = 16u;
    hf->sub_shift_y        = 15u;
    hf->flags              = 0u;
    hf->cols               = 1u;
    hf->rows               = 1u;
    hf->stride             = 20u;
    hf->cells_bytes        = 20u;
    hf->cells              = (uint8_t *)calloc(1u, 20u);
    OW_ASSERT(hf->cells != NULL);

    /* Cell layout (20B, matching hf_test_layer in ow_formats.c:1443-1472):
     *   +0..5: tri0 normal (nx,ny,nz int16), +6..7: tri0 flags (bit 0 = valid)
     *   +8..13: tri1 normal (nx,ny,nz int16), +14..15: tri1 flags (bit 0 = valid)
     *   +16..17: tri0 d (int16), +18..19: tri1 d (int16) */
    cell = hf->cells;
    {
        uint16_t valid_flag = 1u;
        memcpy(cell + 0,  &a, 2); memcpy(cell + 2,  &b, 2); memcpy(cell + 4,  &c, 2); memcpy(cell + 6,  &valid_flag, 2);
        memcpy(cell + 8,  &a, 2); memcpy(cell + 10, &b, 2); memcpy(cell + 12, &c, 2); memcpy(cell + 14, &valid_flag, 2);
        memcpy(cell + 16, &d, 2); memcpy(cell + 18, &d, 2);
    }

    if (with_updraft) {
        /* Convex box volume [-1000..1000, -1000..1000, 0..4000] with special_id OW_VOL_UPDRAFT */
        ow_dpc_volume *v = &dpc->volumes[0];
        dpc->volume_count = 1u;
        v->special_id  = OW_VOL_UPDRAFT;
        v->instance    = 0u;
        v->plane_count = 6u;
        v->origin[0]   = 0; v->origin[1] = 0; v->origin[2] = 1000;
        /* ow_dpc_volume_contains tests: ((n . (world_pos - origin)) >> 12) + d > 0.
         * Inward normals for box [-1000..+1000, -1000..+1000, 0..+4000] around (0,0,1000): */
        v->planes[0][0] = -4096; v->planes[0][1] = 0;     v->planes[0][2] = 0;     v->planes[0][3] = 1000;
        v->planes[1][0] =  4096; v->planes[1][1] = 0;     v->planes[1][2] = 0;     v->planes[1][3] = 1000;
        v->planes[2][0] = 0;     v->planes[2][1] = -4096; v->planes[2][2] = 0;     v->planes[2][3] = 1000;
        v->planes[3][0] = 0;     v->planes[3][1] =  4096; v->planes[3][2] = 0;     v->planes[3][3] = 1000;
        v->planes[4][0] = 0;     v->planes[4][1] = 0;     v->planes[4][2] = -4096; v->planes[4][3] = 3000;
        v->planes[5][0] = 0;     v->planes[5][1] = 0;     v->planes[5][2] =  4096; v->planes[5][3] = 1000;
        {
            int32_t probe[3] = { 0, 0, 1000 };
            OW_ASSERT_EQ_INT(ow_dpc_volume_contains(v, probe), 1);
        }
    }
}

static void setup_remote_player(ow_sim *sim, int slot, int suit_cls, int team,
                                int32_t x, int32_t y, int32_t z, float yaw_deg)
{
    ow_combat_apply_suit_loadout(sim, slot, suit_cls, 0, sim->mission.weapons);
    sim->players[slot].active      = 1;
    sim->players[slot].alive       = 1;
    sim->players[slot].pos[0]      = x;
    sim->players[slot].pos[1]      = y;
    sim->players[slot].pos[2]      = z;
    sim->players[slot].yaw_deg     = yaw_deg;
    sim->players[slot].pitch_deg   = 0.0f;
    sim->players[slot].combat.team = team;
    if (slot == sim->local_player_slot) {
        ow_sim_sync_slot_to_local_player(sim);
    }
}

/* One shot of the local player's (slot 0) from there along those angles */
static int shoot(ow_sim *sim, int weapon, int32_t x, int32_t y, int32_t z, int pitch, int yaw,
                 int aim_at_player)
{
    ow_combat_shot shot = {0};
    shot.weapon     = weapon;
    shot.owner_unit = -1;
    shot.from[0]    = x;
    shot.from[1]    = y;
    shot.from[2]    = z;
    shot.ang[0]     = (int16_t)pitch;
    shot.ang[2]     = (int16_t)yaw;
    if (aim_at_player >= 0) {
        shot.aim.kind  = OW_AIM_PLAYER;
        shot.aim.index = aim_at_player;
    }
    return ow_combat_launch(sim, &shot);
}

#define DOWN 1024 /* a quarter turn, in 4096ths */
#define EAST 1024

static int shots_of(const ow_sim *sim, int weapon)
{
    int i, n = 0;
    for (i = 0; i < (int)OW_SIM_MAX_PROJECTILES; i++)
        n += sim->projectiles[i].active && sim->projectiles[i].weapon_id == weapon;
    return n;
}

/* ---------------------------------------------------------------------------
 * Test 1: 40-Weapon Table & 5-Suit Table Verbatim Retail Parity
 * --------------------------------------------------------------------------- */

static void test_weapons_and_suits_tables(void)
{
    int i;

    /* Out-of-range guards */
    OW_ASSERT(ow_weapon_get(-1) == NULL);
    OW_ASSERT(ow_weapon_get(40) == NULL);
    OW_ASSERT(ow_suit_get(-1) == NULL);
    OW_ASSERT(ow_suit_get(5) == NULL);

    /* All 40 weapons valid with non-empty labels, positive speed/ttl and exact
     * IDs. Labels are OpenOutwars' own; the game's names are read from
     * owres.dll at run time by string ID (name_res_id), so this test holds IDs
     * only. test_owres_spt_hud checks the IDs against a real owres.dll. */
    {
        static const uint16_t k_name_res_ids[20] = {
            1301u, 120u, 101u, 102u, 122u, 100u, 110u, 111u, 111u, 112u,
            104u,  106u, 107u, 105u, 0u,   0u,   121u, 123u, 103u, 25u
        };
        /* Weapons that show the game's name and have no project label of their own */
        static const int k_neutral_label_ids[14] = { 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 13, 16, 18 };
        int with_res_id = 0;
        int k;
        for (i = 0; i < (int)OW_COMBAT_WEAPON_COUNT; i++) {
            const ow_weapon_spec *w = ow_weapon_get(i);
            OW_ASSERT(w != NULL);
            OW_ASSERT_EQ_INT(w->id, i);
            OW_ASSERT(w->name != NULL && w->name[0] != '\0');
            OW_ASSERT(w->cooldown_ticks > 0);
            OW_ASSERT(w->max_ammo > 0);
            OW_ASSERT(w->speed > 0);
            OW_ASSERT(w->ttl_ticks > 0);
            OW_ASSERT_EQ_INT((int)w->name_res_id, i < 20 ? (int)k_name_res_ids[i] : 0);
            if (w->name_res_id != 0u) {
                with_res_id++;
            }
        }
        OW_ASSERT_EQ_INT(with_res_id, 18);
        for (k = 0; k < 14; k++) {
            char expect[16];
            snprintf(expect, sizeof(expect), "Weapon %d", k_neutral_label_ids[k]);
            OW_ASSERT_STREQ(ow_weapon_get(k_neutral_label_ids[k])->name, expect);
        }
    }

    /* Spot-check exact retail 0x529364 values across player & enemy weapons */
    {
        const ow_weapon_spec *w;
        w = ow_weapon_get(OW_WEAP_PULSE_RIFLE);
        OW_ASSERT_EQ_INT(w->raw_damage, 3);
        OW_ASSERT_EQ_INT(w->min_damage, 1);
        OW_ASSERT_EQ_INT(w->regen_ticks, 30);
        OW_ASSERT_EQ_INT(w->cooldown_ticks, 15);
        OW_ASSERT_EQ_INT(w->max_ammo, 12);
        OW_ASSERT_EQ_INT(w->range, 11200);
        OW_ASSERT_EQ_INT(w->speed, 8000);

        w = ow_weapon_get(OW_WEAP_FRAG_GRENADE);
        OW_ASSERT_EQ_INT(w->raw_damage, 12);
        OW_ASSERT_EQ_INT(w->min_damage, 6);
        OW_ASSERT_EQ_INT(w->reach, 96);
        OW_ASSERT_EQ_INT(w->blast, 224);
        OW_ASSERT_EQ_INT(w->speed, 3200);

        w = ow_weapon_get(OW_WEAP_TIMED_MINE);
        OW_ASSERT_EQ_INT(w->raw_damage, 50);
        OW_ASSERT_EQ_INT(w->min_damage, 40);
        OW_ASSERT_EQ_INT(w->reach, 640);
        OW_ASSERT_EQ_INT(w->blast, 1600);
        OW_ASSERT_EQ_INT(w->ttl_ticks, 601);

        w = ow_weapon_get(OW_WEAP_PROX_MINE);
        OW_ASSERT_EQ_INT(w->raw_damage, 25);
        OW_ASSERT_EQ_INT(w->min_damage, 12);
        OW_ASSERT_EQ_INT(w->reach, 192);
        OW_ASSERT_EQ_INT(w->ttl_ticks, 3601);

        w = ow_weapon_get(OW_WEAP_REMOTE_MINE);
        OW_ASSERT_EQ_INT(w->raw_damage, 40);
        OW_ASSERT_EQ_INT(w->min_damage, 25);
        OW_ASSERT_EQ_INT(w->reach, 320);
        OW_ASSERT_EQ_INT(w->blast, 800);
        OW_ASSERT_EQ_INT(w->ttl_ticks, 2401);

        w = ow_weapon_get(OW_WEAP_SWARM_MISSILE);
        OW_ASSERT_EQ_INT(w->raw_damage, 5);
        OW_ASSERT_EQ_INT(w->min_damage, 3);
        OW_ASSERT_EQ_INT(w->max_ammo, 25);

        w = ow_weapon_get(OW_WEAP_PLASMA_CANNON);
        OW_ASSERT_EQ_INT(w->raw_damage, 12);
        OW_ASSERT_EQ_INT(w->min_damage, 12);
        OW_ASSERT_EQ_INT(w->speed, 12800);

        w = ow_weapon_get(OW_WEAP_NAPALM_GRENADE);
        OW_ASSERT_EQ_INT(w->raw_damage, 4);
        OW_ASSERT_EQ_INT(w->min_damage, 1);
        OW_ASSERT_EQ_INT(w->reach, 96);
        OW_ASSERT_EQ_INT(w->blast, 192);

        w = ow_weapon_get(OW_WEAP_OUTBALL);
        OW_ASSERT_EQ_INT(w->raw_damage, OW_DMG_MODE_OUTBALL);

        /* Enemy weapons 20, 28, 32, 35, 39 */
        OW_ASSERT_EQ_INT(ow_weapon_get(20)->raw_damage, 2);
        OW_ASSERT_EQ_INT(ow_weapon_get(28)->raw_damage, 60);
        OW_ASSERT_EQ_INT(ow_weapon_get(28)->min_damage, 45);
        OW_ASSERT_EQ_INT(ow_weapon_get(32)->raw_damage, 24);
        OW_ASSERT_EQ_INT(ow_weapon_get(35)->raw_damage, 30);
        OW_ASSERT_EQ_INT(ow_weapon_get(39)->raw_damage, 4);
    }

    /* All 5 Marine suits & exact model ID formula (0x473325) */
    {
        static const int32_t exp_armor[5]  = { 22, 28, 40, 35, 22 };
        static const int32_t exp_fuel[5]   = { 0, 340, 300, 280, 250 };
        static const int32_t exp_run[5]    = { 0x410, 0x410, 0x360, 0x2A0, 0x310 };
        static const int32_t exp_sig[5]    = { 100, 200, 400, 300, 400 };
        static const int32_t exp_male[5]   = { 100, 100, 200, 300, 400 };
        static const int32_t exp_female[5] = { 150, 150, 250, 350, 450 };

        for (i = 0; i < 5; i++) {
            const ow_suit_spec *s = ow_suit_get(i);
            OW_ASSERT(s != NULL);
            OW_ASSERT_EQ_INT(s->suit_class, i);
            OW_ASSERT_EQ_INT(s->max_hp, 50);
            OW_ASSERT_EQ_INT(s->max_armor, exp_armor[i]);
            OW_ASSERT_EQ_INT(s->max_fuel, exp_fuel[i]);
            OW_ASSERT_EQ_INT(s->run_speed, exp_run[i]);
            OW_ASSERT_EQ_INT(s->walk_speed, 0x90);
            OW_ASSERT_EQ_INT(s->strafe_speed, 0x120);
            OW_ASSERT_EQ_INT(s->radar_sig, exp_sig[i]);
            OW_ASSERT_EQ_INT(s->model_id_male, exp_male[i]);
            OW_ASSERT_EQ_INT(s->model_id_female, exp_female[i]);
            OW_ASSERT_EQ_INT(ow_suit_model_id(i, 0), exp_male[i]);
            OW_ASSERT_EQ_INT(ow_suit_model_id(i, 1), exp_female[i]);
            OW_ASSERT_EQ_INT(s->has_jets, (i == 0) ? 0 : 1);
        }
    }

    /* Per-suit weapon loadout slots (0x47351B..0x4736C4) */
    {
        ow_mis_mission mis;
        ow_sim sim;
        static const int32_t w5[5] = { 0, 2, 1, 2, 3 }; /* Rocket, Guided, Prox, Remote, Plasma */

        build_test_mission(&mis, 0, 0, OW_SUIT_INFANTRY);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "loadout", &mis, NULL, NULL, 1u), 0);

        /* Infantry: slots 0(Pulse), 1(Plasma), 4(Prox); 2,3,5 empty */
        ow_combat_apply_suit_loadout(&sim, 0, OW_SUIT_INFANTRY, 0, w5);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[0], OW_WEAP_PULSE_RIFLE);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[1], OW_WEAP_PLASMA_CANNON);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[2], -1);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[3], -1);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[4], OW_WEAP_PROX_MINE);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[5], -1);

        /* Combat: adds heavy left in slot 2 */
        ow_combat_apply_suit_loadout(&sim, 0, OW_SUIT_COMBAT, 1, w5);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[2], OW_WEAP_ROCKET_POD);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[3], -1);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[5], -1);

        /* Assault / Dreadnaut: all 6 slots populated */
        ow_combat_apply_suit_loadout(&sim, 0, OW_SUIT_ASSAULT, 0, w5);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[2], OW_WEAP_ROCKET_POD);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[3], OW_WEAP_GUIDED_MISSILE);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[4], OW_WEAP_PROX_MINE);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ids[5], OW_WEAP_REMOTE_MINE);

        ow_sim_destroy(&sim);
    }
}

/* ---------------------------------------------------------------------------
 * Test 2: Exact Armor Absorption, Heavy Knockback, Disruptor (-4) & Respawns
 * --------------------------------------------------------------------------- */

static void test_armor_absorption_and_respawns(void)
{
    ow_mis_mission mis;
    ow_sim sim;
    int eff;

    build_test_mission(&mis, 0, 0, OW_SUIT_COMBAT); /* HP 50, Armor 40 */
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "armor_test", &mis, NULL, NULL, 7u), 0);

    OW_ASSERT_EQ_INT(sim.player.hp, 50);
    OW_ASSERT_EQ_INT(sim.player.armor, 40);

    /* Case A: Auto-Rifle (raw=2, min=1) vs Armor 40 -> loss=(2+3)/5=1, eff=max(1,2-40)=1 */
    /* Small hit with one impact, followed by the three spark offsets. */
    sim.rng_state = 0x343cae96u;
    eff = ow_combat_apply_player_hit(&sim, 0, 2, 1, -1, 0.0f, 1.0f, 0.0f);
    OW_ASSERT_EQ_INT(eff, 1);
    OW_ASSERT_EQ_INT(sim.player.hp, 49);
    OW_ASSERT_EQ_INT(sim.player.armor, 39);
    OW_ASSERT(sim.rng_state == 0x6682fa6eu);

    /* Case B: Plasma Cannon (raw=12, min=12 full AP) -> loss=(12+3)/5=3, eff=max(12,12-39)=12 */
    eff = ow_combat_apply_player_hit(&sim, 0, 12, 12, -1, 0.0f, 1.0f, 0.0f);
    OW_ASSERT_EQ_INT(eff, 12);
    OW_ASSERT_EQ_INT(sim.player.hp, 37);
    OW_ASSERT_EQ_INT(sim.player.armor, 36);

    /* Case C: Heavy hit (raw=65, min=25) -> loss=(65+3)/5=13, eff=max(25,65-36)=29 >= 25 -> vz += 0x230! */
    sim.player.vel[2] = 0.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    eff = ow_combat_apply_player_hit(&sim, 0, 65, 25, -1, 1.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(eff, 29);
    OW_ASSERT_EQ_INT(sim.player.hp, 8);
    OW_ASSERT_EQ_INT(sim.player.armor, 23);
    OW_ASSERT(fabsf(sim.player.vel[2] - (float)OW_COMBAT_HEAVY_HIT_VZ) < 0.5f);

    /* Case D: Anti-Jump disruptor (-4) sets burn_ticks = 0x3C and drains jet fuel (dt << 2) */
    {
        int32_t fuel_before = sim.player.jet_fuel;
        eff = ow_combat_apply_player_hit(&sim, 0, OW_DMG_MODE_ANTI_JUMP, 0, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(eff, 0);
        OW_ASSERT_EQ_INT(sim.player.combat.anti_jump_burn_ticks, OW_COMBAT_ANTI_JUMP_TICKS);
        ow_sim_step(&sim, 33u); /* 2 ticks -> drains 2<<2 = 8 fuel */
        OW_ASSERT(sim.player.jet_fuel < fuel_before);
        OW_ASSERT_EQ_INT(sim.player.combat.anti_jump_burn_ticks, OW_COMBAT_ANTI_JUMP_TICKS - 2);
    }

    /* Case E: SP lethal hit sets 500-tick death timer, fails mission when timer expires */
    eff = ow_combat_apply_player_hit(&sim, 0, 50, 40, -1, 0.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(eff, 40);
    OW_ASSERT_EQ_INT(sim.player.hp, 8 - 40); /* it goes below 0 and stays there (0x471EE2) */
    OW_ASSERT_EQ_INT(sim.player.combat.respawn_ticks, OW_COMBAT_SP_RESPAWN_TICKS);
    {
        int f;
        for (f = 0; f < 260; f++) ow_sim_step(&sim, 33u); /* 520 ticks > 500 */
    }
    OW_ASSERT_EQ_INT(sim.mission_result, OW_MISSION_PLAYER_DEAD);
    ow_sim_destroy(&sim);

    /* Case F: MP lethal hit sets 10t + 2000ms timer, auto-respawns cleanly after wait */
    build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_SCOUT);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_respawn", &mis, NULL, NULL, 8u), 0);
    (void)ow_combat_apply_player_hit(&sim, 0, 100, 100, -1, 0.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(sim.player.hp, 50 - 100);
    OW_ASSERT_EQ_INT(sim.player.combat.respawn_ticks, OW_COMBAT_MP_RESPAWN_TICKS);
    OW_ASSERT_EQ_INT(sim.player.combat.respawn_wait_ms, OW_COMBAT_MP_RESPAWN_WAIT_MS);
    {
        int f;
        for (f = 0; f < 80; f++) ow_sim_step(&sim, 33u); /* ~2640ms > 10t + 2000ms */
    }
    OW_ASSERT_EQ_INT(sim.player.hp, 50);
    OW_ASSERT_EQ_INT(sim.player.armor, 28);
    OW_ASSERT_EQ_INT(sim.players[0].alive, 1);
    ow_sim_destroy(&sim);
}

/* ---------------------------------------------------------------------------
 * Test 3: Jetpack, Effect 12, Glider/Stall/Updraft, and Fall Damage
 * --------------------------------------------------------------------------- */

static void test_jetpack_glider_and_fall_damage(void)
{
    ow_mis_mission mis;
    ow_dpc_scene dpc;
    ow_sim sim;
    ow_sim_input in;
    int f;

    /* 1. Jetpack drain, grounded vs airborne recharge, Effect 12 disable */
    build_test_mission(&mis, 0, 0, OW_SUIT_SCOUT); /* fuel=340 */
    build_flat_dpc(&dpc, 0, 1); /* flat ground at Z=0 + updraft volume 0x164C */
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "flight_test", &mis, &dpc, NULL, 11u), 0);

    OW_ASSERT_EQ_INT(sim.player.jet_fuel, 340);
    memset(&in, 0, sizeof(in));
    in.actions = OW_SIM_ACT_JUMP;
    ow_sim_set_input(&sim, &in);
    for (f = 0; f < 15; f++) ow_sim_step(&sim, 33u); /* 30 ticks thrust */
    OW_ASSERT(sim.player.jet_fuel < 340);
    OW_ASSERT(sim.player.pos[2] > 300);
    OW_ASSERT_EQ_INT(sim.player.grounded, 0);

    /* Release jets while airborne -> slow recharge (every 8th tick) */
    {
        int32_t fuel_air_start = sim.player.jet_fuel;
        in.actions = 0u;
        ow_sim_set_input(&sim, &in);
        for (f = 0; f < 8; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT(sim.player.jet_fuel >= fuel_air_start);
        OW_ASSERT(sim.player.jet_fuel <= fuel_air_start + 4);
    }

    /* Effect 12 disables jets and zeroes fuel */
    sim.active_effects |= OW_EFF_JETS_DISABLED;
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.jets_enabled, 0);
    OW_ASSERT_EQ_INT(sim.player.jet_fuel, 0);

    /* 2. The wings. In this mission nobody has any. */
    ow_sim_reset(&sim, 11u);
    sim.player.pos[2] = 2500;
    sim.player.grounded = 0;
    ow_sim_sync_local_player_to_slot(&sim);
    memset(&in, 0, sizeof(in));
    in.actions = OW_SIM_ACT_GLIDER;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.glider_active, 0);
    ow_sim_destroy(&sim);

    /* In one that begins on them the key folds them, in any suit, but not while
     * he looks steeply up or down (842 of 4096, and 800 is the most). */
    build_test_mission(&mis, 0, 0, OW_SUIT_INFANTRY);
    build_flat_dpc(&dpc, 0, 1);
    mis.mission_start = 2;
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "wings_test", &mis, &dpc, NULL, 11u), 0);
    OW_ASSERT_EQ_INT(sim.player.combat.glider_active, 1);
    sim.player.pos[2] = 15000;
    sim.player.pitch_deg = 74.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    in.actions = OW_SIM_ACT_GLIDER;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.glider_active, 1);
    for (f = 0; f < 2; f++) { /* and out again */
        in.actions = 0u;
        ow_sim_set_input(&sim, &in);
        ow_sim_step(&sim, 33u);
        sim.player.pitch_deg = 0.0f;
        ow_sim_sync_local_player_to_slot(&sim);
        in.actions = OW_SIM_ACT_GLIDER;
        ow_sim_set_input(&sim, &in);
        ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.player.combat.glider_active, f);
        OW_ASSERT_EQ_INT(sim.camera.height[1], f ? 256 : 192);
        ow_sim_step(&sim, 33u); /* still down */
        OW_ASSERT_EQ_INT(sim.player.combat.glider_active, f);
    }

    /* 3. Dive accel, climb stall warning/stall, dive recovery, updraft */

    /* Dive (pitch = -25 deg -> ow_pitch > 0x71): accelerates toward 0x8D0 (2256) */
    in.actions = 0u;
    ow_sim_set_input(&sim, &in);
    sim.player.pos[0] = 5000; /* outside updraft box */
    sim.player.pos[2] = 15000;
    sim.player.pitch_deg = -25.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    {
        float spd0 = sim.player.combat.glider_speed;
        for (f = 0; f < 15; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT(sim.player.combat.glider_speed > spd0 + 200.0f);
        OW_ASSERT(sim.player.combat.glider_speed <= (float)OW_COMBAT_GLIDER_MAX_SPEED + 0.1f);
    }

    /* Steep climb (pitch = +25 deg -> ow_pitch < -0x71): bleeds speed -> stall warning (0x80) -> stall */
    sim.player.pos[0] = 5000;
    sim.player.pos[2] = 15000;
    sim.player.pitch_deg = 25.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    {
        int saw_stall_warn = 0;
        ow_sim_audio_event aevs[64];
        for (f = 0; f < 180; f++) {
            uint32_t n, k;
            ow_sim_step(&sim, 33u);
            n = ow_sim_drain_audio_events(&sim, aevs, 64u);
            for (k = 0u; k < n; k++) {
                if (aevs[k].op == OW_SOUND_BEGINS && aevs[k].sfx_id == 0x80) {
                    saw_stall_warn = 1;
                }
            }
            if (sim.player.combat.glider_stalled) break;
        }
        OW_ASSERT_EQ_INT(sim.player.combat.glider_stalled, 1);
        OW_ASSERT_EQ_INT(saw_stall_warn, 1);
    }

    /* Dive recovery (> 0x230 = 560) clears stall flag */
    sim.player.pitch_deg = -30.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    for (f = 0; f < 25; f++) ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.glider_stalled, 0);
    OW_ASSERT(sim.player.combat.glider_speed > (float)OW_COMBAT_GLIDER_RECOVER_SPD);

    /* Updraft volume (0x164C) at (0,0,1000) lifts glider (0x42F8E0 approach toward air_speed) */
    sim.player.pos[0] = 0;
    sim.player.pos[1] = 0;
    sim.player.pos[2] = 1000;
    sim.player.pitch_deg = 0.0f;
    ow_sim_sync_local_player_to_slot(&sim);
    for (f = 0; f < 3; f++) ow_sim_step(&sim, 33u);
    OW_ASSERT(sim.player.vel[2] > 200.0f);

    /* 4. Fall damage: drop from high altitude so air_frames > 7 && vz < -0x5E0 -> HP drops & SFX 0x49 */
    ow_sim_destroy(&sim);
    build_test_mission(&mis, 0, 0, OW_SUIT_SCOUT);
    build_flat_dpc(&dpc, 0, 1);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "fall_test", &mis, &dpc, NULL, 11u), 0);
    sim.player.pos[0] = 5000; /* outside updraft */
    sim.player.pos[1] = 0;
    sim.player.pos[2] = 3500;
    sim.player.vel[2] = 0.0f;
    sim.player.grounded = 0;
    sim.player.armor = 0; /* zero armor so full raw fall damage is directly observable */
    ow_sim_sync_local_player_to_slot(&sim);
    {
        int saw_fall_sfx = 0;
        ow_sim_audio_event aevs[64];
        memset(&in, 0, sizeof(in));
        ow_sim_set_input(&sim, &in);
        for (f = 0; f < 100; f++) {
            uint32_t n, k;
            ow_sim_step(&sim, 33u);
            n = ow_sim_drain_audio_events(&sim, aevs, 64u);
            for (k = 0u; k < n; k++) {
                if (aevs[k].op == OW_SOUND_BEGINS && aevs[k].sfx_id == 0x49) {
                    saw_fall_sfx = 1;
                }
            }
            if (sim.player.grounded) break;
        }
        OW_ASSERT_EQ_INT(sim.player.grounded, 1);
        OW_ASSERT_EQ_INT(saw_fall_sfx, 1);
        OW_ASSERT(sim.player.hp < 50);
    }

    ow_sim_destroy(&sim);
}

typedef struct bubble_rng {
    int32_t roll;
    size_t draws;
} bubble_rng;

static int32_t bubble_rand15(void *user)
{
    bubble_rng *rng = (bubble_rng *)user;
    /* The high bits must be masked. X and Z exercise both offset limits. */
    static const int32_t xyz[] = {0x20, 0x32, 0x7FFF};
    size_t i = rng->draws++;
    if (i == 0) return rng->roll;
    return i <= 3 ? xyz[i - 1] : 0;
}

static int32_t posture_rand15(void *seed)
{
    return ow_unit_rand((uint32_t *)seed);
}

static void test_player_posture_clock(void)
{
    ow_body_clock clk;
    int sex;
    ow_body_frame_clock_reset(&clk);
    for (sex = 0; sex <= 1; ++sex) {
        ow_body_state b;
        ow_body_tick_events ev;
        int32_t pos[3] = {0, 0, 3712};
        uint32_t seed = 0xc89cfba1u;
        ow_body_init_for_suit(&b, OW_SUIT_SCOUT, pos, NULL, 0);
        b.motion_female = (uint8_t)sex;
        OW_ASSERT_EQ_INT(b.posture, 24);
        ow_body_control_tick(&b, pos, NULL, 340, 0, 0, 0, 0, 0, 1,
                             &clk, NULL, NULL, posture_rand15, &seed, NULL, &ev);
        OW_ASSERT_EQ_INT(b.posture, 11);
        OW_ASSERT_EQ_INT(b.idle_limit, 0);
        seed = 0xead68e80u;
        ow_body_control_tick(&b, pos, NULL, 340, 0, 0, 0, 0, 0, 1,
                             &clk, NULL, NULL, posture_rand15, &seed, NULL, &ev);
        OW_ASSERT_EQ_INT(b.posture, 22);
        OW_ASSERT_EQ_INT(b.posture_time, -28);
        OW_ASSERT_EQ_INT(b.idle_time, 4);
        OW_ASSERT_EQ_INT(b.idle_limit, 647);
        OW_ASSERT_EQ_INT(ev.idle_voice, 0);
        OW_ASSERT(seed == 0x365612acu); /* includes the dry bubble roll */

        /* At 7200 ticks the index advances from the previous variation.
         * Slot 28 chooses a voice before the final delay only for men. */
        b.posture = 11;
        b.idle_time = 7198;
        b.fidget_index = 5;
        seed = 0xead68e80u;
        ow_body_control_tick(&b, pos, NULL, 340, 0, 0, 0, 0, 0, 1,
                             &clk, NULL, NULL, posture_rand15, &seed, NULL, &ev);
        OW_ASSERT_EQ_INT(b.posture, 28);
        OW_ASSERT_EQ_INT(b.idle_limit, sex ? 7843 : 7717);
        OW_ASSERT_EQ_INT(ev.idle_voice, 41);
        ow_body_control_tick(&b, pos, NULL, 340, 0, 0, OW_SIM_ACT_FORWARD, 0, 0, 1,
                             &clk, NULL, NULL, posture_rand15, &seed, NULL, &ev);
        OW_ASSERT_EQ_INT(b.idle_time, 0);
        OW_ASSERT_EQ_INT(b.idle_limit, 600);
        {
            const ow_body_control_context script = {.scripted = 1};
            ow_body_control_tick(&b, pos, NULL, 340, 0, 0, OW_SIM_ACT_FORWARD, 0, 0, 1,
                                 &clk, NULL, NULL, posture_rand15, &seed, &script, &ev);
            OW_ASSERT_EQ_INT(b.idle_time, 2);
        }
    }
}

/* His own jets fall silent once, when he lets go of the key. Those of whoever is
 * held, and of the others in a network game, do so in every update without them
 * (0x429BBA, 0x42AAC7; 0x42A20A, 0x42B10F). */
static void hears_jets(void *user, int slot, int begins, int32_t id, int32_t number, int32_t volume)
{
    char *text = (char *)user;
    const size_t n = strlen(text);
    (void)slot; (void)volume;
    if (id == 0x52) snprintf(text + n, 64u - n, "%s%c%d", n > 0u ? " " : "", begins ? '+' : '-', (int)number);
}

static void test_whose_jets_fall_silent(void)
{
    static const struct {
        int held, own, slot;
        uint32_t keys[5];
        uint8_t  jets[5]; /* what somebody who is held has had on */
        const char *heard;
    } cases[] = {
        {0, 1, 0, {0u, OW_SIM_ACT_JUMP, OW_SIM_ACT_JUMP, 0u, 0u}, {0}, "+1 +1 -1"},
        {1, 1, 0, {0u, OW_SIM_ACT_JUMP, 0u, 0u, 0u}, {0, 1, 1, 0, 0}, "-10 +10 +10 -10 -10"},
        {0, 0, 3, {0u, OW_SIM_ACT_JUMP, 0u, 0u, 0u}, {0}, "-13 +13 -13 -13 -13"}
    };
    size_t i;
    int wings, k;
    for (wings = 0; wings < 2; wings++)
        for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
            char heard[64] = "";
            const ow_body_control_context ctx = {.sound = hears_jets, .user = heard, .slot = cases[i].slot};
            ow_body_state b;
            ow_body_clock clk;
            uint32_t seed = 1u;
            int32_t pos[3] = {0, 0, 9000}, fuel = 340;
            ow_body_frame_clock_reset(&clk);
            ow_body_init_for_suit(&b, OW_SUIT_SCOUT, pos, NULL, 0);
            b.glider_active = (uint8_t)wings;
            b.held          = (uint8_t)cases[i].held;
            for (k = 0; k < 5; k++) {
                if (cases[i].held) b.jet_active = cases[i].jets[k];
                ow_body_control_tick(&b, pos, &fuel, 340, 1, 0, cases[i].keys[k], 0, 0, cases[i].own, &clk, NULL,
                                     NULL, posture_rand15, &seed, &ctx, NULL);
            }
            OW_ASSERT_STREQ(heard, cases[i].heard);
        }
}

static void test_player_posture_draws(void)
{
    /* GOG 0x416434, dt 2. The incoming clip gates the three idle rolls.
     * No scene puts the floor at the no-ground sentinel. Freeze translation
     * to check the exact clearance threshold without a model fixture. */
    static const struct {
        int32_t clearance;
        uint64_t actions;
        size_t second_draws;
    } cases[] = {
        {524, 0u, 4}, {161, 0u, 4}, {160, 0u, 1}, {0, 0u, 1},
        {524, OW_SIM_ACT_FORWARD, 1}
    };
    ow_body_clock clk;
    size_t i;
    ow_body_frame_clock_reset(&clk);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        ow_body_state body;
        bubble_rng rng = {5061, 0};
        int32_t pos[3] = {0, 0, OW_COL_NO_GROUND_Z + OW_COL_FEET_CLEARANCE + cases[i].clearance};
        int tick;
        ow_body_init_for_suit(&body, OW_SUIT_SCOUT, pos, NULL, 0);
        for (tick = 0; tick < 3; ++tick) {
            rng.draws = 0;
            ow_body_control_tick(&body, pos, NULL, 340, 0, 0, tick == 1 ? cases[i].actions : 0u,
                                 0, 0, 1, &clk, NULL, NULL, bubble_rand15, &rng, NULL, NULL);
            OW_ASSERT_EQ_INT(body.clearance, cases[i].clearance);
            OW_ASSERT_EQ_SIZE(rng.draws, tick == 1 ? cases[i].second_draws : 1u);
        }
    }
}

static void test_default_listener(void)
{
    /* GOG Mik01, initial fall. These positions become audible next frame. */
    static const int32_t expected[][3] = {
        {23238, 22334, 3753}, {23319, 22381, 3777}, {23366, 22408, 3792}
    };
    static const int32_t height[] = {3712, 3709, 3704};
    static const uint32_t usec[] = {0, 39361, 32259};
    static const int32_t start[3] = {23072, 22240, 3712};
    ow_body_camera listener;
    ow_body_state body = {0};
    ow_body_clock clk = {0};
    int i, k;
    ow_body_camera_init(&listener);
    ow_body_camera_spawn(&listener, start);
    body.angles[2] = body.aim[2] = -1365;
    for (i = 0; i < 3; ++i) {
        int32_t pos[3] = {23072, 22240, height[i]};
        ow_body_frame_clock_update(&clk, 2, usec[i]);
        ow_body_camera_step(&listener, pos, &body, NULL, &clk);
        for (k = 0; k < 3; ++k)
            OW_ASSERT_EQ_INT(listener.pos[k], expected[i][k]);
        OW_ASSERT_EQ_INT(listener.rate, 40 + i);
    }
}

static void test_body_bubble_draws(void)
{
    /* 0x42B7AF always rolls, then tests the low bit of body[7]. */
    static const struct {
        uint8_t water;
        int32_t roll;
        int bubble;
    } cases[] = {
        {0u, 0, 0},  /* dry, even on a successful roll */
        {2u, 0, 0},  /* nonzero with low bit clear */
        {1u, 4, 0},  /* wet, missed roll */
        {1u, 8, 1},  /* only the low three roll bits matter */
        {3u, 0, 1}   /* low bit set with other flags */
    };
    ow_body_clock clk;
    size_t i;

    ow_body_frame_clock_reset(&clk);
    ow_body_frame_clock_update(&clk, 2, 33333u);
    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        int discard;
        for (discard = 0; discard <= 1; ++discard) {
            int32_t pos[3] = {-200, 300, 400};
            ow_body_state body;
            ow_body_tick_events events;
            bubble_rng rng = {cases[i].roll, 0};

            /* No scene, so collision preserves the supplied water byte. */
            ow_body_init_for_suit(&body, OW_SUIT_SCOUT, pos, NULL, 0);
            body.in_water = cases[i].water;
            ow_body_control_tick(&body, pos, NULL, 340, 0, 0, OW_SIM_ACT_FORWARD,
                                 0, 0, 1, &clk, NULL, NULL,
                                 bubble_rand15, &rng, NULL, discard ? NULL : &events);
            OW_ASSERT_EQ_SIZE(rng.draws, cases[i].bubble ? 4 : 1);
            if (discard) continue;
            OW_ASSERT_EQ_INT(events.bubble, cases[i].bubble);
            if (events.bubble) {
                OW_ASSERT_EQ_INT(events.bubble_pos[0], pos[0] - 16);
                OW_ASSERT_EQ_INT(events.bubble_pos[1], pos[1] + 2);
                OW_ASSERT_EQ_INT(events.bubble_pos[2], pos[2] + 15);
            }
        }
    }
}

/* ---------------------------------------------------------------------------
 * Test 4: Projectiles, Grenade Bounce, Homing/ECM/Swarm/Cluster, Mines & Napalm
 * --------------------------------------------------------------------------- */

/* 0x4A939B rolls once per ground hit even when the ricochet is silent. */
static void test_rifle_impact_sound(void)
{
    ow_mis_mission mis;
    ow_dpc_scene dpc;
    ow_sim sim;
    int i;

    build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_ASSAULT);
    build_flat_dpc(&dpc, 0, 0);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "impact", &mis, &dpc, NULL, 99u), 0);
    for (i = 0; i < 2; ++i) {
        int gun = i ? OW_WEAP_AUTO_RIFLE : OW_WEAP_PULSE_RIFLE;
        int p = shoot(&sim, gun, 12000, 12000, 5, DOWN, 0, -1);
        ow_sim_audio_event events[16];
        uint32_t n, j;
        int sounds = 0;
        OW_ASSERT(p >= 0);
        sim.rng_state = i ? 8u : 18u; /* low nibble 2 and 1, respectively */
        OW_ASSERT_EQ_INT(ow_combat_step_world_pre(&sim, 33u), 1);
        OW_ASSERT(!sim.projectiles[p].active);
        OW_ASSERT(sim.rng_state == (i ? 0x0e32a3a1u : 0x9ff1b3e3u));
        n = ow_sim_drain_audio_events(&sim, events, 16u);
        for (j = 0; j < n; ++j)
            if (events[j].sfx_id == 0x50 && events[j].positional) ++sounds;
        OW_ASSERT_EQ_INT(sounds, i ? 0 : 1);
    }
    ow_sim_destroy(&sim);
}

static void test_weapons_ballistics_mines_and_napalm(void)
{
    ow_mis_mission mis;
    ow_dpc_scene dpc;
    ow_sim sim;
    ow_sim_input in;
    const ow_combat_state *cs;
    int f;

    build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_ASSAULT);
    build_flat_dpc(&dpc, 0, 0);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "weapons_test", &mis, &dpc, NULL, 99u), 0);

    /* 1. Pulse Rifle fire + cooldown + 30t ammo regen + weapon switch */
    OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[0], 12);
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 1);
    OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[0], 11);
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 0); /* blocked by 15t cooldown */
    for (f = 0; f < 30; f++) ow_sim_step(&sim, 33u);     /* 60t: 15t cd + 45t -> +1 regen */
    OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[0], 12);

    /* WEAP_NEXT / WEAP_PREV */
    memset(&in, 0, sizeof(in));
    in.actions = OW_SIM_ACT_WEAP_NEXT;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.active_weapon_slot, 1);
    /* The two share one latch (+0x55E): as long as one of them is down, the
     * other does nothing. */
    in.actions = OW_SIM_ACT_WEAP_PREV;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.active_weapon_slot, 1);
    in.actions = 0u;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    in.actions = OW_SIM_ACT_WEAP_PREV;
    ow_sim_set_input(&sim, &in);
    ow_sim_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.player.combat.active_weapon_slot, 0);
    in.actions = 0u;
    ow_sim_set_input(&sim, &in);

    /* 2. A frag grenade bounces until it no longer leaves the ground, and goes off there */
    {
        ow_sim_fx_event fx_evs[64];
        int idx = shoot(&sim, OW_WEAP_FRAG_GRENADE, 500, 0, 120, DOWN / 2, EAST, -1);
        int bounces = 0;
        OW_ASSERT(idx >= 0);
        (void)ow_sim_drain_fx_events(&sim, fx_evs, 64u);
        for (f = 0; f < 420 && sim.projectiles[idx].active; f++) {
            const float before = sim.projectiles[idx].move.vel[0];
            ow_sim_step(&sim, 33u);
            if (!sim.projectiles[idx].active || sim.projectiles[idx].move.vel[0] >= before) continue;
            bounces++; /* only a bounce slows it sideways */
            OW_ASSERT(sim.projectiles[idx].move.vel[0] == before * 4.0f * 0.2f);
            OW_ASSERT(sim.projectiles[idx].move.vel[2] >= 1.0f);
        }
        OW_ASSERT(bounces >= 3);
        OW_ASSERT(!sim.projectiles[idx].active && f < 420);
        OW_ASSERT(ow_sim_drain_fx_events(&sim, fx_evs, 64u) >= 1u);
    }

    /* The ball rolls on 24 units above the ground, and does not go off */
    {
        int idx = shoot(&sim, OW_WEAP_OUTBALL, -20000, -20000, 300, 0, EAST, -1);
        int32_t low = 300;
        OW_ASSERT(idx >= 0);
        for (f = 0; f < 600; f++) {
            ow_sim_step(&sim, 33u);
            if (sim.projectiles[idx].pos[2] < low) low = sim.projectiles[idx].pos[2];
        }
        OW_ASSERT(sim.projectiles[idx].active);
        OW_ASSERT(low >= 24 && low < 32);
        sim.projectiles[idx].active = 0;
    }

    /* 3. A guided missile turns toward its target; without one it flies straight on */
    {
        int with, without;
        setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1, 1500, 1500, 96, 180.0f);
        with    = shoot(&sim, OW_WEAP_GUIDED_MISSILE, 0, 0, 300, 0, 0, 1);
        without = shoot(&sim, OW_WEAP_GUIDED_MISSILE, 0, 0, 900, 0, 0, -1);
        OW_ASSERT(with >= 0 && without >= 0);
        for (f = 0; f < 10; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT(sim.projectiles[with].move.vel[0] > 400.0f);
        OW_ASSERT(sim.projectiles[without].move.vel[0] == 0.0f);
        sim.projectiles[with].active = sim.projectiles[without].active = 0;
    }

    /* 4. Swarm missiles leave five in a row, one an update (0x4755EC), for one press */
    {
        sim.players[0].combat.weapon_ids[2]      = OW_WEAP_SWARM_MISSILE;
        sim.players[0].combat.weapon_ammo[2]     = 25;
        sim.players[0].combat.weapon_max_ammo[2] = 25;
        sim.players[0].combat.weapon_cd_ticks[2] = 0;
        sim.players[0].combat.active_weapon_slot = 2; /* the rest leave from what he has in his hand */
        OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 2), 1);
        for (f = 1; f <= 8; f++) {
            OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ammo[2], f < 5 ? 25 - f : 20);
            OW_ASSERT_EQ_INT(shots_of(&sim, OW_WEAP_SWARM_MISSILE), f < 5 ? f : 5);
            ow_sim_step(&sim, 33u);
        }
        /* and the panel counts how often that goes */
        ow_sim_sync_slot_to_local_player(&sim);
        OW_ASSERT_EQ_INT(ow_combat_rounds(&sim, 2), 4);
        OW_ASSERT_EQ_INT(ow_combat_rounds(&sim, 0), sim.players[0].combat.weapon_ammo[0]);
        OW_ASSERT_EQ_INT(ow_combat_rounds(&sim, 6), 0);
        OW_ASSERT_EQ_INT(ow_combat_rounds(&sim, -1), 0);
        OW_ASSERT(sim.players[0].combat.weapon_cd_ticks[2] > 0);
        memset(sim.projectiles, 0, sizeof sim.projectiles);
    }

    /* 5. A cluster grenade bursts into eight bomblets when its time is up */
    {
        int cidx = shoot(&sim, OW_WEAP_CLUSTER_GRENADE, 0, 500, 4000, 0, 0, -1);
        OW_ASSERT(cidx >= 0);
        sim.projectiles[cidx].ttl = 1;
        ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(shots_of(&sim, OW_WEAP_CLUSTER_GRENADE), 0);
        OW_ASSERT_EQ_INT(shots_of(&sim, OW_PROJ_BOMBLET), 8);
        memset(sim.projectiles, 0, sizeof sim.projectiles);
    }

    /* 6. Remote Mine (REMOTE_DET) and Proximity Mine (arms < 0xD98) */
    {
        int r_idx, p_idx;
        ow_sim_fx_event fx_evs[64];

        /* A remote mine near enemy player 1, set off by ow_combat_detonate_remote_mines */
        setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1, 4100, 0, 96, 180.0f);
        r_idx = shoot(&sim, OW_WEAP_REMOTE_MINE, 4000, 0, 50, 0, 0, -1);
        OW_ASSERT(r_idx >= 0);
        for (f = 0; f < 20; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT(sim.projectiles[r_idx].active && sim.projectiles[r_idx].move.rests);
        OW_ASSERT_EQ_INT(sim.projectiles[r_idx].pos[2], 0); /* it lies on the ground */
        OW_ASSERT_EQ_INT(sim.players[1].hp, 50);
        (void)ow_sim_drain_fx_events(&sim, fx_evs, 64u);
        OW_ASSERT_EQ_INT(ow_combat_detonate_remote_mines(&sim, 0), 1);
        OW_ASSERT(sim.players[1].hp < 50);
        OW_ASSERT(ow_sim_drain_fx_events(&sim, fx_evs, 64u) >= 1u);

        /* A proximity mine under him: it notices nobody for its first 121 ticks */
        setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1, 6000, 0, 96, 180.0f);
        p_idx = shoot(&sim, OW_WEAP_PROX_MINE, 6050, 0, 50, 0, 0, -1);
        OW_ASSERT(p_idx >= 0);
        for (f = 0; f < 58; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT(sim.projectiles[p_idx].active && sim.projectiles[p_idx].ttl >= OW_PROJ_MINE_ARMED);
        OW_ASSERT_EQ_INT(sim.players[1].hp, 50);
        for (f = 0; f < 7; f++) ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.projectiles[p_idx].active, 0);
        OW_ASSERT(sim.players[1].hp < 50);
    }

    /* 7. Napalm Grenade spawns burn pool (r=0x1E0=480, ttl=1200t) dealing burn DoT */
    {
        int nidx;
        setup_remote_player(&sim, 1, OW_SUIT_COMBAT, 1, -3900, 0, 96, 0.0f);
        nidx = shoot(&sim, OW_WEAP_NAPALM_GRENADE, -4000, 0, 50, DOWN, 0, -1);
        OW_ASSERT(nidx >= 0);
        for (f = 0; f < 5; f++) ow_sim_step(&sim, 33u); /* falls 50u -> hits ground Z=0 -> napalm pool */
        cs = ow_combat_get_state(&sim);
        OW_ASSERT(cs->active_napalm_count >= 1u);
        OW_ASSERT_EQ_INT(cs->napalm[0].radius, OW_COMBAT_NAPALM_RADIUS);
        {
            int32_t hp_after_impact = sim.players[1].hp;
            for (f = 0; f < 20; f++) ow_sim_step(&sim, 33u); /* 40 ticks -> 4 DoT ticks */
            OW_ASSERT(sim.players[1].hp < hp_after_impact);
        }
    }

    ow_sim_destroy(&sim);
}

/* ---------------------------------------------------------------------------
 * Test 5: Authentic Pickups (Health, Armor, Cloak, Sensor Shield, Ammo)
 * --------------------------------------------------------------------------- */

static void test_pickups(void)
{
    ow_mis_mission mis;
    ow_sim sim;

    build_test_mission(&mis, 0, 0, OW_SUIT_ASSAULT); /* max_hp=50, max_armor=35 */
    mis.pickup_count = 5u;
    /* 0: Health 2600 at (0,0,0) */
    mis.pickups[0].item_id = OW_ITEM_HEALTH;        mis.pickups[0].collision_range = 10;
    /* 1: Armor 2610 at (1000,0,0) */
    mis.pickups[1].item_id = OW_ITEM_ARMOR;         mis.pickups[1].collision_range = 10; mis.pickups[1].world_pos[0] = 1000;
    /* 2: Cloak 2630 at (2000,0,0) */
    mis.pickups[2].item_id = OW_ITEM_CLOAK;         mis.pickups[2].collision_range = 10; mis.pickups[2].world_pos[0] = 2000;
    /* 3: Sensor Shield 2640 at (3000,0,0) */
    mis.pickups[3].item_id = OW_ITEM_SENSOR_SHIELD; mis.pickups[3].collision_range = 10; mis.pickups[3].world_pos[0] = 3000;
    /* 4: Rifle Ammo 2520 at (4000,0,0) */
    mis.pickups[4].item_id = OW_ITEM_RIFLE_AMMO;    mis.pickups[4].collision_range = 10; mis.pickups[4].world_pos[0] = 4000;

    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "pickups_test", &mis, NULL, NULL, 21u), 0);

    /* Health refused at full HP (50/50) */
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), 0);
    OW_ASSERT_EQ_INT(sim.pickups[0].active, 1);

    /* Damaged HP (20/50) -> +max_hp/2 (+25 -> 45) */
    sim.players[0].hp = 20;
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), OW_ITEM_HEALTH);
    OW_ASSERT_EQ_INT(sim.player.hp, 45);
    OW_ASSERT_EQ_INT(sim.pickups[0].active, 0);

    /* Armor (10/35) -> +max_armor/2 (+17 -> 27) */
    sim.players[0].pos[0] = 1000;
    sim.players[0].armor  = 10;
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), OW_ITEM_ARMOR);
    OW_ASSERT_EQ_INT(sim.player.armor, 27);

    /* Cloak 2630 -> 7200t & radar_sig=0 */
    sim.players[0].pos[0] = 2000;
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), OW_ITEM_CLOAK);
    OW_ASSERT_EQ_INT(sim.player.combat.cloak_ticks, OW_COMBAT_CLOAK_TICKS);
    OW_ASSERT(sim.player.combat.radar_sig > 0);
    ow_sim_step(&sim, 33u); /* from his next update on nobody senses him */
    OW_ASSERT_EQ_INT(sim.player.combat.radar_sig, 0);

    /* Sensor Shield 2640 -> 10800t */
    sim.players[0].pos[0] = 3000;
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), OW_ITEM_SENSOR_SHIELD);
    OW_ASSERT_EQ_INT(sim.player.combat.sensor_shield_ticks, OW_COMBAT_SHIELD_TICKS);

    /* Rifle ammunition 2520 (0x4739F8): the one weapon that it fits is filled up. */
    sim.players[0].pos[0] = 4000;
    sim.players[0].pos[2] = 0;
    sim.players[0].combat.weapon_ammo[1] = 10;
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), OW_ITEM_RIFLE_AMMO);
    OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[1], 180);
    OW_ASSERT_EQ_INT(ow_combat_pickup_check(&sim, 0), 0); /* it is gone */

    /* Of three that are not full, the first two get half of what they hold. */
    {
        int s;
        for (s = 1; s <= 3; s++) {
            sim.players[0].combat.weapon_ids[s] = OW_WEAP_AUTO_RIFLE;
            sim.players[0].combat.weapon_max_ammo[s] = 180;
            sim.players[0].combat.weapon_ammo[s] = 100 * (s - 1);
        }
        OW_ASSERT_EQ_INT(ow_combat_give_item(&sim, 0, OW_ITEM_RIFLE_AMMO), 1);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[1], 90);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[2], 180); /* 190 is too much */
        sim.players[0].combat.weapon_ammo[3] = 170;
        sim.players[0].combat.weapon_ammo[2] = 60;
        OW_ASSERT_EQ_INT(ow_combat_give_item(&sim, 0, OW_ITEM_RIFLE_AMMO), 1);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[1], 180);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[2], 150);
        OW_ASSERT_EQ_INT(sim.player.combat.weapon_ammo[3], 170);
        OW_ASSERT_EQ_INT(ow_combat_give_item(&sim, 0, OW_ITEM_GRENADES), 0); /* he has no use for these */
    }

    ow_sim_destroy(&sim);
}

/* ---------------------------------------------------------------------------
 * Test 6: All 6 Multiplayer Rulesets (FFA, Assassin, Smear, Team War, CTF, Rugby)
 * --------------------------------------------------------------------------- */

static void test_all_6_mp_rulesets(void)
{
    ow_mis_mission mis;
    ow_sim sim;

    /* Mode 0: FFA */
    build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_SCOUT);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_ffa", &mis, NULL, NULL, 1u), 0);
    sim.mp_score_limit = 2;
    setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0, 0, 0, 96, 0.0f);
    setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1, 500, 0, 96, 180.0f);
    (void)ow_combat_apply_player_hit(&sim, 1, 100, 100, 0, 0.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(sim.players[0].combat.score, 1);
    ow_combat_respawn_player(&sim, 1);
    (void)ow_combat_apply_player_hit(&sim, 1, 100, 100, 0, 0.0f, 0.0f, 0.0f);
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.mp_match_over, 1);
    OW_ASSERT_EQ_INT(sim.mp_winner_slot, 0);
    ow_sim_destroy(&sim);

    /* Mode 1: Assassin (+5 target kill, target rotates) */
    build_test_mission(&mis, 1, OW_MP_MODE_ASSASSIN, OW_SUIT_SCOUT);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_assassin", &mis, NULL, NULL, 2u), 0);
    setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0, 0, 0, 96, 0.0f);
    setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1, 500, 0, 96, 180.0f);
    ow_combat_mp_rules_step(&sim, 33u);
    {
        int tgt = ow_combat_get_state(&sim)->assassin_target_slot;
        int killer = (tgt == 0) ? 1 : 0;
        OW_ASSERT(tgt == 0 || tgt == 1);
        (void)ow_combat_apply_player_hit(&sim, tgt, 100, 100, killer, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(sim.players[killer].combat.score, 5);
    }
    ow_sim_destroy(&sim);

    /* Mode 2: Smear-the-Cyborg (Cyball 2802, non-carriers locked to slot 0) */
    build_test_mission(&mis, 1, OW_MP_MODE_SMEAR_CYBORG, OW_SUIT_ASSAULT);
    mis.pickup_count = 1u;
    mis.pickups[0].item_id = OW_ITEM_CYBALL;
    mis.pickups[0].world_pos[0] = 2000;
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_smear", &mis, NULL, NULL, 3u), 0);
    setup_remote_player(&sim, 0, OW_SUIT_ASSAULT, 0, 0, 0, 96, 0.0f);
    setup_remote_player(&sim, 1, OW_SUIT_ASSAULT, 1, 2000, 0, 96, 180.0f);
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.cyball_carrier_slot, 1);
    /* Non-carrier (slot 0) cannot fire slot 2 (Rocket Pod), CAN fire slot 0 (Pulse Rifle) */
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 2), 0);
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 1);
    /* Carrier (slot 1) CAN fire slot 2 (Rocket Pod) */
    OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 1, 2), 1);
    /* Carrier dies -> drops Cyball */
    (void)ow_combat_apply_player_hit(&sim, 1, 100, 100, 0, 0.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(sim.cyball_carrier_slot, -1);
    OW_ASSERT_EQ_INT(sim.players[0].combat.score, 2);
    ow_sim_destroy(&sim);

    /* Mode 3: Team War (+1 kill + +25 team elimination bonus) */
    build_test_mission(&mis, 1, OW_MP_MODE_TEAM_WAR, OW_SUIT_COMBAT);
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_teamwar", &mis, NULL, NULL, 4u), 0);
    setup_remote_player(&sim, 0, OW_SUIT_COMBAT, 0, 0, 0, 96, 0.0f);
    setup_remote_player(&sim, 1, OW_SUIT_COMBAT, 1, 500, 0, 96, 180.0f);
    (void)ow_combat_apply_player_hit(&sim, 1, 100, 100, 0, 0.0f, 0.0f, 0.0f);
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.mp_team_scores[0], 26); /* 1 kill + 25 wipe bonus */
    ow_sim_destroy(&sim);

    /* Mode 4: CTF (full pickup -> drop -> teammate return -> re-take -> capture +10) */
    build_test_mission(&mis, 1, OW_MP_MODE_CTF, OW_SUIT_SCOUT);
    mis.pickup_count = 2u;
    mis.pickups[0].item_id = OW_ITEM_FLAG_BLUE; mis.pickups[0].world_pos[0] = -3000;
    mis.pickups[1].item_id = OW_ITEM_FLAG_RED;  mis.pickups[1].world_pos[0] =  3000;
    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_ctf", &mis, NULL, NULL, 5u), 0);
    sim.mp_score_limit = 10;
    setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0,  3000, 0, 96, 180.0f); /* Blue at Red flag */
    setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 1,     0, 0, 96, 0.0f);   /* Red defender */
    /* 1. Blue takes Red flag */
    sim.audio_event_count = 0u;
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_CARRIED);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].carrier_slot, 0);
    OW_ASSERT_EQ_U32(sim.audio_event_count, 1u); /* which is heard where he is (0x455CB0) */
    OW_ASSERT_EQ_INT(sim.audio_events[0].sfx_id, 0x68);
    OW_ASSERT_EQ_INT(sim.audio_events[0].pos[0], 3000);
    /* 2. Blue carries midway, dies -> Red flag dropped at (500,0) */
    sim.players[0].pos[0] = 500;
    ow_combat_mp_rules_step(&sim, 33u);
    (void)ow_combat_apply_player_hit(&sim, 0, 100, 100, 1, 0.0f, 0.0f, 0.0f);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_DROPPED);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].pos[0], 500);
    /* 3. Red touches dropped Red flag -> returns to Red base (3000,0) */
    sim.players[1].pos[0] = 500;
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_AT_BASE);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].pos[0], 3000);
    /* 4. Blue respawns, takes Red flag again, runs to Blue base (-3000,0) -> +10 capture & win! */
    sim.camera.view = OW_VIEW_DROP;
    sim.camera.pos[0] += 9000;
    ow_combat_respawn_player(&sim, 0);
    OW_ASSERT(sim.camera.view == OW_VIEW_NEAR && memcmp(sim.camera.pos, sim.players[0].pos, sizeof sim.camera.pos) == 0);
    sim.players[0].pos[0] = 3000;
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_CARRIED);
    sim.players[0].pos[0] = -3000;
    ow_combat_mp_rules_step(&sim, 33u);
    OW_ASSERT_EQ_INT(sim.mp_team_scores[0], 10);
    OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_AT_BASE);
    OW_ASSERT_EQ_INT(sim.mp_match_over, 1);
    OW_ASSERT_EQ_INT(sim.mp_winner_slot, 0);
    ow_sim_destroy(&sim);

    /* Mode 5: Battlesuit Rugby (Outball 19 pickup, pass -3, goal 0xC20 -> +10) */
    {
        ow_dpc_scene dpc;
        build_test_mission(&mis, 1, OW_MP_MODE_RUGBY, OW_SUIT_SCOUT);
        build_flat_dpc(&dpc, 0, 0);
        /* Add goal volumes 0xC1E (Blue goal at -2000) and 0xC20 (Red goal at +2000) */
        dpc.volume_count = 2u;
        dpc.volumes[0].special_id = OW_VOL_RUGBY_GOAL_0;
        dpc.volumes[0].origin[0]  = -2000;
        dpc.volumes[1].special_id = OW_VOL_RUGBY_GOAL_1;
        dpc.volumes[1].origin[0]  =  2000;

        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "mp_rugby", &mis, &dpc, NULL, 6u), 0);
        setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0, 0, 0, 96, 90.0f); /* faces +X toward Red goal */
        setup_remote_player(&sim, 1, OW_SUIT_SCOUT, 0, 800, 0, 96, 90.0f);
        /* Pick up Outball at center (0,0) */
        ow_combat_mp_rules_step(&sim, 33u);
        OW_ASSERT_EQ_INT(ow_combat_get_state(&sim)->outball_carrier_slot, 0);
        OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ids[0], OW_WEAP_OUTBALL);
        /* Throw Outball toward teammate at +800 -> teammate catches it (-3 pass) */
        OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 1);
        {
            int f;
            for (f = 0; f < 30; f++) {
                ow_sim_step(&sim, 33u);
                if (ow_combat_get_state(&sim)->outball_carrier_slot == 1) break;
            }
        }
        OW_ASSERT_EQ_INT(ow_combat_get_state(&sim)->outball_carrier_slot, 1);
        /* Teammate scores at Red goal (+2000, 0) -> Blue team +10! */
        sim.players[1].pos[0] = 2000;
        ow_combat_mp_rules_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.mp_team_scores[0], 10);
        OW_ASSERT_EQ_INT(ow_combat_get_state(&sim)->outball_carrier_slot, -1);
        ow_sim_destroy(&sim);
    }
}

/* ---------------------------------------------------------------------------
 * Test 7: Determinism & OW_SIM_PHYSICS_LEGACY Backward Compatibility
 * --------------------------------------------------------------------------- */

static void run_determinism_scenario(char out_hash[OW_SHA256_HEX_SIZE])
{
    ow_mis_mission mis;
    ow_dpc_scene dpc;
    ow_sim sim;
    ow_sim_input in;
    int f;

    build_test_mission(&mis, 1, OW_MP_MODE_CTF, OW_SUIT_ASSAULT);
    mis.pickup_count = 3u;
    mis.pickups[0].item_id = OW_ITEM_FLAG_BLUE; mis.pickups[0].world_pos[0] = -2500;
    mis.pickups[1].item_id = OW_ITEM_FLAG_RED;  mis.pickups[1].world_pos[0] =  2500;
    mis.pickups[2].item_id = OW_ITEM_CLOAK;     mis.pickups[2].world_pos[1] =  600;
    build_flat_dpc(&dpc, 0, 1);

    ow_sim_init(&sim);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "det_arena", &mis, &dpc, NULL, 0xC0DE42u), 0);
    setup_remote_player(&sim, 1, OW_SUIT_COMBAT, 1, 0, 1400, 96, 180.0f);

    /* Fire cluster, napalm, swarm & step 60 frames with jetpack + movement */
    {
        OW_ASSERT(shoot(&sim, OW_WEAP_CLUSTER_GRENADE, 0, 200, 180, 0, 0, -1) >= 0);
        OW_ASSERT(shoot(&sim, OW_WEAP_NAPALM_GRENADE,  0, 200, 180, 0, 0, -1) >= 0);
    }
    memset(&in, 0, sizeof(in));
    for (f = 0; f < 60; f++) {
        in.actions = (f < 15) ? (OW_SIM_ACT_FORWARD | OW_SIM_ACT_JUMP)
                              : ((f == 20) ? OW_SIM_ACT_FIRE_PRIMARY : OW_SIM_ACT_FORWARD);
        in.mouse_dx = (f == 10) ? 18 : 0;
        ow_sim_set_input(&sim, &in);
        ow_sim_step(&sim, 33u);
    }
    ow_sim_compute_state_hash(&sim, out_hash);
    ow_sim_destroy(&sim);
}

static void test_determinism_and_legacy_compat(void)
{
    char h1[OW_SHA256_HEX_SIZE];
    char h2[OW_SHA256_HEX_SIZE];
    ow_mis_mission mis;
    ow_sim sim;
    ow_ramps_world rw;

    run_determinism_scenario(h1);
    run_determinism_scenario(h2);
    OW_ASSERT_STREQ(h1, h2);
    printf("  Combat parity determinism hash=%s\n", h1);

    /* Verify unified 0x428980 parity physics core (legacy 780/110 path deleted) */
    build_test_mission(&mis, 0, 0, OW_SUIT_INFANTRY);
    build_flat_ramps(&rw, 0);
    ow_sim_init(&sim);
    ow_sim_set_physics_mode(&sim, OW_SIM_PHYSICS_LEGACY);
    OW_ASSERT_EQ_INT(ow_sim_load(&sim, "unified_chk", &mis, NULL, &rw, 42u), 0);
    OW_ASSERT_EQ_INT(ow_sim_get_physics_mode(&sim), OW_SIM_PHYSICS_PARITY);
    OW_ASSERT_EQ_INT(sim.player.hp, 50);
    OW_ASSERT_EQ_INT(sim.player.armor, 22);
    OW_ASSERT_EQ_INT(sim.player.jet_fuel, 0);
    OW_ASSERT_EQ_INT(ow_combat_step(&sim, 33u), 1);
    ow_sim_destroy(&sim);
}

static void test_adversarial_and_audit_regressions(void)
{
    ow_mis_mission mis;
    ow_dpc_scene dpc;
    ow_sim sim;
    ow_sim_input in;
    int f;

    /* 1. UBSan float-cast-overflow & NaN/Inf velocity poisoning */
    {
        uint32_t qnan_bits = 0x7FC00000u;
        uint32_t inf_bits  = 0x7F800000u;
        float qnan_f = 0.0f, inf_f = 0.0f;
        memcpy(&qnan_f, &qnan_bits, sizeof(qnan_f));
        memcpy(&inf_f,  &inf_bits,  sizeof(inf_f));
        build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_SCOUT);
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_nan", &mis, &dpc, NULL, 77u), 0);

        memset(&in, 0, sizeof(in));
        in.mouse_dx = INT32_MIN;
        in.mouse_dy = INT32_MAX;
        in.actions  = OW_SIM_ACT_GLIDER | OW_SIM_ACT_FORWARD;
        ow_sim_set_input(&sim, &in);
        ow_sim_step(&sim, 33u);
        OW_ASSERT(isfinite(sim.players[0].yaw_deg));
        OW_ASSERT(isfinite(sim.players[0].pitch_deg));
        OW_ASSERT(isfinite(sim.players[0].vel[0]));
        OW_ASSERT(isfinite(sim.players[0].vel[1]));
        OW_ASSERT(isfinite(sim.players[0].vel[2]));

        /* NaN yaw/pitch passed into ow_combat_fire_slot */
        sim.players[0].yaw_deg   = qnan_f;
        sim.players[0].pitch_deg = qnan_f;
        OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 1);
        OW_ASSERT(isfinite(sim.players[0].yaw_deg));
        OW_ASSERT(isfinite(sim.players[0].pitch_deg));

        /* INFINITY direction vector in heavy hit must not poison vel with NaN */
        (void)ow_combat_apply_player_hit(&sim, 0, 50, 30, -1, inf_f, 0.0f, 0.0f);
        OW_ASSERT(isfinite(sim.players[0].vel[0]));
        OW_ASSERT(isfinite(sim.players[0].vel[1]));
        OW_ASSERT(isfinite(sim.players[0].vel[2]));

        /* Every weapon at the ends of the world, thrown as hard as numbers go */
        for (f = 0; f < 80; f++) {
            ow_combat_shot shot = {0};
            shot.weapon     = f % 40;
            shot.owner_unit = -1;
            shot.from[0]    = (f & 1) ? INT32_MAX : INT32_MIN;
            shot.from[1]    = (f & 2) ? INT32_MAX : INT32_MIN;
            shot.from[2]    = (f < 40) ? INT32_MAX : INT32_MIN;
            shot.ang[0]     = INT16_MAX;
            shot.ang[2]     = INT16_MIN;
            shot.carry[0]   = shot.carry[1] = INT32_MIN;
            shot.carry[2]   = (f & 1) ? INT32_MIN : INT32_MAX;
            shot.aim.kind   = OW_AIM_PLAYER;
            (void)ow_combat_launch(&sim, &shot);
            ow_sim_step(&sim, 33u);
            OW_ASSERT(isfinite(sim.players[0].vel[0]));
        }
        for (f = 0; f < (int)OW_SIM_MAX_PROJECTILES; f++) ow_combat_detonate(&sim, f);
        ow_sim_destroy(&sim);
    }

    /* 2. Unclamped dt_ms (0xFFFFFFFFu) must clamp cleanly without negative timers / UBSan */
    {
        build_test_mission(&mis, 1, OW_MP_MODE_CTF, OW_SUIT_SCOUT);
        mis.pickup_count = 2u;
        mis.pickups[0].item_id = OW_ITEM_FLAG_BLUE; mis.pickups[0].world_pos[0] = -2000;
        mis.pickups[1].item_id = OW_ITEM_FLAG_RED;  mis.pickups[1].world_pos[0] =  2000;
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_dt", &mis, &dpc, NULL, 78u), 0);
        sim.ctf_flags[1].state         = OW_FLAG_DROPPED;
        sim.ctf_flags[1].carrier_slot  = -1;
        sim.ctf_flags[1].drop_timer_ms = 0;
        ow_combat_mp_rules_step(&sim, 0xFFFFFFFFu);
        OW_ASSERT(sim.ctf_flags[1].drop_timer_ms >= 0);
        OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_AT_BASE);

        memset(&in, 0, sizeof(in));
        in.actions = OW_SIM_ACT_FORWARD;
        ow_sim_set_input(&sim, &in);
        OW_ASSERT_EQ_INT(ow_combat_step(&sim, 0xFFFFFFFFu), 1);
        OW_ASSERT(isfinite(sim.players[0].vel[0]));
        ow_sim_destroy(&sim);
    }

    /* 3. Signed int overflow: ow_suit_model_id & extreme mission.bounds + top-bound kill */
    {
        OW_ASSERT_EQ_INT(ow_suit_model_id(INT_MAX, 0), 400);
        OW_ASSERT_EQ_INT(ow_suit_model_id(INT_MAX, 1), 450);
        OW_ASSERT_EQ_INT(ow_suit_model_id(INT_MIN, 0), 100);
        OW_ASSERT_EQ_INT(ow_suit_model_id(INT_MIN, 1), 150);

        build_test_mission(&mis, 0, 0, OW_SUIT_SCOUT);
        mis.bounds[0].value = 100000000;
        mis.bounds[1].value = -100000000;
        mis.bounds[2].value = 100000000;
        mis.bounds[3].value = -100000000;
        mis.bounds[4].value = 100000000;
        mis.bounds[5].value = -100000000;
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_bnds", &mis, &dpc, NULL, 79u), 0);
        ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.players[0].alive, 1);

        /* Top bound kill type == 2u: triggers retail 0x470EA4 + 0x46E974 #10
         * 180-tick (0xB4) fall/killplane death timer -> OW_MISSION_PLAYER_DEAD (1). */
        sim.mission.bounds[4].value = 10; /* 320 world units */
        sim.mission.bounds[4].type  = 2u;
        sim.mission.bounds[5].value = -10;
        sim.players[0].pos[2]   = 500;
        sim.players[0].grounded = 0;
        ow_sim_sync_slot_to_local_player(&sim);
        ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.players[0].combat.body.dead, 1);
        OW_ASSERT(sim.players[0].combat.body.fall_death_timer_4612 > 0);
        for (f = 0; f < 95 && sim.mission_result == OW_MISSION_RUNNING; f++) {
            ow_sim_step(&sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim.mission_result, OW_MISSION_PLAYER_DEAD);
        ow_sim_destroy(&sim);
    }

    /* 4. Target Designator (wid=14, regen=1t) must NOT starve Pulse Rifle (wid=0, regen=30t) */
    {
        build_test_mission(&mis, 0, 0, OW_SUIT_ASSAULT);
        mis.weapons[0] = 8; /* Target Designator (wid=14) in slot 2 */
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_regen", &mis, &dpc, NULL, 80u), 0);
        OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ids[0], OW_WEAP_PULSE_RIFLE);
        OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ids[2], OW_WEAP_DESIGNATOR);
        sim.players[0].combat.weapon_ammo[0] = 0;
        sim.players[0].combat.weapon_ammo[2] = 0;
        for (f = 0; f < 300; f++) {
            ow_sim_step(&sim, 33u);
        }
        OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ammo[0], 12);
        OW_ASSERT_EQ_INT(sim.players[0].combat.weapon_ammo[2], 6);
        ow_sim_destroy(&sim);
    }

    /* 5. A heavy hit throws the player up, and no explosion pushes him sideways */
    {
        int mine;
        build_test_mission(&mis, 1, OW_MP_MODE_FFA, OW_SUIT_DREADNAUT);
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_kb", &mis, &dpc, NULL, 81u), 0);
        sim.players[0].pos[0] = 100;
        sim.players[0].pos[1] = 0;
        sim.players[0].pos[2] = 96;
        ow_sim_sync_slot_to_local_player(&sim);
        mine = shoot(&sim, OW_WEAP_TIMED_MINE, 0, 0, 96, 0, 0, -1);
        OW_ASSERT(mine >= 0);
        ow_combat_detonate(&sim, mine);
        OW_ASSERT_EQ_INT(sim.players[0].hp, 10); /* 50 - 22 of armour, but at least 40 */
        OW_ASSERT_EQ_INT(sim.players[0].combat.body.vel[2], OW_COMBAT_HEAVY_HIT_VZ);
        OW_ASSERT(sim.players[0].vel[0] == 0.0f && sim.players[0].vel[1] == 0.0f);
        for (f = 0; f < 10; f++) {
            ow_sim_step(&sim, 33u);
        }
        OW_ASSERT(sim.players[0].pos[2] > 96);
        OW_ASSERT_EQ_INT(sim.players[0].pos[0], 100);
        OW_ASSERT_EQ_INT(sim.players[0].pos[1], 0);
        ow_sim_destroy(&sim);
    }

    /* 6. Battlesuit Rugby own-goal awards +10 to OPPOSING team, not thrower's team */
    {
        build_test_mission(&mis, 1, OW_MP_MODE_RUGBY, OW_SUIT_SCOUT);
        build_flat_dpc(&dpc, 0, 0);
        dpc.volume_count = 2u;
        dpc.volumes[0].special_id = OW_VOL_RUGBY_GOAL_0; /* Blue's goal at -2000 */
        dpc.volumes[0].origin[0]  = -2000;
        dpc.volumes[1].special_id = OW_VOL_RUGBY_GOAL_1; /* Red's goal at +2000 */
        dpc.volumes[1].origin[0]  =  2000;

        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_owngoal", &mis, &dpc, NULL, 82u), 0);
        /* Blue (team 0) faces -X (-90 deg) toward Blue's OWN goal at -2000 */
        setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0, -1400, 0, 96, -90.0f);
        (void)ow_combat_apply_player_hit(&sim, 0, OW_DMG_MODE_OUTBALL, 0, -1, 0.0f, 0.0f, 0.0f);
        OW_ASSERT_EQ_INT(ow_combat_fire_slot(&sim, 0, 0), 1);
        for (f = 0; f < 40; f++) {
            ow_sim_step(&sim, 33u);
            if (sim.mp_team_scores[1] > 0 || sim.mp_team_scores[0] > 0) break;
        }
        OW_ASSERT_EQ_INT(sim.mp_team_scores[0], 0);
        OW_ASSERT_EQ_INT(sim.mp_team_scores[1], 10);
        OW_ASSERT_EQ_INT(sim.players[0].combat.score, 0);
        ow_sim_destroy(&sim);
    }

    /* 7. ow_combat_apply_suit_loadout drops carried CTF flag cleanly & SUIT_NEXT blocked in MP */
    {
        build_test_mission(&mis, 1, OW_MP_MODE_CTF, OW_SUIT_SCOUT);
        mis.pickup_count = 2u;
        mis.pickups[0].item_id = OW_ITEM_FLAG_BLUE; mis.pickups[0].world_pos[0] = -2000;
        mis.pickups[1].item_id = OW_ITEM_FLAG_RED;  mis.pickups[1].world_pos[0] =  2000;
        build_flat_dpc(&dpc, 0, 0);
        ow_sim_init(&sim);
        OW_ASSERT_EQ_INT(ow_sim_load(&sim, "adv_ctf_suit", &mis, &dpc, NULL, 83u), 0);
        setup_remote_player(&sim, 0, OW_SUIT_SCOUT, 0, 2000, 0, 96, 0.0f);
        ow_combat_mp_rules_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_CARRIED);
        OW_ASSERT_EQ_INT(sim.players[0].combat.carrying_flag_team, 1);

        /* Switching loadout must drop Red's flag cleanly rather than orphaning it */
        ow_combat_apply_suit_loadout(&sim, 0, OW_SUIT_COMBAT, 0, mis.weapons);
        OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_DROPPED);
        OW_ASSERT_EQ_INT(sim.ctf_flags[1].carrier_slot, -1);
        OW_ASSERT_EQ_INT(sim.players[0].combat.carrying_flag_team, -1);

        /* Player can immediately re-pickup the dropped flag and score at Blue base */
        ow_combat_mp_rules_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.ctf_flags[1].state, OW_FLAG_CARRIED);
        sim.players[0].pos[0] = -2000;
        ow_combat_mp_rules_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.mp_team_scores[0], 10);

        /* Mid-life SUIT_NEXT in MP must not give free full-heal exploit */
        sim.players[0].hp = 40;
        ow_sim_sync_slot_to_local_player(&sim);
        memset(&in, 0, sizeof(in));
        in.actions = OW_SIM_ACT_SUIT_NEXT;
        ow_sim_set_input(&sim, &in);
        ow_sim_step(&sim, 33u);
        OW_ASSERT_EQ_INT(sim.players[0].hp, 40);
        OW_ASSERT_EQ_INT(sim.players[0].combat.suit_class, OW_SUIT_COMBAT);
        ow_sim_destroy(&sim);
    }
}

int main(void)
{
    OW_RUN_TEST(test_weapons_and_suits_tables);
    OW_RUN_TEST(test_armor_absorption_and_respawns);
    OW_RUN_TEST(test_jetpack_glider_and_fall_damage);
    OW_RUN_TEST(test_player_posture_clock);
    OW_RUN_TEST(test_whose_jets_fall_silent);
    OW_RUN_TEST(test_player_posture_draws);
    OW_RUN_TEST(test_default_listener);
    OW_RUN_TEST(test_body_bubble_draws);
    OW_RUN_TEST(test_rifle_impact_sound);
    OW_RUN_TEST(test_weapons_ballistics_mines_and_napalm);
    OW_RUN_TEST(test_pickups);
    OW_RUN_TEST(test_all_6_mp_rulesets);
    OW_RUN_TEST(test_determinism_and_legacy_compat);
    OW_RUN_TEST(test_adversarial_and_audit_regressions);
    OW_TEST_FINISH("phase4_combat_parity");
}
