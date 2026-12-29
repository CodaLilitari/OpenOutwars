/* test_room_menu.c - the menus of a network game (ow_room_menu.h), and that the others follow it (ow_shell.h)
 *
 * Several engines sit in one process, connected by the transport inside it. One of them has the menus. They play
 * missions of ours, so this needs none of the game's files, and nothing is drawn: what stands where is a list. */
#include "../phase3/ow_test.h"
#include "mission_file.h"

#include "net/ow_net_transport.h"
#include "platform/ow_dik_map.h"
#include "standalone/ow_game.h"
#include "standalone/ow_room_menu.h"
#include "standalone/ow_shell.h"
#include "vfs/ow_asset_setup.h"

#if defined(_WIN32)
#  include <direct.h>
#  define make_dir(p) _mkdir(p)
#else
#  include <sys/stat.h>
#  define make_dir(p) mkdir(p, 0755)
#endif

enum { ENGINES = 4 };

static char tmp[400];
static ow_game *at[ENGINES];
static ow_room_menu menu; /* the first one's */

static ow_game *engine(const char *name, int menus)
{
    ow_game_config cfg;
    ow_game *g = NULL;
    ow_game_config_defaults(&cfg);
    cfg.renderer_name   = "none";
    cfg.headless        = !menus;
    cfg.offscreen       = 1;
    cfg.offline         = 1;
    cfg.enable_audio    = 0;
    cfg.enable_input    = 0;
    cfg.enable_shell    = menus;
    cfg.net_backend     = "loopback";
    cfg.net_callsign    = name;
    cfg.mp_missions_dir = tmp;
    return ow_game_create(&cfg, &g) == 0 ? g : NULL;
}

static ow_room_menu_wish wish; /* what the menu has wanted last */

static void frames(int n)
{
    int i;
    while (n-- > 0) {
        for (i = 0; i < ENGINES; i++)
            if (at[i] != NULL) (void)ow_game_step(at[i], 33u);
        if (at[0] != NULL && ow_game_shell(at[0]) == NULL) {
            const ow_room_menu_wish w = ow_room_menu_step(&menu, at[0]);
            if (w != OW_ROOM_MENU_STAYS) wish = w;
        }
        ow_net_loopback_hub_advance_ms(NULL, 33u);
    }
}

static ow_net_session *session(int i) { return ow_game_net_session(at[i]); }
static const ow_room *room(int i) { return ow_net_session_room(session(i)); }

static void press(int id, int dir)
{
    wish = ow_room_menu_press(&menu, at[0], id, dir);
    frames(1);
}

static void key(uint8_t dik)
{
    wish = ow_room_menu_key(&menu, at[0], dik);
    frames(1);
}

static void writes(const char *text)
{
    for (; *text != '\0'; text++) ow_room_menu_write(&menu, *text);
}

static void rub_out(int n)
{
    while (n-- > 0) (void)ow_room_menu_key(&menu, at[0], OW_DIK_BACK);
}

static void begin(int engines)
{
    static const char *const NAMES[ENGINES] = {"Red", "Coda", "Vespera", "Lily"};
    int i;
    memset(at, 0, sizeof at);
    memset(&menu, 0, sizeof menu);
    for (i = 0; i < engines; i++) at[i] = engine(NAMES[i], 0);
    ow_room_menu_open(&menu, at[0]);
}

static void ends(void)
{
    int i;
    for (i = ENGINES - 1; i >= 0; i--) {
        ow_game_destroy(at[i]);
        at[i] = NULL;
    }
}

/* ---- a page ---------------------------------------------------------------------- */

static ow_menu_page page;

static const ow_menu_item *item(int id)
{
    int i;
    for (i = 0; i < page.count; i++)
        if (page.item[i].id == id) return &page.item[i];
    return NULL;
}

static int shows(const char *text)
{
    int i;
    for (i = 0; i < page.count; i++)
        if (strstr(page.item[i].text, text) != NULL) return 1;
    return strstr(page.title, text) != NULL || strstr(page.foot, text) != NULL;
}

