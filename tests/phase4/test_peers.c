/* test_peers.c - network games (ow_peers.h) without the game's files
 *
 * A few engines have the same small field. At each somebody sits, and they hear of one
 * another only what they tell. In the end one of them is told whatever comes along.
 * How a game goes in the original, to the byte, is in test_network_games.c. With the game's files
 * (OW_TEST_GAME_DIR) the last part goes on in three of its missions. */
#include "../phase3/ow_test.h"
#include "net_field.h"

#include "standalone/ow_game.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_peers_int.h"

enum { NOBODY = 7 };
#define BLUE (1u << 30)
#define RED  (2u << 30)
#define COME_BACK (1u << OW_PEER_RULE_COME_BACK)
#define MINUTES(n) ((uint32_t)(n) << 8)
#define POINTS(n) ((uint32_t)(n) / 10u << 16)
/* The second of the suits, with a rifle and what goes on the other mounts */
#define SUIT 0x02101821u

typedef struct field {
    stage *at[OW_PEERS];
    int    count;
} field;

static void field_open(field *f, int count, int mode, uint32_t rules)
{
    int m, k;
    f->count = count;
    for (m = 0; m < count; m++) {
        ow_peers_setup set;
        memset(&set, 0, sizeof set);
        set.own        = m;
        set.mode       = mode;
        set.rules      = rules;
        set.clock_us   = 1000000u;
        set.begun_ms   = 1000u;
        set.spawn_seed = 77u;
        for (k = 0; k < count; k++) {
            set.there[k] = 1u;
            set.looks[k] = SUIT | (k % 2 ? RED : BLUE);
            snprintf(set.name[k], sizeof set.name[k], "Player %d", k + 1);
        }
        f->at[m] = field_new();
        small_check(ow_peers_begin(f->at[m]->sim, &set) == 0, "the game does not begin");
    }
}

static void field_close(field *f)
{
    while (f->count > 0) stage_free(f->at[--f->count]);
}

/* An update of all, with the keys of one of them, and then the messages */
static void field_step(field *f, int who, uint64_t keys)
{
    ow_peer_message msg;
    int m, to;
    for (m = 0; m < f->count; m++) stage_step(f->at[m], m == who ? keys : 0u);
    for (m = 0; m < f->count; m++)
        while (ow_peers_take(f->at[m]->sim, &msg))
            for (to = 0; to < f->count; to++)
                if (to != m && (msg.slot < 0 || msg.slot == to))
                    (void)ow_peers_receive(f->at[to]->sim, m, msg.bytes, msg.size);
}

static void field_run(field *f, int updates, int who, uint64_t keys)
{
    while (updates-- > 0) field_step(f, who, keys);
}

static ow_sim_remote_player *player(const field *f, int machine, int slot) { return &f->at[machine]->sim->players[slot]; }

/* How far apart two machines have somebody */
static int32_t apart(const field *f, int a, int b, int slot)
{
    int32_t most = 0;
    int k;
    for (k = 0; k < 3; k++) {
        const int32_t d = player(f, a, slot)->pos[k] - player(f, b, slot)->pos[k];
        if ((d < 0 ? -d : d) > most) most = d < 0 ? -d : d;
    }
    return most;
}

/* Puts somebody somewhere, on his own machine */
static void put(field *f, int slot, int32_t x, int32_t y, int yaw)
{
    ow_sim *sim = f->at[slot]->sim;
    ow_sim_remote_player *rp = &sim->players[slot];
    rp->pos[0] = x;
    rp->pos[1] = y;
    rp->combat.body.angles[2] = (int16_t)yaw;
    ow_sim_sync_slot_to_local_player(sim);
}

static void leave_him(field *f, int slot, int32_t hp)
{
    f->at[slot]->sim->players[slot].hp    = hp;
    f->at[slot]->sim->players[slot].armor = 0;
    ow_sim_sync_slot_to_local_player(f->at[slot]->sim);
}

/* ---- how it begins --------------------------------------------------------- */

