/* test_net_session.c - the waiting room and what carries a network game (ow_net_session.h, ow_net_proto.h)
 *
 * Several sessions sit around a table, over the transport inside a process, each with a small field of its own
 * (net_field.h). First the messages by themselves, also broken ones; then the room, the game, and whoever goes; and
 * in the end guests who do not keep to the rules. */
#include "../phase3/ow_test.h"
#include "net_field.h"

#include "standalone/ow_combat.h"
#include "standalone/ow_json.h"
#include "standalone/ow_net_session.h"

#include <stdlib.h>

/* ---- the messages by themselves ---------------------------------------------- */

static uint32_t dice_state = 12345u;
static uint32_t dice(void)
{
    dice_state = dice_state * 1664525u + 1013904223u;
    return dice_state >> 8;
}

static void any_text(char *to, size_t cap)
{
    size_t i, n = dice() % cap;
    for (i = 0u; i < n; i++) to[i] = (char)(' ' + dice() % 95u);
    to[n] = '\0';
}

static void any_message(ow_net_msg *m, ow_net_msg_type type)
{
    size_t i;
    int k;
    memset(m, 0, sizeof *m);
    m->type = type;
    switch (type) {
    case OW_MSG_HELLO:
        m->looks = dice();
        any_text(m->text, OW_PEER_NAME_CAP);
        break;
    case OW_MSG_REFUSED: m->why = (uint8_t)dice(); break;
    case OW_MSG_LOOKS: m->looks = dice() << 9 ^ dice(); break;
    case OW_MSG_READY:
        m->yes   = (uint8_t)dice();
        m->lacks = (uint8_t)dice();
        break;
    case OW_MSG_CHAT:
        m->slot = (uint8_t)(dice() % OW_PEERS);
        m->yes  = (uint8_t)dice();
        any_text(m->text, sizeof m->text);
        break;
    case OW_MSG_START:
    case OW_MSG_BACK: m->game = dice(); break;
    case OW_MSG_LOADED:
        m->game = dice();
        m->yes  = (uint8_t)dice();
        break;
    case OW_MSG_GO:
        m->game    = dice();
        m->players = (uint8_t)dice();
        break;
    case OW_MSG_PEER:
        m->slot = (uint8_t)(dice() % OW_PEERS);
        m->to   = (int8_t)((int)(dice() % 9u) - 1);
        m->size = dice() % (OW_PEER_MESSAGE_CAP + 1u);
        for (i = 0u; i < m->size; i++) m->bytes[i] = (uint8_t)dice();
        break;
    case OW_MSG_OUT:
        m->slot = (uint8_t)(dice() % OW_PEERS);
        m->host = (uint8_t)(dice() % OW_PEERS);
        break;
    case OW_MSG_ROOM:
        m->room.own         = (uint8_t)(dice() % OW_PEERS);
        m->room.host        = (uint8_t)(dice() % OW_PEERS);
        m->room.on          = (uint8_t)(dice() % 3u);
        m->room.mode        = (uint8_t)(dice() % 6u);
        m->room.max_players = (uint8_t)(2u + dice() % 7u);
        m->room.rules       = dice() << 9 ^ dice();
        m->room.allowed     = dice();
        m->room.game        = dice();
        any_text(m->room.name, sizeof m->room.name);
        any_text(m->room.mission, sizeof m->room.mission);
        any_text(m->room.mission_url, sizeof m->room.mission_url);
        for (i = 0u; i < 32u; i++) m->room.mission_hash[i] = (uint8_t)dice();
        for (k = 0; k < OW_PEERS; k++) {
            ow_room_seat *s = &m->room.seat[k];
            s->there = k == m->room.own || k == m->room.host || dice() % 2u;
            if (!s->there) continue;
            s->ready = dice() % 2u;
            s->lacks = dice() % 2u;
            s->plays = dice() % 2u;
            s->looks = dice() << 9 ^ dice();
            any_text(s->name, sizeof s->name);
        }
        break;
    }
}

static void test_messages(void)
{
    static ow_net_msg in, out;
    uint8_t bytes[OW_NET_PROTO_MAX_BYTES + 1];
    int type, round, n, k;
    for (type = OW_MSG_HELLO; type <= OW_MSG_BACK; type++) {
        for (round = 0; round < 200; round++) {
            any_message(&in, (ow_net_msg_type)type);
            memset(bytes, 0xAA, sizeof bytes);
            n = ow_net_pack(&in, bytes, OW_NET_PROTO_MAX_BYTES);
            OW_ASSERT(n >= (int)OW_NET_PROTO_HEADER_BYTES && n <= (int)OW_NET_PROTO_MAX_BYTES && bytes[n] == 0xAAu);
            OW_ASSERT_EQ_INT(ow_net_unpack(bytes, (size_t)n, &out), OW_NET_OK);
            OW_ASSERT(memcmp(&in, &out, sizeof in) == 0);
            if (round > 3) continue;
            /* no part of it is one, nor is it one with something behind it, and it needs all of its room */
            for (k = 0; k < n; k++) {
                OW_ASSERT(ow_net_unpack(bytes, (size_t)k, &out) == OW_NET_ERR_INVALID);
                OW_ASSERT(ow_net_pack(&in, bytes, (size_t)k) == OW_NET_ERR_INVALID);
                (void)ow_net_pack(&in, bytes, sizeof bytes);
            }
            OW_ASSERT_EQ_INT(ow_net_unpack(bytes, (size_t)n + 1u, &out), OW_NET_ERR_INVALID);
            bytes[4]++;
            OW_ASSERT_EQ_INT(ow_net_unpack(bytes, (size_t)n, &out), OW_NET_ERR_UNSUPPORTED);
            bytes[4]--;
            bytes[0]++;
            OW_ASSERT_EQ_INT(ow_net_unpack(bytes, (size_t)n, &out), OW_NET_ERR_INVALID);
        }
    }
    in.type = (ow_net_msg_type)0;
    OW_ASSERT_EQ_INT(ow_net_pack(&in, bytes, sizeof bytes), OW_NET_ERR_INVALID);
    in.type = (ow_net_msg_type)(OW_MSG_BACK + 1);
    OW_ASSERT_EQ_INT(ow_net_pack(&in, bytes, sizeof bytes), OW_NET_ERR_INVALID);
    any_message(&in, OW_MSG_PEER);
    in.size = OW_PEER_MESSAGE_CAP + 1u;
    OW_ASSERT_EQ_INT(ow_net_pack(&in, bytes, sizeof bytes), OW_NET_ERR_INVALID);
}

