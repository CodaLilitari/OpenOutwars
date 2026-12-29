/* test_player_body.c - what stops a player's body, and how (0x4EAFF0:
 * ow_col_part_collide_world and ow_col_collide_crowd in ow_collide.c), and
 * where a suit's motion puts what is solid of it (0x41580C:
 * ow_body_motion_pose in ow_body_core.c), against outwars.exe
 *
 * tools/emulate_player_body.py puts a player among the models of the suits and
 * the units, and in the levels of all missions, plays the suits' motions, and
 * prints player_body_golden.h; this makes the same scenes from the same seed
 * and compares the hashes. It needs the game's files, so without
 * OW_TEST_GAME_DIR it is skipped. With OW_BODY_ROWS=others, levels or motions
 * the records go to stdout as the tool's --rows prints them. */
#include "standalone/ow_body_core.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_game.h"
#include "standalone/ow_sim.h"
#include "vfs/ow_vfs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "player_body_golden.h"

enum { SKIPPED = 77, SEED = 0x2468ACE1 };

/* Whose model it is. The queens come last: they have the most to show. */
static const struct { const char *name; int32_t type; } k_models[] = {
    {"inf_ma", 100}, {"inf_fa", 150}, {"scout_ma", 100}, {"scout_fa", 150}, {"scout_mj", 100}, {"combat_ma", 200},
    {"combat_fa", 250}, {"combat_mj", 200}, {"assault_ma", 300}, {"assault_fa", 350}, {"assault_mj", 300},
    {"dread_ma", 400}, {"dread_fa", 450},
    {"master", 1000}, {"laborer", 1020}, {"defenderwmortar", 1030}, {"flyingberzerker", 1040},
    {"flyingassassin", 1060}, {"walkingassassin", 1070}, {"walkingbabyassassin", 1080}, {"defenderwmissile", 1090},
    {"turret1", 1100}, {"turret2", 1100}, {"defendersmall", 1110}, {"rail1", 1140}, {"walkberzerker", 1150},
    {"walkingsmallberzerker", 1160}, {"spawn", 1190}, {"hdrop", 1200}, {"walkingmicroassassin", 1210},
    {"hopperfiresupport", 1230}, {"hopperinfighting", 1240}, {"shredder", 1250}, {"royalguard", 1260},
    {"hstrike", 1300}, {"dropship", 5012}, {"strikecraft", 5028}, {"strikedrone", 5028}, {"truck01", 5040},
    {"launcher", 5050}, {"bigtank", 5060}, {"queen", 1170}, {"queen_jug", 1270}};
enum { MODELS = (int)(sizeof k_models / sizeof k_models[0]) };
static ow_dpc_scene g_models[MODELS];
static int32_t g_bounds[MODELS];

/* ---- the scenes ----------------------------------------------------------- */

static uint32_t g_scenes;

static int32_t pick(int32_t n)
{
    g_scenes = g_scenes * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scenes >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

typedef struct someone {
    int32_t model, shown, solid, at[3], joint[3], look, frame;
    int16_t ang[3], bent[3], gun[3];
} someone;

static void pick_someone(someone *w)
{
    static const int32_t suit_reach[3] = {60, 120, 240}, leans[4] = {0, 0, 200, 2047}, bends[3] = {60, 400, 2047};
    int32_t reach, lean, bend, type;
    int k;
    w->model = pick(MODELS + 8);
    if (w->model >= MODELS) w->model = MODELS - 1 - w->model % 2;
    type = k_models[w->model].type;
    if (type < 1000) reach = suit_reach[pick(3)];
    else reach = g_bounds[w->model] * (1 + pick(4)) / 4 + 60;
    lean = leans[pick(4)];
    bend = bends[pick(3)];
    w->shown = pick(12) != 0;
    w->solid = pick(12) != 0;
    for (k = 0; k < 3; k++) w->at[k] = span(reach);
    for (k = 0; k < 3; k++) w->ang[k] = (int16_t)span(k < 2 ? lean : 2047);
    for (k = 0; k < 3; k++) w->joint[k] = span(800);
    for (k = 0; k < 3; k++) w->bent[k] = (int16_t)span(bend);
    w->look = pick(type == 1270 ? 5 : 4);
    w->frame = pick(10);
    w->gun[0] = (int16_t)(0x400 + span(300));
    w->gun[1] = (int16_t)span(100);
    w->gun[2] = (int16_t)span(2047);
    if (pick(2)) w->frame = 9; /* her shell is all open */
}

/* How he stands at part->pos, and how and where he stood before */
static void pick_body(ow_col_part *part, const int32_t pos[3], int32_t old_mat[9], int32_t old_pos[3])
{
    static const int32_t fars[3] = {20, 100, 400};
    const int glide = pick(3) == 0;
    const int32_t tip = glide ? 600 : 150, far_off = fars[pick(3)];
    int16_t ang[3], old_ang[3];
    int k;
    for (k = 0; k < 3; k++) ang[k] = (int16_t)span(k < 2 ? tip : 2047);
    for (k = 0; k < 3; k++) old_ang[k] = (int16_t)(ang[k] + span(40));
    for (k = 0; k < 3; k++) old_pos[k] = pos[k] + span(far_off);
    ow_col_setup_player_part(part, pos, ang, glide);
    ow_col_angles_to_matrix(old_ang, old_mat);
}

/* ---- against the original ------------------------------------------------- */

static uint32_t g_hash;
static int g_rows, g_bad;

static void put(int32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * i)) & 0xFFu)) * 0x01000193u;
    if (g_rows) printf(" %d", (int)v);
}

