/* OpenOutwars: a network game from the waiting room to the points (ow_net_session.h). */

#include "standalone/ow_net_session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ow_net_session_config_defaults(ow_net_session_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof *cfg);
    cfg->backend          = "webrtc";
    cfg->room             = "drop-bay-alpha";
    cfg->callsign         = "Pilot";
    cfg->looks            = OW_ROOM_LOOKS;
    cfg->seed             = 1u;
    cfg->game.max_players = OW_PEERS;
    cfg->game.rules       = 1u << OW_PEER_RULE_COME_BACK | 1u << OW_PEER_RULE_PICKUPS | 1u << OW_PEER_RULE_RADAR |
                      1u << OW_PEER_RULE_NAMES;
    cfg->game.allowed     = ow_room_of_tech(4);
}

#if !defined(OW_STANDALONE_HAVE_NET) || OW_STANDALONE_HAVE_NET

#include "standalone/ow_json.h"
#include "standalone/ow_lobby_relay.h"
#if !defined(__EMSCRIPTEN__)
#  include "net/ow_net_http.h"
#endif

#define CHAT_LINES      64u
#define KNOCK_MS        500u   /* a guest says his hello so often, */
#define ENTER_MS        20000u /* and gives up after that */
#define LOAD_MS         90000u /* nobody waits longer for somebody who loads the mission */
#define TALK_LINES      8u     /* so many lines at once, */
#define TALK_MS         1000u  /* and then one in this time */
#define EVENTS          32u

struct ow_net_session {
    ow_net_session_role role;
    ow_room_state       state;
    ow_net_refusal      why;
    ow_net_transport   *transport;
    ow_lobby_relay     *relay;
    ow_room             room;
    uint32_t            looks, seed;
    int                 lacks, in_room;
    uint64_t            now_ms;
    uint64_t            knocked_ms, entered_ms; /* a guest's hello */
    uint64_t            loads_ms, loaded_ms;    /* since when it is loaded, and when this machine was through */
    int                 loaded;                 /* 0 not yet, 1 it is, 2 it could not be */
    uint8_t             gone;                   /* the game has to hear of them, a bit for each, */
    int                 decides;                /* and who is its host */
    char                callsign[OW_PEER_NAME_CAP];
    char                signal_url[OW_NET_URL_CAP], lobby_url[OW_NET_URL_CAP];
    char                missions_dir[OW_NET_URL_CAP], fetched[OW_NET_URL_CAP];

    /* the host's */
    uint32_t            peer[OW_PEERS];     /* the transport's number for whoever sits there */
    uint8_t             is_loaded[OW_PEERS];
    uint32_t            may_talk[OW_PEERS]; /* a guest who talks too much is not passed on */
    uint64_t            talked_ms[OW_PEERS];
    uint32_t            removed[OW_PEERS];  /* the last ones who had to go. They do not get in again like that */
    uint32_t            removals;
    int                 news;               /* the guests have to hear of the room */

    ow_net_chat_line    chat[CHAT_LINES];
    uint32_t            chat_count;
};

static void copy_text(char *to, size_t cap, const char *from)
{
    size_t n = from != NULL ? strlen(from) : 0u;
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memmove(to, from, n);
    to[n] = '\0';
}

/* Only what one can see, and not nothing */
static void copy_name(char to[OW_PEER_NAME_CAP], const char *from)
{
    size_t i, n = 0u;
    for (i = 0u; from != NULL && from[i] != '\0' && n + 1u < OW_PEER_NAME_CAP; i++)
        if (from[i] >= ' ' && from[i] < 0x7F && (n > 0u || from[i] != ' ')) to[n++] = from[i];
    while (n > 0u && to[n - 1u] == ' ') n--;
    to[n] = '\0';
    if (n == 0u) copy_text(to, OW_PEER_NAME_CAP, "Pilot");
}

/* ---- what has been said ------------------------------------------------------ */

static void sess_line(ow_net_session *s, int slot, int team, const char *name, const char *text)
{
    ow_net_chat_line *l = &s->chat[s->chat_count % CHAT_LINES];
    l->n    = ++s->chat_count;
    l->slot = (int8_t)slot;
    l->team = team != 0;
    copy_text(l->name, sizeof l->name, name);
    copy_text(l->text, sizeof l->text, text);
}

/* Something about somebody */
static void sess_note(ow_net_session *s, int slot, const char *what)
{
    char text[OW_NET_CHAT_MAX_BYTES];
    (void)snprintf(text, sizeof text, "%s %s", s->room.seat[slot].name, what);
    sess_line(s, -1, 0, "", text);
}

uint32_t ow_net_session_chat_count(const ow_net_session *s)
{
    return s != NULL ? s->chat_count : 0u;
}

const ow_net_chat_line *ow_net_session_chat(const ow_net_session *s, uint32_t n)
{
    if (s == NULL || n == 0u || n > s->chat_count || s->chat_count - n >= CHAT_LINES) return NULL;
    return &s->chat[(n - 1u) % CHAT_LINES];
}

/* ---- sending ------------------------------------------------------------------ */

static void sess_send(ow_net_session *s, uint32_t peer, const ow_net_msg *m)
{
    uint8_t bytes[OW_NET_PROTO_MAX_BYTES];
    const int n = ow_net_pack(m, bytes, sizeof bytes);
    if (n > 0 && s->transport != NULL) (void)ow_net_send(s->transport, peer, bytes, (uint32_t)n, 1);
}

/* To every guest who has a seat, or to those who play */
static void host_tells(ow_net_session *s, const ow_net_msg *m, int players_only)
{
    int i;
    for (i = 0; i < OW_PEERS; i++)
        if (s->peer[i] != OW_NET_PEER_NONE && (!players_only || s->room.seat[i].plays)) sess_send(s, s->peer[i], m);
}

