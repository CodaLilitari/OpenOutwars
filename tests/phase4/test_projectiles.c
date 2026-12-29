/* The projectiles against the original's: every weapon's launch and flight,
 * how a shot lands and bursts, and the camera that turns the player's own.
 * tools/emulate_projectiles.py runs the same scenes in outwars.exe and writes
 * projectiles_golden.h. Only the last test needs game files: with
 * OW_TEST_GAME_DIR set, steps through every mission's level compare the
 * ground, the walls and the view with the original's.
 *
 * With OW_PROJ_ROWS=slots|flight|crowd|touch|landing|blast|camera|levels in
 * the environment the test prints its records as the tool's --rows does, to
 * be compared with diff. */
#include "standalone/ow_body_core.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_game.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "projectiles_golden.h"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, ...)                                        \
    do {                                                        \
        if (cond) {                                             \
            g_pass++;                                           \
        } else {                                                \
            fprintf(stderr, "FAIL [%s:%d]: ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                       \
            fputc('\n', stderr);                                \
            g_fail++;                                           \
        }                                                       \
    } while (0)

/* ---- the scenes ----------------------------------------------------------- */

static uint32_t g_seed; /* the scenes' own generator: the game's rand() */

static int32_t pick(int32_t n)
{
    g_seed = g_seed * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_seed >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

static void spans(int32_t *out, int count, int32_t n)
{
    int k;
    for (k = 0; k < count; k++)
        out[k] = span(n);
}

static uint32_t pick_seed(void)
{
    const uint32_t high = (uint32_t)pick(0x8000);
    return high << 16 | (uint32_t)pick(0x8000);
}

static int32_t pick_frame(int32_t n)
{
    static const int32_t us[] = {14286, 16667, 28571, 33333, 40000, 50000, 71000};
    return us[pick(n)];
}

static int32_t pick_scale(void)
{
    static const int32_t scales[] = {12, 20, 30, 35, 60, 70};
    return scales[pick(6)];
}

typedef struct {
    int32_t pos[3], vel[3], scale, target;
    const int32_t *muzzle;
    int16_t turn[3], ang[3];
} launch;

static launch launch_scene(void)
{
    static const int32_t muzzles[5][3] = {{16, 128, 16}, {10, 128, 12}, {-32, 16, 80}, {32, 16, 80}, {0, 0, 96}};
    launch s;
    spans(s.pos, 3, 16000);
    s.turn[0] = (int16_t)span(400);
    s.turn[1] = (int16_t)span(400);
    s.turn[2] = (int16_t)span(2047);
    s.muzzle = muzzles[pick(5)];
    spans(s.vel, 3, 1200);
    s.ang[0] = (int16_t)span(900);
    s.ang[1] = (int16_t)span(300);
    s.ang[2] = (int16_t)span(2047);
    s.scale = pick_scale();
    s.target = pick(5) != 0;
    return s;
}

/* ---- the records ---------------------------------------------------------- */

static const char *g_kind; /* the records now being made, and a weapon, a mission or "" */
static char g_of[32];
static int32_t g_row[1024], g_len, g_index;
static uint32_t g_hash;

static void begin(const char *kind, int weapon)
{
    g_kind = kind;
    g_of[0] = '\0';
    if (weapon >= 0)
        snprintf(g_of, sizeof g_of, " %d", weapon);
    g_index = 0;
    g_len = 0;
    g_hash = 0x811C9DC5u;
}

static void put(int32_t v)
{
    int b;
    if (g_len < (int32_t)(sizeof g_row / sizeof g_row[0]))
        g_row[g_len++] = v;
    for (b = 0; b < 4; b++)
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * b)) & 0xFFu)) * 0x01000193u;
}

static void put3(const int32_t *v)
{
    put(v[0]);
    put(v[1]);
    put(v[2]);
}

static void put_bits(float v)
{
    int32_t i;
    memcpy(&i, &v, sizeof i);
    put(i);
}

static void end_row(void)
{
    const char *rows = getenv("OW_PROJ_ROWS");
    int32_t i;
    if (rows != NULL && strcmp(rows, g_kind) == 0) {
        printf("%s%s %d", g_kind, g_of, (int)g_index);
        for (i = 0; i < g_len; i++)
            printf(" %d", (int)g_row[i]);
        putchar('\n');
    }
    g_index++;
    g_len = 0;
}

/* Its position, time to live and motion: three angles and the speed of a
 * missile, the angles of a seeker, else the velocity's float bits */
static void put_shot(const ow_sim_projectile *pr)
{
    int k;
    put3(pr->pos);
    put(pr->ttl);
    for (k = 0; k < 3; k++) {
        if (pr->move.mover == OW_PROJ_MOVER_MISSILE || pr->move.mover == OW_PROJ_MOVER_SEEKER)
            put(pr->move.ang[k]);
        else
            put_bits(pr->move.vel[k]);
    }
    put(pr->move.mover == OW_PROJ_MOVER_MISSILE ? pr->move.speed : 0);
}