/* One byte after another becomes something else. Whatever is let through keeps to its limits. */
static void test_broken_messages(void)
{
    static ow_net_msg in, out;
    uint8_t bytes[OW_NET_PROTO_MAX_BYTES], broken[OW_NET_PROTO_MAX_BYTES];
    int type, round, n, k, through = 0;
    for (type = OW_MSG_HELLO; type <= OW_MSG_BACK; type++) {
        for (round = 0; round < 3000; round++) {
            if (round % 300 == 0) any_message(&in, (ow_net_msg_type)type);
            n = ow_net_pack(&in, bytes, sizeof bytes);
            memcpy(broken, bytes, sizeof broken);
            for (k = 0; k < 1 + round % 3; k++) broken[8u + dice() % (uint32_t)(n - 8 > 0 ? n - 8 : 1)] = (uint8_t)dice();
            if (ow_net_unpack(broken, (size_t)n, &out) != OW_NET_OK) continue;
            through++;
            OW_ASSERT(out.slot < OW_PEERS && out.host < OW_PEERS && out.to >= -1 && out.to < OW_PEERS);
            OW_ASSERT(out.size <= OW_PEER_MESSAGE_CAP && memchr(out.text, 0, sizeof out.text) != NULL);
            for (k = 0; out.text[k] != '\0'; k++) OW_ASSERT(out.text[k] >= ' ' && out.text[k] < 0x7F);
            if (out.type != OW_MSG_ROOM) continue;
            OW_ASSERT(out.room.own < OW_PEERS && out.room.seat[out.room.own].there && out.room.mode < 6u);
            OW_ASSERT(out.room.host < OW_PEERS && out.room.seat[out.room.host].there && out.room.on < 3u);
            OW_ASSERT(out.room.max_players >= 2u && out.room.max_players <= OW_PEERS);
            for (k = 0; k < OW_PEERS; k++) OW_ASSERT(memchr(out.room.seat[k].name, 0, OW_PEER_NAME_CAP) != NULL);
        }
    }
    OW_ASSERT(through > 1000);
    /* bytes that nobody can see are not shown */
    any_message(&in, OW_MSG_CHAT);
    strcpy(in.text, "one two");
    n = ow_net_pack(&in, bytes, sizeof bytes);
    bytes[n - 4] = 0x1Bu;
    bytes[n - 1] = 0xE4u;
    OW_ASSERT_EQ_INT(ow_net_unpack(bytes, (size_t)n, &out), OW_NET_OK);
    OW_ASSERT_STREQ(out.text, "one?tw?");
}

/* ---- what one can have ---------------------------------------------------------- */

static uint32_t looks_of(int suit, int woman, int a, int b, int c, int d, int e, uint32_t team)
{
    return (uint32_t)(suit - 1) | (uint32_t)woman << 4 | (uint32_t)a << 5 | (uint32_t)b << 10 | (uint32_t)c << 15 |
           (uint32_t)d << 20 | (uint32_t)e << 25 | team << 30;
}

static void test_what_is_allowed(void)
{
    static const int SUITS[4] = {2, 2, 3, 4}, SHOULDERS[4] = {3, 4, 6, 8}, RIFLES[4] = {1, 2, 3, 4}, MINES[4] = {2, 2, 3, 3};
    int tech, i, k;
    for (tech = 0; tech < 4; tech++) {
        const uint32_t allowed = ow_room_of_tech(tech + 1);
        OW_ASSERT_EQ_INT(ow_room_tech(allowed), tech + 1);
        OW_ASSERT(allowed >> OW_ROOM_WINGS & 1u);
        OW_ASSERT_EQ_INT(allowed >> 24, 0);
        for (i = 0; i < 4; i++) OW_ASSERT_EQ_INT(allowed >> (OW_ROOM_SUIT + i) & 1u, i < SUITS[tech]);
        for (i = 0; i < 8; i++) OW_ASSERT_EQ_INT(allowed >> (OW_ROOM_SHOULDERS + i) & 1u, i < SHOULDERS[tech]);
        for (i = 0; i < 4; i++) OW_ASSERT_EQ_INT(allowed >> (OW_ROOM_RIFLES + i) & 1u, i < RIFLES[tech]);
        for (i = 0; i < 3; i++) OW_ASSERT_EQ_INT(allowed >> (OW_ROOM_MINES + i) & 1u, i < MINES[tech]);
        /* whatever one wants, it ends up allowed, and what is allowed stays */
        for (k = 0; k < 500; k++) {
            const uint32_t want = dice() << 9 ^ dice(), got = ow_room_fit(want, allowed);
            OW_ASSERT(OW_PEER_LOOKS_SUIT(got) <= SUITS[tech]);
            for (i = 0; i < 5; i++)
                OW_ASSERT(OW_PEER_LOOKS_WEAPON(got, i) < (i < 2 ? SHOULDERS : i < 4 ? MINES : RIFLES)[tech]);
            OW_ASSERT_EQ_U32(ow_room_fit(got, allowed), got);
            OW_ASSERT_EQ_U32(got & 0xC0000010u, want & 0xC0000010u);
        }
    }
    OW_ASSERT_EQ_U32(ow_room_of_tech(0), ow_room_of_tech(4)); /* a file can have anything */
    OW_ASSERT_EQ_U32(ow_room_of_tech(5), ow_room_of_tech(4));
    OW_ASSERT_EQ_INT(ow_room_tech(0u), 0);
    /* the next one that there is: from the fourth suit to the first, past what is missing in the middle */
    OW_ASSERT_EQ_U32(ow_room_fit(looks_of(4, 1, 5, 7, 2, 0, 3, 2u), ow_room_of_tech(1)), looks_of(1, 1, 0, 0, 0, 0, 0, 2u));
    OW_ASSERT_EQ_U32(ow_room_fit(looks_of(2, 0, 1, 1, 0, 0, 0, 1u), 0x3FFFFu & ~(1u << 1) & ~(2u << OW_ROOM_SHOULDERS)),
                     looks_of(3, 0, 2, 2, 0, 0, 0, 1u));
    OW_ASSERT_EQ_U32(ow_room_fit(looks_of(3, 0, 2, 2, 1, 1, 1, 1u), 0u), looks_of(3, 0, 2, 2, 1, 1, 1, 1u)); /* nothing at all */
    OW_ASSERT_STREQ(ow_room_mode_name(OW_MP_MODE_CTF), "Capture the Flag");
    OW_ASSERT_STREQ(ow_room_mode_name(77), "Free For All");
}

/* ---- a table ----------------------------------------------------------------------- */

typedef struct table {
    ow_net_loopback_hub *hub;
    ow_net_session *at[OW_PEERS];
    stage   *field[OW_PEERS];
    uint64_t keys[OW_PEERS];
    int      count;
    unsigned slow, fails; /* who does not get done with loading, and with whom it does not work */
} table;

static void table_host(table *t, int mode, uint32_t rules, int max)
{
    ow_net_session_config cfg;
    memset(t, 0, sizeof *t);
    t->hub = ow_net_loopback_hub_create();
    ow_net_session_config_defaults(&cfg);
    cfg.backend      = "loopback";
    cfg.loopback_hub = t->hub;
    cfg.callsign     = "Host";
    strcpy(cfg.game.name, "The Table");
    strcpy(cfg.game.mission, "field");
    cfg.game.mode        = (uint8_t)mode;
    cfg.game.rules       = rules;
    cfg.game.max_players = (uint8_t)max;
    small_check(ow_net_session_create(&t->at[0]) == OW_NET_OK && ow_net_session_host(t->at[0], &cfg) == OW_NET_OK,
                "the room does not open");
    t->count = 1;
}

/* Returns his place at the table, which is not yet a seat in the room */
static int table_joins(table *t, const char *name, uint32_t looks)
{
    ow_net_session_config cfg;
    const int i = t->count++;
    ow_net_session_config_defaults(&cfg);
    cfg.backend      = "loopback";
    cfg.loopback_hub = t->hub;
    cfg.callsign     = name;
    cfg.looks        = looks;
    cfg.seed         = 100u + (uint32_t)i;
    small_check(ow_net_session_create(&t->at[i]) == OW_NET_OK && ow_net_session_join(t->at[i], &cfg) == OW_NET_OK,
                "he does not get to the door");
    return i;
}