static void host_tells_room(ow_net_session *s)
{
    ow_net_msg m;
    int i;
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_ROOM;
    m.room = s->room;
    for (i = 0; i < OW_PEERS; i++) {
        if (s->peer[i] == OW_NET_PEER_NONE) continue;
        m.room.own = (uint8_t)i;
        sess_send(s, s->peer[i], &m);
    }
    s->news = 0;
}

static void host_refuses(ow_net_session *s, uint32_t peer, ow_net_refusal why)
{
    ow_net_msg m;
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_REFUSED;
    m.why  = (uint8_t)why;
    sess_send(s, peer, &m);
}

/* ---- the lobby ------------------------------------------------------------------ */

static uint32_t room_count(const ow_room *r)
{
    uint32_t n = 0u;
    int i;
    for (i = 0; i < OW_PEERS; i++) n += r->seat[i].there != 0u;
    return n;
}

static void lobby_shows(const ow_net_session *s, ow_lobby_shown *what)
{
    memset(what, 0, sizeof *what);
    copy_text(what->mission, sizeof what->mission, s->room.mission);
    copy_text(what->mode, sizeof what->mode, ow_room_mode_name(s->room.mode));
    what->players     = room_count(&s->room);
    what->max_players = s->room.max_players;
    what->playing     = s->room.on != 0u;
}

/* ---- somebody comes and goes ------------------------------------------------------- */

/* 0x4575FC: into the smaller team */
static uint32_t room_team(const ow_room *r, int except)
{
    int i, n[4] = {0, 0, 0, 0};
    for (i = 0; i < OW_PEERS; i++)
        if (r->seat[i].there && i != except) n[OW_PEER_LOOKS_TEAM(r->seat[i].looks)]++;
    return n[2] < n[1] ? 2u : 1u;
}

/* What a seat can have on: what the room allows, and one of the two teams */
static uint32_t room_looks(const ow_room *r, int seat, uint32_t looks)
{
    const uint32_t team = OW_PEER_LOOKS_TEAM(looks);
    looks = ow_room_fit(looks, r->allowed) & 0x3FFFFFFFu;
    return looks | (team == 1u || team == 2u ? team : room_team(r, seat)) << 30;
}

static void room_sit(ow_net_session *s, int seat, const char *name, uint32_t looks)
{
    ow_room_seat *it = &s->room.seat[seat];
    memset(it, 0, sizeof *it);
    it->there = 1u;
    copy_name(it->name, name);
    it->looks = room_looks(&s->room, seat, looks & 0x3FFFFFFFu);
}

/* What has happened since the last frame, for the game that is played here */
static void sess_tells_game(ow_net_session *s, ow_sim *sim)
{
    int i;
    if (s->state == OW_ROOM_PLAYING && sim != NULL && sim->peers != NULL) {
        for (i = 0; i < OW_PEERS; i++)
            if ((s->gone >> i & 1u) != 0u) (void)ow_peers_hear(sim, i, OW_PEER_GONE);
        if (s->decides != sim->peers->set.host) (void)ow_peers_hear(sim, s->decides, OW_PEER_HOST);
    }
    s->gone = 0u;
}

/* The host: somebody is not in the game any more */
static void host_out(ow_net_session *s, int slot)
{
    ow_net_msg m;
    int i;
    if (!s->room.seat[slot].plays) return;
    s->room.seat[slot].plays = 0u;
    s->is_loaded[slot]       = 0u;
    if (slot == s->decides) {
        for (i = 0; i < OW_PEERS && !s->room.seat[i].plays; i++) {}
        if (i < OW_PEERS) s->decides = i;
    }
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_OUT;
    m.slot = (uint8_t)slot;
    m.host = (uint8_t)s->decides;
    host_tells(s, &m, 1);
    s->gone |= (uint8_t)(1u << slot);
    for (i = 0; i < OW_PEERS && !s->room.seat[i].plays; i++) {}
    if (i == OW_PEERS) s->room.on = 0u;
    s->news = 1;
}

static void host_vacates(ow_net_session *s, int seat, const char *what)
{
    if (seat <= 0 || seat >= OW_PEERS || !s->room.seat[seat].there) return;
    s->peer[seat] = OW_NET_PEER_NONE;
    host_out(s, seat);
    sess_note(s, seat, what);
    memset(&s->room.seat[seat], 0, sizeof s->room.seat[seat]);
    s->news = 1;
}

static int host_seat_of(const ow_net_session *s, uint32_t peer)
{
    int i;
    for (i = 1; i < OW_PEERS; i++)
        if (peer != OW_NET_PEER_NONE && s->peer[i] == peer) return i;
    return -1;
}

static void host_hello(ow_net_session *s, uint32_t peer, const ow_net_msg *m)
{
    int i;
    if (host_seat_of(s, peer) >= 0) { /* he has not heard yet that he is in */
        s->news = 1;
        return;
    }
    for (i = 0; i < OW_PEERS; i++)
        if (s->removed[i] == peer) {
            host_refuses(s, peer, OW_REFUSED_REMOVED);
            return;
        }
    for (i = 1; i < OW_PEERS && s->room.seat[i].there; i++) {}
    if (i == OW_PEERS || room_count(&s->room) >= s->room.max_players) {
        host_refuses(s, peer, OW_REFUSED_FULL);
        return;
    }
    s->peer[i] = peer;
    room_sit(s, i, m->text, m->looks);
    s->may_talk[i]  = TALK_LINES;
    s->talked_ms[i] = s->now_ms;
    s->news         = 1;
    sess_note(s, i, "has come in.");
}

/* ---- the game begins ------------------------------------------------------------------ */