/* ---- the simulation ------------------------------------------------------- */

static ow_sim g_sim;

static void sim_begin(void)
{
    ow_sim_init(&g_sim);
    g_sim.loaded = 1;
    g_sim.player.unit_index = -1;
    /* there is no lightning without its picture (0x438546) */
    g_sim.effects.albums[OW_FX_BOLT].count[0] = g_sim.effects.albums[OW_FX_BOLT].count[1] = 1;
    CHECK(ow_combat_init(&g_sim) == 0 && g_sim.combat_ctx != NULL, "the combat code is built in");
}

static void sim_end(void) { ow_combat_shutdown(&g_sim); }

/* What a guided shot flies at is player 0's place. He is not in the game, so
 * nothing touches him. */
static int fire(int weapon, const launch *s)
{
    const int guided = weapon == 3 || weapon == 12 || weapon == 13 || ow_proj_actor_aims(weapon);
    ow_combat_shot shot = {0};
    int32_t mat[9];
    shot.weapon = weapon;
    shot.owner_unit = -1;
    shot.owner_player_slot = -1;
    memcpy(shot.ang, s->ang, sizeof shot.ang);
    ow_col_angles_to_matrix(s->turn, mat);
    ow_proj_leave(s->pos, mat, s->muzzle, s->vel, s->scale, shot.from, shot.carry);
    if (guided && s->target)
        shot.aim.kind = OW_AIM_PLAYER;
    return ow_combat_launch(&g_sim, &shot);
}

static void tick(int32_t us)
{
    g_sim.clock.frames_60hz = (float)(us * 0.00006);
    g_sim.clock.seconds = (float)(us * 0.000001);
    g_sim.clock.dt_ticks = 2;
    (void)ow_combat_step_world_pre(&g_sim, (uint32_t)us / 1000u);
}

static int in_flight(void)
{
    int i, n = 0;
    for (i = 0; i < OW_PROJ_POOL; i++)
        n += g_sim.projectiles[i].active != 0;
    return n;
}

static void clear_shots(void)
{
    memset(g_sim.projectiles, 0, sizeof g_sim.projectiles);
    ow_looks_reset(&g_sim); /* a bolt of lightning takes random numbers as well */
}

/* ---- the tests ------------------------------------------------------------ */

static void test_slots(void)
{
    int w;
    begin("slots", -1);
    for (w = 0; w < 40; w++) {
        const ow_weapon_spec *gun = ow_weapon_get(w);
        put(gun->raw_damage);
        put(gun->min_damage);
        put(gun->reach);
        put(gun->blast);
        put(gun->cooldown_ticks);
        put(gun->max_ammo);
        put(gun->range);
        put((int16_t)gun->speed); /* weapon 14's, which shoots nothing, does not fit */
        put(gun->ttl_ticks);
        put(gun->regen_ticks);
        end_row();
    }
    CHECK(g_hash == slot_golden, "the 40 weapons are the original's (0x%08X)", (unsigned)g_hash);
}

static void put_flight(void)
{
    int i, n = 0, k;
    put(in_flight());
    put((int32_t)g_sim.rng_state);
    for (i = 0; i < OW_PROJ_POOL && n < FLIGHT_LIVE; i++) {
        if (!g_sim.projectiles[i].active)
            continue;
        put_shot(&g_sim.projectiles[i]);
        n++;
    }
    for (; n < FLIGHT_LIVE; n++)
        for (k = 0; k < 8; k++)
            put(0);
    end_row();
}

static void test_flight(int w)
{
    const int weapon = shot_golden[w].weapon;
    int scene, i, k;
    g_seed = SCENE_SEED;
    begin("flight", weapon);
    for (scene = 0; scene < FLIGHT_SCENES; scene++) {
        const launch s = launch_scene();
        int32_t aim[3], run[3], *target = g_sim.players[0].pos;
        spans(aim, 3, 6000);
        for (k = 0; k < 3; k++)
            aim[k] += s.pos[k];
        spans(run, 3, 60);
        g_sim.rng_state = pick_seed();
        clear_shots();
        memcpy(target, aim, sizeof aim);
        (void)fire(weapon, &s);
        if (scene == 0)
            CHECK(in_flight() == shot_golden[w].made, "weapon %d makes %d shots", weapon, (int)shot_golden[w].made);
        put_flight();
        for (i = 1; i <= FLIGHT_TICKS; i++) {
            for (k = 0; k < 3; k++)
                target[k] = aim[k] + i * run[k];
            tick(pick_frame(7));
            put_flight();
        }
    }
    CHECK(g_hash == shot_golden[w].flight, "weapon %d flies as in the original (0x%08X)", weapon, (unsigned)g_hash);
}