static void begin(const char *kind)
{
    const char *rows = getenv("OW_BODY_ROWS");
    g_rows = rows != NULL && strcmp(rows, kind) == 0;
    g_hash = 0x811C9DC5u;
    g_scenes = (uint32_t)SEED;
}

static void end(const char *what, uint32_t want)
{
    if (g_hash == want) return;
    fprintf(stderr, "FAIL %s: 0x%08X, not 0x%08X\n", what, (unsigned)g_hash, (unsigned)want);
    g_bad++;
}

/* numbered: with the instance, which the game gives to the parts of a level when
 * it sets it up. The tool leaves that out. */
static void put_hits(const ow_col_hit hits[OW_COL_MAX_PROBES], int numbered)
{
    int32_t stopped = 0;
    int i, k;
    for (i = 0; i < POINTS; i++) stopped |= (hits[i].hit != 0) << i;
    put(stopped);
    for (i = 0; i < POINTS; i++) {
        if (!hits[i].hit) continue;
        for (k = 0; k < 3; k++) put(hits[i].normal[k]);
        put(hits[i].depth);
        put(hits[i].special_id);
        put(numbered ? hits[i].sub_id : 0);
        put(hits[i].surface);
    }
    if (g_rows) putchar('\n');
}

static void among_others(int row)
{
    static ow_col_crowd crowd;
    someone all[OTHERS];
    ow_col_part part;
    ow_col_hit hits[OW_COL_MAX_PROBES];
    int32_t pos[3], old_pos[3], old_mat[9];
    int i, k, count, before;
    for (k = 0; k < 3; k++) pos[k] = span(k < 2 ? 16000 : 4000);
    pick_body(&part, pos, old_mat, old_pos);
    count = 1 + pick(OTHERS);
    for (i = 0; i < count; i++) pick_someone(&all[i]);
    memset(&crowd, 0, sizeof crowd);
    for (i = 0; i < count; i++) {
        const someone *w = &all[i];
        ow_col_visual *v = &crowd.visuals[crowd.count];
        for (before = 0; before < i && all[before].model != w->model; before++) {}
        if (before < i || !w->shown || !w->solid) continue;
        v->model = &g_models[w->model];
        for (k = 0; k < 3; k++) v->pos[k] = pos[k] + w->at[k];
        ow_col_angles_to_matrix(w->ang, v->mat);
        v->suit = k_models[w->model].type < 1000;
        for (k = 0; k < 3; k++) v->joint.pos[k] = (int16_t)w->joint[k];
        memcpy(v->joint.angles, w->bent, sizeof v->joint.angles);
        if (!v->suit) v->pose.type = k_models[w->model].type;
        v->pose.motion = w->look;
        v->pose.frame = w->frame;
        memcpy(v->pose.gun, w->gun, sizeof v->pose.gun);
        crowd.count++;
    }
    ow_col_part_collide_world(NULL, &part, old_mat, old_pos, 1, hits);
    ow_col_collide_crowd(&crowd, 0, &part, old_mat, old_pos, hits);
    if (g_rows) printf("others %d", row);
    put_hits(hits, 1);
}

static void in_level(ow_game *game, const char *mission, uint32_t want)
{
    static const int32_t wides[3] = {200, 1000, 3000};
    const ow_sim *sim = ow_game_sim(game);
    int i;
    if (ow_game_load_mission(game, mission, NULL, 1u) != 0) {
        fprintf(stderr, "FAIL %s does not load\n", mission);
        g_bad++;
        return;
    }
    begin("levels");
    for (i = 0; i < LEVEL_STEPS; i++) {
        const int32_t *squad = sim->mission.units[pick((int32_t)sim->mission.unit_count)].world_pos;
        const int32_t wide = wides[pick(3)];
        ow_col_part part;
        ow_col_hit hits[OW_COL_MAX_PROBES];
        int32_t pos[3], old_pos[3], old_mat[9];
        pos[0] = squad[0] + span(wide);
        pos[1] = squad[1] + span(wide);
        pos[2] = squad[2] - 100 + pick(400);
        pick_body(&part, pos, old_mat, old_pos);
        ow_col_part_collide_world(&sim->dpc, &part, old_mat, old_pos, 1, hits);
        if (g_rows) printf("levels %s %d", mission, i);
        put_hits(hits, 0);
    }
    end(mission, want);
}