/* Everybody has loaded it who is in it now. */
static void sess_begins(ow_net_session *s, ow_sim *sim, uint8_t players)
{
    ow_peers_setup set;
    int i;
    memset(&set, 0, sizeof set);
    set.own        = s->room.own;
    set.host       = s->room.host;
    set.mode       = s->room.mode;
    set.rules      = s->room.rules;
    set.wings      = (int32_t)(s->room.allowed >> OW_ROOM_WINGS & 1u);
    set.begun_ms   = (uint32_t)s->loaded_ms;
    set.clock_us   = s->now_ms * 1000u;
    set.spawn_seed = (s->seed + (uint32_t)s->now_ms * 0x10003u) | 1u;
    if ((players >> set.host & 1u) == 0u) /* he could not load it: the next one */
        for (set.host = 0; set.host < OW_PEERS - 1 && (players >> set.host & 1u) == 0u; set.host++) {}
    for (i = 0; i < OW_PEERS; i++) {
        set.there[i] = players >> i & 1u;
        set.looks[i] = s->room.seat[i].looks;
        copy_text(set.name[i], sizeof set.name[i], s->room.seat[i].name);
    }
    if (sim == NULL || !sim->loaded || ow_peers_begin(sim, &set) != 0) {
        ow_net_session_back(s);
        return;
    }
    ow_peers_opening(sim);
    s->state   = OW_ROOM_PLAYING;
    s->decides = set.host;
    s->gone    = 0u;
}

static void sess_loads(ow_net_session *s)
{
    s->state    = OW_ROOM_LOADING;
    s->loaded   = 0;
    s->loads_ms = s->now_ms;
}

/* The host: whether all are through. Nobody has to wait for ever. */
static void host_goes(ow_net_session *s, ow_sim *sim)
{
    ow_net_msg m;
    int i;
    if (s->room.on != 1u) return;
    memset(&m, 0, sizeof m);
    for (i = 0; i < OW_PEERS; i++) {
        if (!s->room.seat[i].plays) continue;
        if (s->is_loaded[i] == 0u && s->now_ms - s->loads_ms < LOAD_MS) return;
        if (s->is_loaded[i] == 1u) m.players |= (uint8_t)(1u << i);
    }
    for (i = 0; i < OW_PEERS; i++) {
        if (!s->room.seat[i].plays || (m.players >> i & 1u) != 0u) continue;
        if (i == s->room.own) ow_net_session_back(s);
        else host_out(s, i);
    }
    if (m.players == 0u) return;
    m.type     = OW_MSG_GO;
    m.game     = s->room.game;
    s->room.on = 2u;
    s->news    = 1;
    host_tells(s, &m, 1);
    if (s->state == OW_ROOM_LOADING) sess_begins(s, sim, m.players);
}

int ow_net_session_can_launch(const ow_net_session *s)
{
    int i;
    if (s == NULL || s->role != OW_NET_ROLE_HOST || s->state != OW_ROOM_WAITING || s->room.on != 0u) return 0;
    for (i = 0; i < OW_PEERS; i++)
        if (s->room.seat[i].there && !s->room.seat[i].ready) return 0;
    return 1;
}

int ow_net_session_launch(ow_net_session *s)
{
    ow_net_msg m;
    int i;
    if (!ow_net_session_can_launch(s)) return OW_NET_ERR_STATE;
    s->room.on = 1u;
    s->room.game++;
    s->decides = s->room.own;
    memset(s->is_loaded, 0, sizeof s->is_loaded);
    for (i = 0; i < OW_PEERS; i++) {
        s->room.seat[i].plays = s->room.seat[i].there;
        s->room.seat[i].ready = 0u;
    }
    host_tells_room(s);
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_START;
    m.game = s->room.game;
    host_tells(s, &m, 1);
    sess_loads(s);
    return OW_NET_OK;
}

int ow_net_session_wants(const ow_net_session *s)
{
    return s != NULL && s->state == OW_ROOM_LOADING && s->loaded == 0;
}

void ow_net_session_loaded(ow_net_session *s, int ok)
{
    ow_net_msg m;
    if (!ow_net_session_wants(s)) return;
    s->loaded    = ok ? 1 : 2;
    s->loaded_ms = s->now_ms;
    if (s->role == OW_NET_ROLE_HOST) {
        s->is_loaded[s->room.own] = (uint8_t)s->loaded;
        return;
    }
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_LOADED;
    m.game = s->room.game;
    m.yes  = ok != 0;
    sess_send(s, OW_NET_PEER_HOST, &m);
    if (!ok) s->state = OW_ROOM_WAITING;
}

void ow_net_session_back(ow_net_session *s)
{
    ow_net_msg m;
    if (s == NULL || (s->state != OW_ROOM_LOADING && s->state != OW_ROOM_PLAYING)) return;
    s->state = OW_ROOM_WAITING;
    if (s->role == OW_NET_ROLE_HOST) {
        host_out(s, s->room.own);
        return;
    }
    s->room.seat[s->room.own].plays = 0u;
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_BACK;
    m.game = s->room.game;
    sess_send(s, OW_NET_PEER_HOST, &m);
}

/* ---- what one can do in the room ------------------------------------------------------- */

static int sess_is_in(const ow_net_session *s)
{
    return s != NULL && s->role != OW_NET_ROLE_OFFLINE && s->in_room;
}

int ow_net_session_set_looks(ow_net_session *s, uint32_t looks)
{
    ow_net_msg m;
    if (!sess_is_in(s)) return OW_NET_ERR_STATE;
    looks    = room_looks(&s->room, s->room.own, looks);
    s->looks = looks;
    if (s->room.seat[s->room.own].looks == looks) return OW_NET_OK;
    s->room.seat[s->room.own].looks = looks;
    s->news                         = 1;
    if (s->role == OW_NET_ROLE_HOST) return OW_NET_OK;
    memset(&m, 0, sizeof m);
    m.type  = OW_MSG_LOOKS;
    m.looks = looks;
    sess_send(s, OW_NET_PEER_HOST, &m);
    return OW_NET_OK;
}

