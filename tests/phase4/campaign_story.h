/* Integration run. Drive the front end via physical key codes. From each
 * deployment onward the simulation receives only the freshly recorded tape.
 * Nothing here selects a mission directly on the shell game or edits a save. */
#if defined(_WIN32)
#include <direct.h>
#include <process.h>
#define story_mkdir(dir) _mkdir(dir)
#define story_rmdir(dir) _rmdir(dir)
#define story_pid() _getpid()
#else
#include <sys/stat.h>
#include <unistd.h>
#define story_mkdir(dir) mkdir(dir, 0700)
#define story_rmdir(dir) rmdir(dir)
#define story_pid() getpid()
#endif

typedef struct story_tape {
    controls *inputs;
    size_t steps;
    char hash[OW_SHA256_HEX_SIZE];
} story_tape;

static ow_shell *shell;
static char save_directory[OW_PHASE3_PATH_CAP], save_path[OW_PHASE3_PATH_CAP];

static void expect_screen(ow_shell_screen expected)
{
    if (ow_shell_get_screen(shell) != expected) {
        char json[2048];
        if (ow_shell_serialize_state_json(shell, json, sizeof json) >= 0)
            fprintf(stderr, "Expected screen %d, got %s\n", (int)expected, json);
        fail("wrong screen");
    }
}

static void key(unsigned code)
{
    uint8_t keys[256] = {0};
    keys[code] = 0x80;
    ow_game_read_keys(game, keys);
    if (keys[code]) fail("menu key leaked to player");
    memset(keys, 0, sizeof keys);
    ow_game_read_keys(game, keys);
    if (ow_game_should_quit(game)) fail("unexpected quit");
}

static void accept(void)
{
    key(OW_DIK_RETURN);
}

static void presentations(void)
{
    /* Like the player pressing Space to skip the current title or movie.
     * Keep a bound so a stuck presentation fails the test. */
    for (int i = 0; i < 12 && ow_shell_get_screen(shell) == OW_SHELL_CINEMATIC; ++i)
        key(OW_DIK_SPACE);
}

static void fresh_directory(const char *base)
{
    for (int i = 0; i < 100; ++i) {
        int n = snprintf(save_directory, sizeof save_directory, "%s/ow-story-%ld-%d",
                         base, (long)story_pid(), i);
        if (n < 0 || (size_t)n >= sizeof save_directory) fail("test directory path");
        if (story_mkdir(save_directory) == 0) {
            n = snprintf(save_path, sizeof save_path, "%s/campaign-1.json", save_directory);
            if (n < 0 || (size_t)n >= sizeof save_path) fail("test save path");
            return;
        }
    }
    fail("cannot create isolated save directory");
}

static void read_profile(unsigned next, unsigned completed)
{
    ow_campaign_save save;
    if (ow_campaign_save_load(save_path, &save) != 0) fail("missing profile");
    if (strcmp(save.profile_name, "w2") || save.gender != 0) fail("wrong pilot");
    if (save.current_mission != next || save.completed_mask != ((1u << completed) - 1u))
        fail("incorrect campaign progress");
    if (save.unlocked_tech != (next == 0 ? 0u : next < 8 ? 1u : next < 13 ? 2u : next < 19 ? 3u : 4u))
        fail("incorrect tech unlock");
}

static void start_shell(const ow_game_config *base, int enhanced)
{
    ow_game_config cfg = *base;
    cfg.enable_shell = cfg.offline = cfg.offscreen = 1;
    cfg.headless = 0;
    cfg.visual_mode = enhanced ? OW_VMODE_ENHANCED : OW_VMODE_CLASSIC_SW;
    if (ow_game_create(&cfg, &game) != 0) fail("shell creation");
    shell = ow_game_shell(game);
    if (!shell || ow_shell_set_save_directory(shell, save_directory) != 0) fail("save isolation");
    sim = ow_game_sim_const(game);
    expect_screen(OW_SHELL_MAIN_MENU);
    if (sim->loaded) fail("unexpected mission at startup");
}

static void deploy(int briefing, int loadout)
{
    presentations();
    if (briefing) {
        expect_screen(OW_SHELL_BRIEFING);
        accept();
        presentations();
    }
    if (loadout) {
        expect_screen(OW_SHELL_LOADOUT);
        accept();
        presentations();
    }
    expect_screen(OW_SHELL_IN_GAME);
    if (!running() || !sim->loaded || sim->tick || strcmp(sim->mission_name, current->stem))
        fail("wrong deployment");
}