static void test_begin(void)
{
    ow_peers_setup set;
    stage *s = field_new();
    ow_sim *sim = s->sim;
    ow_peer_message msg;
    memset(&set, 0, sizeof set);
    /* somebody has to sit here and at the host, and there has to be a game */
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), -1);
    set.there[0] = set.there[2] = 1u;
    set.looks[0] = SUIT | BLUE;
    set.looks[2] = 0x3u | 1u << 4 | RED; /* the fourth suit, and a woman */
    set.own = 1;
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), -1);
    set.own  = 2;
    set.host = 1;
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), -1);
    set.host = OW_PEERS;
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), -1);
    set.host = 0;
    set.mode = OW_MP_MODE_RUGBY + 1;
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), -1);
    set.mode = OW_MP_MODE_CTF;
    OW_ASSERT_EQ_INT(ow_peers_begin(NULL, &set), -1);
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, NULL), -1);
    OW_ASSERT(sim->peers == NULL && !ow_peers_is_other(sim, 0) && ow_peers_rule(sim, OW_PEER_RULE_NAMES));
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 0, (const uint8_t *)"\021\035", 2u), -1);
    OW_ASSERT_EQ_INT(ow_peers_take(sim, &msg), 0);

    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), 0);
    OW_ASSERT(sim->players[0].active && !sim->players[1].active && sim->players[2].active && !sim->players[3].active);
    OW_ASSERT_EQ_INT(sim->local_player_slot, 2);
    OW_ASSERT(ow_peers_is_other(sim, 0) && !ow_peers_is_other(sim, 2));
    OW_ASSERT_EQ_INT(sim->players[0].combat.suit_class, 2);
    OW_ASSERT_EQ_INT(sim->players[2].combat.suit_class, 4);
    OW_ASSERT(sim->players[0].combat.gender == 0 && sim->players[2].combat.gender != 0);
    OW_ASSERT_EQ_INT(sim->players[0].combat.team, 0);
    OW_ASSERT_EQ_INT(sim->players[2].combat.team, 1);
    /* each at the mark of his team that has his number */
    OW_ASSERT_EQ_INT(sim->players[0].pos[0], -5000);
    OW_ASSERT_EQ_INT(sim->players[0].pos[1], -4500);
    OW_ASSERT_EQ_INT(sim->players[2].pos[0], 5000);
    OW_ASSERT_EQ_INT(sim->players[2].pos[1], -2500);
    OW_ASSERT(sim->peers->thing[OW_PEER_BLUE].shown && !sim->peers->thing[OW_PEER_BALL].shown);
    OW_ASSERT_EQ_INT(sim->peers->thing[OW_PEER_RED].home[0], 5000);
    OW_ASSERT_EQ_INT(sim->peers->thing[OW_PEER_RED].who, -1);
    /* only bits that the host has set are so */
    OW_ASSERT(!ow_peers_rule(sim, OW_PEER_RULE_NAMES) && !ow_peers_rule(sim, OW_PEER_RULE_COME_BACK));
    ow_peers_end(sim);
    OW_ASSERT(sim->peers == NULL);
    ow_peers_end(sim);
    ow_peers_end(NULL);

    /* a game of everybody for himself: whoever sits here is on another side than all others, and they
     * begin where the marks have no team */
    set.mode = OW_MP_MODE_FFA;
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), 0);
    OW_ASSERT_EQ_INT(sim->players[2].combat.team, 0);
    OW_ASSERT_EQ_INT(sim->players[0].combat.team, 1);
    OW_ASSERT_EQ_INT(sim->players[2].pos[1], 3000);
    OW_ASSERT(!sim->peers->thing[OW_PEER_BLUE].shown);
    stage_free(s);
}

/* ---- what they do ----------------------------------------------------------- */

/* The others move him on by themselves, and four times a second they hear where he is. */
static void test_moves(void)
{
    field f;
    int i;
    field_open(&f, 3, OW_MP_MODE_FFA, COME_BACK);
    for (i = 0; i < 120; i++) {
        field_step(&f, 1, i < 50 ? OW_SIM_ACT_FORWARD : i < 60 ? OW_SIM_ACT_JUMP : 0u);
        OW_ASSERT(apart(&f, 1, 0, 1) < 400 && apart(&f, 1, 2, 1) < 400);
        OW_ASSERT(apart(&f, 0, 2, 0) == 0);
    }
    OW_ASSERT(player(&f, 1, 1)->pos[1] != 3000 || player(&f, 1, 1)->pos[0] != -3500); /* he has gone */
    OW_ASSERT(apart(&f, 1, 0, 1) <= 2 && apart(&f, 1, 2, 1) <= 2);
    OW_ASSERT_EQ_INT(player(&f, 0, 1)->combat.body.angles[2], player(&f, 1, 1)->combat.body.angles[2]);
    field_close(&f);
}

