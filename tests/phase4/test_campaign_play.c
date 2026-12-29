/* Play the supplied single-player missions through the standalone game's
 * controls. The route planner can read the world. Its second pass can only
 * replay keys and mouse motion. Neither can write to the simulation.
 *
 * Each mission must reach its own .MIS completion trigger and give the game
 * a victory while the player is alive. A timeout, failed step, different
 * final state on replay or premature result is a test failure.
 */
#include "platform/ow_dik_map.h"
#include "audio/ow_audio.h"
#include "standalone/ow_ai.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_shell.h"
#include "standalone/ow_game.h"

#include <inttypes.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SEED = 42, MAX_STEPS = 120000 };

typedef struct controls {
    uint64_t keys;
    int32_t dx, dy;
} controls;

typedef struct route {
    const char *stem;
    unsigned trigger;
    unsigned step_ms; /* Fixed for the whole run, including replay. */
    void (*play)(void);
} route;

static ow_game *game;
static const ow_sim *sim;
static controls *tape;
static size_t length;
static const route *current;

static void fail(const char *reason)
{
    fprintf(stderr, "FAIL %s: %s", current->stem, reason);
    if (sim != NULL && sim->loaded)
        fprintf(stderr, " at step %" PRIu64 ", result %d, health %d, position (%d,%d,%d)",
                sim->tick, sim->mission_result, sim->player.hp,
                sim->player.pos[0], sim->player.pos[1], sim->player.pos[2]);
    fputc('\n', stderr);
    exit(1);
}

static void apply(controls in)
{
    ow_sim_input input = {0};
    input.actions = in.keys;
    input.mouse_dx = in.dx;
    input.mouse_dy = in.dy;
    input.scripted = 1;
    ow_game_set_input(game, &input);
    if (ow_game_step(game, current->step_ms) != 0) fail("game step");
}

static int running(void)
{
    return sim->mission_result == OW_MISSION_RUNNING;
}

static void send_controls(uint64_t keys, int32_t dx, int32_t dy)
{
    controls in = {keys, dx, dy};
    if (length >= MAX_STEPS) fail("route exceeded time budget");
    tape[length++] = in;
    apply(in);
}

static void hold(uint64_t keys, int steps)
{
    for (int i = 0; i < steps && running(); ++i) send_controls(keys, 0, 0);
}

static void rest(int steps)
{
    hold(0, steps);
}

/* The engine stores positions in 32nds and angles in turns of 4096 units.
 * At the default sensitivity two yaw units equal one horizontal mouse count.
 * Limit both axes even when turning round to face a new waypoint. */
static double angle(double x, double y)
{
    return atan2(x, y) * (2048.0 / 3.141592653589793);
}

static int mouse_turn(double target, int facing)
{
    int d = (int)round((target - facing) * 0.5);
    d = ((d + 1024) & 2047) - 1024;
    return d > 180 ? 180 : d < -180 ? -180 : d;
}

static void move_to(double x, double y, double z, double radius, double climb,
                    int steps, int brake, int fly, uint64_t keys)
{
    for (int i = 0; i < steps && running(); ++i) {
        const double dx = x - sim->player.pos[0] / 32.0;
        const double dy = y - sim->player.pos[1] / 32.0;
        const double dz = z - sim->player.pos[2] / 32.0;
        const double distance = hypot(dx, dy);
        const double speed = sim->player.combat.body.vel[1] * 0.00128;
        int turn = mouse_turn(angle(dx, dy), sim->player.combat.body.angles[2]);
        uint64_t action = OW_SIM_ACT_FORWARD;

        if (distance < radius && (!fly || fabs(dz) < radius)) return;
        if (distance <= 1) turn = 0;
        if (brake) {
            if (distance < speed * 8.7 + 2) action = OW_SIM_ACT_BACK;
            else if (distance < 3.5 || distance < speed * 12 + 3) action = 0;
        }
        if (fly) {
            /* Request a short arc, descend as the waypoint approaches,
             * then feather the jets to brake the fall. */
            const double height = dz + fmax(0, fmin(climb, (distance - 12) * 0.55));
            const double wanted = height > 0 ? fmin(1400, sqrt(85000 * height))
                                             : fmax(-1750, -sqrt(-80000 * height));
            if (height > -1000 && wanted > sim->player.combat.body.vel[2] - 15)
                action |= OW_SIM_ACT_JUMP;
        }
        send_controls(action | keys, turn, 0);
    }
}

static void walk(double x, double y, double radius, int steps, int brake)
{
    move_to(x, y, 0, radius, 0, steps, brake, 0, 0);
}

static void fly_to(double x, double y, double z, double radius, double climb, int steps)
{
    move_to(x, y, z, radius, climb, steps, 1, 1, 0);
}

/* Aim at a place, destructible or individual squad member. The optional
 * lead is in updates of the target's observed motion. The game still does
 * the firing, shot travel, line of sight, collision and damage. */