static void test_crowd(void)
{
    int crowd, t, i, k;
    g_seed = SCENE_SEED;
    begin("crowd", -1);
    for (crowd = 0; crowd < CROWDS; crowd++) {
        int32_t *target = g_sim.players[0].pos;
        g_sim.rng_state = pick_seed();
        clear_shots();
        spans(target, 3, 9000);
        for (t = 0; t < CROWD_TICKS; t++) {
            const int launches = pick(CROWD_LAUNCHES + 1);
            int32_t made = 0;
            for (i = 0; i < launches; i++) {
                const int weapon = pick(40);
                launch s = launch_scene();
                for (k = 0; k < 3; k++) /* rounded down */
                    s.pos[k] = (s.pos[k] - (s.pos[k] < 0 ? 3 : 0)) / 4;
                made |= (fire(weapon, &s) >= 0) << i;
            }
            for (k = 0; k < 3; k++)
                target[k] += span(90);
            tick(pick_frame(4));
            put(made);
            put((int32_t)g_sim.rng_state);
            for (i = 0; i < OW_PROJ_POOL; i++) {
                if (!g_sim.projectiles[i].active)
                    continue;
                put(i);
                put(g_sim.projectiles[i].weapon_id);
                put_shot(&g_sim.projectiles[i]);
            }
            end_row();
        }
    }
    CHECK(g_hash == crowd_golden, "full pools, the order of the draws and the decoys match (0x%08X)",
          (unsigned)g_hash);
}

/* Which of six a shot touches first, when some of them are near enough */
static void test_touch(void)
{
    static const int32_t types[3][5] = {
        {100, 150, 200, 300, 450}, {1020, 1070, 1110, 1070, 1020}, {5012, 5060, 5012, 5028, 5060}
    };
    static const int32_t lives[6] = {1, 1799, 1800, 0xD97, 0xD98, 3601};
    int i, k;
    g_seed = SCENE_SEED;
    begin("touch", -1);
    for (i = 0; i < TOUCHES; i++) {
        const int weapon = pick(40), network = pick(2), mode = pick(6);
        const int32_t ttl = lives[pick(6)];
        const int shooter = pick(PARTY);
        ow_proj_party who[PARTY];
        int near[PARTY], met = -1;
        for (k = 0; k < PARTY; k++) {
            const int player = k < (network ? 3 : 1);
            const int kind = player ? 0 : pick(3);
            who[k].place = k;
            who[k].player = player;
            who[k].type = types[kind][pick(5)];
            who[k].side = pick(2);
            near[k] = pick(2);
        }
        if (!network)
            who[0].side = 0;
        if (ow_proj_kind_of(weapon)->form == OW_PROJ_FORM_NONE)
            continue;
        for (k = 0; k < PARTY && met < 0; k++)
            if (near[k] && ow_proj_notices(weapon, ttl, &who[shooter], &who[k], network, mode == 3 || mode == 4))
                met = k;
        put(weapon);
        put(met >= 0 && weapon == OW_WEAP_ECM_GRENADE ? -2 : met);
        put(met >= 0 && weapon != OW_WEAP_ECM_GRENADE);
        end_row();
    }
    CHECK(g_hash == touch_golden, "a shot touches whom it does in the original (0x%08X)", (unsigned)g_hash);
}

static void test_landing(void)
{
    enum { GROUND = 1, WALL, ACTOR };
    int i, k;
    g_seed = SCENE_SEED;
    begin("landing", -1);
    for (i = 0; i < LANDINGS * 40; i++) {
        const int weapon = i % 40;
        const launch s = launch_scene();
        int32_t speed[3], now[3], prev[3], met, deep, under, off;
        ow_sim_projectile *pr = &g_sim.projectiles[0];
        int slides;
        spans(speed, 3, 4000);
        spans(now, 3, 200);
        met = 1 + pick(weapon == 10 ? 3 : 2);
        deep = pick(90);
        under = span(300);
        clear_shots();
        if (fire(weapon, &s) < 0)
            continue;
        slides = pr->move.mover != OW_PROJ_MOVER_MISSILE && pr->move.mover != OW_PROJ_MOVER_SEEKER;
        for (k = 0; k < 3; k++) {
            prev[k] = pr->pos[k];
            now[k] += prev[k];
            pr->move.vel[k] = (float)speed[k] / 4.0f;
        }
        if (met == GROUND) /* the ball's ground is a little higher (shot_meets) */
            off = ow_proj_land(&pr->move, pr->weapon_id, now, now[2] + deep + (weapon == OW_WEAP_OUTBALL ? 0x18 : 0));
        else if (met == WALL)
            off = ow_proj_hit_wall(&pr->move, pr->weapon_id, now, prev, now[2] + under);
        else
            ow_proj_bounce_off(&pr->move, now, prev), off = 0;
        put(weapon);
        put(met);
        put(off);
        put3(now);
        for (k = 0; k < 3; k++)
            put_bits(slides ? pr->move.vel[k] : 0.0f);
        put(pr->move.rests);
        end_row();
    }
    CHECK(g_hash == landing_golden, "every shot lands, bounces or goes off as in the original (0x%08X)",
          (unsigned)g_hash);
}