static int sess_is_ready(ow_net_session *s, int ready)
{
    ow_room_seat *seat = &s->room.seat[s->room.own];
    ow_net_msg m;
    seat->lacks = s->lacks != 0;
    seat->ready = ready && !s->lacks;
    s->news     = 1;
    if (s->role == OW_NET_ROLE_HOST) return OW_NET_OK;
    memset(&m, 0, sizeof m);
    m.type  = OW_MSG_READY;
    m.yes   = seat->ready;
    m.lacks = seat->lacks;
    sess_send(s, OW_NET_PEER_HOST, &m);
    return OW_NET_OK;
}

int ow_net_session_set_ready(ow_net_session *s, int ready)
{
    if (!sess_is_in(s) || s->state != OW_ROOM_WAITING || (ready && s->lacks)) return OW_NET_ERR_STATE;
    return sess_is_ready(s, ready);
}

int ow_net_session_set_lacks(ow_net_session *s, int lacks)
{
    if (!sess_is_in(s)) return OW_NET_ERR_STATE;
    if ((lacks != 0) == (s->lacks != 0) && (lacks != 0) == (s->room.seat[s->room.own].lacks != 0u)) return OW_NET_OK;
    s->lacks = lacks != 0;
    return sess_is_ready(s, s->room.seat[s->room.own].ready);
}

int ow_net_session_set_game(ow_net_session *s, const ow_room *game)
{
    ow_room *r;
    uint32_t n;
    int i, other;
    if (!sess_is_in(s) || s->role != OW_NET_ROLE_HOST || s->room.on != 0u || game == NULL ||
        game->mode > OW_MP_MODE_CTF)
        return OW_NET_ERR_STATE;
    r     = &s->room;
    n     = room_count(r);
    other = r->mode != game->mode || r->rules != game->rules || r->allowed != game->allowed ||
            strcmp(r->mission, game->mission) != 0 ||
            memcmp(r->mission_hash, game->mission_hash, sizeof r->mission_hash) != 0;
    r->mode        = game->mode;
    r->rules       = game->rules;
    r->allowed     = game->allowed;
    if (!ow_room_is_for_one(r))
        r->max_players = (uint8_t)(game->max_players < 2u ? 2u : game->max_players > OW_PEERS ? OW_PEERS : game->max_players);
    if (r->max_players < n) r->max_players = (uint8_t)n;
    copy_text(r->mission, sizeof r->mission, game->mission);
    copy_text(r->mission_url, sizeof r->mission_url, game->mission_url);
    memcpy(r->mission_hash, game->mission_hash, sizeof r->mission_hash);
    for (i = 0; i < OW_PEERS && other; i++) {
        if (!r->seat[i].there) continue;
        r->seat[i].ready = 0u;
        r->seat[i].looks = room_looks(r, i, r->seat[i].looks);
    }
    s->news = 1;
    return OW_NET_OK;
}

int ow_net_session_remove(ow_net_session *s, int seat)
{
    if (!sess_is_in(s) || s->role != OW_NET_ROLE_HOST || seat <= 0 || seat >= OW_PEERS || !s->room.seat[seat].there)
        return OW_NET_ERR_STATE;
    host_refuses(s, s->peer[seat], OW_REFUSED_REMOVED);
    s->removed[s->removals++ % OW_PEERS] = s->peer[seat];
    host_vacates(s, seat, "has been removed.");
    return OW_NET_OK;
}

/* The host: a line goes to everybody, or to those of the same team. */
static void host_says(ow_net_session *s, int slot, const char *text, int team)
{
    const int32_t side = OW_PEER_LOOKS_TEAM(s->room.seat[slot].looks);
    ow_net_msg m;
    int i;
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_CHAT;
    m.slot = (uint8_t)slot;
    m.yes  = team != 0;
    copy_text(m.text, sizeof m.text, text);
    for (i = 0; i < OW_PEERS; i++) {
        const ow_room_seat *it = &s->room.seat[i];
        if (!it->there || (team && OW_PEER_LOOKS_TEAM(it->looks) != side)) continue;
        if (i == s->room.own) sess_line(s, slot, team, s->room.seat[slot].name, m.text);
        else sess_send(s, s->peer[i], &m);
    }
}

int ow_net_session_say(ow_net_session *s, const char *text, int to_team)
{
    ow_net_msg m;
    size_t i, n = 0u;
    if (!sess_is_in(s)) return OW_NET_ERR_STATE;
    memset(&m, 0, sizeof m);
    for (i = 0u; text != NULL && text[i] != '\0' && n + 1u < sizeof m.text; i++)
        if (text[i] >= ' ' && text[i] < 0x7F && (n > 0u || text[i] != ' ')) m.text[n++] = text[i];
    if (n == 0u) return OW_NET_ERR_INVALID;
    if (s->role == OW_NET_ROLE_HOST) {
        host_says(s, s->room.own, m.text, to_team);
        return OW_NET_OK;
    }
    m.type = OW_MSG_CHAT;
    m.slot = s->room.own;
    m.yes  = to_team != 0;
    sess_send(s, OW_NET_PEER_HOST, &m);
    return OW_NET_OK;
}

/* ---- a message has come ------------------------------------------------------------------- */

static int is_the_games(const ow_net_msg *m)
{
    return m->size >= 2u && (m->bytes[0] == OW_PEER_EVENT || m->bytes[0] == OW_PEER_STATE);
}