static void field_goes(table *t, int i)
{
    if (t->field[i] != NULL) stage_free(t->field[i]);
    t->field[i] = NULL;
}

static ow_sim *sim_of(const table *t, int i) { return t->field[i] != NULL ? t->field[i]->sim : NULL; }

/* A frame of everybody's program */
static void table_step(table *t)
{
    int i;
    for (i = 0; i < t->count; i++) {
        ow_net_session *s = t->at[i];
        if (s == NULL) continue;
        (void)ow_net_session_step(s, sim_of(t, i), 33u);
        if (ow_net_session_wants(s) && !(t->slow >> i & 1u)) {
            field_goes(t, i);
            if (!(t->fails >> i & 1u)) t->field[i] = field_new();
            ow_net_session_loaded(s, t->field[i] != NULL);
        }
        if (ow_net_session_state(s) != OW_ROOM_PLAYING) continue;
        stage_step(t->field[i], t->keys[i]);
        ow_net_session_sends(s, sim_of(t, i));
    }
    ow_net_loopback_hub_advance_ms(t->hub, 33u);
}

static void table_run(table *t, int frames)
{
    while (frames-- > 0) table_step(t);
}

static void table_leaves(table *t, int i)
{
    ow_net_session_destroy(t->at[i]);
    t->at[i] = NULL;
    field_goes(t, i);
}

static void table_close(table *t)
{
    int i;
    for (i = t->count - 1; i >= 0; i--) table_leaves(t, i);
    ow_net_loopback_hub_destroy(t->hub);
}

static const ow_room *room(const table *t, int i) { return ow_net_session_room(t->at[i]); }
static ow_room_state state(const table *t, int i) { return ow_net_session_state(t->at[i]); }

static int seats(const ow_room *r)
{
    int i, n = 0;
    for (i = 0; i < OW_PEERS; i++) n += r->seat[i].there;
    return n;
}

/* Everybody who is there says that he is ready, and the host launches it. */
static void table_plays(table *t)
{
    int i;
    for (i = 0; i < t->count; i++)
        if (state(t, i) == OW_ROOM_WAITING) (void)ow_net_session_set_ready(t->at[i], 1);
    table_run(t, 3);
    small_check(ow_net_session_launch(t->at[0]) == OW_NET_OK, "it cannot be launched");
    table_run(t, 5);
}

static const char *last_line(const table *t, int i)
{
    const ow_net_chat_line *l = ow_net_session_chat(t->at[i], ow_net_session_chat_count(t->at[i]));
    return l != NULL ? l->text : "";
}

/* ---- the room ------------------------------------------------------------------------- */

static void test_the_room(void)
{
    table t;
    const ow_room *r;
    ow_room game;
    int i;
    table_host(&t, OW_MP_MODE_CTF, 0xD8000500u, 4);
    OW_ASSERT_EQ_INT(ow_net_session_get_role(t.at[0]), OW_NET_ROLE_HOST);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_WAITING);
    r = room(&t, 0);
    OW_ASSERT(r != NULL && seats(r) == 1 && r->own == 0u && r->host == 0u && r->max_players == 4u);
    OW_ASSERT_STREQ(r->seat[0].name, "Host");
    OW_ASSERT_EQ_U32(r->seat[0].looks, OW_ROOM_LOOKS | 1u << 30);
    OW_ASSERT_STREQ(r->name, "The Table");

    (void)table_joins(&t, "  Vex\x01\x02 ", looks_of(4, 1, 7, 0, 1, 2, 3, 0u));
    (void)table_joins(&t, "", 0u);
    OW_ASSERT_EQ_INT(state(&t, 1), OW_ROOM_ENTERING);
    OW_ASSERT(room(&t, 1) == NULL);
    table_run(&t, 3);
    for (i = 0; i < 3; i++) { /* all see the same, each from his own seat */
        r = room(&t, i);
        OW_ASSERT(r != NULL && seats(r) == 3);
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_WAITING);
        OW_ASSERT_EQ_INT(r->own, i);
        OW_ASSERT_EQ_INT(r->mode, OW_MP_MODE_CTF);
        OW_ASSERT_EQ_U32(r->rules, 0xD8000500u);
        OW_ASSERT_STREQ(r->mission, "field");
        OW_ASSERT_STREQ(r->seat[1].name, "Vex");
        OW_ASSERT_STREQ(r->seat[2].name, "Pilot");
        OW_ASSERT_EQ_U32(r->seat[1].looks, looks_of(4, 1, 7, 0, 1, 2, 3, 2u)); /* into the smaller team */
        OW_ASSERT_EQ_U32(r->seat[2].looks, OW_ROOM_LOOKS | 1u << 30);
    }
    OW_ASSERT_STREQ(last_line(&t, 0), "Pilot has come in.");

    /* somebody puts on something else and goes over to the others */
    OW_ASSERT_EQ_INT(ow_net_session_set_looks(t.at[2], looks_of(1, 0, 2, 2, 0, 0, 1, 2u)), OW_NET_OK);
    table_run(&t, 3);
    for (i = 0; i < 3; i++) OW_ASSERT_EQ_U32(room(&t, i)->seat[2].looks, looks_of(1, 0, 2, 2, 0, 0, 1, 2u));

    /* it can be launched when all are ready, the host too, and only by him */
    OW_ASSERT_EQ_INT(ow_net_session_launch(t.at[0]), OW_NET_ERR_STATE);
    for (i = 0; i < 3; i++) {
        OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[0]), 0);
        OW_ASSERT_EQ_INT(ow_net_session_set_ready(t.at[i], 1), OW_NET_OK);
        table_run(&t, 2);
    }
    OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[0]), 1);
    OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[1]), 0);
    OW_ASSERT_EQ_INT(ow_net_session_launch(t.at[1]), OW_NET_ERR_STATE);
    OW_ASSERT(room(&t, 2)->seat[0].ready && room(&t, 2)->seat[1].ready);
    (void)ow_net_session_set_ready(t.at[1], 0);
    table_run(&t, 2);
    OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[0]), 0);
    (void)ow_net_session_set_ready(t.at[1], 1);
    table_run(&t, 2);

    /* another mission with other things to have, and they have to say so again. Nobody keeps what is not allowed. */
    game         = *room(&t, 0);
    game.allowed = ow_room_of_tech(1);
    game.mode    = OW_MP_MODE_TEAM_WAR;
    strcpy(game.mission, "other");
    OW_ASSERT_EQ_INT(ow_net_session_set_game(t.at[1], &game), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_set_game(t.at[0], &game), OW_NET_OK);
    table_run(&t, 2);
    for (i = 0; i < 3; i++) {
        OW_ASSERT(!room(&t, i)->seat[0].ready && !room(&t, i)->seat[1].ready && !room(&t, i)->seat[2].ready);
        OW_ASSERT_STREQ(room(&t, i)->mission, "other");
        OW_ASSERT_EQ_U32(room(&t, i)->seat[1].looks, looks_of(1, 1, 0, 0, 1, 0, 0, 2u));
        OW_ASSERT_EQ_INT(OW_PEER_LOOKS_SUIT(room(&t, i)->seat[0].looks), 2);
    }
    OW_ASSERT_EQ_INT(ow_net_session_set_looks(t.at[1], looks_of(4, 0, 7, 7, 2, 2, 3, 1u)), OW_NET_OK);
    OW_ASSERT_EQ_U32(room(&t, 1)->seat[1].looks, looks_of(1, 0, 0, 0, 0, 0, 0, 1u));
    /* the same once more changes nothing for those who are ready, and neither does the number of seats */
    (void)ow_net_session_set_ready(t.at[1], 1);
    table_run(&t, 2);
    game.max_players = 2u;
    OW_ASSERT_EQ_INT(ow_net_session_set_game(t.at[0], &game), OW_NET_OK);
    table_run(&t, 2);
    OW_ASSERT(room(&t, 0)->seat[1].ready);
    OW_ASSERT_EQ_INT(room(&t, 2)->max_players, 3); /* nobody is sent away by that */
    game.mode = OW_MP_MODE_RUGBY;
    OW_ASSERT_EQ_INT(ow_net_session_set_game(t.at[0], &game), OW_NET_ERR_STATE);

    /* whoever has not got the mission cannot be ready */
    OW_ASSERT_EQ_INT(ow_net_session_set_lacks(t.at[1], 1), OW_NET_OK);
    table_run(&t, 2);
    OW_ASSERT(room(&t, 0)->seat[1].lacks && !room(&t, 0)->seat[1].ready);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(t.at[1], 1), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_set_lacks(t.at[1], 0), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(t.at[1], 1), OW_NET_OK);
    table_run(&t, 2);
    OW_ASSERT(!room(&t, 0)->seat[1].lacks && room(&t, 0)->seat[1].ready);

    /* full, */
    i = table_joins(&t, "Late", 0u);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(ow_net_session_why(t.at[i]), OW_REFUSED_FULL);
    OW_ASSERT_EQ_INT(ow_net_session_get_role(t.at[i]), OW_NET_ROLE_OFFLINE);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 3);
    /* and somebody has to go */
    OW_ASSERT_EQ_INT(ow_net_session_remove(t.at[1], 2), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_remove(t.at[0], 0), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_remove(t.at[0], 5), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_remove(t.at[0], 1), OW_NET_OK);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(ow_net_session_why(t.at[1]), OW_REFUSED_REMOVED);
    OW_ASSERT(room(&t, 1) == NULL && seats(room(&t, 2)) == 2 && !room(&t, 2)->seat[1].there);
    OW_ASSERT_STREQ(last_line(&t, 0), "Vex has been removed.");
    /* his seat is free for the next one */
    i = table_joins(&t, "Next", 0u);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(room(&t, i)->own, 1);
    OW_ASSERT_STREQ(room(&t, 2)->seat[1].name, "Next");
    table_leaves(&t, 2);
    table_run(&t, 3);
    OW_ASSERT(!room(&t, 0)->seat[2].there && !room(&t, i)->seat[2].there);
    OW_ASSERT_STREQ(last_line(&t, 0), "Pilot has left.");
    /* and without the host there is no room */
    table_leaves(&t, 0);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(ow_net_session_why(t.at[i]), OW_REFUSED_GONE);
    OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_NONE);
    table_close(&t);
}