/* The bystanders are squads without members. Every other one has an armour
 * that leaves only the least damage. */
static void test_blast(int w)
{
    const int weapon = shot_golden[w].weapon;
    int scene, i, k;
    g_seed = SCENE_SEED;
    begin("blast", weapon);
    g_sim.unit_count = BYSTANDERS;
    for (scene = 0; scene < BLASTS; scene++) {
        const launch s = launch_scene();
        const int32_t reach = 200 + 200 * pick(10);
        int32_t offset[BYSTANDERS][3], hurt = 0, raw, least;
        ow_sim_projectile *pr = &g_sim.projectiles[0];
        for (i = 0; i < BYSTANDERS; i++)
            spans(offset[i], 3, reach);
        clear_shots();
        g_sim.rng_state = pick_seed();
        if (fire(weapon, &s) < 0)
            continue;
        raw = pr->damage;
        least = pr->min_damage;
        for (i = 0; i < BYSTANDERS; i++) {
            ow_sim_unit *u = &g_sim.units[i];
            memset(u, 0, sizeof *u);
            u->active = u->alive = 1;
            u->type_id = 1070;
            u->hp = 1000;
            u->armor = (i & 1) ? 1000 : 0;
            for (k = 0; k < 3; k++)
                u->pos[k] = pr->pos[k] + offset[i][k];
        }
        ow_combat_detonate(&g_sim, 0);
        CHECK(!pr->active || pr->weapon_id == OW_PROJ_BOMBLET, "weapon %d goes off", weapon);
        for (i = 0; i < BYSTANDERS; i++) {
            const int32_t lost = 1000 - g_sim.units[i].hp;
            if (lost == 0)
                continue;
            hurt |= 1 << i;
            CHECK(lost == ((i & 1) ? least : raw), "weapon %d does its damage", weapon);
        }
        put((int32_t)g_sim.rng_state);
        put(pr->pos[2]);
        put(hurt);
        put(hurt ? raw : 0);
        put(hurt ? least : 0);
        for (i = 0; i < OW_PROJ_POOL; i++) {
            const ow_sim_projectile *q = &g_sim.projectiles[i];
            if (!q->active)
                continue;
            put(q->weapon_id);
            put_shot(q);
            put3(q->prev_pos);
            put(q->damage);
            put(q->reach);
            put(q->blast);
            put(q->min_damage);
        }
        end_row();
    }
    g_sim.unit_count = 0;
    CHECK(g_hash == shot_golden[w].blast, "weapon %d bursts as in the original (0x%08X)", weapon, (unsigned)g_hash);
}

static void test_camera(void)
{
    static ow_body_state b;
    int scene, t, k;
    g_seed = SCENE_SEED;
    begin("camera", -1);
    for (scene = 0; scene < CAMERAS; scene++) {
        ow_body_camera cam;
        ow_body_clock clk = {0};
        int32_t pos[3], turn[2] = {0, 0}, end;
        memset(&b, 0, sizeof b);
        ow_body_camera_init(&cam);
        b.view_rate = 2;
        spans(pos, 3, 20000);
        ow_body_camera_spawn(&cam, pos);
        b.view[0] = (int16_t)span(900);
        b.view[2] = (int16_t)span(2047);
        memcpy(b.angles, b.view, sizeof b.angles);
        end = 30 + pick(60);
        for (t = 0; t < CAMERA_TICKS; t++) {
            int32_t pitch, roll;
            int roll_left, roll_right;
            if (pick(6) == 0) {
                turn[0] = span(60);
                turn[1] = span(200);
            }
            for (k = 0; k < 3; k++)
                pos[k] += span(120);
            pitch = b.angles[0] + turn[0];
            roll = span(700);
            b.angles[0] = (int16_t)(pitch > 1000 ? 1000 : pitch < -1000 ? -1000 : pitch);
            b.angles[1] = (int16_t)roll;
            b.angles[2] = (int16_t)((b.angles[2] + turn[1] + 2047 + 4095) % 4095 - 2047);
            memcpy(b.aim, b.angles, sizeof b.aim);
            b.glider_active = pick(5) == 0;
            b.quickturn = pick(9) == 0;
            b.dead = t >= end;
            b.airborne = (uint8_t)pick(2);
            b.glider_roll_lock = pick(8) == 0;
            b.glider_flip = pick(8) == 0;
            roll_left = pick(6) == 0;
            roll_right = pick(6) == 0;
            b.roll_keys = (uint8_t)(roll_left || roll_right);
            b.clearance = pick(700);
            if (pick(12) == 0)
                b.view_jolt = -0x32;
            clk.scale = pick_scale();
            clk.frame_count = (uint32_t)t;
            ow_body_camera_step(&cam, pos, &b, NULL, &clk);
            for (k = 0; k < 3; k++)
                put(b.view[k]);
            put3(cam.pos);
            put(cam.rate);
            put(b.view_rate);
            put(cam.height[0]);
            end_row();
        }
    }
    CHECK(g_hash == camera_golden, "the chase camera follows as in the original (0x%08X)", (unsigned)g_hash);
}

