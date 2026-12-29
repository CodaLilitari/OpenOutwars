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

/* The ordered oracle is independent of the CMP parser. A matching name
 * at the wrong point in the flow must fail, even in the skip run. */
static int cinema;
static unsigned cards, movies, portraits;
static const char *capture_dir;
static unsigned captures;

static void capture(const char *label)
{
    ow_capture_receipt receipt;
    char path[OW_PHASE3_PATH_CAP];
    if (!capture_dir) return;
    int n = snprintf(path, sizeof path, "%s/%03u-%s-%s.png", capture_dir,
                     ++captures, current->stem, label);
    if (n < 0 || (size_t)n >= sizeof path ||
        ow_game_capture_frame(game, path, -1, 0, 0, &receipt) != 0 ||
        receipt.non_black_pct <= 0 || !receipt.sha256_hex[0]) fail("frame capture");
    printf("SCREEN %s %s\n", receipt.sha256_hex, path);
}

static void check_clip(const char *name, unsigned stage, unsigned frame)
{
    ow_shell_presentation clip;
    if (!ow_shell_get_presentation(shell, &clip) || strcmp(clip.name, name) ||
        clip.stage != stage || clip.frame != frame) {
        fprintf(stderr, "Expected %s stage %u at frame %u\n", name, stage, frame);
        fail("unexpected presentation");
    }
}

/* Let every card and clip finish on its own in the cinema run. Before
 * advancing each 50 ms of simulated time, sample the real offline mixer. */
static void watch(const char *name, unsigned stage, int is_movie)
{
    const uint64_t tick = sim->tick;
    ow_shell_screen screen = ow_shell_get_screen(shell);
    ow_shell_presentation clip;
    unsigned duration, elapsed = 0;
    int audible = 0;
    if (ow_game_step(game, 0) != 0 || !ow_shell_get_presentation(shell, &clip))
        fail("missing presentation");
    if (is_movie && (!clip.audio || !clip.frames)) fail("missing movie sound or length");
    duration = is_movie ? (clip.frames * 1000u + 14u) / 15u : 4000u;
    if (!duration || duration > 100000u) fail("unexpected duration");
    while (elapsed < duration) {
        unsigned dt = duration - elapsed < 50u ? duration - elapsed : 50u;
        expect_screen(screen);
        check_clip(name, stage, is_movie ? 1u + elapsed * 15u / 1000u : 1u);
        if (sim->tick != tick) fail("play advanced during a presentation");
        if (elapsed == (is_movie ? 1500u : 0u)) capture(name);
#if defined(OW_STANDALONE_HAVE_AUDIO) && OW_STANDALONE_HAVE_AUDIO
        {
            float samples[4410];
            unsigned count = ((elapsed + dt) * 441u / 10u) - (elapsed * 441u / 10u);
            ow_audio_mix_frames(ow_game_audio(game), samples, count);
            for (unsigned j = 0; j < 2u * count; ++j) {
                if (!isfinite(samples[j])) fail("non-finite mix");
                if (fabsf(samples[j]) > .0001f) audible = 1;
            }
        }
#endif
        if (ow_game_step(game, dt) != 0) fail("presentation step");
        elapsed += dt;
    }
    if (is_movie && !audible) fail("silent movie in offline mixer");
    if (!stage) {
        expect_screen(screen);
        check_clip(name, stage, clip.frames); /* Portrait holds on its last picture. */
    } else if (ow_shell_get_presentation(shell, &clip) && !strcmp(clip.name, name)) {
        fail("presentation did not finish");
    }
    printf("WATCH %s stage=%u duration=%u ms mixed=%d\n", name, stage, duration, audible);
}

static void cue(const char *file, unsigned stage)
{
    int movie = strstr(file, ".avi") != NULL;
#if !defined(OW_HAVE_FFMPEG) || !OW_HAVE_FFMPEG
    if (movie) return;
#endif
    expect_screen(OW_SHELL_CINEMATIC);
    check_clip(file, stage, 1u);
    if (movie) movies++;
    else cards++;
    if (cinema) watch(file, stage, movie);
    else key((cards + movies) % 2 ? OW_DIK_SPACE : OW_DIK_ESCAPE);
}