static void test_talking(void)
{
    char text[400];
    table t;
    uint32_t n;
    int i;
    table_host(&t, OW_MP_MODE_CTF, 0u, 8);
    for (i = 0; i < 3; i++) (void)table_joins(&t, "Guest", 0u); /* teams: the host 1, then 2, 1 and 2 */
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[1], "Hello\x07 there", 0), OW_NET_OK);
    table_run(&t, 3);
    for (i = 0; i < 4; i++) {
        const ow_net_chat_line *l = ow_net_session_chat(t.at[i], ow_net_session_chat_count(t.at[i]));
        OW_ASSERT(l != NULL && l->slot == 1 && l->team == 0u);
        OW_ASSERT_STREQ(l->text, "Hello there");
        OW_ASSERT_STREQ(l->name, "Guest");
    }
    /* for his own team only */
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[3], "to us", 1), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[0], "to the two of us", 1), OW_NET_OK);
    table_run(&t, 3);
    OW_ASSERT_STREQ(last_line(&t, 0), "to the two of us");
    OW_ASSERT_STREQ(last_line(&t, 1), "to us");
    OW_ASSERT_STREQ(last_line(&t, 2), "to the two of us");
    OW_ASSERT_STREQ(last_line(&t, 3), "to us");
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[1], "", 0), OW_NET_ERR_INVALID);
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[1], "  \n", 0), OW_NET_ERR_INVALID);
    memset(text, 'x', sizeof text);
    text[sizeof text - 1u] = '\0';
    OW_ASSERT_EQ_INT(ow_net_session_say(t.at[2], text, 0), OW_NET_OK);
    table_run(&t, 3);
    OW_ASSERT_EQ_SIZE(strlen(last_line(&t, 1)), OW_NET_CHAT_MAX_BYTES - 1u);
    /* A guest who does not stop is heard eight times, and then once a second. The host can say what he wants. */
    table_run(&t, 300);
    n = ow_net_session_chat_count(t.at[2]);
    for (i = 0; i < 100; i++) (void)ow_net_session_say(t.at[1], "again", 0);
    table_run(&t, 3);
    OW_ASSERT_EQ_U32(ow_net_session_chat_count(t.at[2]) - n, 8u);
    for (i = 0; i < 305; i++) {
        (void)ow_net_session_say(t.at[1], "and again", 0);
        table_step(&t);
    }
    n = ow_net_session_chat_count(t.at[2]) - n;
    OW_ASSERT(n >= 8u + 9u && n <= 8u + 11u);
    /* only the last 64 are kept */
    for (i = 0; i < 100; i++) {
        snprintf(text, sizeof text, "%d", i);
        OW_ASSERT_EQ_INT(ow_net_session_say(t.at[0], text, 0), OW_NET_OK);
    }
    n = ow_net_session_chat_count(t.at[0]);
    OW_ASSERT_STREQ(ow_net_session_chat(t.at[0], n)->text, "99");
    OW_ASSERT_STREQ(ow_net_session_chat(t.at[0], n - 63u)->text, "36");
    OW_ASSERT_EQ_U32(ow_net_session_chat(t.at[0], n - 63u)->n, n - 63u);
    OW_ASSERT(ow_net_session_chat(t.at[0], n - 64u) == NULL && ow_net_session_chat(t.at[0], n + 1u) == NULL);
    OW_ASSERT(ow_net_session_chat(t.at[0], 0u) == NULL);
    table_close(&t);
}

/* ---- the game ---------------------------------------------------------------------------- */

static ow_sim_remote_player *player(const table *t, int machine, int slot) { return &t->field[machine]->sim->players[slot]; }

static int32_t apart(const table *t, int a, int b, int slot)
{
    int32_t most = 0;
    int k;
    for (k = 0; k < 3; k++) {
        const int32_t d = player(t, a, slot)->pos[k] - player(t, b, slot)->pos[k];
        if ((d < 0 ? -d : d) > most) most = d < 0 ? -d : d;
    }
    return most;
}