/* A seeker that has arrived only strays: it does not divide by the distance. */
static void test_seeker_arrived(void)
{
    ow_proj_motion m = {0};
    int32_t pos[3] = {5, 6, 7};
    const int32_t at[3] = {5, 6, 7};
    m.mover = OW_PROJ_MOVER_SEEKER;
    m.speed = 960;
    ow_proj_fly(&m, pos, at, 0.05f, NULL, NULL);
    CHECK(pos[0] == 5 && pos[1] > 6 && pos[1] <= 6 + 18 && pos[2] == 7, "a seeker at its target (%d, %d, %d)",
          (int)pos[0], (int)pos[1], (int)pos[2]);
}

/* ---- whom a shot passes through, and whom a blast spares ------------------ */

enum { PLAYER, MATE, MARINE, LABORER, ASSASSIN, ASSASSINS, EVERYBODY }; /* two players, then squads */

static const char *const who_name[EVERYBODY] = {"the player",  "a second player", "a marine",
                                                "a laborer",   "an assassin",     "another squad of assassins"};

/* Everybody in place, 20000 units apart */
static void everybody(int multiplayer, int mode)
{
    static const int32_t types[EVERYBODY] = {0, 0, 200, 1020, 1070, 1070};
    static ow_peers peers;
    int i;
    clear_shots();
    free(peers.out);
    memset(&peers, 0, sizeof peers);
    peers.set.mode  = mode;
    peers.set.rules = 1u << OW_PEER_RULE_COME_BACK;
    for (i = 0; i <= MATE; i++) peers.set.there[i] = 1u;
    g_sim.peers = multiplayer ? &peers : NULL;
    g_sim.mission.multiplayer = multiplayer;
    g_sim.mp_mode = (uint8_t)mode;
    g_sim.local_player_slot = PLAYER;
    g_sim.unit_count = EVERYBODY;
    memset(g_sim.units, 0, EVERYBODY * sizeof g_sim.units[0]);
    for (i = 0; i < EVERYBODY; i++) {
        if (i <= MATE) {
            ow_sim_remote_player *rp = &g_sim.players[i];
            memset(rp, 0, sizeof *rp);
            rp->active = rp->alive = i == PLAYER || multiplayer;
            rp->hp = 50;
            rp->pos[0] = i * 20000;
        } else {
            ow_sim_unit *u = &g_sim.units[i];
            u->active = u->alive = 1;
            u->hp = 1000;
            u->type_id = (int16_t)types[i];
            u->side = types[i] >= 1000;
            u->pos[0] = i * 20000;
        }
    }
}

static int is_hurt(int who)
{
    return who <= MATE ? g_sim.players[who].hp < 50 : g_sim.units[who].hp < 1000;
}

/* One of them shoots, from right behind somebody, at him. */
static int shoot_at(int weapon, int shooter, int target)
{
    ow_combat_shot shot = {0};
    if (g_sim.peers != NULL && target <= MATE) /* only his own machine hurts a player */
        g_sim.peers->set.own = g_sim.local_player_slot = target;
    shot.weapon = weapon;
    shot.owner_unit = shooter <= MATE ? -1 : shooter;
    shot.owner_player_slot = shooter <= MATE ? shooter : -1;
    shot.from[0] = target * 20000;
    shot.from[1] = -150;
    return ow_combat_launch(&g_sim, &shot);
}