enum target { PLACE, STRUCTURE, MEMBER };
static void fire_at(enum target kind, int id, int member, uint64_t keys, int steps,
                    int lead, double x, double y, double z)
{
    double last[3] = {0}, velocity[3] = {0};
    for (int i = 0; i < steps && running(); ++i) {
        const int32_t *pos = NULL;
        ow_ai_member_view view;
        double point[3] = {x, y, z};
        int turn, pitch;
        if (kind == STRUCTURE) {
            if (id < 0 || id >= sim->structures.count) fail("missing structure");
            if (!sim->structures.slots[id].active) return;
            pos = sim->structures.slots[id].pos;
        } else if (kind == MEMBER) {
            if ((uint32_t)id >= sim->unit_count) fail("missing unit");
            if (!sim->units[id].active || !sim->units[id].alive) return;
            if (ow_ai_member_get(sim, (uint32_t)id, member, &view)) {
                if (!view.alive) return;
                pos = view.pos;
            } else {
                pos = sim->units[id].pos;
            }
        }
        for (int k = 0; k < 3; ++k) {
            if (pos != NULL) {
                point[k] += pos[k] / 32.0;
                if (i) velocity[k] = velocity[k] * 0.55 + (point[k] - last[k]) * 0.45;
                last[k] = point[k];
                point[k] += lead * velocity[k];
            }
            point[k] -= sim->player.pos[k] / 32.0;
        }
        turn = mouse_turn(angle(point[0], point[1]),
                          sim->player.combat.body.angles[2] + sim->player.combat.body.aim_off[2]);
        pitch = (int)round(angle(-point[2], hypot(point[0], point[1])))
                - sim->player.combat.body.aim_off[0] - sim->player.combat.body.angles[0];
        if (abs(pitch) > 350) pitch = pitch > 0 ? 350 : -350;
        send_controls(i < 2 || abs(turn) > 14 || abs(pitch) > 21 ? keys & 255u : keys,
                      turn, pitch);
    }
}

static void engage(int id, int member, uint64_t weapon, int steps, int lead)
{
    fire_at(MEMBER, id, member, weapon, steps, lead, 0, 0, 0);
}

#define PRIMARY OW_SIM_ACT_FIRE_PRIMARY
#define FIRE(slot) OW_SIM_ACT_FIRE_WEAPON(slot)
#define JETS OW_SIM_ACT_JUMP

#include "campaign_routes.h"

static void require_victory(char hash[OW_SHA256_HEX_SIZE])
{
    if (sim->mission_result != OW_MISSION_VICTORY) fail("no victory");
    if (sim->player.hp <= 0) fail("player did not survive");
    if (sim->tick != length) fail("input count differs from steps played");
    if (current->trigger >= sim->mission.trigger_count ||
        !sim->trigger_fire_count[current->trigger]) fail("completion trigger did not fire");
    ow_sim_compute_state_hash(sim, hash);
}

static void load_mission(void)
{
    if (ow_game_load_mission(game, current->stem, NULL, SEED) != 0) fail("mission load");
    sim = ow_game_sim_const(game);
    if (sim == NULL || !sim->loaded || sim->tick != 0 || !running()) fail("dirty start");
}

static void play_twice(void)
{
    char planned[OW_SHA256_HEX_SIZE], played[OW_SHA256_HEX_SIZE];
    length = 0;
    load_mission();
    current->play();
    require_victory(planned);
    load_mission();
    for (size_t i = 0; i < length; ++i) {
        if (!running()) fail("premature result on replay");
        apply(tape[i]);
    }
    require_victory(played);
    if (strcmp(played, planned)) fail("replay hash differs");
    printf("PASS %s  steps=%zu hp=%d armor=%d trigger=%u sha256=%s\n",
           current->stem, length, sim->player.hp, sim->player.armor, current->trigger, played);
    fflush(stdout);
}

#include "campaign_story.h"

int main(int argc, char **argv)
{
    ow_game_config cfg;
    int count = 0;
    const char *dir = getenv("OW_TEST_GAME_DIR");
    if (dir == NULL || !*dir) {
        puts("SKIP campaign play (set OW_TEST_GAME_DIR to the GOG installation)");
        return 77;
    }
    ow_game_config_defaults(&cfg);
    cfg.game_dir = dir;
    cfg.renderer_name = "none";
    cfg.headless = 1;
    cfg.enable_shell = cfg.enable_audio = cfg.enable_input = 0;
    cfg.detail_level = 2;
    if (ow_game_create(&cfg, &game) != 0) return 1;
    tape = (controls *)calloc(MAX_STEPS, sizeof *tape);
    if (tape == NULL) return 1;
    cinema = argc == 3 && (!strcmp(argv[1], "--cinema") || !strcmp(argv[1], "--cinema-enhanced"));
    if (cinema) {
#if !defined(OW_HAVE_FFMPEG) || !OW_HAVE_FFMPEG || !OW_STANDALONE_HAVE_AUDIO
        puts("SKIP cinema run (requires FFmpeg and the audio mixer)");
        ow_game_destroy(game);
        free(tape);
        return 77;
#else
        capture_dir = getenv("OW_STORY_CAPTURES");
        if (capture_dir && !*capture_dir) capture_dir = NULL;
#endif
    }
    if (argc == 3 && (cinema || !strcmp(argv[1], "--story") || !strcmp(argv[1], "--enhanced"))) {
        int result = play_story(&cfg, argv[2], strstr(argv[1], "enhanced") != NULL);
        free(tape);
        return result;
    }
    for (size_t i = 0; i < sizeof routes / sizeof routes[0]; ++i) {
        current = &routes[i];
        if (argc == 1 || (argc == 2 && !strcmp(current->stem, argv[1]))) {
            play_twice();
            ++count;
        }
    }
    free(tape);
    ow_game_destroy(game);
    if (count == 0) {
        fprintf(stderr, "Expected no argument, one mission stem or --story/--enhanced/--cinema/--cinema-enhanced <scratch directory>.\n");
        return 2;
    }
    printf("Verified %d mission victories and %d control replays.\n", count, count);
    return 0;
}