static void test_a_game(void)
{
    table t;
    int i, k;
    int32_t from[3];
    table_host(&t, OW_MP_MODE_CTF, 0x08000000u, 8);
    for (i = 1; i < 4; i++) (void)table_joins(&t, i == 1 ? "Ann" : i == 2 ? "Bo" : "Cy", looks_of(1 + i, 0, 0, 0, 0, 0, 0, 0u));
    table_run(&t, 3);
    table_plays(&t);
    for (i = 0; i < 4; i++) {
        const ow_sim *sim = sim_of(&t, i);
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(room(&t, i)->on, 2);
        OW_ASSERT(sim != NULL && sim->peers != NULL && sim->peers->set.own == i && sim->peers->set.host == 0);
        OW_ASSERT_EQ_INT(sim->peers->set.mode, OW_MP_MODE_CTF);
        OW_ASSERT_EQ_U32(sim->peers->set.rules, 0x08000000u);
        OW_ASSERT_EQ_INT(sim->peers->set.wings, 1);
        for (k = 0; k < OW_PEERS; k++) OW_ASSERT_EQ_INT(sim->peers->set.there[k], k < 4);
        OW_ASSERT_STREQ(sim->peers->set.name[2], "Bo");
        OW_ASSERT_EQ_INT(sim->players[3].combat.suit_class, 4);
        OW_ASSERT(room(&t, i)->seat[i].plays && !room(&t, i)->seat[i].ready);
    }
    /* Everybody runs, and the others see where to */
    memcpy(from, player(&t, 2, 2)->pos, sizeof from);
    for (i = 0; i < 4; i++) t.keys[i] = OW_SIM_ACT_FORWARD;
    table_run(&t, 60);
    memset(t.keys, 0, sizeof t.keys);
    table_run(&t, 60);
    for (k = 0; k < 2; k++) from[k] = abs(player(&t, 2, 2)->pos[k] - from[k]);
    OW_ASSERT(from[0] + from[1] > 800);
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++) OW_ASSERT(apart(&t, i, k, k) <= 2);

    /* Somebody comes to the room while they play. He waits there, and hears nothing of the game. */
    i = table_joins(&t, "Dee", 0u);
    table_run(&t, 30);
    OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(room(&t, i)->own, 4);
    OW_ASSERT(room(&t, i)->on == 2u && room(&t, i)->seat[1].plays && !room(&t, i)->seat[4].plays);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(t.at[i], 1), OW_NET_OK);
    OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[0]), 0);

    /* One goes back to the room, and one goes for good: they are gone for the others, whose game goes on. */
    ow_net_session_back(t.at[1]);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(state(&t, 1), OW_ROOM_WAITING);
    OW_ASSERT(!room(&t, 0)->seat[1].plays && room(&t, 0)->seat[1].there);
    for (k = 0; k < 4; k++)
        if (k != 1) OW_ASSERT(!player(&t, k, 1)->active && player(&t, k, 0)->active);
    table_leaves(&t, 3);
    table_run(&t, 3);
    OW_ASSERT(!player(&t, 0, 3)->active && !player(&t, 2, 3)->active && !room(&t, 1)->seat[3].there);
    OW_ASSERT_EQ_INT(state(&t, 2), OW_ROOM_PLAYING);
    /* Whoever gets the seat of one who has gone is nobody in that game. */
    t.count = 5;
    i       = table_joins(&t, "Eve", 0u);
    table_run(&t, 30);
    OW_ASSERT_EQ_INT(room(&t, i)->own, 3);
    OW_ASSERT(!room(&t, 0)->seat[3].plays && !player(&t, 0, 3)->active && !player(&t, 2, 3)->active);

    /* The host goes back to the room too, and somebody else decides from then on. */
    OW_ASSERT_EQ_INT(sim_of(&t, 2)->peers->set.host, 0);
    ow_net_session_back(t.at[0]);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(state(&t, 2), OW_ROOM_PLAYING);
    OW_ASSERT_EQ_INT(sim_of(&t, 2)->peers->set.host, 2);
    OW_ASSERT_EQ_INT(room(&t, 1)->on, 2);
    ow_net_session_back(t.at[2]);
    table_run(&t, 3);
    for (i = 0; i < 6; i++) {
        if (t.at[i] == NULL) continue;
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_WAITING);
        OW_ASSERT_EQ_INT(room(&t, i)->on, 0);
        OW_ASSERT_EQ_INT(seats(room(&t, i)), 5);
    }

    /* and the next game */
    table_plays(&t);
    OW_ASSERT_EQ_U32(room(&t, 0)->game, 2u);
    for (i = 0; i < 6; i++) {
        if (t.at[i] == NULL) continue;
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(sim_of(&t, i)->peers->set.host, 0);
        for (k = 0; k < OW_PEERS; k++) OW_ASSERT_EQ_INT(sim_of(&t, i)->players[k].active, k < 5);
    }
    OW_ASSERT_STREQ(sim_of(&t, 0)->peers->set.name[3], "Eve");
    table_close(&t);
}

/* What one of them does the others get to know: a hit, a death, and in the end the points on every machine. */
static void test_the_points(void)
{
    table t;
    int i, k, end = 0;
    table_host(&t, OW_MP_MODE_FFA, 0u, 8); /* nobody comes back, so there is a last one */
    for (i = 1; i < 3; i++) (void)table_joins(&t, "Guest", 0u);
    table_run(&t, 3);
    table_plays(&t);
    table_run(&t, 20);
    for (i = 0; i < 2; i++) {
        ow_sim *sim = sim_of(&t, i);
        (void)ow_combat_apply_player_hit(sim, i, 500, 500, 2, 1.0f, 0.0f, 0.0f);
        ow_sim_sync_slot_to_local_player(sim);
        /* It is over for him soon after that, and he goes back to the room, perhaps before he says how he is. */
        for (k = 0; k < 400 && player(&t, 2, i)->active; k++) table_step(&t);
        OW_ASSERT(!player(&t, 2, i)->active && state(&t, i) == OW_ROOM_WAITING && sim->ended != OW_MISSION_RUNNING);
        OW_ASSERT_EQ_INT(state(&t, 2), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(sim_of(&t, 2)->peers->set.host, i + 1);
    }
    for (k = 0; k < 2000 && end == 0; k++) {
        table_step(&t);
        end = state(&t, 2) == OW_ROOM_WAITING;
    }
    OW_ASSERT(end && k > 200); /* the last one has won, and sees it for seven seconds */
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(room(&t, 1)->on, 0);
    OW_ASSERT_EQ_INT(sim_of(&t, 2)->ended, OW_MISSION_VICTORY);
    OW_ASSERT_EQ_INT(ow_peers_score(sim_of(&t, 2), 2), 2 * (25 + 50) + 50); /* two kills, what they took, and for the last one */
    for (i = 0; i < 2; i++) OW_ASSERT_EQ_INT(ow_peers_score(sim_of(&t, 2), i), 0);
    table_close(&t);
}

/* Not everybody gets through with loading. */
static void test_loading(void)
{
    table t;
    int i;
    table_host(&t, OW_MP_MODE_FFA, 0x08000000u, 8);
    for (i = 1; i < 5; i++) (void)table_joins(&t, "Guest", 0u);
    table_run(&t, 3);
    t.fails = 1u << 1; /* one cannot, */
    t.slow  = 1u << 2 | 1u << 3;
    table_plays(&t);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_LOADING);
    OW_ASSERT_EQ_INT(state(&t, 1), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(room(&t, 4)->on, 1);
    table_run(&t, 100);
    OW_ASSERT_EQ_INT(state(&t, 4), OW_ROOM_LOADING); /* and they wait for two others, */
    table_leaves(&t, 3);                             /* of whom one goes, */
    table_run(&t, 100);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_LOADING);
    table_run(&t, 2600);                             /* and one never gets there. */
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_PLAYING);
    OW_ASSERT_EQ_INT(state(&t, 4), OW_ROOM_PLAYING);
    OW_ASSERT_EQ_INT(state(&t, 2), OW_ROOM_WAITING);
    OW_ASSERT(ow_net_session_room(t.at[0])->seat[2].there && !room(&t, 0)->seat[2].plays);
    for (i = 0; i < OW_PEERS; i++) OW_ASSERT_EQ_INT(sim_of(&t, 4)->peers->set.there[i], i == 0 || i == 4);
    /* He gets it done too late, which bothers nobody. */
    t.slow = 0u;
    table_run(&t, 10);
    OW_ASSERT_EQ_INT(state(&t, 2), OW_ROOM_WAITING);
    OW_ASSERT(t.field[2] == NULL);
    table_close(&t);

    /* With the host himself it does not work: the others play, and the first of them decides. */
    table_host(&t, OW_MP_MODE_CTF, 0x08000000u, 8);
    for (i = 1; i < 3; i++) (void)table_joins(&t, "Guest", 0u);
    table_run(&t, 3);
    t.fails = 1u;
    table_plays(&t);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_WAITING);
    for (i = 1; i < 3; i++) {
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_PLAYING);
        OW_ASSERT_EQ_INT(sim_of(&t, i)->peers->set.host, 1);
        OW_ASSERT(!sim_of(&t, i)->peers->set.there[0]);
    }
    t.keys[1] = OW_SIM_ACT_FORWARD; /* The host still passes on what they say. */
    table_run(&t, 60);
    t.keys[1] = 0u;
    table_run(&t, 60);
    OW_ASSERT(apart(&t, 1, 2, 1) <= 2);
    OW_ASSERT_EQ_INT(ow_net_session_can_launch(t.at[0]), 0);
    /* without him it is over */
    table_leaves(&t, 0);
    table_run(&t, 3);
    for (i = 1; i < 3; i++) {
        OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_NONE);
        OW_ASSERT_EQ_INT(ow_net_session_why(t.at[i]), OW_REFUSED_GONE);
    }
    table_close(&t);

    /* with nobody */
    table_host(&t, OW_MP_MODE_FFA, 0u, 8);
    (void)table_joins(&t, "Guest", 0u);
    table_run(&t, 3);
    t.fails = 3u;
    table_plays(&t);
    OW_ASSERT(state(&t, 0) == OW_ROOM_WAITING && state(&t, 1) == OW_ROOM_WAITING && room(&t, 1)->on == 0u);
    t.fails = 0u;
    table_plays(&t);
    OW_ASSERT(state(&t, 0) == OW_ROOM_PLAYING && state(&t, 1) == OW_ROOM_PLAYING);
    table_close(&t);
}