static void host_hears(ow_net_session *s, ow_sim *sim, uint32_t peer, const ow_net_msg *m)
{
    const int slot = host_seat_of(s, peer);
    ow_room_seat *seat;
    uint64_t lines;
    int i;
    if (m->type == OW_MSG_HELLO) {
        host_hello(s, peer, m);
        return;
    }
    if (slot < 0) return;
    seat = &s->room.seat[slot];
    switch (m->type) {
    case OW_MSG_LOOKS:
        seat->looks = room_looks(&s->room, slot, m->looks);
        s->news     = 1;
        break;
    case OW_MSG_READY:
        seat->lacks = m->lacks != 0u;
        seat->ready = m->yes != 0u && !seat->lacks && !seat->plays;
        s->news     = 1;
        break;
    case OW_MSG_CHAT:
        lines = (s->now_ms - s->talked_ms[slot]) / TALK_MS;
        s->talked_ms[slot] += lines * TALK_MS;
        s->may_talk[slot] = lines + s->may_talk[slot] > TALK_LINES ? TALK_LINES : (uint32_t)lines + s->may_talk[slot];
        if (s->may_talk[slot] == 0u || m->text[0] == '\0') break;
        s->may_talk[slot]--;
        host_says(s, slot, m->text, m->yes);
        break;
    case OW_MSG_LOADED:
        if (s->room.on != 1u || m->game != s->room.game || !seat->plays) break;
        s->is_loaded[slot] = m->yes ? 1u : 2u;
        break;
    case OW_MSG_BACK:
        if (m->game == s->room.game) host_out(s, slot);
        break;
    case OW_MSG_PEER: {
        ow_net_msg on = *m;
        if (s->room.on != 2u || !seat->plays || !is_the_games(m)) break;
        on.slot = (uint8_t)slot; /* whatever he says himself */
        for (i = 0; i < OW_PEERS; i++) {
            if (!s->room.seat[i].plays || i == slot || (m->to >= 0 && m->to != i)) continue;
            if (i != s->room.own) sess_send(s, s->peer[i], &on);
            else if (s->state == OW_ROOM_PLAYING) (void)ow_peers_receive(sim, slot, m->bytes, m->size);
        }
        break;
    }
    default:
        break;
    }
}

/* It is over with this room. */
static void sess_ends(ow_net_session *s, ow_net_refusal why)
{
    ow_net_session_disconnect(s);
    s->why = why;
}

static void guest_room(ow_net_session *s, const ow_room *room)
{
    const int first = !s->in_room;
    s->room    = *room;
    s->in_room = 1;
    if (first) {
        s->state = OW_ROOM_WAITING;
        if (s->lacks) (void)sess_is_ready(s, 0);
    } else if ((s->state == OW_ROOM_LOADING || s->state == OW_ROOM_PLAYING) && !room->seat[room->own].plays) {
        s->state = OW_ROOM_WAITING; /* they have not waited for him */
    }
    s->looks = room->seat[room->own].looks;
}

static void guest_hears(ow_net_session *s, ow_sim *sim, const ow_net_msg *m)
{
    if (m->type == OW_MSG_REFUSED) {
        sess_ends(s, (ow_net_refusal)m->why);
        return;
    }
    if (m->type == OW_MSG_ROOM) {
        guest_room(s, &m->room);
        return;
    }
    if (!s->in_room) return;
    switch (m->type) {
    case OW_MSG_CHAT:
        if (s->room.seat[m->slot].there) sess_line(s, m->slot, m->yes, s->room.seat[m->slot].name, m->text);
        break;
    case OW_MSG_START:
        if (s->state != OW_ROOM_WAITING || m->game != s->room.game || !s->room.seat[s->room.own].plays) break;
        sess_loads(s);
        break;
    case OW_MSG_GO:
        if (s->state != OW_ROOM_LOADING || m->game != s->room.game) break;
        if (s->loaded != 1 || (m->players >> s->room.own & 1u) == 0u) ow_net_session_back(s);
        else sess_begins(s, sim, m->players);
        break;
    case OW_MSG_PEER:
        if (s->state == OW_ROOM_PLAYING && is_the_games(m)) (void)ow_peers_receive(sim, m->slot, m->bytes, m->size);
        break;
    case OW_MSG_OUT:
        s->room.seat[m->slot].plays = 0u;
        s->gone |= (uint8_t)(1u << m->slot);
        s->decides = m->host;
        break;
    default:
        break;
    }
}

static void sess_hears_of(ow_net_session *s, ow_sim *sim, const ow_net_event *ev)
{
    const int host = s->role == OW_NET_ROLE_HOST;
    ow_net_msg m;
    int rc;
    switch (ev->type) {
    case OW_NET_EVT_PEER_LEAVE:
        if (host) host_vacates(s, host_seat_of(s, ev->peer_id), "has left.");
        else if (ev->peer_id == OW_NET_PEER_HOST) sess_ends(s, OW_REFUSED_GONE);
        break;
    case OW_NET_EVT_DISCONNECTED:
        sess_ends(s, OW_REFUSED_GONE);
        break;
    case OW_NET_EVT_DATA:
        if (!host && ev->peer_id != OW_NET_PEER_HOST) break; /* a guest hears the host only */
        rc = ow_net_unpack(ev->data, ev->data_len, &m);
        if (rc == OW_NET_ERR_UNSUPPORTED) {
            if (host) host_refuses(s, ev->peer_id, OW_REFUSED_VERSION);
            else sess_ends(s, OW_REFUSED_VERSION);
        } else if (rc == OW_NET_OK) {
            if (host) host_hears(s, sim, ev->peer_id, &m);
            else guest_hears(s, sim, &m);
        }
        break;
    default:
        break;
    }
}

/* ---- a frame -------------------------------------------------------------------------------- */

/* A guest knocks until somebody answers. */
static void guest_knocks(ow_net_session *s)
{
    ow_net_msg m;
    if (s->state != OW_ROOM_ENTERING) return;
    if (s->now_ms - s->entered_ms > ENTER_MS) {
        sess_ends(s, OW_REFUSED_GONE);
        return;
    }
    if (ow_net_local_peer_id(s->transport) == OW_NET_PEER_NONE || s->now_ms - s->knocked_ms < KNOCK_MS) return;
    s->knocked_ms = s->now_ms;
    memset(&m, 0, sizeof m);
    m.type  = OW_MSG_HELLO;
    m.looks = s->looks;
    copy_text(m.text, OW_PEER_NAME_CAP, s->callsign);
    sess_send(s, OW_NET_PEER_HOST, &m);
}