/* Everything is on it, nothing that one can press lies over something else, every text has its room, and the arrows
 * lead from anywhere to anywhere. */
static void page_is_good(void)
{
    uint8_t seen[256] = {0};
    int i, k, n = 0, found = 0, more = 1;
    const int focus = menu.focus;
    ow_room_menu_shows(&menu, at[0], &page);
    OW_ASSERT(page.count > 0 && page.count < OW_MENU_ITEMS && page.title[0] != '\0' && page.foot[0] != '\0');
    for (i = 0; i < page.count; i++) {
        const ow_menu_item *a = &page.item[i];
        OW_ASSERT(a->x >= 8 && a->y >= 34 && a->w > 0 && a->h > 0 && a->x + a->w <= OW_MENU_PAGE_W && a->y + a->h <= 416);
        OW_ASSERT((int)strlen(a->text) * 8 <= a->w || (a->look == OW_MENU_TEXT && a->x + (int)strlen(a->text) * 8 <= OW_MENU_PAGE_W));
        OW_ASSERT(a->look != OW_MENU_BOX || a->text[0] == '\0');
        if (a->id == 0u) continue;
        n++;
        OW_ASSERT(!seen[a->id]);
        seen[a->id] = 1u;
        for (k = 0; k < i; k++) {
            const ow_menu_item *b = &page.item[k];
            OW_ASSERT(b->id == 0u || a->x >= b->x + b->w || b->x >= a->x + a->w || a->y >= b->y + b->h || b->y >= a->y + a->h);
        }
    }
    OW_ASSERT(item(focus) != NULL);
    if (menu.typing != 0) return;
    memset(seen, 0, sizeof seen);
    seen[focus] = 1u;
    while (more) {
        more = 0;
        for (i = 0; i < page.count; i++) {
            static const uint8_t WAYS[4] = {OW_DIK_UP, OW_DIK_DOWN, OW_DIK_LEFT, OW_DIK_RIGHT};
            if (page.item[i].id == 0u || seen[page.item[i].id] != 1u) continue;
            seen[page.item[i].id] = 2u;
            found++;
            for (k = 0; k < (page.item[i].turns ? 2 : 4); k++) {
                menu.focus = page.item[i].id;
                (void)ow_room_menu_key(&menu, at[0], WAYS[k]);
                if (seen[menu.focus]) continue;
                seen[menu.focus] = 1u;
                more             = 1;
            }
        }
    }
    menu.focus = focus;
    OW_ASSERT_EQ_INT(found, n);
}

/* ---- the rooms that there are ------------------------------------------------------ */