static void quit_sortie(void)
{
    key(OW_DIK_ESCAPE);
    expect_screen(OW_SHELL_PAUSE);
    key(OW_DIK_5);
    expect_screen(OW_SHELL_MAIN_MENU);
}

static void resume_to_armory(void)
{
    accept();
    expect_screen(OW_SHELL_CAMPAIGN);
    accept();
    presentations();
    expect_screen(OW_SHELL_BRIEFING);
    accept();
    presentations();
    expect_screen(OW_SHELL_LOADOUT);
}

static void expect_suit(int suit)
{
    char buf[1024], field[40];
    snprintf(field, sizeof field, "\"suit_class\":%d,", suit);
    if (ow_shell_serialize_state_json(shell, buf, sizeof buf) < 0 || !strstr(buf, field))
        fail("unexpected armory suit");
}

static void check_saved_kit(const ow_game_config *config, int enhanced)
{
    ow_campaign_save on_disk;
    presentations();
    expect_screen(OW_SHELL_BRIEFING);
    accept();
    presentations();
    expect_screen(OW_SHELL_LOADOUT);
    expect_suit(OW_SUIT_SCOUT);
    key(enhanced ? OW_DIK_DOWN : OW_DIK_TAB);
    key(enhanced ? OW_DIK_DOWN : OW_DIK_TAB);
    key(OW_DIK_RIGHT);
    expect_suit(OW_SUIT_COMBAT);
    key(OW_DIK_RIGHT);
    expect_suit(OW_SUIT_SCOUT); /* Tech 1 has no Assault or Dreadnaut. */
    key(OW_DIK_LEFT);
    expect_suit(OW_SUIT_COMBAT);
    if (enhanced) {
        key(OW_DIK_UP);
        key(OW_DIK_UP);
    } else key(OW_DIK_TAB);
    accept();
    deploy(0, 0);
    if (sim->player.combat.suit_class != OW_SUIT_COMBAT ||
        sim->player.combat.weapon_ids[2] != OW_WEAP_ROCKET_POD)
        fail("selected Combat suit not equipped");
    quit_sortie();
    read_profile(1, 1);
    if (ow_campaign_save_load(save_path, &on_disk) || !on_disk.custom_loadout ||
        on_disk.suit_class != OW_SUIT_COMBAT) fail("equipment not saved");
    ow_game_destroy(game);
    game = NULL;
    sim = NULL;
    start_shell(config, enhanced);
    resume_to_armory();
    expect_suit(OW_SUIT_COMBAT);
    accept();
    deploy(0, 0);
    if (sim->player.combat.suit_class != OW_SUIT_COMBAT) fail("equipment lost on resume");
    quit_sortie();
    resume_to_armory();
    if (enhanced) {
        key(OW_DIK_2);
        key(OW_DIK_UP);
        key(OW_DIK_UP);
        key(OW_DIK_UP);
    } else key(OW_DIK_R);
    expect_suit(OW_SUIT_SCOUT);
    accept();
    deploy(0, 0);
    if (sim->player.combat.suit_class != OW_SUIT_SCOUT || sim->player.combat.weapon_ids[2] != -1)
        fail("failed to restore the original equipment");
    read_profile(1, 1);
}

static void settle_result(void)
{
    const uint64_t tick = sim->tick;
    const int result = sim->mission_result;
    for (int i = 0; i < 100 && ow_shell_get_screen(shell) == OW_SHELL_IN_GAME; ++i) {
        if (ow_game_step(game, 33) != 0) fail("debrief delay");
        if (sim->tick != tick || sim->mission_result != result) fail("result changed during debrief delay");
    }
    presentations();
}

static void retry_test(void)
{
    for (int i = 0; i < 1600 && running(); ++i) apply((controls){0});
    if (sim->mission_result != OW_MISSION_FAILED || sim->player.hp <= 0)
        fail("expected to lose the objective while idle");
    settle_result();
    expect_screen(OW_SHELL_DEBRIEF);
    read_profile(19, 19);
    accept();
    deploy(0, 0);
}