/* Shots fly on every machine, but only his own takes something from him. He tells who it was. */
static void test_shots(void)
{
    field f;
    int i, m;
    int32_t hp;
    field_open(&f, 3, OW_MP_MODE_FFA, COME_BACK);
    put(&f, 0, 0, 0, 0);
    put(&f, 1, 0, 600, 0);
    leave_him(&f, 1, 20);
    field_run(&f, 30, -1, 0u);
    hp = player(&f, 1, 1)->hp;
    OW_ASSERT(hp == 20 && player(&f, 0, 1)->hp == 20);
    for (i = 0; i < 600 && player(&f, 1, 1)->hp > 0; i++) field_step(&f, 0, OW_SIM_ACT_FIRE_PRIMARY);
    OW_ASSERT(i > 1 && i < 600);
    field_run(&f, 10, -1, 0u);
    for (m = 0; m < 3; m++) {
        const ow_peers *ps = f.at[m]->sim->peers;
        OW_ASSERT(player(&f, m, 1)->hp <= 0);
        OW_ASSERT_EQ_INT(ps->kills[0][1], 1);
        OW_ASSERT(ps->damage[0][1] >= hp);
        OW_ASSERT_EQ_INT(ow_peers_score(f.at[m]->sim, 0), 25 + ps->damage[0][1]);
        OW_ASSERT_EQ_INT(ow_peers_score(f.at[m]->sim, 1), 0);
        OW_ASSERT_EQ_INT(ow_peers_leads(f.at[m]->sim, 0), 1);
        OW_ASSERT_EQ_INT(ow_peers_leads(f.at[m]->sim, 1), 0);
        OW_ASSERT_EQ_INT(ps->damage[0][1], f.at[1]->sim->peers->damage[0][1]);
    }
    /* He lies there until he presses a key, but not in the first two seconds. */
    field_run(&f, 300, -1, 0u);
    OW_ASSERT(f.at[1]->sim->peers->waits && player(&f, 1, 1)->hp <= 0);
    field_run(&f, 20, 1, OW_SIM_ACT_FORWARD);
    OW_ASSERT(!f.at[1]->sim->peers->waits);
    for (m = 0; m < 3; m++) OW_ASSERT_EQ_INT(player(&f, m, 1)->hp, player(&f, 1, 1)->max_hp);
    OW_ASSERT(f.at[1]->sim->ended == OW_MISSION_RUNNING && f.at[0]->sim->ended == OW_MISSION_RUNNING);
    field_close(&f);
}

/* ---- what they fight for ----------------------------------------------------- */

static void test_flags(void)
{
    field f;
    int m;
    field_open(&f, 4, OW_MP_MODE_CTF, COME_BACK); /* 0 and 2 are blue, 1 and 3 red */
    /* he asks the host for it, and then everybody knows */
    ow_peers_touches(f.at[2]->sim, 2, OW_PEER_RED);
    OW_ASSERT_EQ_INT(f.at[2]->sim->peers->thing[OW_PEER_RED].who, -1);
    field_run(&f, 4, -1, 0u);
    for (m = 0; m < 4; m++) {
        const ow_peers *ps = f.at[m]->sim->peers;
        OW_ASSERT_EQ_INT(ps->thing[OW_PEER_RED].who, 2);
        OW_ASSERT(ps->thing[OW_PEER_RED].has[2] && !ps->thing[OW_PEER_RED].solid);
        OW_ASSERT_EQ_INT(ps->points[2], 10);
    }
    /* somebody else gets nothing of it any more */
    ow_peers_touches(f.at[0]->sim, 0, OW_PEER_RED);
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 4; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_RED].who, 2);
    /* he brings it home, where his own is */
    put(&f, 2, -5000, 0, 0);
    field_run(&f, 30, -1, 0u);
    for (m = 0; m < 4; m++) {
        const ow_peers *ps = f.at[m]->sim->peers;
        OW_ASSERT_EQ_INT(ps->thing[OW_PEER_RED].who, -1);
        OW_ASSERT(!ps->thing[OW_PEER_RED].has[2] && ps->thing[OW_PEER_RED].solid);
        OW_ASSERT_EQ_INT(ps->thing[OW_PEER_RED].at[0], 5000);
        OW_ASSERT_EQ_INT(ps->points[2], 25);
        OW_ASSERT_EQ_INT(ow_peers_team_score(f.at[m]->sim, 0), 25);
        OW_ASSERT_EQ_INT(ow_peers_team_score(f.at[m]->sim, 1), 0);
    }
    /* One who has it and dies lets go of it. A minute later the host sends it home. */
    ow_peers_touches(f.at[1]->sim, 1, OW_PEER_BLUE);
    field_run(&f, 3, -1, 0u);
    put(&f, 1, 0, 0, 0);
    field_run(&f, 10, -1, 0u);
    ow_peers_drops(f.at[1]->sim);
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 4; m++) {
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BLUE].who, -1);
        OW_ASSERT(f.at[m]->sim->peers->thing[OW_PEER_BLUE].at[0] > -1000);
    }
    field_run(&f, 60 * 30, -1, 0u);
    for (m = 0; m < 4; m++) OW_ASSERT(f.at[m]->sim->peers->thing[OW_PEER_BLUE].at[0] > -1000);
    field_run(&f, 40, -1, 0u);
    for (m = 0; m < 4; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BLUE].at[0], -5000);
    field_close(&f);
}