static void test_rooms(void)
{
    ow_asset_config cfg;
    begin(2);
    OW_ASSERT(at[0] != NULL && at[1] != NULL);
    page_is_good();
    OW_ASSERT(shows("Red") && shows("PASSWORD  none") && shows("192.168"));

    /* He writes his name, and it is still there the next time. */
    press(OW_ROOM_MENU_NAME, 1);
    OW_ASSERT_EQ_INT(menu.typing, OW_ROOM_MENU_NAME);
    rub_out(5);
    writes("Nua the \x01Second\xE4");
    page_is_good();
    OW_ASSERT(shows("CALLSIGN  Nua the Second_"));
    key(OW_DIK_W); /* only a letter now */
    OW_ASSERT_EQ_INT(menu.focus, OW_ROOM_MENU_NAME);
    key(OW_DIK_RETURN);
    OW_ASSERT_STREQ(ow_game_net_of(at[0])->callsign, "Nua the Second");
    OW_ASSERT(menu.typing == 0 && ow_asset_config_load(&cfg) == OW_ASSET_OK);
    OW_ASSERT_STREQ(cfg.callsign, "Nua the Second");
    press(OW_ROOM_MENU_NAME, 1);
    writes(", and a lot more than there is room for in a name");
    page_is_good();
    key(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)strlen(ow_game_net_of(at[0])->callsign), OW_PEER_NAME_CAP - 1);
    /* Escape leaves it as it was, and nobody has no name */
    press(OW_ROOM_MENU_NAME, 1);
    rub_out(40);
    key(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT((int)strlen(ow_game_net_of(at[0])->callsign), OW_PEER_NAME_CAP - 1);
    press(OW_ROOM_MENU_NAME, 1);
    rub_out(40);
    writes("Red");
    key(OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT((int)strlen(ow_game_net_of(at[0])->callsign), OW_PEER_NAME_CAP - 1);
    /* and so does pressing something else */
    press(OW_ROOM_MENU_NAME, 1);
    writes("x");
    press(OW_ROOM_MENU_PASSWORD, 1);
    OW_ASSERT_EQ_INT(menu.typing, OW_ROOM_MENU_PASSWORD);
    writes("open");
    press(OW_ROOM_MENU_PASSWORD, 1); /* a second time is as good as Enter */
    OW_ASSERT(menu.typing == 0 && strcmp(menu.password, "open") == 0);
    page_is_good();
    OW_ASSERT(shows("PASSWORD  (set)") && !shows("open"));

    /* Nobody is there. It says first that it looks. */
    press(OW_ROOM_MENU_LOOK, 1);
    ow_room_menu_shows(&menu, at[0], &page);
    OW_ASSERT(menu.later != 0 && strcmp(page.foot, "Looking for rooms...") == 0);
    press(OW_ROOM_MENU_BACK, 1); /* and nothing else can be pressed */
    OW_ASSERT_EQ_INT(wish, OW_ROOM_MENU_STAYS);
    frames(2);
    OW_ASSERT(menu.later == 0 && strcmp(menu.told, "There is no room at the moment.") == 0);
    press(OW_ROOM_MENU_LOBBY, 1);
    writes("http://127.0.0.1:9");
    key(OW_DIK_NUMPADENTER);
    OW_ASSERT_EQ_INT(ow_asset_config_load(&cfg), OW_ASSET_OK);
    OW_ASSERT_STREQ(cfg.lobby_url, "http://127.0.0.1:9");
    press(OW_ROOM_MENU_LOOK, 1);
    frames(2);
    OW_ASSERT_STREQ(menu.told, "The lobby has not answered.");
    press(OW_ROOM_MENU_OPEN, 1);
    frames(2);
    OW_ASSERT(room(0) == NULL && strcmp(menu.told, "The lobby has not answered.") == 0);
    press(OW_ROOM_MENU_LOBBY, 1);
    rub_out(30);
    key(OW_DIK_RETURN);
    OW_ASSERT_STREQ(ow_game_net_of(at[0])->lobby_url, "");

    /* A list, also with more in it than there is room for */
    menu.rooms = OW_ROOM_MENU_ROOMS;
    memset(menu.room, 'W', sizeof menu.room);
    for (int i = 0; i < OW_ROOM_MENU_ROOMS; i++) {
        ow_game_net_found *f = &menu.room[i];
        f->name[sizeof f->name - 1u] = f->mission[sizeof f->mission - 1u] = f->mode[sizeof f->mode - 1u] = f->url[sizeof f->url - 1u] = '\0';
        f->players = f->max_players = 12345678u;
    }
    page_is_good();
    menu.rooms = 0u;

    /* He comes in by an address, which is remembered, too. */
    OW_ASSERT_EQ_INT(ow_game_net_host(at[1], "alpha", -1, "", NULL, NULL), OW_NET_OK);
    press(OW_ROOM_MENU_ADDRESS, 1);
    key(OW_DIK_RETURN);
    OW_ASSERT(menu.later == 0);
    press(OW_ROOM_MENU_ADDRESS, 1);
    writes(" 192.168.1.5 ");
    key(OW_DIK_RETURN);
    OW_ASSERT(ow_asset_config_load(&cfg) == OW_ASSET_OK && strstr(cfg.net_address, "192.168.1.5") != NULL);
    frames(1);
    OW_ASSERT_STREQ(ow_net_session_signal_url(session(0)), "http://192.168.1.5:27916");
    frames(5);
    OW_ASSERT(wish == OW_ROOM_MENU_ENTERS && menu.place == OW_ROOM_MENU_ROOM && room(0) != NULL);
    page_is_good();
    OW_ASSERT(shows("Coda's game") && shows("Coda") && item(OW_ROOM_MENU_LAUNCH) == NULL && item(OW_ROOM_MENU_MISSION) == NULL);

    /* The host goes. */
    ow_game_net_disconnect(at[1]);
    frames(4);
    OW_ASSERT(wish == OW_ROOM_MENU_ENTERS && menu.place == OW_ROOM_MENU_GAMES);
    OW_ASSERT_STREQ(menu.told, "The host is gone, and the room with him.");
    page_is_good();
    key(OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT(wish, OW_ROOM_MENU_OUT);
    ends();
}

/* ---- the waiting room ----------------------------------------------------------------- */

/* The host turns something until it is as it was. Returns how many there are of it. */
static int turns(int id, int dir)
{
    const ow_room was = *room(0);
    int n = 0;
    do {
        press(id, dir);
        n++;
        page_is_good();
        if (n > 200) break;
    } while (room(0)->mode != was.mode || room(0)->rules != was.rules || room(0)->allowed != was.allowed ||
             room(0)->max_players != was.max_players || strcmp(room(0)->mission, was.mission) != 0);
    return n;
}

static void test_the_host_chooses(void)
{
    static const struct { int id, count; } THINGS[] = {
        {OW_ROOM_MENU_KIND, 5}, {OW_ROOM_MENU_PLAYERS, 7}, {OW_ROOM_MENU_MINUTES, 10}, {OW_ROOM_MENU_SCORE, 10}, {OW_ROOM_MENU_TECH, 4},
        {OW_ROOM_MENU_COME_BACK, 2}, {OW_ROOM_MENU_PICKUPS, 2}, {OW_ROOM_MENU_RADAR, 2}, {OW_ROOM_MENU_NAMES, 2}, {OW_ROOM_MENU_WINGS, 2},
    };
    int i, seats;
    begin(3);
    press(OW_ROOM_MENU_OPEN, 1);
    ow_room_menu_shows(&menu, at[0], &page);
    OW_ASSERT_STREQ(page.foot, "Opening a room...");
    frames(2);
    OW_ASSERT(wish == OW_ROOM_MENU_ENTERS && menu.place == OW_ROOM_MENU_ROOM && room(0) != NULL);
    OW_ASSERT_STREQ(ow_room_mode_name(room(0)->mode), "Free For All");
    page_is_good();
    OW_ASSERT(shows("PLAYERS  1 OF 8") && shows("First Field") && item(OW_ROOM_MENU_TEAM) == NULL);
    for (i = 0; i < (int)(sizeof THINGS / sizeof THINGS[0]); i++) {
        OW_ASSERT_EQ_INT(turns(THINGS[i].id, 1), THINGS[i].count);
        OW_ASSERT_EQ_INT(turns(THINGS[i].id, -1), THINGS[i].count);
    }
    /* Three missions are there, and one of them is not for several. Each has its own idea of the game. */
    press(OW_ROOM_MENU_MISSION, 1);
    OW_ASSERT_STREQ(room(0)->mission, "beta");
    page_is_good();
    OW_ASSERT(shows("Second Field") && shows("Team War") && shows("up to 6") && shows("level 2") && item(OW_ROOM_MENU_TEAM) != NULL);
    press(OW_ROOM_MENU_MISSION, 1);
    OW_ASSERT_STREQ(room(0)->mission, "alpha");
    press(OW_ROOM_MENU_MISSION, -1);
    OW_ASSERT_STREQ(room(0)->mission, "beta");

    /* No fewer than there are */
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[1], "here", NULL, NULL), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[2], "here", NULL, NULL), OW_NET_OK);
    frames(5);
    page_is_good();
    OW_ASSERT(shows("Coda") && shows("Vespera") && item(OW_ROOM_MENU_SEAT) == NULL && item(OW_ROOM_MENU_SEAT + 2) != NULL);
    for (seats = 0; seats < 20; seats++) {
        press(OW_ROOM_MENU_PLAYERS, seats < 10 ? 1 : -1);
        OW_ASSERT(room(0)->max_players >= 3u && room(0)->max_players <= OW_PEERS);
    }

    /* What one can have. Whoever has it on gets something else, and has to be ready again. */
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(1), 1), OW_NET_OK);
    frames(3);
    page_is_good();
    OW_ASSERT(shows("READY"));
    press(OW_ROOM_MENU_HAVE, 1);
    page_is_good();
    OW_ASSERT(menu.place == OW_ROOM_MENU_ALLOWED && page.count > 20 && shows("[x]") && shows("[ ]"));
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(1)->seat[1].looks), 2);
    press(OW_ROOM_MENU_BIT + OW_ROOM_SUIT + 1, 1);
    frames(3);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(1)->seat[1].looks), 1);
    OW_ASSERT(!room(0)->seat[1].ready);
    key(OW_DIK_ESCAPE);
    page_is_good();
    OW_ASSERT(menu.place == OW_ROOM_MENU_ROOM && menu.focus == OW_ROOM_MENU_HAVE && shows("own choice"));
    press(OW_ROOM_MENU_WINGS, 1);
    press(OW_ROOM_MENU_TECH, 1); /* as the level is, but for the wings */
    OW_ASSERT_EQ_U32(room(0)->allowed, ow_room_of_tech(2) & ~(1u << OW_ROOM_WINGS));
    press(OW_ROOM_MENU_TECH, -1);
    OW_ASSERT_EQ_U32(room(0)->allowed, ow_room_of_tech(1) & ~(1u << OW_ROOM_WINGS));
    ends();
}

