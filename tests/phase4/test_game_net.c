/* test_game_net.c - a network game in the engine (ow_game_net.h)
 *
 * Several engines in one process, connected by the transport inside it. They play a small mission of ours, which one
 * of them has not got at first, and with the game's files (OW_TEST_GAME_DIR, only read) one of its own. */
#include "../phase3/ow_test.h"
#include "mission_file.h"

#include "net/ow_net_transport.h"
#include "standalone/ow_game.h"
#include "standalone/ow_game_net.h"
#include "standalone/ow_peers.h"

#if defined(_WIN32)
#  include <direct.h>
#  define make_dir(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define make_dir(p) mkdir(p, 0755)
#endif

enum { ENGINES = 4 };

static char tmp[400];

static ow_game *engine(const char *name, const char *missions, int launch)
{
    ow_game_config cfg;
    ow_game *g = NULL;
    ow_game_config_defaults(&cfg);
    cfg.game_dir        = getenv("OW_TEST_GAME_DIR");
    cfg.renderer_name   = "none";
    cfg.headless        = 1;
    cfg.net_backend     = "loopback";
    cfg.net_callsign    = name;
    cfg.mp_missions_dir = missions;
    cfg.mp_launch       = launch;
    if (ow_game_create(&cfg, &g) != 0) g = NULL;
    return g;
}

static void frames(ow_game *const *g, int n)
{
    int i;
    while (n-- > 0) {
        for (i = 0; i < ENGINES; i++)
            if (g[i] != NULL) (void)ow_game_step(g[i], 33u);
        ow_net_loopback_hub_advance_ms(NULL, 33u);
    }
}

static ow_net_session *session(ow_game *g) { return ow_game_net_session(g); }
static ow_room_state state(ow_game *g) { return ow_net_session_state(session(g)); }
static const ow_room *room(ow_game *g) { return ow_net_session_room(session(g)); }

static void ready(ow_game *const *g)
{
    int i;
    for (i = 0; i < ENGINES; i++)
        if (g[i] != NULL) OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(g[i]), 1), OW_NET_OK);
}

static void where(char *out, size_t cap, const char *dir, const char *name)
{
    if (dir != NULL) (void)snprintf(out, cap, "%s/%s/%s.mis", tmp, dir, name);
    else (void)snprintf(out, cap, "%s/%s", tmp, name);
}

/* How many see somebody somewhere else than where he is. He may have gone on until the others hear of it, and a man
 * falls 155 units in an update at most. */
static int far_off(ow_game *const *g)
{
    int a, b, k, n = 0;
    for (a = 0; a < ENGINES; a++) {
        for (b = 0; b < ENGINES; b++) {
            const ow_sim_remote_player *seen;
            int32_t most = 0;
            if (a == b || g[a] == NULL || g[b] == NULL) continue;
            seen = &ow_game_sim(g[a])->players[ow_game_sim(g[b])->local_player_slot];
            for (k = 0; k < 3; k++) {
                const int32_t d = abs(seen->pos[k] - ow_game_sim(g[b])->player.pos[k]);
                if (d > most) most = d;
            }
            n += !seen->active || most > 2 * 155;
        }
    }
    return n;
}

/* ---- what a mission's file says ------------------------------------------------- */