static void test_ball(void)
{
    field f;
    int m;
    field_open(&f, 3, OW_MP_MODE_SMEAR_CYBORG, COME_BACK);
    /* The host takes it himself. Now all are after him, and he is the only one with more than a rifle. */
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 3; m++) {
        OW_ASSERT(player(&f, m, m)->combat.weapon_ammo[1] > 0 && ow_combat_rounds(f.at[m]->sim, 0) > 0);
        OW_ASSERT_EQ_INT(ow_combat_rounds(f.at[m]->sim, 1), 0);
        OW_ASSERT(f.at[m]->sim->picture.panel.count > 0 && f.at[m]->sim->picture.panel.markers[0].kind == 3);
    }
    ow_peers_touches(f.at[0]->sim, 0, OW_PEER_BALL);
    field_run(&f, 3, -1, 0u);
    OW_ASSERT_EQ_INT(ow_combat_rounds(f.at[0]->sim, 1), player(&f, 0, 0)->combat.weapon_ammo[1]);
    OW_ASSERT_EQ_INT(ow_combat_rounds(f.at[1]->sim, 1), 0);
    for (m = 0; m < 3; m++) {
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BALL].who, 0);
        OW_ASSERT(player(&f, m, 0)->combat.team != player(&f, m, 1)->combat.team);
        OW_ASSERT_EQ_INT(player(&f, m, 1)->combat.team, player(&f, m, 2)->combat.team);
    }
    /* He goes out of the world with it: it is where it was. */
    ow_peers_leaves(f.at[0]->sim);
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 3; m++) {
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BALL].who, -1);
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BALL].at[0], 0);
    }
    /* Whoever kills the one who has it gets a hundred for that. */
    ow_peers_touches(f.at[1]->sim, 1, OW_PEER_BALL);
    field_run(&f, 3, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[2]->sim->peers->thing[OW_PEER_BALL].who, 1);
    ow_peers_hurt(f.at[1]->sim, 2, 5, 0);
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 3; m++) {
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->points[2], 100);
        OW_ASSERT_EQ_INT(ow_peers_score(f.at[m]->sim, 2), 10 + 5 + 100);
    }
    field_close(&f);
}

/* Everybody is after somebody else, and nobody after himself. */
static void test_victims(void)
{
    field f;
    int m, i, n;
    field_open(&f, 5, OW_MP_MODE_ASSASSIN, 0u);
    field_run(&f, 5, -1, 0u);
    for (m = 0; m < 5; m++) {
        const ow_peers *ps = f.at[m]->sim->peers;
        int32_t at = 0;
        for (i = 0; i < 5; i++) OW_ASSERT_EQ_INT(ps->victim[i], f.at[0]->sim->peers->victim[i]);
        for (n = 0; n < 5; n++) { /* a ring through all */
            OW_ASSERT(at >= 0 && at < 5 && ps->victim[at] != at);
            at = ps->victim[at];
            OW_ASSERT((at == 0) == (n == 4));
        }
        OW_ASSERT_EQ_INT(ps->hunts[m], ps->victim[m]);
    }
    field_close(&f);
}

/* ---- somebody leaves ----------------------------------------------------------- */

/* The others hear it from whoever carries the messages. His own machine goes on, and nobody listens to it. */
static void field_loses(field *f, int slot)
{
    int m;
    for (m = 0; m < f->count; m++)
        if (m != slot) (void)ow_peers_hear(f->at[m]->sim, slot, OW_PEER_GONE);
}