static void test_the_room(void)
{
    char longest[OW_NET_CHAT_MAX_BYTES];
    int i, lines;
    begin(3);
    press(OW_ROOM_MENU_OPEN, 1);
    frames(2);
    press(OW_ROOM_MENU_MISSION, 1); /* with teams */
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[1], "here", "Somebody with quite a long name", NULL), OW_NET_OK);
    frames(5);
    page_is_good();

    /* They talk. A long line needs several rows, and an old one can be brought back. */
    key(OW_DIK_T);
    OW_ASSERT_EQ_INT(menu.typing, OW_ROOM_MENU_SAY);
    writes("Hello there");
    key(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(menu.typing, OW_ROOM_MENU_SAY); /* he can go on */
    key(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(menu.typing, 0);
    memset(longest, 'x', sizeof longest);
    for (i = 6; i < (int)sizeof longest; i += 7) longest[i] = ' ';
    longest[sizeof longest - 1u] = '\0';
    frames(3);
    page_is_good();
    OW_ASSERT(shows("Red: Hello there"));
    for (i = 0; i < 8; i++) {
        longest[0] = (char)('0' + i);
        OW_ASSERT_EQ_INT(ow_net_session_say(session(1), longest, i % 2), OW_NET_OK);
        frames(40);
    }
    page_is_good();
    OW_ASSERT(!shows("Hello there") && shows("name: 6") && !shows("7xxxxx")); /* the last one was for his team */
    lines = (int)ow_net_session_chat_count(session(0));
    for (i = 0; i < lines + 5; i++) key(OW_DIK_PRIOR);
    page_is_good();
    OW_ASSERT(!shows("Hello there") && shows("has come in"));
    key(OW_DIK_NEXT);
    page_is_good();
    OW_ASSERT(shows("Hello there"));

    /* Teams: he changes his, and what he says can be for them only. */
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_TEAM(room(0)->seat[0].looks), 1);
    press(OW_ROOM_MENU_TEAM, 1);
    frames(2);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_TEAM(room(1)->seat[0].looks), 2);
    page_is_good();
    OW_ASSERT(shows("RED TEAM") && item(OW_ROOM_MENU_TEAM)->ink == OW_INK_RED);
    press(OW_ROOM_MENU_TO, 1);
    page_is_good();
    OW_ASSERT(menu.to_team && shows("to the team"));
    press(OW_ROOM_MENU_TO, 1);

    /* The other one goes on Red's word, but only after a second one. */
    press(OW_ROOM_MENU_SEAT + 1, 1);
    OW_ASSERT(menu.sure != 0 && strncmp(menu.told, "Press it again to remove Somebody", 33) == 0 && room(0)->seat[1].there);
    key(OW_DIK_UP);
    press(OW_ROOM_MENU_SEAT + 1, 1);
    OW_ASSERT(room(0)->seat[1].there); /* he has been somewhere else since */
    press(OW_ROOM_MENU_SEAT + 1, 1);
    OW_ASSERT(!room(0)->seat[1].there);
    frames(3);
    OW_ASSERT_EQ_INT(ow_net_session_why(session(1)), OW_REFUSED_REMOVED);

    /* Nobody is ready. Alone he can play, too, and he leaves without a question. */
    press(OW_ROOM_MENU_LAUNCH, 1);
    OW_ASSERT_STREQ(menu.told, "Not before everybody is ready, you too.");
    page_is_good();
    OW_ASSERT_EQ_INT(item(OW_ROOM_MENU_LAUNCH)->ink, OW_INK_OFF);
    press(OW_ROOM_MENU_READY, 1);
    page_is_good();
    OW_ASSERT(shows("NOT READY") && item(OW_ROOM_MENU_LAUNCH)->ink == OW_INK_PLAIN);
    press(OW_ROOM_MENU_ARMOURY, 1);
    OW_ASSERT_EQ_INT(wish, OW_ROOM_MENU_ARMS);
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[2], "here", NULL, NULL), OW_NET_OK);
    frames(5);
    press(OW_ROOM_MENU_LEAVE, 1);
    OW_ASSERT(room(0) != NULL && menu.sure == OW_ROOM_MENU_LEAVE); /* somebody is with him */
    key(OW_DIK_ESCAPE);
    OW_ASSERT(room(0) == NULL && menu.place == OW_ROOM_MENU_GAMES && menu.told[0] == '\0');
    frames(3);
    OW_ASSERT(room(2) == NULL);
    ends();
}