/* Eight play for a while over a slow line, with whatever keys. In the end all of them agree about the flags and the points. */
static void test_eight_over_a_slow_line(void)
{
    static const uint64_t KEYS[] = {OW_SIM_ACT_FORWARD, OW_SIM_ACT_TURN_LEFT, OW_SIM_ACT_TURN_RIGHT, OW_SIM_ACT_JUMP,
                                    OW_SIM_ACT_FIRE_PRIMARY};
    int mode, frame, i, k;
    for (mode = OW_MP_MODE_FFA; mode <= OW_MP_MODE_CTF; mode++) {
        table t;
        int32_t points[OW_PEERS];
        table_host(&t, mode, 0xD8000000u, 8);
        ow_net_loopback_hub_set_sim(t.hub, 70u, 0u, 9u);
        for (i = 1; i < 8; i++) (void)table_joins(&t, "Guest", dice());
        table_run(&t, 20);
        for (i = 0; i < 8; i++) (void)ow_net_session_set_ready(t.at[i], 1);
        table_run(&t, 20);
        OW_ASSERT_EQ_INT(ow_net_session_launch(t.at[0]), OW_NET_OK);
        table_run(&t, 20);
        for (i = 0; i < 8; i++) OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_PLAYING);
        for (frame = 0; frame < 900; frame++) {
            for (i = 0; i < 8; i++)
                if (dice() % 16u == 0u) {
                    t.keys[i] = 0u;
                    for (k = 0; k < 5; k++)
                        if (dice() % 2u) t.keys[i] |= KEYS[k];
                }
            table_step(&t);
        }
        memset(t.keys, 0, sizeof t.keys);
        table_run(&t, 400); /* until nothing flies any more, and all have told their points */
        for (i = 0; i < 8; i++) points[i] = ow_peers_score(sim_of(&t, 0), i);
        for (i = 1; i < 8; i++) {
            const ow_peers *a = sim_of(&t, 0)->peers, *b = sim_of(&t, i)->peers;
            OW_ASSERT_EQ_INT(state(&t, i), OW_ROOM_PLAYING);
            for (k = 0; k < 8; k++) OW_ASSERT_EQ_INT(ow_peers_score(sim_of(&t, i), k), points[k]);
            for (k = 0; k < OW_PEER_THINGS; k++) OW_ASSERT_EQ_INT(a->thing[k].who, b->thing[k].who);
            for (k = 0; k < 8; k++) OW_ASSERT_EQ_INT(player(&t, i, k)->alive, player(&t, 0, k)->alive);
        }
        table_close(&t);
    }
}

/* ---- guests who do not keep to the rules ------------------------------------------------------ */

typedef struct liar {
    ow_net_transport *t;
    int  refused;
    ow_room room;
    int  heard[OW_MSG_BACK + 1];
} liar;

static void liar_opens(liar *l, table *t)
{
    ow_net_config cfg;
    ow_net_session_desc desc;
    memset(l, 0, sizeof *l);
    l->t = ow_net_create_loopback();
    ow_net_config_defaults(&cfg);
    cfg.local_callsign = "Mallory";
    cfg.backend_ctx    = t->hub;
    small_check(ow_net_init(l->t, &cfg) == OW_NET_OK, "no transport");
    ow_net_session_desc_defaults(&desc);
    small_check(ow_net_join(l->t, NULL, &desc) == OW_NET_OK, "no way in");
}

static void liar_says(liar *l, uint32_t to, const ow_net_msg *m)
{
    uint8_t bytes[OW_NET_PROTO_MAX_BYTES];
    const int n = ow_net_pack(m, bytes, sizeof bytes);
    small_check(n > 0, "that is no message");
    (void)ow_net_send(l->t, to, bytes, (uint32_t)n, 1);
}

static void liar_listens(liar *l)
{
    static ow_net_msg m;
    ow_net_event ev[16];
    uint32_t n, i;
    while ((n = ow_net_poll(l->t, ev, 16u)) > 0u)
        for (i = 0u; i < n; i++)
            if (ev[i].type == OW_NET_EVT_DATA && ow_net_unpack(ev[i].data, ev[i].data_len, &m) == OW_NET_OK) {
                l->heard[m.type]++;
                if (m.type == OW_MSG_ROOM) l->room = m.room;
                if (m.type == OW_MSG_REFUSED) l->refused = m.why;
            }
}

static void liar_goes(liar *l)
{
    ow_net_leave(l->t);
    ow_net_shutdown(l->t);
    ow_net_destroy(l->t);
}