static void test_a_mission_says(void)
{
    static mission_file f;
    static char names[64][OW_NET_NAME_CAP];
    char dir[480], path[512], title[32];
    ow_game *g;
    ow_room r;
    int i, there = 0;
    where(dir, sizeof dir, NULL, "says");
    (void)make_dir(dir);
    mission_file_make(&f, "Three", 5, OW_MP_MODE_CTF, 0x1Au, 2, "");
    where(path, sizeof path, "says", "three");
    OW_ASSERT_EQ_INT(mission_file_write(&f, path), 0);
    mission_file_make(&f, "Odd", 1, 77, 0xE5u, 9, "");
    where(path, sizeof path, "says", "odd");
    OW_ASSERT_EQ_INT(mission_file_write(&f, path), 0);
    mission_file_make(&f, "Alone", 0, 0, 0u, 1, "");
    where(path, sizeof path, "says", "alone");
    OW_ASSERT_EQ_INT(mission_file_write(&f, path), 0);

    g = engine("Red", dir, 0);
    OW_ASSERT(g != NULL);
    memset(&r, 0, sizeof r);
    r.max_players = 7;
    r.rules       = 15u << OW_PEER_RULE_MINUTES | 40u << OW_PEER_RULE_POINTS | 1u << OW_PEER_RULE_PICKUPS;
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "three", &r), 0);
    OW_ASSERT_STREQ(r.mission, "three");
    OW_ASSERT_STREQ(r.mission_url, "three.mis"); /* one can ask for it */
    OW_ASSERT_EQ_INT(r.mode, OW_MP_MODE_CTF);
    OW_ASSERT_EQ_INT(r.max_players, 5);
    /* they come back, there are no pickups, the radar and the names are on; the time and the points stay */
    OW_ASSERT_EQ_U32(r.rules, 15u << OW_PEER_RULE_MINUTES | 40u << OW_PEER_RULE_POINTS | 1u << OW_PEER_RULE_COME_BACK |
                                  1u << OW_PEER_RULE_RADAR | 1u << OW_PEER_RULE_NAMES);
    OW_ASSERT_EQ_U32(r.allowed, ow_room_of_tech(2));
    /* a file can have anything */
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "odd", &r), 0);
    OW_ASSERT_EQ_INT(r.mode, OW_MP_MODE_FFA);
    OW_ASSERT_EQ_INT(r.max_players, 5);
    OW_ASSERT_EQ_U32(r.allowed, ow_room_of_tech(4));
    OW_ASSERT_EQ_U32(r.rules >> 27, 1u << (OW_PEER_RULE_PICKUPS - 27) | 1u << (29 - 27));
    /* but not every one is for several, or there, or here */
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "alone", &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "nobody", &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "../says/three", &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "", &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, NULL, &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_host(g, "alone", -1, NULL, NULL, NULL), OW_NET_ERR_NOT_FOUND);
    OW_ASSERT_EQ_INT(ow_game_net_connect(g, "", NULL, NULL), OW_NET_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_game_net_mission(NULL, "three", &r), -1);
    OW_ASSERT_EQ_INT(ow_game_net_connect(NULL, "x", NULL, NULL), OW_NET_ERR_INVALID);
    /* all that are there, by their names, and what they are called */
    OW_ASSERT(ow_game_net_missions(g, names, 64u) >= 3u);
    for (i = 0; i < 64 && names[i][0] != '\0'; i++) there += strcmp(names[i], "three") == 0 || strcmp(names[i], "alone") == 0;
    OW_ASSERT_EQ_INT(there, 2);
    OW_ASSERT_EQ_U32(ow_game_net_missions(g, names, 1u), 1u);
    OW_ASSERT_EQ_INT(ow_game_net_mission(g, "three", &r), 0);
    ow_game_net_title(g, &r, title, sizeof title);
    OW_ASSERT_STREQ(title, "Three");
    r.mission_hash[0] ^= 1u; /* somebody else's of the same name */
    ow_game_net_title(g, &r, title, sizeof title);
    OW_ASSERT_STREQ(title, "three");
    ow_game_destroy(g);
}

/* ---- somebody has not got it ------------------------------------------------------ */