static void test_leaving(void)
{
    const uint8_t state[2] = {OW_PEER_STATE, 0u}, gone[2] = {OW_PEER_GONE, 0u}, host[2] = {OW_PEER_HOST, 0u};
    const ow_sim_projectile *shot;
    int32_t at[3];
    ow_sim *sim;
    field f;
    int m, i;

    /* Whoever goes with a flag lets go of it where he is. */
    field_open(&f, 4, OW_MP_MODE_CTF, COME_BACK);
    ow_peers_touches(f.at[2]->sim, 2, OW_PEER_RED);
    field_run(&f, 4, -1, 0u);
    put(&f, 2, 500, 200, 0);
    field_run(&f, 12, -1, 0u);
    sim = f.at[0]->sim;
    OW_ASSERT_EQ_INT(ow_peers_hear(sim, 0, OW_PEER_GONE), -1); /* not of himself, */
    OW_ASSERT_EQ_INT(ow_peers_hear(sim, 5, OW_PEER_GONE), -1); /* of nobody, */
    OW_ASSERT_EQ_INT(ow_peers_hear(sim, -1, OW_PEER_GONE), -1);
    OW_ASSERT_EQ_INT(ow_peers_hear(sim, OW_PEERS, OW_PEER_HOST), -1);
    OW_ASSERT_EQ_INT(ow_peers_hear(sim, 2, OW_PEER_STATE), -1); /* and nothing else. */
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 2, gone, 2u), -1); /* The others cannot say it. */
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 2, host, 2u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 2, state, 2u), 0);
    field_loses(&f, 2);
    field_run(&f, 2, -1, 0u);
    for (m = 0; m < 4; m++) {
        const ow_peers *ps = f.at[m]->sim->peers;
        if (m == 2) continue;
        OW_ASSERT_EQ_INT(ps->thing[OW_PEER_RED].who, -1);
        OW_ASSERT(!ps->thing[OW_PEER_RED].has[2] && ps->thing[OW_PEER_RED].solid);
        OW_ASSERT(ps->thing[OW_PEER_RED].at[0] > 300 && ps->thing[OW_PEER_RED].at[0] < 700);
        OW_ASSERT(!player(&f, m, 2)->active && ps->gone[2] && player(&f, m, 1)->active);
        OW_ASSERT_EQ_INT(told(f.at[m], "2 Player 3"), 0);
        /* what he has got still counts */
        OW_ASSERT_EQ_INT(ow_peers_score(f.at[m]->sim, 2), 10);
        OW_ASSERT_EQ_INT(ow_peers_team_score(f.at[m]->sim, 0), 10);
        OW_ASSERT_EQ_INT(ow_peers_receive(f.at[m]->sim, 2, state, 2u), -1);
        OW_ASSERT_EQ_INT(ow_peers_hear(f.at[m]->sim, 2, OW_PEER_GONE), -1);
    }
    /* His place stops a shot, as if he still stood there. */
    memcpy(at, player(&f, 0, 2)->pos, sizeof at);
    shot = shoot(f.at[0], 2, at[0], at[1] - 1500, at[2], 0, 0x400);
    for (i = 0; i < 60 && shot->active; i++) {
        OW_ASSERT(shot->pos[1] < at[1] + 100);
        field_step(&f, -1, 0u);
    }
    OW_ASSERT(!shot->active && i > 2);

    /* The host goes. The next one gives away the flag from now on. */
    field_loses(&f, 0);
    OW_ASSERT_EQ_INT(ow_peers_hear(f.at[1]->sim, 1, OW_PEER_HOST), 0);
    field_run(&f, 2, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[1]->sim->peers->set.host, 1);
    ow_peers_touches(f.at[3]->sim, 3, OW_PEER_BLUE);
    field_run(&f, 4, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[1]->sim->peers->thing[OW_PEER_BLUE].who, 3);
    OW_ASSERT_EQ_INT(f.at[3]->sim->peers->thing[OW_PEER_BLUE].who, 3);
    field_close(&f);

    /* The ball falls down, too. */
    field_open(&f, 3, OW_MP_MODE_SMEAR_CYBORG, COME_BACK);
    ow_peers_touches(f.at[1]->sim, 1, OW_PEER_BALL);
    field_run(&f, 4, -1, 0u);
    put(&f, 1, -700, 0, 0);
    field_run(&f, 12, -1, 0u);
    field_loses(&f, 1);
    field_run(&f, 3, -1, 0u);
    for (m = 0; m < 3; m += 2) {
        OW_ASSERT_EQ_INT(f.at[m]->sim->peers->thing[OW_PEER_BALL].who, -1);
        OW_ASSERT(f.at[m]->sim->peers->thing[OW_PEER_BALL].at[0] < -500);
    }
    field_close(&f);

    /* Whoever has been after him is after somebody else. */
    field_open(&f, 4, OW_MP_MODE_ASSASSIN, COME_BACK);
    field_run(&f, 5, -1, 0u);
    field_loses(&f, 3);
    field_run(&f, 40, -1, 0u);
    for (m = 0; m < 3; m++) OW_ASSERT(f.at[m]->sim->peers->hunts[m] >= 0 && f.at[m]->sim->peers->hunts[m] != 3);
    field_close(&f);

    /* And the last one who is there has won, if nobody comes back. */
    field_open(&f, 3, OW_MP_MODE_FFA, 0u);
    field_run(&f, 5, -1, 0u);
    field_loses(&f, 1);
    field_run(&f, 5, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[0]->sim->end_count, 0);
    field_loses(&f, 2);
    field_run(&f, 5, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[0]->sim->end_count, 1);
    OW_ASSERT_EQ_INT(ow_peers_score(f.at[0]->sim, 0), 50);
    field_close(&f);
}