static void test_a_guest_who_lies(void)
{
    static ow_net_msg m;
    uint8_t bytes[64];
    int32_t was[3];
    uint32_t n;
    table t;
    liar l;
    int i;
    table_host(&t, OW_MP_MODE_CTF, 0x08000000u, 8);
    (void)table_joins(&t, "Ann", 0u);
    table_run(&t, 3);
    liar_opens(&l, &t);

    /* Without a hello nobody listens to him, whatever it is. */
    for (i = OW_MSG_REFUSED; i <= OW_MSG_BACK; i++) {
        any_message(&m, (ow_net_msg_type)i);
        liar_says(&l, OW_NET_PEER_HOST, &m);
        liar_says(&l, OW_NET_PEER_BROADCAST, &m);
    }
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 2);
    OW_ASSERT_EQ_INT(seats(room(&t, 1)), 2);
    OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_WAITING);
    OW_ASSERT_EQ_INT(state(&t, 1), OW_ROOM_WAITING);
    /* nor with a hello of another version, but he is told so */
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_HELLO;
    strcpy(m.text, "Mallory");
    n        = (uint32_t)ow_net_pack(&m, bytes, sizeof bytes);
    bytes[4] = 3u;
    (void)ow_net_send(l.t, OW_NET_PEER_HOST, bytes, n, 1);
    table_run(&t, 2);
    liar_listens(&l);
    OW_ASSERT_EQ_INT(l.refused, OW_REFUSED_VERSION);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 2);

    /* Then he comes in as anybody, and sees the room. A second hello changes nothing. */
    m.looks = 0xFFFFFFFFu; /* with everything that there is not */
    for (i = 0; i < 3; i++) liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 2);
    liar_listens(&l);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 3);
    OW_ASSERT_EQ_INT(l.room.own, 2);
    OW_ASSERT_EQ_U32(ow_room_fit(room(&t, 0)->seat[2].looks, room(&t, 0)->allowed), room(&t, 0)->seat[2].looks);
    OW_ASSERT(OW_PEER_LOOKS_TEAM(room(&t, 0)->seat[2].looks) == 1 || OW_PEER_LOOKS_TEAM(room(&t, 0)->seat[2].looks) == 2);

    /* What only the host can say, he says for nothing: to him, or to Ann directly. */
    for (i = OW_MSG_REFUSED; i <= OW_MSG_BACK; i++) {
        if (i == OW_MSG_LOOKS || i == OW_MSG_READY || i == OW_MSG_CHAT) continue;
        any_message(&m, (ow_net_msg_type)i);
        m.game = room(&t, 0)->game;
        liar_says(&l, OW_NET_PEER_HOST, &m);
        liar_says(&l, OW_NET_PEER_BROADCAST, &m);
    }
    table_run(&t, 3);
    OW_ASSERT(seats(room(&t, 0)) == 3 && seats(room(&t, 1)) == 3 && room(&t, 1)->own == 1u);
    OW_ASSERT(state(&t, 0) == OW_ROOM_WAITING && state(&t, 1) == OW_ROOM_WAITING);
    /* In somebody else's name he cannot talk either, */
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_CHAT;
    m.slot = 0u;
    strcpy(m.text, "I am the host");
    liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 3);
    n = ow_net_session_chat_count(t.at[1]);
    OW_ASSERT_EQ_INT(ow_net_session_chat(t.at[1], n)->slot, 2);
    OW_ASSERT_STREQ(ow_net_session_chat(t.at[1], n)->name, "Mallory");

    /* and in the game he can only move himself. He is through with loading before it has begun, which does not count. */
    m.type = OW_MSG_LOADED;
    m.yes  = 1u;
    m.game = room(&t, 0)->game + 1u;
    liar_says(&l, OW_NET_PEER_HOST, &m);
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_READY;
    m.yes  = 1u;
    liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 2);
    table_plays(&t);
    table_run(&t, 20);
    OW_ASSERT_EQ_INT(state(&t, 1), OW_ROOM_LOADING);
    m.type = OW_MSG_LOADED;
    m.game = room(&t, 0)->game;
    liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 3);
    OW_ASSERT(state(&t, 0) == OW_ROOM_PLAYING && state(&t, 1) == OW_ROOM_PLAYING);
    table_run(&t, 30);
    memcpy(was, player(&t, 1, 0)->pos, sizeof was);
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_PEER;
    m.to   = -1;
    m.slot = 0u; /* the host's */
    m.size = 2u + OW_PEER_STATE_SIZE + 1u;
    m.bytes[0]        = OW_PEER_STATE;
    m.bytes[2]        = 0u; /* dead */
    m.bytes[m.size - 1u] = 0x7Fu;
    liar_says(&l, OW_NET_PEER_HOST, &m);
    liar_says(&l, OW_NET_PEER_BROADCAST, &m);
    for (i = 0; i < 2; i++) { /* the words that are DirectPlay's own, for him and for others */
        m.size     = 2u;
        m.bytes[0] = i ? OW_PEER_GONE : OW_PEER_HOST;
        m.bytes[1] = 0u;
        liar_says(&l, OW_NET_PEER_HOST, &m);
        liar_says(&l, OW_NET_PEER_BROADCAST, &m);
    }
    table_run(&t, 5);
    for (i = 0; i < 2; i++) {
        OW_ASSERT(player(&t, i, 0)->alive && player(&t, i, 1)->alive && player(&t, i, 2)->active);
        OW_ASSERT_EQ_INT(sim_of(&t, i)->peers->set.host, 0);
    }
    OW_ASSERT(memcmp(was, player(&t, 1, 0)->pos, sizeof was) == 0);

    /* The host sends him away, and he does not get back in over the same line. */
    OW_ASSERT_EQ_INT(ow_net_session_remove(t.at[0], 2), OW_NET_OK);
    table_run(&t, 3);
    OW_ASSERT(!player(&t, 0, 2)->active && !player(&t, 1, 2)->active);
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_HELLO;
    strcpy(m.text, "Not Mallory");
    liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 3);
    liar_listens(&l);
    OW_ASSERT_EQ_INT(l.refused, OW_REFUSED_REMOVED);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 2);
    liar_goes(&l);
    table_run(&t, 3);
    OW_ASSERT(state(&t, 0) == OW_ROOM_PLAYING && state(&t, 1) == OW_ROOM_PLAYING);
    table_close(&t);
}