/* ---- a game ------------------------------------------------------------------------------ */

static void test_a_game(void)
{
    begin(2);
    press(OW_ROOM_MENU_OPEN, 1);
    frames(2);
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[1], "here", NULL, NULL), OW_NET_OK);
    frames(5);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(1), 1), OW_NET_OK);
    press(OW_ROOM_MENU_READY, 1);
    frames(3);
    press(OW_ROOM_MENU_LAUNCH, 1);
    frames(5);
    OW_ASSERT(wish == OW_ROOM_MENU_PLAYS && ow_net_session_state(session(0)) == OW_ROOM_PLAYING);
    frames(30);
    ow_peers_hurt(ow_game_sim(at[1]), 0, 30, 0); /* he has shot, and hit */
    frames(10);
    ow_net_session_back(session(0));
    frames(3);
    OW_ASSERT(wish == OW_ROOM_MENU_ENTERS && menu.place == OW_ROOM_MENU_POINTS);
    page_is_good();
    OW_ASSERT(shows("THE GAME IS OVER") && shows("Red") && shows("Coda") && !shows("BLUE"));
    key(OW_DIK_RETURN);
    page_is_good();
    OW_ASSERT(menu.place == OW_ROOM_MENU_ROOM && shows("The others play.") && shows("PLAYS"));
    ow_net_session_back(session(1));
    frames(4);
    page_is_good();
    OW_ASSERT(!shows("The others play."));
    ends();
}