int ow_net_session_step(ow_net_session *s, ow_sim *sim, uint32_t dt_ms)
{
    ow_net_event ev[EVENTS];
    uint32_t n, i;
    if (s == NULL || s->role == OW_NET_ROLE_OFFLINE) return 0;
    s->now_ms += dt_ms;
    do {
        n = ow_net_poll(s->transport, ev, EVENTS);
        for (i = 0u; i < n && s->transport != NULL; i++) sess_hears_of(s, sim, &ev[i]);
    } while (n == EVENTS && s->transport != NULL);
    if (s->transport == NULL) return 0; /* it has ended */
    if (s->state == OW_ROOM_PLAYING && (sim == NULL || sim->peers == NULL || sim->ended != OW_MISSION_RUNNING))
        ow_net_session_back(s);
    if (s->role == OW_NET_ROLE_CLIENT) guest_knocks(s);
    else host_goes(s, sim);
    if (s->transport == NULL) return 0;
    sess_tells_game(s, sim);
    if (s->role == OW_NET_ROLE_HOST && s->news) {
        ow_lobby_shown what;
        host_tells_room(s);
        lobby_shows(s, &what);
        ow_lobby_relay_show(s->relay, &what);
    }
    return 0;
}

void ow_net_session_sends(ow_net_session *s, ow_sim *sim)
{
    ow_peer_message out;
    ow_net_msg m;
    int i;
    if (s == NULL || s->state != OW_ROOM_PLAYING || sim == NULL) return;
    memset(&m, 0, sizeof m);
    m.type = OW_MSG_PEER;
    m.slot = s->room.own;
    while (ow_peers_take(sim, &out)) {
        m.to   = (int8_t)out.slot;
        m.size = out.size;
        memcpy(m.bytes, out.bytes, out.size);
        if (s->role == OW_NET_ROLE_CLIENT) {
            sess_send(s, OW_NET_PEER_HOST, &m);
            continue;
        }
        for (i = 0; i < OW_PEERS; i++)
            if (i != s->room.own && s->room.seat[i].plays && (out.slot < 0 || out.slot == i)) sess_send(s, s->peer[i], &m);
    }
}

/* ---- hosting and joining ----------------------------------------------------------------------- */

int ow_net_session_create(ow_net_session **out)
{
    if (out == NULL) return OW_NET_ERR_INVALID;
    *out = (ow_net_session *)calloc(1u, sizeof **out);
    return *out != NULL ? OW_NET_OK : OW_NET_ERR_NOMEM;
}

void ow_net_session_destroy(ow_net_session *s)
{
    if (s == NULL) return;
    ow_net_session_disconnect(s);
    free(s);
}

void ow_net_session_disconnect(ow_net_session *s)
{
    if (s == NULL) return;
    ow_lobby_relay_stop(s->relay);
    if (s->transport != NULL) {
        ow_net_leave(s->transport);
        ow_net_shutdown(s->transport);
        ow_net_destroy(s->transport);
    }
    memset(s, 0, sizeof *s);
}

static ow_net_transport *transport_of(const char *backend)
{
    if (backend == NULL || strcmp(backend, "webrtc") == 0) return ow_net_create_webrtc();
    if (strcmp(backend, "loopback") == 0) return ow_net_create_loopback();
    return NULL;
}

/* What both have to do first */
static int sess_opens(ow_net_session *s, const ow_net_session_config *cfg, const char *signal_url, int no_beacon,
                      ow_net_transport **out)
{
    ow_net_config net;
    ow_net_transport *t;
    int rc;
    ow_net_session_disconnect(s);
    copy_name(s->callsign, cfg->callsign);
    copy_text(s->lobby_url, sizeof s->lobby_url, cfg->lobby_url);
    copy_text(s->missions_dir, sizeof s->missions_dir, cfg->custom_missions_dir);
    s->looks = cfg->looks != 0u ? cfg->looks : OW_ROOM_LOOKS;
    s->seed  = cfg->seed;
    t        = transport_of(cfg->backend);
    if (t == NULL) return OW_NET_ERR_UNSUPPORTED;
    ow_net_config_defaults(&net);
    net.local_callsign      = s->callsign;
    net.signal_url          = signal_url;
    net.disable_lan_beacon  = no_beacon;
    net.custom_missions_dir = s->missions_dir[0] ? cfg->custom_missions_dir : NULL;
    net.serve_missions_dir  = cfg->serve_missions_dir;
    net.signal_port         = cfg->signal_port;
    net.lan_port            = cfg->lan_port;
    net.ephemeral_lan_port  = cfg->lan_port == 0u;
    net.backend_ctx         = cfg->loopback_hub;
    rc = ow_net_init(t, &net);
    if (rc != OW_NET_OK) {
        ow_net_destroy(t);
        return rc;
    }
    *out = t;
    return OW_NET_OK;
}

#if !defined(__EMSCRIPTEN__)
/* The game goes into the lobby's list. */
static int host_goes_public(ow_net_session *s, const ow_net_session_config *cfg, uint16_t signal_port, int direct)
{
    ow_lobby_created_game made;
    ow_lobby_create_req req;
    ow_lobby_shown what;
    int rc;
    memset(&req, 0, sizeof req);
    memset(&made, 0, sizeof made);
    req.room              = cfg->room != NULL && cfg->room[0] ? cfg->room : "drop-bay-alpha";
    req.name              = s->room.name;
    req.host_callsign     = s->callsign;
    req.mission           = s->room.mission;
    req.mode              = ow_room_mode_name(s->room.mode);
    req.password          = cfg->password != NULL && cfg->password[0] ? cfg->password : NULL;
    req.signaling_mode    = direct ? "direct" : "relay";
    req.direct_signal_url = direct ? cfg->signal_url : NULL;
    req.max_players       = s->room.max_players;
    rc = ow_lobby_create_game(s->lobby_url, &req, &made);
    if (rc != OW_NET_OK) return rc;
    /* The token that makes one the host of a game goes to nobody but this lobby. */
    if ((made.poll_offers_url[0] && !ow_net_http_same_origin(s->lobby_url, made.poll_offers_url)) ||
        (made.answer_url[0] && !ow_net_http_same_origin(s->lobby_url, made.answer_url)))
        return OW_NET_ERR_SECURITY;
    if (made.signal_url[0]) copy_text(s->signal_url, sizeof s->signal_url, made.signal_url);
    lobby_shows(s, &what);
    s->relay = ow_lobby_relay_start(s->lobby_url, &made, direct ? 0u : signal_port, &what);
    return s->relay != NULL ? OW_NET_OK : OW_NET_ERR_NOMEM;
}
#endif