/* Joint 1 of the suits, in every motion at every time. Where its way back from
 * the last frame divides evenly the original can lose a unit: that is left out. */
static void in_motion(ow_game *game)
{
    static const int32_t rates[4] = {8, 11, 5, 4};
    const ow_sim *sim = ow_game_sim(game);
    int32_t time;
    int sex, clip, i, k, n = 0;
    if (ow_game_load_mission(game, "Mik01", NULL, 1u) != 0) { /* a network mission does not need them */
        fprintf(stderr, "FAIL no motions\n");
        g_bad++;
        return;
    }
    begin("motions");
    for (sex = 0; sex < 2; sex++) {
        for (clip = 0; clip < 30; clip++) {
            const ow_mc_motion *const motion = &sim->suit_motion[sex][clip];
            const int32_t frames = (int32_t)motion->frame_count;
            for (i = 0; i < 4; i++) {
                const int32_t period = (frames * 2 - 1) * 8 / rates[i];
                for (time = -9; time < period + 4; time++) {
                    ow_motion_pose pose;
                    int32_t now;
                    memset(&pose, 0, sizeof pose);
                    for (k = 0; k < 3; k++) pose.turned[0][k] = (int16_t)span(700);
                    for (k = 0; k < 3; k++) pose.pos[k] = (int16_t)span(700);
                    now = ow_body_motion_pose(&pose, motion, clip, time, rates[i]);
                    if (now > 0 && now % 2 && now / (16 / rates[i]) >= frames - 1 && period > 4)
                        for (k = 0; k < 3; k++)
                            if ((motion->frames[0].root_pos[k] - motion->frames[frames - 1].root_pos[k]) % (period - 2) == 0)
                                pose.pos[k] = 0;
                    if (g_rows) printf("motions %d", n++);
                    for (k = 0; k < 3; k++) put(pose.turned[0][k]);
                    for (k = 0; k < 3; k++) put(pose.pos[k]);
                    put(now);
                    if (g_rows) putchar('\n');
                }
            }
        }
    }
    end("the motions", motions_golden);
}

static void load_models(const ow_game *game)
{
    int i;
    for (i = 0; i < MODELS; i++) {
        char name[40];
        const uint8_t *data;
        uint32_t size;
        (void)snprintf(name, sizeof name, "%s.dpc", k_models[i].name);
        if (ow_ff_vfs_get_slice(ow_game_archives(game)->units_ff, name, &data, &size) != 1 ||
            ow_dpc_parse(data, size, NULL, &g_models[i]) != 0) {
            fprintf(stderr, "FAIL no model %s\n", name);
            g_bad++;
            continue;
        }
        ow_dpc_walk_actor_root(&g_models[i]);
        g_bounds[i] = ow_dpc_actor_radius(data, size, (int16_t)k_models[i].type);
        if (k_models[i].type < 1000 && g_bounds[i] != OW_COL_SUIT_BOUND) {
            fprintf(stderr, "FAIL the bound of %s is %d\n", name, (int)g_bounds[i]);
            g_bad++;
        }
    }
}

int main(void)
{
    const char *dir = getenv("OW_TEST_GAME_DIR");
    ow_game_config cfg;
    ow_game *game = NULL;
    size_t m;
    int i;
    if (dir == NULL || dir[0] == '\0') {
        printf("test_player_body: skipped (it needs the game's files)\n");
        return SKIPPED;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.headless = 1;
    if (ow_game_create(&cfg, &game) != 0) {
        fprintf(stderr, "FAIL the game's files do not open\n");
        return 1;
    }
    load_models(game);
    if (!g_bad) {
        begin("others");
        for (i = 0; i < SCENES; i++) among_others(i);
        end("the others", others_golden);
    }
    for (i = 0; i < MODELS; i++) ow_dpc_free(&g_models[i]);
    for (m = 0; m < sizeof level_golden / sizeof level_golden[0]; m++)
        in_level(game, level_golden[m].mission, level_golden[m].want);
    in_motion(game);
    ow_game_destroy(game);
    fprintf(getenv("OW_BODY_ROWS") != NULL ? stderr : stdout, "test_player_body: %s\n", g_bad ? "failed" : "passed");
    return g_bad != 0;
}