static void titles(unsigned index)
{
    static const char *const title[] = {
        "tsm1", "tso1", "tso2", "tso3", "tso4", "tso5", "tso6", "tso7",
        "tsa1", "tsa2", "tsa3", "tsa4", "tsa5", "tsr1", "tsr2", "tsr3",
        "tsr4", "tsr5", "tsr6", "tsj1", "tsj2", "tsj3", "tsd1", "tsd2", "tsd3", "tsd4"
    };
    char file[20];
    if (index >= sizeof title / sizeof title[0]) fail("unexpected campaign index");
    if (index == 1 || index == 8 || index == 13 || index == 19 || index == 22) {
        snprintf(file, sizeof file, "%.3s.pcx", title[index]);
        cue(file, 1);
    }
    if (index == 1) cue("oasis01.avi", 2);
    if (index == 8) cue("anubis01.avi", 2);
    if (index == 22) cue("dead01.avi", 2);
    snprintf(file, sizeof file, "%s.pcx", title[index]);
    cue(file, 2);
}

static void portrait(int victory)
{
    expect_screen(victory ? OW_SHELL_DEBRIEF : OW_SHELL_BRIEFING);
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
    char file[32];
    const char *stem = !strcmp(current->stem, "ia01") ? "standin" : current->stem;
    snprintf(file, sizeof file, "%s%c.avi", stem, victory ? 'd' : 'b');
    check_clip(file, 0, 1);
    portraits++;
    if (cinema) watch(file, 0, 1);
#endif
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
    cfg.enable_audio = cinema;
    cfg.visual_mode = enhanced ? OW_VMODE_ENHANCED : OW_VMODE_CLASSIC_SW;
    if (ow_game_create(&cfg, &game) != 0) fail("shell creation");
    shell = ow_game_shell(game);
    if (!shell || ow_shell_set_save_directory(shell, save_directory) != 0) fail("save isolation");
    sim = ow_game_sim_const(game);
    expect_screen(OW_SHELL_MAIN_MENU);
    if (sim->loaded) fail("unexpected mission at startup");
    if (cinema && !ow_game_audio(game)) fail("offline mixer unavailable");
}

static void deploy(int briefing, int loadout)
{
    if (briefing) {
        portrait(0);
        accept();
    }
    if (loadout) {
        expect_screen(OW_SHELL_LOADOUT);
        capture("armory");
        accept();
    }
    if (!strcmp(current->stem, "oasis4")) cue("oasis04.avi", 5);
    if (!strcmp(current->stem, "rag01")) cue("rag01.avi", 5);
    if (!strcmp(current->stem, "jug01")) cue("jug01.avi", 5);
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
    titles(1);
    portrait(0);
    accept();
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
    portrait(0);
    accept();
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
    /* It goes on for 720 ticks after the script has ended it, and not at all after he has died. */
    const uint64_t tick = sim->tick;
    const int result = sim->mission_result;
    for (int i = 0; i < 500 && ow_shell_get_screen(shell) == OW_SHELL_IN_GAME; ++i)
        if (ow_game_step(game, 33) != 0) fail("the time until the end");
    if (sim->ended != result || sim->mission_result != result) fail("another end than the one that was expected");
    if ((sim->tick - tick > 5u) != (result != OW_MISSION_PLAYER_DEAD)) fail("how long it goes on");
}