/* ---- when it is over ---------------------------------------------------------- */

static void test_ends(void)
{
    field f;
    int m, i;
    /* after a minute and a second, but for the last one */
    field_open(&f, 2, OW_MP_MODE_FFA, COME_BACK | MINUTES(1));
    field_run(&f, 59 * 30, -1, 0u);
    for (m = 0; m < 2; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->end_count, 0);
    field_run(&f, 60, -1, 0u);
    for (m = 0; m < 2; m++) OW_ASSERT(f.at[m]->sim->end_count == 1 && f.at[m]->sim->ended == OW_MISSION_RUNNING);
    field_run(&f, 220, -1, 0u);
    for (m = 0; m < 2; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->ended, OW_MISSION_VICTORY);
    field_close(&f);

    /* with that many points */
    field_open(&f, 2, OW_MP_MODE_FFA, COME_BACK | POINTS(50));
    for (i = 0; i < 2; i++) {
        ow_peers_hurt(f.at[1]->sim, 0, 10, 0);
        field_run(&f, 10, -1, 0u);
        for (m = 0; m < 2; m++) OW_ASSERT_EQ_INT(ow_peers_score(f.at[m]->sim, 0), 35 * (i + 1));
        for (m = 0; m < 2; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->end_count, i);
    }
    field_close(&f);

    /* and where nobody comes back, with the last one */
    field_open(&f, 3, OW_MP_MODE_FFA, 0u);
    field_run(&f, 10, -1, 0u);
    leave_him(&f, 1, 0);
    field_run(&f, 20, -1, 0u);
    for (m = 0; m < 3; m++) OW_ASSERT_EQ_INT(player(&f, m, 1)->hp, 0);
    OW_ASSERT_EQ_INT(f.at[0]->sim->end_count, 0);
    leave_him(&f, 2, 0);
    field_run(&f, 20, -1, 0u);
    OW_ASSERT_EQ_INT(f.at[0]->sim->end_count, 1);
    OW_ASSERT_EQ_INT(f.at[0]->sim->peers->points[0], 50);
    field_close(&f);
}

/* The mission's script says after a second that it is over. Only a game of teams takes any notice: blue
 * has won what is done, and red what has failed. */
static void test_script(void)
{
    static const uint32_t text[2][2] = {{0x6E8Eu, 0x6E8Fu}, {0x6E90u, 0x6E8Du}};
    int mode, done, m, i;
    for (mode = OW_MP_MODE_FFA; mode <= OW_MP_MODE_CTF; mode++)
        for (done = 0; done < 2; done++) {
            const int war = mode == OW_MP_MODE_TEAM_WAR;
            field f;
            field_open(&f, 3, mode, COME_BACK);
            for (m = 0; m < 3; m++) {
                ow_mis_mission *mis = &f.at[m]->sim->mission;
                ow_mis_trigger *t = &mis->triggers[mis->trigger_count];
                ow_mis_action *a = &mis->actions[mis->action_count++];
                t->kind          = 5u;
                t->params[1]     = 1;
                a->trigger_index = (int32_t)mis->trigger_count++;
                a->kind          = 6u;
                a->params[0]     = !done;
            }
            field_run(&f, 40, -1, 0u);
            for (m = 0; m < 3; m++) {
                const stage *s = f.at[m];
                const int wins = (m % 2 == 0) == done;
                char line[16];
                OW_ASSERT_EQ_INT(s->sim->script_ended, 1);
                OW_ASSERT_EQ_INT(s->sim->end_count, war);
                for (i = 0; i < 3; i++)
                    OW_ASSERT_EQ_INT(s->sim->peers->points[i], war && (i % 2 == 0) == done ? 50 : 0);
                if (!war) continue;
                OW_ASSERT(s->sayings >= 2 && s->sim->text_log_count > 0u);
                OW_ASSERT_EQ_INT(s->said[s->sayings - 2], OW_NETWORK_LINES + OW_NET_GAME_OVER);
                OW_ASSERT_EQ_INT(s->said[s->sayings - 1], OW_NETWORK_LINES + (wins ? OW_NET_YOU_WIN : OW_NET_YOU_LOSE));
                snprintf(line, sizeof line, "[RES#%u]", (unsigned)text[done][wins]);
                OW_ASSERT_STREQ(s->sim->text_log[s->sim->text_log_count - 1u], line);
            }
            field_run(&f, OW_SIM_SCRIPT_END_TICKS / 2 - 15, -1, 0u);
            for (m = 0; m < 3; m++) OW_ASSERT_EQ_INT(f.at[m]->sim->ended, OW_MISSION_RUNNING);
            field_run(&f, 15, -1, 0u);
            for (m = 0; m < 3; m++)
                OW_ASSERT_EQ_INT(f.at[m]->sim->ended,
                                 !war ? OW_MISSION_RUNNING : done ? OW_MISSION_VICTORY : OW_MISSION_FAILED);
            field_close(&f);
        }
}