/* ---- the other menus follow ------------------------------------------------------------------ */

static void event(uint32_t type, uint8_t dik, char c)
{
    ow_shell_event ev;
    memset(&ev, 0, sizeof ev);
    ev.type     = type;
    ev.dik_code = dik;
    ev.ch       = c;
    (void)ow_shell_handle_event(ow_game_shell(at[0]), at[0], &ev);
    frames(1);
}

static void hits(uint8_t dik) { event(OW_SHELL_EVT_KEY_DOWN, dik, 0); }
static ow_shell_screen screen(void) { return ow_shell_get_screen(ow_game_shell(at[0])); }

static void test_the_menus_follow(void)
{
    ow_shell_chat_line heard[4];
    ow_sim_input in;
    uint32_t n, tick;
    memset(at, 0, sizeof at);
    at[0] = engine("Red", 1);
    at[1] = engine("Coda", 0);
    OW_ASSERT(at[0] != NULL && at[1] != NULL && ow_game_shell(at[0]) != NULL);
    ow_shell_set_screen(ow_game_shell(at[0]), OW_SHELL_MAIN_MENU);
    hits(OW_DIK_3);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MP_BROWSER);
    hits(OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MAIN_MENU);
    hits(OW_DIK_3);
    /* the name comes in letters, also in large ones */
    OW_ASSERT_EQ_INT(ow_shell_writes(ow_game_shell(at[0])), 0);
    hits(OW_DIK_UP);
    hits(OW_DIK_UP);
    hits(OW_DIK_UP);
    hits(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(ow_shell_writes(ow_game_shell(at[0])), 2);
    ow_game_read_text(at[0], "R\b\b\b\bRed 7");
    hits(OW_DIK_RETURN);
    OW_ASSERT_STREQ(ow_game_net_of(at[0])->callsign, "Red 7");
    ow_game_read_text(at[0], "nobody reads this");

    /* the room opens, and its screen with it */
    OW_ASSERT_EQ_INT(ow_game_net_host(at[0], "alpha", -1, "", NULL, NULL), OW_NET_OK);
    frames(2);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MP_ROOM);
    OW_ASSERT_EQ_INT(ow_game_net_connect(at[1], "here", NULL, NULL), OW_NET_OK);
    frames(5);

    /* The armoury: READY is chosen, and it is to its left. He takes the next suit that there is, and is somebody else. */
    hits(OW_DIK_LEFT);
    hits(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_LOADOUT);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(0)->seat[0].looks), 2);
    for (n = 0u; n < 9u; n++) hits(OW_DIK_UP); /* from DONE up to the suit */
    hits(OW_DIK_RIGHT);
    for (n = 0u; n < 7u; n++) hits(OW_DIK_DOWN);
    hits(OW_DIK_RIGHT);
    hits(OW_DIK_DOWN);
    hits(OW_DIK_DOWN);
    hits(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MP_ROOM);
    frames(2);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(1)->seat[0].looks), 3);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_WOMAN(room(1)->seat[0].looks), 1);
    /* Escape changes nothing */
    hits(OW_DIK_LEFT);
    hits(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_LOADOUT);
    for (n = 0u; n < 9u; n++) hits(OW_DIK_UP);
    hits(OW_DIK_RIGHT);
    hits(OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MP_ROOM);
    OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(0)->seat[0].looks), 3);

    /* the game */
    OW_ASSERT_EQ_INT(ow_net_session_say(session(1), "Ready", 0), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(0), 1), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(1), 1), OW_NET_OK);
    frames(3);
    OW_ASSERT_EQ_INT(ow_net_session_launch(session(0)), OW_NET_OK);
    frames(5);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_IN_GAME);
    n = ow_shell_get_chat(ow_game_shell(at[0]), heard, 1u);
    OW_ASSERT(n == 1u && strcmp(heard[0].text, "Ready") == 0 && strcmp(heard[0].sender, "Coda") == 0);
    /* Escape opens a menu, and the game goes on behind it, but he does not. */
    memset(&in, 0, sizeof in);
    in.actions = OW_SIM_STICK_UP;
    ow_game_set_input(at[0], &in);
    OW_ASSERT(ow_game_sim(at[0])->input.actions == OW_SIM_STICK_UP);
    hits(OW_DIK_ESCAPE);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_PAUSE);
    ow_game_set_input(at[0], &in);
    OW_ASSERT(ow_game_sim(at[0])->input.actions == 0u);
    tick = (uint32_t)ow_game_sim(at[0])->tick;
    frames(10);
    OW_ASSERT_EQ_INT((int)((uint32_t)ow_game_sim(at[0])->tick - tick), 10);
    hits(OW_DIK_ESCAPE);
    /* He says something, and hears it once. */
    hits(OW_DIK_T);
    OW_ASSERT_EQ_INT(ow_shell_writes(ow_game_shell(at[0])), 2);
    ow_game_read_text(at[0], "Here I am");
    hits(OW_DIK_RETURN);
    frames(3);
    n = ow_shell_get_chat(ow_game_shell(at[0]), heard, 2u);
    OW_ASSERT(n == 2u && strcmp(heard[1].text, "Here I am") == 0 && strcmp(heard[0].text, "Ready") == 0);
    OW_ASSERT_STREQ(ow_net_session_chat(session(1), ow_net_session_chat_count(session(1)))->text, "Here I am");
    /* back to the room with the fourth thing of that menu, past the points */
    hits(OW_DIK_ESCAPE);
    hits(OW_DIK_4);
    frames(3);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_MP_ROOM);
    OW_ASSERT_EQ_INT(ow_net_session_state(session(0)), OW_ROOM_WAITING);
    ow_net_session_back(session(1));
    frames(3);
    hits(OW_DIK_RETURN);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(0), 1), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(session(1), 1), OW_NET_OK);
    frames(3);
    OW_ASSERT_EQ_INT(ow_net_session_launch(session(0)), OW_NET_OK);
    frames(5);
    OW_ASSERT_EQ_INT(screen(), OW_SHELL_IN_GAME);
    /* and with the fifth away from all of them */
    hits(OW_DIK_ESCAPE);
    hits(OW_DIK_5);
    frames(3);
    OW_ASSERT(screen() == OW_SHELL_MP_BROWSER && room(0) == NULL && room(1) == NULL);
    ends();
}