static void test_somebody_lacks_it(void)
{
    static mission_file f, other;
    char dirs[2][480], path[512], json[16384];
    ow_game *g[ENGINES] = {NULL};
    int i;
    where(dirs[0], sizeof dirs[0], NULL, "host");
    where(dirs[1], sizeof dirs[1], NULL, "guest");
    for (i = 0; i < 2; i++) (void)make_dir(dirs[i]);
    mission_file_make(&f, "Ours", 6, OW_MP_MODE_TEAM_WAR, 0x1Fu, 4, "");
    mission_file_make(&other, "Not Ours", 6, OW_MP_MODE_TEAM_WAR, 0x1Fu, 4, "");
    where(path, sizeof path, "host", "ours");
    OW_ASSERT_EQ_INT(mission_file_write(&f, path), 0);
    where(path, sizeof path, "guest", "ours");
    (void)remove(path);

    for (i = 0; i < 2; i++) OW_ASSERT((g[i] = engine(i ? "Coda" : "Red", dirs[i], 0)) != NULL);
    OW_ASSERT_EQ_INT(ow_game_net_host(g[0], "ours", -1, "", "The Field", NULL), 0);
    OW_ASSERT_EQ_INT(ow_game_net_connect(g[1], "here", NULL, NULL), 0);
    frames(g, 5);
    OW_ASSERT_EQ_INT(state(g[1]), OW_ROOM_WAITING);
    OW_ASSERT_STREQ(room(g[1])->name, "The Field");
    OW_ASSERT_EQ_INT(room(g[1])->mode, OW_MP_MODE_TEAM_WAR);
    OW_ASSERT(room(g[0])->seat[1].lacks && !room(g[0])->seat[0].lacks);
    /* so he cannot be ready, and it does not begin */
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(g[0]), 1), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(g[1]), 1), OW_NET_ERR_STATE);
    frames(g, 3);
    OW_ASSERT(room(g[0])->seat[0].ready && !room(g[0])->seat[1].ready);
    OW_ASSERT(!ow_net_session_can_launch(session(g[0])));
    /* one that is only called the same is no use */
    OW_ASSERT_EQ_INT(mission_file_write(&other, path), 0);
    frames(g, 90);
    OW_ASSERT(room(g[0])->seat[1].lacks);
    /* and then it is there */
    OW_ASSERT_EQ_INT(mission_file_write(&f, path), 0);
    frames(g, 90);
    OW_ASSERT(!room(g[0])->seat[1].lacks);
    ready(g);
    frames(g, 3);
    OW_ASSERT_EQ_INT(ow_net_session_launch(session(g[0])), OW_NET_OK);
    frames(g, 60);
    for (i = 0; i < 2; i++) {
        OW_ASSERT_EQ_INT(state(g[i]), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(ow_game_sim(g[i])->local_player_slot, i);
        OW_ASSERT(ow_game_sim(g[i])->tick > 40u);
        OW_ASSERT_STREQ(ow_game_sim(g[i])->peers->set.name[1], "Coda");
    }
    OW_ASSERT(ow_game_sim(g[0])->players[0].combat.team != ow_game_sim(g[0])->players[1].combat.team);
    OW_ASSERT_EQ_INT(far_off(g), 0);
    OW_ASSERT(ow_game_net_json(g[1], json, sizeof json) > 0);
    OW_ASSERT(strstr(json, "\"state\":\"playing\"") != NULL && strstr(json, "\"table\":[{\"slot\":0,\"name\":\"Red\"") != NULL);
    OW_ASSERT(ow_game_net_json(g[1], json, 300u) < 0);
    OW_ASSERT(ow_game_net_json(g[1], json, 4u) < 0);

    /* The host goes back to the room, and the other one plays on without him. Then he goes back, too. */
    ow_net_session_back(session(g[0]));
    frames(g, 5);
    OW_ASSERT_EQ_INT(state(g[0]), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(state(g[1]), OW_ROOM_PLAYING);
    OW_ASSERT(!ow_game_sim(g[1])->players[0].active && ow_game_sim(g[1])->peers->set.host == 1);
    ow_net_session_back(session(g[1]));
    frames(g, 5);
    OW_ASSERT_EQ_INT(state(g[1]), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(room(g[0])->on, 0);

    /* The file goes away when both have said that they are ready. Then he cannot load it, and nobody waits for him. */
    ready(g);
    frames(g, 3);
    (void)remove(path);
    OW_ASSERT_EQ_INT(ow_net_session_launch(session(g[0])), OW_NET_OK);
    frames(g, 10);
    OW_ASSERT_EQ_INT(state(g[0]), OW_ROOM_PLAYING);
    OW_ASSERT_EQ_INT(state(g[1]), OW_ROOM_WAITING);
    OW_ASSERT(ow_game_sim(g[0])->players[0].active && !ow_game_sim(g[0])->players[1].active);

    /* And when the host is gone there is no room any more. */
    ow_game_net_disconnect(g[0]);
    frames(g, 5);
    OW_ASSERT(state(g[0]) == OW_ROOM_NONE && state(g[1]) == OW_ROOM_NONE && room(g[1]) == NULL);
    OW_ASSERT_EQ_INT(ow_net_session_why(session(g[1])), OW_REFUSED_GONE);
    for (i = 0; i < 2; i++) ow_game_destroy(g[i]);
}

/* ---- without menus ------------------------------------------------------------------ */

static void test_by_themselves(void)
{
    char dir[480];
    ow_game *g[ENGINES] = {NULL};
    int i;
    where(dir, sizeof dir, NULL, "host");
    for (i = 0; i < 3; i++) OW_ASSERT((g[i] = engine(i == 0 ? "Red" : i == 1 ? "Coda" : "Vespera", dir, 3)) != NULL);
    OW_ASSERT_EQ_INT(ow_game_net_host(g[0], "ours", OW_MP_MODE_FFA, "", NULL, NULL), 0);
    OW_ASSERT_EQ_INT(ow_game_net_connect(g[1], "here", NULL, NULL), 0);
    frames(g, 30);
    OW_ASSERT_EQ_INT(state(g[0]), OW_ROOM_WAITING); /* there are only two */
    OW_ASSERT(room(g[0])->seat[1].ready);
    OW_ASSERT_EQ_INT(ow_game_net_connect(g[2], "here", "Nua", NULL), 0);
    frames(g, 30);
    for (i = 0; i < 3; i++) {
        OW_ASSERT_EQ_INT(state(g[i]), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(ow_game_sim(g[i])->mp_mode, OW_MP_MODE_FFA);
        OW_ASSERT_STREQ(ow_game_sim(g[i])->peers->set.name[2], "Nua");
    }
    OW_ASSERT_EQ_INT(far_off(g), 0);
    for (i = 0; i < 3; i++) ow_game_destroy(g[i]);
}

/* ---- one of the game's own ------------------------------------------------------------- */

static void test_one_of_the_games_own(void)
{
    static const char *const NAMES[ENGINES] = {"Red", "Coda", "Vespera", "Lily"};
    ow_game *g[ENGINES] = {NULL};
    ow_sim_input in;
    int i, turn, far = 0;
    if (getenv("OW_TEST_GAME_DIR") == NULL) {
        puts("SKIP a mission of the game's own (OW_TEST_GAME_DIR unset)");
        return;
    }
    for (i = 0; i < ENGINES; i++) OW_ASSERT((g[i] = engine(NAMES[i], tmp, ENGINES)) != NULL);
    OW_ASSERT_EQ_INT(ow_game_net_host(g[0], "rag2m", OW_MP_MODE_TEAM_WAR, "", NULL, NULL), 0);
    OW_ASSERT_STREQ(room(g[0])->mission_url, ""); /* everybody has got it */
    for (i = 1; i < ENGINES; i++) OW_ASSERT_EQ_INT(ow_game_net_connect(g[i], "here", NULL, NULL), 0);
    frames(g, 20);
    for (i = 0; i < ENGINES; i++) OW_ASSERT_EQ_INT(state(g[i]), OW_ROOM_PLAYING);
    /* they run about and shoot, each somewhere else */
    for (turn = 0; turn < 20; turn++) {
        for (i = 0; i < ENGINES; i++) {
            memset(&in, 0, sizeof in);
            in.actions = OW_SIM_STICK_UP | ((turn + i) % 3 ? 0u : OW_SIM_ACT_FIRE_PRIMARY) |
                         ((turn + 2 * i) % 5 ? 0u : OW_SIM_STICK_RIGHT) | ((turn + i) % 7 ? 0u : OW_SIM_ACT_JUMP);
            ow_game_set_input(g[i], &in);
        }
        frames(g, 30);
        for (i = 0; i < ENGINES; i++) OW_ASSERT_EQ_INT(state(g[i]), OW_ROOM_PLAYING);
        far += far_off(g);
    }
    /* Whoever falls out of the world is at a mark again at once, and that the others hear a little later. */
    OW_ASSERT(far <= 24);
    for (i = 0; i < ENGINES; i++) {
        OW_ASSERT(ow_game_sim(g[i])->tick > 600u);
        ow_game_destroy(g[i]);
    }
}

int main(void)
{
    const char *base = getenv("OW_TEST_TEMP_DIR");
    if (base == NULL || base[0] == '\0') base = ".";
    (void)make_dir(base);
    (void)snprintf(tmp, sizeof tmp, "%s/game_net", base);
    (void)make_dir(tmp);
    OW_RUN_TEST(test_a_mission_says);
    OW_RUN_TEST(test_somebody_lacks_it);
    OW_RUN_TEST(test_by_themselves);
    OW_RUN_TEST(test_one_of_the_games_own);
    OW_TEST_FINISH("test_game_net");
}