/* ---- whatever comes along ------------------------------------------------------- */

static uint32_t random_state;

static uint32_t some(uint32_t most)
{
    random_state = random_state * 1664525u + 1013904223u;
    return (random_state >> 8) % most;
}

/* A number that somebody could think of */
static int32_t odd_number(void)
{
    static const int32_t odd[] = {0, 1, -1, 2, 7, 8, 9, 0x37, 255, 256, 0x7FFF, 0x8000, -0x8000, 0xFFFF, 0x3FFFFF, 0x400000,
                                  0x400001, 0x7FFFFFFF, -0x7FFFFFFF, -0x7FFFFFFF - 1};
    return some(3u) ? odd[some((uint32_t)(sizeof odd / sizeof odd[0]))] : (int32_t)(some(65536u) << 16 | some(65536u));
}

static void odd_bytes(uint8_t *p, size_t size)
{
    while (size-- > 0u) *p++ = (uint8_t)some(256u);
}

static void put_number(uint8_t *p, int32_t v)
{
    int k;
    for (k = 0; k < 4; k++) p[k] = (uint8_t)((uint32_t)v >> 8 * k);
}

/* A message that looks like one of the game's, at least for the most part. Returns its length. */
static size_t odd_message(uint8_t *p, int slot)
{
    size_t size, at;
    int k;
    odd_bytes(p, OW_PEER_MESSAGE_CAP);
    if (some(8u) == 0u) return some(OW_PEER_MESSAGE_CAP + 1u);
    if (some(2u)) {
        p[0] = OW_PEER_EVENT;
        p[1] = (uint8_t)some(0x28u);
        for (k = 0; k < 4; k++) put_number(p + 2 + 4 * k, some(3u) ? (int32_t)some(9u) - 1 : odd_number());
        return some(4u) ? 18u : 18u + some(0x50u);
    }
    p[0] = OW_PEER_STATE;
    p[1] = 0u;
    p[2] = (uint8_t)some(3u) == 0u ? 0u : (uint8_t)some(256u);
    p[4] = (uint8_t)some(33u);
    p[6] = (uint8_t)(some(20u) ? slot : 9);
    p[7] = 0u;
    for (k = 0; k < 3; k++) put_number(p + 2 + 0x14 + 4 * k, some(4u) ? (int32_t)some(12000u) - 6000 : odd_number());
    for (k = 0; k < 6; k++) p[2 + 0x3A + k] = (uint8_t)some(24u);
    size = 2u + OW_PEER_STATE_SIZE;
    for (at = some(12u); at > 0u && size + 8u < OW_PEER_MESSAGE_CAP; at--) {
        p[size]     = some(30u) ? 0x2Au : (uint8_t)some(256u);
        p[size + 1] = (uint8_t)some(20u);
        if (some(2u)) p[size + 2] = (uint8_t)some(9u), p[size + 3] = 0u;
        size += 2u + some(7u);
    }
    p[size++] = 0x7Fu;
    return some(10u) ? size : some((uint32_t)size);
}

/* Four others say something else all the time. Whoever sits here plays on, and comes to nothing by it
 * but by what the rules allow. */