static void test_whom_it_spares(void)
{
    /* by shooter: who is hurt, in the order of the enumeration */
    static const char *const alone[EVERYBODY] = {".-xxxx", "------", ".-.xxx", "x-x.xx", "x-xx..", "x-xx.."};
    static const char *const network[2] = {".xxxxx", "x.xxxx"};
    int shooter, target, blast;
    for (blast = 0; blast <= 1; blast++) {
        for (shooter = 0; shooter < EVERYBODY; shooter++) {
            for (target = 0; target < EVERYBODY; target++) {
                int pass;
                for (pass = 0; pass <= 1; pass++) { /* alone, then on the network */
                    const char *row = pass == 0 ? alone[shooter] : shooter <= MATE ? network[shooter] : "------";
                    int shot;
                    if (row[target] == '-')
                        continue;
                    everybody(pass, OW_MP_MODE_TEAM_WAR);
                    shot = shoot_at(blast ? 32 : 17, shooter, target);
                    if (blast) /* a blast asks nobody but the Hydrans' own kind */
                        ow_combat_detonate(&g_sim, shot);
                    else
                        tick(33333);
                    CHECK(is_hurt(target) == (row[target] == 'x' || (blast && shooter <= MARINE)),
                          "%s, %s shoots %s%s", pass ? "on the network" : "alone", who_name[shooter],
                          who_name[target], blast ? " with a blast" : "");
                    CHECK(blast || g_sim.projectiles[shot].active == (row[target] == '.'),
                          "the shot of %s flies on past %s", who_name[shooter], who_name[target]);
                }
            }
        }
    }
}

/* The mines: only the proximity mines notice anybody, once 121 ticks have
 * passed, and not a teammate in the two team games. */
static void test_mines_that_wait(void)
{
    static const struct {
        int weapon, mode, team, goes_off;
    } cases[] = {
        {7, OW_MP_MODE_FFA, 0, 1},      {7, OW_MP_MODE_TEAM_WAR, 0, 0}, {7, OW_MP_MODE_CTF, 0, 0},
        {8, OW_MP_MODE_TEAM_WAR, 0, 0}, {8, OW_MP_MODE_TEAM_WAR, 1, 1}, {7, OW_MP_MODE_CTF, 1, 1},
        {7, OW_MP_MODE_RUGBY, 0, 1},    {6, OW_MP_MODE_FFA, 1, 0},      {9, OW_MP_MODE_FFA, 1, 0},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int mine;
        everybody(1, cases[i].mode);
        g_sim.players[MATE].combat.team = cases[i].team;
        mine = shoot_at(cases[i].weapon, PLAYER, MATE);
        g_sim.projectiles[mine].move.rests = 1;
        g_sim.projectiles[mine].ttl = 0xD98;
        tick(33333);
        CHECK(g_sim.projectiles[mine].active, "mine %d waits", cases[i].weapon);
        tick(33333);
        CHECK(g_sim.projectiles[mine].active == !cases[i].goes_off && is_hurt(MATE) == cases[i].goes_off,
              "mine %d in mode %d near a player of team %d", cases[i].weapon, cases[i].mode, cases[i].team);
    }
}

/* A proximity mine knows its owner's side: that of his team, or 0 alone. */
static void test_mines_and_vehicles(void)
{
    static const struct {
        int network, mode, team, side, goes_off;
    } cases[] = {
        {0, 0, 1, 0, 0}, {0, 0, 1, 1, 1}, {1, OW_MP_MODE_TEAM_WAR, 1, 1, 0}, {1, OW_MP_MODE_TEAM_WAR, 1, 0, 1},
        {1, OW_MP_MODE_CTF, 0, 0, 0}, {1, OW_MP_MODE_FFA, 1, 1, 1},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int mine;
        everybody(cases[i].network, cases[i].mode);
        g_sim.players[PLAYER].combat.team = cases[i].team;
        g_sim.units[LABORER].type_id = 5012; /* a dropship */
        g_sim.units[LABORER].side = cases[i].side;
        mine = shoot_at(OW_WEAP_PROX_MINE, PLAYER, LABORER);
        g_sim.projectiles[mine].move.rests = 1;
        g_sim.projectiles[mine].ttl = 0xD00;
        tick(33333);
        CHECK(g_sim.projectiles[mine].active == !cases[i].goes_off && is_hurt(LABORER) == cases[i].goes_off,
              "a mine and a dropship, case %d", (int)i);
    }
}