int ow_net_session_host(ow_net_session *s, const ow_net_session_config *cfg)
{
    ow_net_session_desc desc;
    ow_net_transport *t = NULL;
    int rc, direct, relayed;
    if (s == NULL || cfg == NULL || cfg->game.mission[0] == '\0' || cfg->game.mode > OW_MP_MODE_CTF)
        return OW_NET_ERR_INVALID;
    direct  = cfg->signal_url != NULL && cfg->signal_url[0] != '\0';
    relayed = !direct && cfg->lobby_url != NULL && cfg->lobby_url[0] != '\0';
    /* With a lobby in between nobody else has to reach our signalling. */
    rc = sess_opens(s, cfg, relayed ? "relay" : cfg->signal_url, relayed, &t);
    if (rc != OW_NET_OK) return rc;
    s->room             = cfg->game;
    s->room.own         = 0u;
    s->room.host        = 0u;
    s->room.on          = 0u;
    s->room.game        = 0u;
    s->room.max_players = (uint8_t)(cfg->game.max_players >= 1u && cfg->game.max_players <= OW_PEERS ? cfg->game.max_players
                                                                                                    : OW_PEERS);
    memset(s->room.seat, 0, sizeof s->room.seat);
    if (s->room.name[0] == '\0') (void)snprintf(s->room.name, sizeof s->room.name, "%s's game", s->callsign);
    room_sit(s, 0, s->callsign, s->looks);

    ow_net_session_desc_defaults(&desc);
    copy_text(desc.name, sizeof desc.name, s->room.name);
    copy_text(desc.mission, sizeof desc.mission, s->room.mission);
    copy_text(desc.password, sizeof desc.password, cfg->password);
    desc.max_players = OW_PEERS; /* the room itself says when it is full */
    desc.signal_port = cfg->signal_port;
    desc.lan_port    = cfg->lan_port;
    rc = ow_net_host(t, &desc);
    if (rc != OW_NET_OK) {
        ow_net_shutdown(t);
        ow_net_destroy(t);
        ow_net_session_disconnect(s);
        return rc;
    }
    s->transport = t;
    s->role      = OW_NET_ROLE_HOST;
    s->state     = OW_ROOM_WAITING;
    s->in_room   = 1;
    memset(&desc, 0, sizeof desc);
    (void)ow_net_get_session_desc(t, &desc);
    if (direct) copy_text(s->signal_url, sizeof s->signal_url, cfg->signal_url);
    else if (desc.signal_port != 0u)
        (void)snprintf(s->signal_url, sizeof s->signal_url, "http://127.0.0.1:%u", (unsigned)desc.signal_port);
#if !defined(__EMSCRIPTEN__)
    if (s->lobby_url[0]) {
        rc = host_goes_public(s, cfg, desc.signal_port, direct);
        if (rc != OW_NET_OK) {
            ow_net_session_disconnect(s);
            return rc;
        }
    }
#endif
    return OW_NET_OK;
}

int ow_net_session_join(ow_net_session *s, const ow_net_session_config *cfg)
{
    const char *url = cfg != NULL && cfg->signal_url != NULL && cfg->signal_url[0] ? cfg->signal_url : NULL;
    ow_net_session_desc desc;
    ow_net_transport *t = NULL;
    int rc;
    if (s == NULL || cfg == NULL) return OW_NET_ERR_INVALID;
    rc = sess_opens(s, cfg, url, 0, &t);
    if (rc != OW_NET_OK) return rc;
    ow_net_session_desc_defaults(&desc);
    copy_text(desc.password, sizeof desc.password, cfg->password);
    rc = ow_net_join(t, url, &desc);
    if (rc != OW_NET_OK) {
        ow_net_shutdown(t);
        ow_net_destroy(t);
        ow_net_session_disconnect(s);
        return rc;
    }
    copy_text(s->signal_url, sizeof s->signal_url, url);
    s->transport  = t;
    s->role       = OW_NET_ROLE_CLIENT;
    s->state      = OW_ROOM_ENTERING;
    s->now_ms     = KNOCK_MS; /* so that the first step knocks */
    s->entered_ms = KNOCK_MS;
    return OW_NET_OK;
}

/* ---- a mission that is not the game's own --------------------------------------------------------- */