int main(void)
{
    static mission_file f;
    const char *base = getenv("OW_TEST_TEMP_DIR");
    ow_asset_config nothing;
    char path[512];
    if (base == NULL || base[0] == '\0') base = ".";
    if (getenv("OW_CONFIG_DIR") == NULL) {
        puts("test_room_menu: it changes the names that are remembered, so it wants an OW_CONFIG_DIR of its own");
        return 1;
    }
    ow_asset_config_defaults(&nothing);
    (void)ow_asset_config_save(&nothing);
    (void)make_dir(base);
    (void)snprintf(tmp, sizeof tmp, "%s/room_menu", base);
    (void)make_dir(tmp);
    mission_file_make(&f, "First Field", 8, OW_MP_MODE_FFA, 0x1Fu, 4, "");
    (void)snprintf(path, sizeof path, "%s/alpha.mis", tmp);
    (void)mission_file_write(&f, path);
    mission_file_make(&f, "Second Field", 6, OW_MP_MODE_TEAM_WAR, 0x1Fu, 2, "");
    (void)snprintf(path, sizeof path, "%s/beta.mis", tmp);
    (void)mission_file_write(&f, path);
    mission_file_make(&f, "Alone", 0, 0, 0u, 1, "");
    (void)snprintf(path, sizeof path, "%s/gamma.mis", tmp);
    (void)mission_file_write(&f, path);
    OW_RUN_TEST(test_rooms);
    OW_RUN_TEST(test_the_host_chooses);
    OW_RUN_TEST(test_the_room);
    OW_RUN_TEST(test_a_game);
    OW_RUN_TEST(test_the_menus_follow);
    OW_TEST_FINISH("test_room_menu");
}