/* What a shot touches and how far it bursts are two different distances. */
static void test_reach_and_blast(void)
{
    static const struct {
        int weapon, off, touched, blasted;
        const char *what;
    } cases[] = {
        {32, 170, 1, 1, "a tank's shell touches 170 units off"},
        {32, 300, 0, 1, "but not 300, where its blast would still reach"},
        {32, 340, 0, 0, "and beyond that neither does"},
        {24, 170, 1, 0, "a plasma glob touches as well but has no blast"},
        {24, 300, 0, 0, "so it hurts nobody else"},
        {17, 170, 0, 0, "and a plasma bolt has neither"},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        int shot;
        everybody(0, 0);
        shot = shoot_at(cases[i].weapon, LABORER, PLAYER);
        g_sim.projectiles[shot].pos[1] = -20;
        g_sim.players[PLAYER].pos[0] = cases[i].off;
        tick(16667);
        CHECK(is_hurt(PLAYER) == cases[i].touched, "%s", cases[i].what);
        CHECK(!cases[i].touched || g_sim.players[PLAYER].hp == 50 - ow_weapon_get(cases[i].weapon)->raw_damage,
              "and hurts him once");
        everybody(0, 0);
        shot = shoot_at(cases[i].weapon, LABORER, PLAYER);
        g_sim.projectiles[shot].pos[1] = 0;
        g_sim.players[PLAYER].pos[0] = cases[i].off;
        ow_combat_detonate(&g_sim, shot);
        CHECK(is_hurt(PLAYER) == cases[i].blasted, "%s (when it bursts)", cases[i].what);
    }
}

/* The ball of the sixth game, which nobody can play, passes through its thrower for two seconds. */
static void test_ball(void)
{
    int ball, t;
    everybody(1, OW_MP_MODE_FFA);
    ball = shoot_at(OW_WEAP_OUTBALL, PLAYER, PLAYER);
    for (t = 0; t < 90 && g_sim.projectiles[ball].active; t++) {
        memcpy(g_sim.players[PLAYER].pos, g_sim.projectiles[ball].pos, sizeof g_sim.players[PLAYER].pos);
        tick(33333);
        CHECK(g_sim.projectiles[ball].active || g_sim.projectiles[ball].ttl < 1800, "nobody catches his own throw");
    }
    CHECK(!g_sim.projectiles[ball].active && !is_hurt(PLAYER), "later it ends with him, and does him no harm");
}

/* Where a player's shots leave him (0x46E974, 0x471992): the hands and the
 * shoulders turn with the camera, but for the guided missiles; those and the
 * mines at the hips turn with the body. Other players' cameras are not here. */
static void test_player_fires(void)
{
    static const int16_t aim[3] = {50, 30, 400}, view[3] = {100, 0, 500}, stance[3] = {-20, 60, -300};
    static const struct {
        int player, slot, weapon;
        int32_t muzzle[3];
        const int16_t *turned, *along;
    } cases[] = {
        {0, 0, 0, {16, 128, 16}, view, aim},     {0, 1, 1, {10, 128, 12}, view, aim},
        {0, 2, 5, {32, 16, 80}, view, aim},      {0, 3, 2, {-32, 16, 80}, view, aim},
        {0, 2, 3, {32, 16, 80}, stance, aim},    {0, 3, 12, {-32, 16, 80}, stance, aim},
        {0, 4, 6, {32, -16, 0}, stance, NULL},   {0, 5, 9, {-32, -16, 0}, stance, NULL},
        {1, 0, 0, {16, 128, 16}, aim, aim},      {1, 2, 3, {32, 16, 80}, stance, aim},
    };
    size_t i;
    for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        const int slot = cases[i].slot;
        ow_sim_remote_player *rp = &g_sim.players[cases[i].player];
        ow_body_state *body = &rp->combat.body;
        const ow_sim_projectile *pr = &g_sim.projectiles[0];
        const ow_weapon_spec *gun = ow_weapon_get(cases[i].weapon);
        ow_proj_motion want;
        int32_t mat[9], from[3], carry[3];
        static const int16_t level[3] = {0};
        int k;
        everybody(1, OW_MP_MODE_FFA);
        g_sim.clock.scale = 30;
        body->initialized = 1;
        memcpy(body->angles, aim, sizeof body->angles);
        memcpy(body->view, view, sizeof body->view);
        ow_col_angles_to_matrix(stance, body->obj_rot);
        body->vel[0] = 300;
        body->vel[1] = 1040;
        for (k = 0; k < (int)OW_SIM_MAX_WEAPON_SLOTS; k++)
            rp->combat.weapon_ids[k] = -1;
        rp->combat.weapon_ids[slot] = cases[i].weapon;
        rp->combat.weapon_ammo[slot] = 3;
        rp->combat.pulse_regen_ticks = 20;
        ow_col_angles_to_matrix(cases[i].turned, mat);
        ow_proj_leave(rp->pos, mat, cases[i].muzzle, body->vel, 30, from, carry);
        ow_proj_start(&want, cases[i].weapon, gun->speed, cases[i].along ? cases[i].along : level, carry, NULL, NULL);
        CHECK(ow_combat_fire_slot(&g_sim, cases[i].player, slot) == 1 && pr->active &&
              pr->weapon_id == cases[i].weapon, "weapon %d is fired", cases[i].weapon);
        CHECK(!memcmp(pr->pos, from, sizeof from), "weapon %d leaves its muzzle in slot %d", cases[i].weapon, slot);
        CHECK(!memcmp(pr->move.ang, want.ang, sizeof want.ang) && !memcmp(pr->move.vel, want.vel, sizeof want.vel),
              "weapon %d leaves the way it is aimed from slot %d", cases[i].weapon, slot);
        CHECK(rp->combat.weapon_ammo[slot] == 2 && rp->combat.weapon_cd_ticks[slot] == gun->cooldown_ticks &&
              rp->combat.pulse_regen_ticks == (slot ? 20 : 0), "and costs a round, a wait and what had recharged");
        CHECK(ow_combat_fire_slot(&g_sim, cases[i].player, slot) == 0 && in_flight() == 1, "it has to wait");
        rp->combat.weapon_cd_ticks[slot] = 0;
        if (cases[i].weapon == OW_WEAP_REMOTE_MINE) {
            CHECK(ow_combat_fire_slot(&g_sim, cases[i].player, slot) == 1 && in_flight() == 0 &&
                  rp->combat.weapon_ammo[slot] == 2, "the next press sets the remote mine off");
            continue;
        }
        for (k = 0; k < OW_PROJ_POOL; k++) /* no room for another */
            g_sim.projectiles[k].active = 1;
        CHECK(ow_combat_fire_slot(&g_sim, cases[i].player, slot) == 0 && rp->combat.weapon_ammo[slot] == 2 &&
              rp->combat.weapon_cd_ticks[slot] == 0, "with every pool full it costs nothing");
    }
}