const char *ow_net_session_fetch_mission(ow_net_session *s)
{
#if defined(__EMSCRIPTEN__)
    (void)s;
    return NULL; /* the page does that */
#else
    char name[OW_NET_NAME_CAP + 4u], origin[OW_NET_URL_CAP], file[OW_NET_URL_CAP] = "";
    const char *url;
    size_t n;
    if (!sess_is_in(s) || s->missions_dir[0] == '\0' || s->room.mission_url[0] == '\0') return NULL;
    url = s->room.mission_url;
    n   = strlen(s->room.mission);
    (void)snprintf(name, sizeof name, "%s%s", s->room.mission,
                   n >= 4u && (strcmp(s->room.mission + n - 4u, ".mis") == 0 || strcmp(s->room.mission + n - 4u, ".MIS") == 0)
                       ? "" : ".mis");
    /* The host's word is not enough: the name must be that of a mission and not one of the game's own, and an address
     * must be that of the lobby, or of the host if there is none. */
    if (ow_net_http_validate_mis_name(name) != OW_NET_OK || ow_net_http_is_stock_mission_name(name) ||
        ow_net_http_extract_origin(s->lobby_url[0] ? s->lobby_url : s->signal_url, origin, sizeof origin) != OW_NET_OK)
        return NULL;
    if (strstr(url, "://") != NULL ? ow_net_http_validate_pinned_mission_url(url, origin, NULL, 0u) != OW_NET_OK
                                   : ow_net_http_validate_mis_name(url) != OW_NET_OK)
        return NULL;
    if (ow_lobby_make_dir(s->missions_dir) != OW_NET_OK) return NULL;
    if (ow_net_download_mission(s->transport, url, name, file, sizeof file) != OW_NET_OK || file[0] == '\0') {
        file[0] = '\0';
        if (s->lobby_url[0]) (void)ow_lobby_download_mission(s->lobby_url, url, s->missions_dir, file, sizeof file);
    }
    if (file[0] == '\0') return NULL;
    copy_text(s->fetched, sizeof s->fetched, file);
    return s->fetched;
#endif
}

/* ---- for everybody else ---------------------------------------------------------------------------- */

ow_net_session_role ow_net_session_get_role(const ow_net_session *s)
{
    return s != NULL ? s->role : OW_NET_ROLE_OFFLINE;
}

ow_room_state ow_net_session_state(const ow_net_session *s)
{
    return s != NULL ? s->state : OW_ROOM_NONE;
}

const ow_room *ow_net_session_room(const ow_net_session *s)
{
    return sess_is_in(s) ? &s->room : NULL;
}

ow_net_refusal ow_net_session_why(const ow_net_session *s)
{
    return s != NULL ? s->why : OW_REFUSED_NOT;
}

const char *ow_net_session_signal_url(const ow_net_session *s)
{
    return s != NULL ? s->signal_url : "";
}

static void json_number(ow_json_out *w, const char *key, long value)
{
    ow_json_raw(w, ",\"");
    ow_json_raw(w, key);
    ow_json_raw(w, "\":");
    ow_json_int(w, value);
}

static void json_text(ow_json_out *w, const char *key, const char *value)
{
    ow_json_raw(w, ",\"");
    ow_json_raw(w, key);
    ow_json_raw(w, "\":");
    ow_json_str(w, value);
}

int ow_net_session_json(const ow_net_session *s, char *out, size_t cap)
{
    static const char *const ROLE[] = {"offline", "host", "client"};
    static const char *const STATE[] = {"none", "entering", "room", "loading", "playing"};
    static const char *const WHY[] = {"", "version", "full", "removed", "gone"};
    const ow_room *r = ow_net_session_room(s);
    ow_json_out w;
    uint32_t n;
    int i, any = 0;
    if (out == NULL || cap == 0u) return OW_NET_ERR_INVALID;
    ow_json_begin(&w, out, cap);
    ow_json_raw(&w, "{\"role\":");
    ow_json_str(&w, ROLE[ow_net_session_get_role(s)]);
    json_text(&w, "state", STATE[ow_net_session_state(s)]);
    json_text(&w, "why", s != NULL && s->why <= OW_REFUSED_GONE ? WHY[s->why] : "");
    json_text(&w, "signal_url", ow_net_session_signal_url(s));
    if (r != NULL) {
        char hash[65];
        for (i = 0; i < 32; i++) (void)snprintf(hash + 2 * i, 3u, "%02x", (unsigned)r->mission_hash[i]);
        json_number(&w, "own", r->own);
        json_number(&w, "host", r->host);
        json_number(&w, "on", r->on);
        json_number(&w, "game", (long)r->game);
        json_text(&w, "name", r->name);
        json_text(&w, "mission", r->mission);
        json_text(&w, "mission_url", r->mission_url);
        json_text(&w, "mission_hash", hash);
        json_number(&w, "mode", r->mode);
        json_text(&w, "mode_name", ow_room_mode_name(r->mode));
        json_number(&w, "rules", (long)r->rules);
        json_number(&w, "allowed", (long)r->allowed);
        json_number(&w, "max_players", r->max_players);
        json_number(&w, "can_launch", ow_net_session_can_launch(s));
        ow_json_raw(&w, ",\"players\":[");
        for (i = 0; i < OW_PEERS; i++) {
            const ow_room_seat *it = &r->seat[i];
            if (!it->there) continue;
            ow_json_raw(&w, any++ ? ",{\"slot\":" : "{\"slot\":");
            ow_json_int(&w, i);
            json_text(&w, "name", it->name);
            json_number(&w, "looks", (long)it->looks);
            json_number(&w, "team", OW_PEER_LOOKS_TEAM(it->looks));
            json_number(&w, "suit", OW_PEER_LOOKS_SUIT(it->looks));
            json_number(&w, "ready", it->ready);
            json_number(&w, "lacks", it->lacks);
            json_number(&w, "plays", it->plays);
            ow_json_raw(&w, "}");
        }
        ow_json_raw(&w, "]");
    }
    ow_json_raw(&w, ",\"chat\":[");
    for (n = s != NULL && s->chat_count > 16u ? s->chat_count - 15u : 1u, any = 0; ow_net_session_chat(s, n) != NULL; n++) {
        const ow_net_chat_line *l = ow_net_session_chat(s, n);
        ow_json_raw(&w, any++ ? ",{\"n\":" : "{\"n\":");
        ow_json_int(&w, (long)l->n);
        json_number(&w, "slot", l->slot);
        json_number(&w, "team", l->team);
        json_text(&w, "name", l->name);
        json_text(&w, "text", l->text);
        ow_json_raw(&w, "}");
    }
    ow_json_raw(&w, "]}");
    return w.overflow ? OW_NET_ERR_NOMEM : (int)w.pos;
}

#endif /* without the network: ow_stage2_stubs.c */