static int play_story(const ow_game_config *config, const char *base, int enhanced)
{
    enum { N = sizeof routes / sizeof routes[0], STORY = 26 };
    story_tape plan[N] = {0};
    current = &routes[0];
    fresh_directory(base);
    if (N != STORY + 1) fail("expected 26 campaign missions and one exercise");

    /* First reproduce the direct runs. Retain controls only, never game state. */
    for (int i = 0; i < N; ++i) {
        current = &routes[i];
        length = 0;
        load_mission();
        current->play();
        require_victory(plan[i].hash);
        plan[i].steps = length;
        plan[i].inputs = malloc(length * sizeof *tape);
        if (!plan[i].inputs) fail("input allocation");
        memcpy(plan[i].inputs, tape, length * sizeof *tape);
    }
    ow_game_destroy(game);
    game = NULL;
    sim = NULL;
    current = &routes[0];
    start_shell(config, enhanced);
    accept();
    expect_screen(OW_SHELL_CAMPAIGN);
    key(OW_DIK_DOWN);
    accept();
    expect_screen(OW_SHELL_ENLIST);
    key(OW_DIK_W);
    key(OW_DIK_2);
    accept();
    read_profile(0, 0);
    for (int i = 0; i < N; ++i) {
        char hash[OW_SHA256_HEX_SIZE];
        current = &routes[i];
        if (i == STORY) {
            expect_screen(OW_SHELL_MAIN_MENU);
            key(OW_DIK_DOWN);
            accept();
            expect_screen(OW_SHELL_SKIRMISH);
            accept();
        }
        if (i == 1) check_saved_kit(config, enhanced);
        else deploy(i != 0, i != 0 && i != 14 && i != 21 && i != 25);
        if (i == 0) {
            for (int frame = 0; frame < 43; ++frame) apply(plan[i].inputs[frame]);
            key(OW_DIK_ESCAPE);
            expect_screen(OW_SHELL_PAUSE);
            if (ow_game_step(game, 45) != 0 || sim->tick != 43) fail("pause advanced play");
            key(OW_DIK_4);
            deploy(0, 0);
        }
        if (i == 19) retry_test();
        length = plan[i].steps;
        for (size_t j = 0; j < length; ++j) {
            if (!running()) fail("premature campaign result");
            apply(plan[i].inputs[j]);
        }
        require_victory(hash);
        if (strcmp(hash, plan[i].hash)) fail("shell and direct runs diverged");
        printf("PASS %s  steps=%zu hp=%d armor=%d trigger=%u sha256=%s\n",
               current->stem, length, sim->player.hp, sim->player.armor, current->trigger, hash);
        fflush(stdout);
        free(plan[i].inputs);
        key(OW_DIK_ESCAPE);
        expect_screen(OW_SHELL_IN_GAME); /* A result cannot be restarted or abandoned in the delay. */
        settle_result();
        if (i != STORY - 1) expect_screen(OW_SHELL_DEBRIEF);
        else expect_screen(OW_SHELL_MAIN_MENU);
        if (i == 0) {
            key(enhanced ? OW_DIK_DOWN : OW_DIK_UP);
            accept(); /* Save. Keep the debrief open. */
            expect_screen(OW_SHELL_DEBRIEF);
            key(enhanced ? OW_DIK_UP : OW_DIK_DOWN);
        }
        read_profile(i >= STORY - 1 ? STORY - 1 : (unsigned)i + 1,
                     i >= STORY ? STORY : (unsigned)i + 1);
        if (i != STORY - 1) {
            accept();
            presentations();
        }
        if (i == 7 || i == 18 || i == 24) {
            /* Finish the outgoing mission including any presentation, then
             * back out of the next briefing. Resume must read from disk. */
            expect_screen(OW_SHELL_BRIEFING);
            key(OW_DIK_ESCAPE);
            expect_screen(OW_SHELL_CAMPAIGN);
            ow_game_destroy(game);
            game = NULL;
            sim = NULL;
            start_shell(config, enhanced);
            accept();
            expect_screen(OW_SHELL_CAMPAIGN);
            key(OW_DIK_DOWN);
            accept();
            expect_screen(OW_SHELL_ENLIST);
            accept(); /* Never replace a pilot on the first confirmation. */
            expect_screen(OW_SHELL_ENLIST);
            key(OW_DIK_ESCAPE);
            expect_screen(OW_SHELL_CAMPAIGN);
            read_profile((unsigned)i + 1, (unsigned)i + 1);
            accept();
        }
    }
    expect_screen(OW_SHELL_MAIN_MENU);
    ow_game_destroy(game);
    game = NULL;
    sim = NULL;
    if (remove(save_path) || story_rmdir(save_directory)) fail("unexpected files in isolated profile");
    puts("Verified New Game, restart, campaign victories, disk resumes, failure, retry, finale return and separate IA01.");
    return 0;
}