static void anything(ow_sim *sim, int mode, int updates)
{
    static const uint64_t KEYS[] = {0u, OW_SIM_ACT_FORWARD, OW_SIM_ACT_FIRE_PRIMARY, OW_SIM_ACT_JUMP, OW_SIM_ACT_TURN_LEFT};
    uint8_t bytes[OW_PEER_MESSAGE_CAP];
    ow_peers_setup set;
    ow_peer_message msg;
    ow_sim_input in;
    int i;
    random_state = 1000u + (uint32_t)mode;
    memset(&in, 0, sizeof in);
    memset(&set, 0, sizeof set);
    set.own        = mode % 2;
    set.mode       = mode;
    set.rules      = COME_BACK | 1u << OW_PEER_RULE_PICKUPS | 1u << OW_PEER_RULE_RADAR | 1u << OW_PEER_RULE_NAMES;
    set.spawn_seed = 5u;
    for (i = 0; i < 5; i++) {
        set.there[i] = 1u;
        set.looks[i] = SUIT | (i % 2 ? RED : BLUE);
    }
    OW_ASSERT_EQ_INT(ow_peers_begin(sim, &set), 0);
    /* that is nothing for him: from himself, from nobody, too short or too long */
    memset(bytes, 0, sizeof bytes);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, set.own, bytes, 18u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, NOBODY, bytes, 18u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, -1, bytes, 18u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, OW_PEERS, bytes, 18u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 3, bytes, 1u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 3, bytes, OW_PEER_MESSAGE_CAP + 1u), -1);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 3, NULL, 18u), -1);
    for (i = 0; i < updates; i++) {
        int n = (int)some(6u);
        while (n-- > 0) {
            const int from = (int)some(5u);
            size_t size;
            if (from == set.own) continue;
            size = odd_message(bytes, from);
            (void)ow_peers_receive(sim, from, bytes, size);
        }
        in.actions = KEYS[some(5u)] | KEYS[some(5u)];
        ow_sim_set_input(sim, &in);
        ow_sim_step(sim, 33u);
        while (ow_peers_take(sim, &msg)) OW_ASSERT(msg.size >= 2u && msg.size <= OW_PEER_MESSAGE_CAP);
    }
    OW_ASSERT(sim->players[set.own].active && sim->players[set.own].hp <= sim->players[set.own].max_hp);
    /* and somebody who never stops does not take all the memory */
    for (i = 0; i < 100000 && ow_peers_receive(sim, 3, bytes, 18u) == 0; i++) {}
    OW_ASSERT(i > 500 && i < 10000);
    ow_sim_step(sim, 33u);
    OW_ASSERT_EQ_INT(ow_peers_receive(sim, 3, bytes, 18u), 0);
}

static void test_anything(void)
{
    int mode;
    for (mode = 0; mode <= OW_MP_MODE_RUGBY; mode++) {
        stage *s = field_new();
        anything(s->sim, mode, 3000);
        stage_free(s);
    }
}

/* In missions of the game there are squads and structures besides, which the others can tell of. */
static void test_anything_there(void)
{
    static const char *const MISSIONS[] = {"rag3m", "oasis1m", "rag2m"};
    const char *game_dir = getenv("OW_TEST_GAME_DIR");
    int i;
    for (i = 0; i < 3 && game_dir != NULL && game_dir[0] != '\0'; i++) {
        ow_game_config cfg;
        ow_game *game = NULL;
        ow_game_config_defaults(&cfg);
        cfg.game_dir      = game_dir;
        cfg.headless      = 1;
        cfg.offscreen     = 1;
        cfg.enable_audio  = 0;
        cfg.enable_input  = 0;
        cfg.renderer_name = "none";
        OW_ASSERT(ow_game_create(&cfg, &game) == 0 && ow_game_load_mission(game, MISSIONS[i], NULL, 1u) == 0);
        anything(ow_game_sim(game), i == 0 ? OW_MP_MODE_FFA : i == 1 ? OW_MP_MODE_CTF : OW_MP_MODE_SMEAR_CYBORG, 3000);
        ow_game_destroy(game);
    }
}

int main(void)
{
    OW_RUN_TEST(test_begin);
    OW_RUN_TEST(test_moves);
    OW_RUN_TEST(test_shots);
    OW_RUN_TEST(test_flags);
    OW_RUN_TEST(test_ball);
    OW_RUN_TEST(test_victims);
    OW_RUN_TEST(test_leaving);
    OW_RUN_TEST(test_ends);
    OW_RUN_TEST(test_script);
    OW_RUN_TEST(test_anything);
    OW_RUN_TEST(test_anything_there);
    OW_TEST_FINISH("test_peers");
}