static void retry_test(int index, const story_tape *plan)
{
    /* Miss Mik01's evacuation, lose Jug01's objective, or die in the
     * field. The last two attempts follow an early part of the actual
     * route, then keep walking (Dead01) or stop flying (Dead04). */
    int prefix = index == 22 ? 2110 : index == 25 ? 1700 : 0;
    int limit = index == 19 ? 1600 : 3000;
    if ((size_t)prefix >= plan->steps) fail("short tape before loss");
    for (int j = 0; j < prefix && running(); ++j) apply(plan->inputs[j]);
    for (int j = 0; j < limit && running(); ++j)
        apply((controls){index == 22 ? OW_SIM_ACT_FORWARD : 0, 0, 0});
    if (index == 19) {
        if (sim->mission_result != OW_MISSION_FAILED || sim->player.hp <= 0)
            fail("expected to lose the objective while idle");
    } else if (sim->mission_result != OW_MISSION_PLAYER_DEAD || sim->player.hp > 0) {
        fail("expected a combat death");
    }
    printf("LOSS %s step=%" PRIu64 " result=%d hp=%d\n",
           current->stem, sim->tick, sim->mission_result, sim->player.hp);
    settle_result();
    read_profile((unsigned)index, (unsigned)index);
    if (index == 21) cue("jug03_b.avi", 8);
    if (index == 22) cue("dead01_b.avi", 8);
    if (index == 25) cue("dead04_b.avi", 8);
    if (index != 25) {
        ow_shell_presentation clip;
        expect_screen(OW_SHELL_DEBRIEF);
        if (ow_shell_get_presentation(shell, &clip)) fail("victory portrait on a loss");
        capture("failed");
        accept();
    }
    if (index == 0) {
        expect_screen(OW_SHELL_CAMPAIGN);
        accept();
        titles(0);
    }
    deploy(index != 0, index == 19 || index == 22);
    if (index == 19) {
        for (int j = 0; j < limit && running(); ++j) apply((controls){0});
        if (sim->mission_result != OW_MISSION_FAILED || sim->player.hp <= 0)
            fail("second objective failure");
        settle_result();
        expect_screen(OW_SHELL_DEBRIEF);
        read_profile(19, 19);
        key(OW_DIK_F2);
        deploy(0, 0); /* F2 bypasses briefing and equipment. */
    }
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
    key(OW_DIK_W); /* the keys themselves write nothing, */
    key(OW_DIK_2);
    ow_game_read_text(game, "w2"); /* but the letters that come with them */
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
        if (i < STORY) titles((unsigned)i);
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
        if (i == 0 || i == 19 || i == 21 || i == 22 || i == 25)
            retry_test(i, &plan[i]);
        capture("deployment");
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
        key(OW_DIK_ESCAPE); /* until it ends it can be paused like any other */
        expect_screen(OW_SHELL_PAUSE);
        key(OW_DIK_ESCAPE);
        expect_screen(OW_SHELL_IN_GAME);
        settle_result();
        if (i != STORY - 1) portrait(1);
        else {
            cue("dead04_a.avi", 6);
            expect_screen(OW_SHELL_MAIN_MENU);
            char json[2048];
            if (ow_shell_serialize_state_json(shell, json, sizeof json) < 0 ||
                !strstr(json, "Campaign complete. Saved in slot 1")) fail("missing completion notice");
            capture("completed");
        }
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
            if (i == 0) cue("mikhal01.avi", 7);
            if (i == 7) cue("oasis07.avi", 7);
            if (i == 12) cue("anubis05.avi", 7);
            if (i == 18) cue("rag06.avi", 7);
            if (i == 21) cue("jug03_a.avi", 7);
        }
        if (i == 7 || i == 18 || i == 24) {
            titles((unsigned)i + 1u);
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
    if (cards != 41) fail("title count");
#if defined(OW_HAVE_FFMPEG) && OW_HAVE_FFMPEG
    if (movies != 20 || portraits != 58) fail("movie/portrait count");
#endif
    printf("Presentations: %u cards, %u movie cues, %u portraits, %u captures.\n",
           cards, movies, portraits, captures);
    puts("Verified New Game, restart, campaign victories, disk resumes, failure, retry, finale return and separate IA01.");
    return 0;
}