/* And one who says whatever comes along, in the room and in the game */
static void test_a_guest_who_babbles(void)
{
    static ow_net_msg m;
    uint8_t bytes[OW_NET_PROTO_MAX_BYTES];
    table t;
    liar l;
    int i, n;
    table_host(&t, OW_MP_MODE_SMEAR_CYBORG, 0xD8000000u, 8);
    (void)table_joins(&t, "Ann", 0u);
    table_run(&t, 3);
    liar_opens(&l, &t);
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_HELLO;
    liar_says(&l, OW_NET_PEER_HOST, &m);
    table_run(&t, 3);
    OW_ASSERT_EQ_INT(seats(room(&t, 0)), 3);
    for (i = 0; i < 6000; i++) {
        if (i == 1500) {
            memset(&m, 0, sizeof m);
            m.type = OW_MSG_READY;
            m.yes  = 1u;
            liar_says(&l, OW_NET_PEER_HOST, &m);
            table_plays(&t);
            m.type = OW_MSG_LOADED;
            m.game = room(&t, 0)->game;
            liar_says(&l, OW_NET_PEER_HOST, &m);
            table_run(&t, 3);
            OW_ASSERT_EQ_INT(state(&t, 0), OW_ROOM_PLAYING);
        }
        any_message(&m, i % 3 ? OW_MSG_PEER : (ow_net_msg_type)(1u + dice() % OW_MSG_BACK));
        if (m.type == OW_MSG_BACK && i >= 1500) m.type = OW_MSG_PEER;
        if (m.type == OW_MSG_PEER && dice() % 4u) {
            m.bytes[0] = dice() % 2u ? OW_PEER_EVENT : OW_PEER_STATE;
            if (dice() % 2u) m.size = m.bytes[0] == OW_PEER_EVENT ? 18u : m.size;
        }
        n = ow_net_pack(&m, bytes, sizeof bytes);
        if (dice() % 8u == 0u) bytes[dice() % (uint32_t)n] = (uint8_t)dice();
        if (dice() % 32u == 0u) n = (int)(dice() % (uint32_t)n);
        if (n > 0) (void)ow_net_send(l.t, OW_NET_PEER_HOST, bytes, (uint32_t)n, 1);
        if (i % 4 == 0) table_step(&t);
        if (i % 64 == 0) liar_listens(&l);
    }
    OW_ASSERT(state(&t, 1) == OW_ROOM_PLAYING || state(&t, 1) == OW_ROOM_WAITING);
    OW_ASSERT(room(&t, 0)->seat[1].there && room(&t, 1)->own == 1u);
    OW_ASSERT_STREQ(room(&t, 1)->seat[0].name, "Host");
    liar_goes(&l);
    table_close(&t);
}

/* ---- the rest ------------------------------------------------------------------------------------ */

static void test_what_a_page_reads(void)
{
    char text[4096], value[128];
    table t;
    int n;
    OW_ASSERT(ow_net_session_json(NULL, text, sizeof text) > 0);
    OW_ASSERT(ow_json_text(ow_json_find(text, "role"), value, sizeof value));
    OW_ASSERT_STREQ(value, "offline");
    table_host(&t, OW_MP_MODE_CTF, 0u, 8);
    (void)table_joins(&t, "An \"n\\", 0u);
    table_run(&t, 3);
    (void)ow_net_session_say(t.at[1], "a \"line\"", 0);
    table_run(&t, 3);
    n = ow_net_session_json(t.at[1], text, sizeof text);
    OW_ASSERT(n > 0 && (size_t)n == strlen(text));
    OW_ASSERT(*ow_json_skip(text) == '\0');
    OW_ASSERT(ow_json_text(ow_json_find(text, "state"), value, sizeof value));
    OW_ASSERT_STREQ(value, "room");
    OW_ASSERT_EQ_INT(atoi(ow_json_find(text, "own")), 1);
    OW_ASSERT(ow_json_text(ow_json_find(text, "mode_name"), value, sizeof value));
    OW_ASSERT_STREQ(value, "Capture the Flag");
    OW_ASSERT(strstr(text, "{\"slot\":1,\"name\":\"An \\\"n\\\\\"") != NULL);
    OW_ASSERT(strstr(text, "\"text\":\"a \\\"line\\\"\"") != NULL);
    OW_ASSERT(ow_net_session_json(t.at[1], text, (size_t)n) < 0); /* and it says so when there is no room */
    OW_ASSERT_EQ_INT(ow_net_session_json(t.at[1], text, (size_t)n + 1u), n);
    table_close(&t);
}

static void test_the_door_stays_shut(void)
{
    ow_net_session_config cfg;
    ow_net_session *s = NULL;
    ow_net_loopback_hub *hub = ow_net_loopback_hub_create();
    int i;
    OW_ASSERT_EQ_INT(ow_net_session_create(&s), OW_NET_OK);
    ow_net_session_config_defaults(&cfg);
    cfg.backend      = "loopback";
    cfg.loopback_hub = hub;
    OW_ASSERT_EQ_INT(ow_net_session_host(s, &cfg), OW_NET_ERR_INVALID); /* no mission */
    strcpy(cfg.game.mission, "field");
    cfg.game.mode = OW_MP_MODE_RUGBY;
    OW_ASSERT_EQ_INT(ow_net_session_host(s, &cfg), OW_NET_ERR_INVALID);
    cfg.game.mode = OW_MP_MODE_FFA;
    cfg.backend   = "none";
    OW_ASSERT_EQ_INT(ow_net_session_host(s, &cfg), OW_NET_ERR_UNSUPPORTED);
    cfg.backend = "loopback";
    OW_ASSERT(ow_net_session_join(s, &cfg) != OW_NET_OK); /* nobody hosts there */
    OW_ASSERT_EQ_INT(ow_net_session_get_role(s), OW_NET_ROLE_OFFLINE);
    /* somebody hosts, but does not answer */
    {
        ow_net_transport *mute = ow_net_create_loopback();
        ow_net_session_desc desc;
        ow_net_config net;
        ow_net_config_defaults(&net);
        net.backend_ctx = hub;
        ow_net_session_desc_defaults(&desc);
        OW_ASSERT_EQ_INT(ow_net_init(mute, &net), OW_NET_OK);
        OW_ASSERT_EQ_INT(ow_net_host(mute, &desc), OW_NET_OK);
        OW_ASSERT_EQ_INT(ow_net_session_join(s, &cfg), OW_NET_OK);
        for (i = 0; i < 300; i++) (void)ow_net_session_step(s, NULL, 33u);
        OW_ASSERT_EQ_INT(ow_net_session_state(s), OW_ROOM_ENTERING);
        for (i = 0; i < 400; i++) (void)ow_net_session_step(s, NULL, 33u);
        OW_ASSERT_EQ_INT(ow_net_session_state(s), OW_ROOM_NONE);
        OW_ASSERT_EQ_INT(ow_net_session_why(s), OW_REFUSED_GONE);
        ow_net_destroy(mute);
    }
    /* whoever is nowhere can do nothing */
    OW_ASSERT_EQ_INT(ow_net_session_set_looks(s, 0u), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_set_ready(s, 1), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_set_lacks(s, 1), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_say(s, "x", 0), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_launch(s), OW_NET_ERR_STATE);
    OW_ASSERT_EQ_INT(ow_net_session_remove(s, 1), OW_NET_ERR_STATE);
    OW_ASSERT(ow_net_session_room(s) == NULL && ow_net_session_fetch_mission(s) == NULL && !ow_net_session_wants(s));
    ow_net_session_loaded(s, 1);
    ow_net_session_back(s);
    ow_net_session_sends(s, NULL);
    OW_ASSERT_EQ_INT(ow_net_session_step(s, NULL, 33u), 0);
    ow_net_session_destroy(s);
    ow_net_loopback_hub_destroy(hub);
}

int main(void)
{
    OW_RUN_TEST(test_messages);
    OW_RUN_TEST(test_broken_messages);
    OW_RUN_TEST(test_what_is_allowed);
    OW_RUN_TEST(test_the_room);
    OW_RUN_TEST(test_talking);
    OW_RUN_TEST(test_a_game);
    OW_RUN_TEST(test_the_points);
    OW_RUN_TEST(test_loading);
    OW_RUN_TEST(test_eight_over_a_slow_line);
    OW_RUN_TEST(test_a_guest_who_lies);
    OW_RUN_TEST(test_a_guest_who_babbles);
    OW_RUN_TEST(test_what_a_page_reads);
    OW_RUN_TEST(test_the_door_stays_shut);
    OW_TEST_FINISH("test_net_session");
}