static void test_level(ow_game *game, const char *mission, uint32_t want)
{
    const ow_sim *sim = ow_game_sim(game);
    const ow_dpc_scene *level = &sim->dpc;
    int i, k;
    if (ow_game_load_mission(game, mission, NULL, 1u) != 0) {
        CHECK(0, "%s loads", mission);
        return;
    }
    g_seed = SCENE_SEED;
    begin("levels", -1);
    snprintf(g_of, sizeof g_of, " %s", mission);
    for (i = 0; i < LEVEL_STEPS; i++) {
        const int32_t *squad = sim->mission.units[pick((int32_t)sim->mission.unit_count)].world_pos;
        const int32_t step = 20 + pick(280);
        int32_t prev[3], now[3], eye[3], ground = OW_COL_NO_GROUND_Z;
        ow_proj_world_hit hit;
        ow_col_ray_result ray;
        prev[0] = squad[0] + span(800);
        prev[1] = squad[1] + span(800);
        prev[2] = squad[2] - 96 + pick(260);
        for (k = 0; k < 3; k++)
            now[k] = prev[k] + span(step);
        eye[0] = now[0] + span(400);
        eye[1] = now[1] + span(400);
        eye[2] = squad[2] + pick(200);
        (void)ow_proj_ground_below(level, NULL, NULL, now, &ground, NULL);
        put(ground);
        put(ow_proj_world_ray_test(level, NULL, prev, now, &hit) ? hit.oid : 0);
        put(!ow_col_hierarchy_raycast(level, eye, now, 0, &ray));
        end_row();
    }
    CHECK(g_hash == want, "%s stops shots and hides from blasts where the original does (0x%08X)", mission,
          (unsigned)g_hash);
}

static void test_levels(void)
{
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t i;
    memset(&cfg, 0, sizeof cfg);
    cfg.game_dir = getenv("OW_TEST_GAME_DIR");
    cfg.headless = 1;
    cfg.renderer_name = "none";
    if (cfg.game_dir == NULL || cfg.game_dir[0] == '\0') {
        fprintf(stderr, "SKIP the levels: OW_TEST_GAME_DIR is not set\n");
        return;
    }
    if (ow_game_create(&cfg, &game) != 0) {
        CHECK(0, "the game starts from %s", cfg.game_dir);
        return;
    }
    for (i = 0; i < sizeof level_golden / sizeof level_golden[0]; i++)
        test_level(game, level_golden[i].mission, level_golden[i].want);
    ow_game_destroy(game);
}

int main(void)
{
    int w;
    sim_begin();
    test_slots();
    for (w = 0; w < (int)(sizeof shot_golden / sizeof shot_golden[0]); w++) {
        test_flight(w);
        test_blast(w);
    }
    test_crowd();
    test_touch();
    test_landing();
    test_camera();
    test_seeker_arrived();
    test_whom_it_spares();
    test_mines_that_wait();
    test_mines_and_vehicles();
    test_reach_and_blast();
    test_ball();
    test_player_fires();
    sim_end();
    test_levels();
    fprintf(getenv("OW_PROJ_ROWS") != NULL ? stderr : stdout, "test_projectiles: %d passed, %d failed\n",
            g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
