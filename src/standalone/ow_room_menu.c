/* OpenOutwars: the menus of a network game (ow_room_menu.h).
 *
 * The original has a screen for each of these things (shelldb/netmain, nethost, netjoin, netaddr, netchat and
 * netscore), and in the waiting room a page for the players, the armour, the teams, the mission, its rules and what
 * one can have. Here is all of that on four pages. */

#include "standalone/ow_room_menu.h"

#include "platform/ow_dik_map.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_game.h"
#include "standalone/ow_shell.h"
#include "vfs/ow_asset_setup.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TALK_ROWS    10 /* in the waiting room */
#define TALK_COLUMNS 71

static void copy_text(char *to, size_t cap, const char *from)
{
    size_t n = strlen(from);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memmove(to, from, n);
    to[n] = '\0';
}

/* ---- what stands where ------------------------------------------------------------- */

static ow_menu_item *put(ow_menu_page *p, ow_menu_look look, int id, int x, int y, int w, int h)
{
    static ow_menu_item none;
    ow_menu_item *it = p->count < OW_MENU_ITEMS ? &p->item[p->count++] : &none;
    memset(it, 0, sizeof *it);
    it->look = (uint8_t)look;
    it->id   = (uint8_t)id;
    it->x    = (int16_t)x;
    it->y    = (int16_t)y;
    it->w    = (int16_t)w;
    it->h    = (int16_t)h;
    return it;
}

#if defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
static void says(ow_menu_item *it, ow_menu_ink ink, const char *how, ...)
{
    va_list args;
    va_start(args, how);
    (void)vsnprintf(it->text, sizeof it->text, how, args);
    va_end(args);
    it->ink = (uint8_t)ink;
}

static void line(ow_menu_page *p, int x, int y, ow_menu_ink ink, const char *text)
{
    says(put(p, OW_MENU_TEXT, 0, x, y, OW_MENU_PAGE_W - x, 8), ink, "%s", text);
}

/* Something that he can write into. While he does, it shows the end of that. */
static void field(const ow_room_menu *m, ow_menu_page *p, int id, int x, int y, int w, const char *label,
                  const char *text, const char *otherwise)
{
    ow_menu_item *it = put(p, OW_MENU_ROW, id, x, y, w, 15);
    const int room = (w - 8) / 8 - (int)strlen(label) - 3, n = (int)strlen(m->draft);
    if (m->typing == id) says(it, OW_INK_WARN, "%s  %s_", label, m->draft + (n > room ? n - room : 0));
    else says(it, text[0] ? OW_INK_PLAIN : OW_INK_QUIET, "%s  %.*s", label, room + 1, text[0] ? text : otherwise);
}

static void button(ow_menu_page *p, int id, int x, int y, int w, const char *text)
{
    says(put(p, OW_MENU_BUTTON, id, x, y, w, 28), OW_INK_PLAIN, "%s", text);
}

/* ---- the rooms that there are ------------------------------------------------------- */

static void shows_games(const ow_room_menu *m, const ow_game_net *net, ow_menu_page *p)
{
    uint32_t i;
    copy_text(p->title, sizeof p->title, "NETWORK GAMES");
    field(m, p, OW_ROOM_MENU_NAME, 12, 38, 284, "CALLSIGN", net->callsign, "Pilot");
    field(m, p, OW_ROOM_MENU_PASSWORD, 304, 38, 284, "PASSWORD", m->password[0] ? "(set)" : "", "none");
    field(m, p, OW_ROOM_MENU_LOBBY, 12, 56, 576, "LOBBY", net->lobby_url, "none, only this network and addresses");
    line(p, 18, 80, OW_INK_QUIET, "ROOM                     MISSION    GAME               PLAYERS");
    (void)put(p, OW_MENU_BOX, 0, 12, 92, 576, 132);
    for (i = 0u; i < m->rooms && i < OW_ROOM_MENU_ROOMS; i++) {
        const ow_game_net_found *f = &m->room[i];
        says(put(p, OW_MENU_ROW, OW_ROOM_MENU_GAME + (int)i, 14, 94 + 16 * (int)i, 572, 16),
             f->playing ? OW_INK_QUIET : OW_INK_PLAIN, "%-24.24s %-10.10s %-16.16s %3u/%u%s%s", f->name, f->mission, f->mode,
             (unsigned)f->players % 100u, (unsigned)f->max_players % 100u, f->locked ? " locked" : "", f->playing ? " on" : "");
    }
    if (m->rooms == 0u) {
        line(p, 22, 112, OW_INK_PLAIN, "LOOK FOR ROOMS finds those of this network and of the lobby.");
        line(p, 22, 128, OW_INK_PLAIN, "OPEN A ROOM makes one for others to come to.");
        line(p, 22, 160, OW_INK_QUIET, "Without a lobby they join by your address, over port 27916.");
    }
    button(p, OW_ROOM_MENU_LOOK, 12, 234, 186, "LOOK FOR ROOMS");
    button(p, OW_ROOM_MENU_OPEN, 207, 234, 186, "OPEN A ROOM");
    button(p, OW_ROOM_MENU_BACK, 402, 234, 186, "BACK");
    field(m, p, OW_ROOM_MENU_ADDRESS, 12, 276, 576, "JOIN BY ADDRESS", m->address, "for example 192.168.1.5");
}

/* ---- the waiting room ------------------------------------------------------------------ */

static int has_teams(const ow_room *r) { return r->mode == OW_MP_MODE_TEAM_WAR || r->mode == OW_MP_MODE_CTF; }

static ow_menu_ink ink_of(const ow_room *r, uint32_t looks)
{
    if (!has_teams(r)) return OW_INK_PLAIN;
    return OW_PEER_LOOKS_TEAM(looks) == 2 ? OW_INK_RED : OW_INK_BLUE;
}

static int count_of(const ow_room *r)
{
    int i, n = 0;
    for (i = 0; i < OW_PEERS; i++) n += r->seat[i].there != 0u;
    return n;
}

static void shows_players(const ow_room *r, ow_game *game, int hosts, ow_menu_page *p)
{
    int i, y = 50;
    char head[48];
    (void)snprintf(head, sizeof head, "PLAYERS  %d OF %u", count_of(r), (unsigned)r->max_players);
    line(p, 16, 38, OW_INK_QUIET, ow_room_is_for_one(r) ? "THE ONLY ONE" : head);
    for (i = 0; i < OW_PEERS; i++) {
        const ow_room_seat *it = &r->seat[i];
        const char *how = it->plays && r->on != 0u ? "PLAYS" : it->lacks ? "NO MISSION" : it->ready ? "READY" : "";
        if (!it->there) continue;
        says(put(p, OW_MENU_ROW, hosts && i != r->own ? OW_ROOM_MENU_SEAT + i : 0, 12, y, 332, 15), ink_of(r, it->looks),
             "%c%c%-15.15s %-11.11s %s", i == r->own ? '>' : ' ', i == r->host ? '*' : ' ', it->name,
             ow_shell_suit_name(game, OW_PEER_LOOKS_SUIT(it->looks)), how);
        y += 15;
    }
}

static void rule(ow_menu_page *p, int hosts, int id, int y, const char *label, const char *value)
{
    ow_menu_item *it = put(p, OW_MENU_ROW, hosts ? id : 0, 352, y, 236, 15);
    says(it, OW_INK_PLAIN, "%-11s %s", label, value);
    it->turns = hosts != 0;
}

static const char *choice(uint32_t rules, int bit, const char *yes, const char *no) { return rules >> bit & 1u ? yes : no; }

/* The level that somebody has chosen, or 0 if he has changed something of what it brings with it */
static int32_t level_of(uint32_t allowed)
{
    const int32_t level = ow_room_tech(allowed);
    return level != 0 && ((ow_room_of_tech(level) ^ allowed) & ~(1u << OW_ROOM_WINGS)) == 0u ? level : 0;
}

static void shows_rules(const ow_room_menu *m, const ow_room *r, int hosts, ow_menu_page *p)
{
    const uint32_t minutes = r->rules >> OW_PEER_RULE_MINUTES & 0xFFu, points = r->rules >> OW_PEER_RULE_POINTS & 0x7FFu;
    const int32_t tech = level_of(r->allowed);
    char value[48];
    line(p, 356, 38, OW_INK_QUIET, "THE GAME");
    rule(p, hosts, OW_ROOM_MENU_MISSION, 50, "MISSION", strcmp(m->titled, r->mission) == 0 ? m->title : r->mission);
    rule(p, hosts, OW_ROOM_MENU_KIND, 65, "KIND", ow_room_mode_name(r->mode));
    (void)snprintf(value, sizeof value, "up to %u", (unsigned)r->max_players);
    rule(p, hosts && !ow_room_is_for_one(r), OW_ROOM_MENU_PLAYERS, 80, "PLAYERS", ow_room_is_for_one(r) ? "only you" : value);
    (void)snprintf(value, sizeof value, "%u minutes", (unsigned)minutes);
    rule(p, hosts, OW_ROOM_MENU_MINUTES, 95, "TIME", minutes ? value : "no limit");
    (void)snprintf(value, sizeof value, "%u", (unsigned)points * 10u);
    rule(p, hosts, OW_ROOM_MENU_SCORE, 110, "POINTS", points ? value : "no limit");
    (void)snprintf(value, sizeof value, "level %d", (int)tech);
    rule(p, hosts, OW_ROOM_MENU_TECH, 125, "TECHNOLOGY", tech ? value : "own choice");
    rule(p, hosts, OW_ROOM_MENU_COME_BACK, 140, "THE DEAD", choice(r->rules, OW_PEER_RULE_COME_BACK, "come back", "are out"));
    rule(p, hosts, OW_ROOM_MENU_PICKUPS, 155, "PICKUPS", choice(r->rules, OW_PEER_RULE_PICKUPS, "come back", "only once"));
    rule(p, hosts, OW_ROOM_MENU_RADAR, 170, "RADAR", choice(r->rules, OW_PEER_RULE_RADAR, "shows others", "without others"));
    rule(p, hosts, OW_ROOM_MENU_NAMES, 185, "NAMES", choice(r->rules, OW_PEER_RULE_NAMES, "over others", "not shown"));
    rule(p, hosts, OW_ROOM_MENU_WINGS, 200, "WINGS", choice(r->allowed, OW_ROOM_WINGS, "allowed", "not allowed"));
    says(put(p, OW_MENU_ROW, OW_ROOM_MENU_HAVE, 352, 215, 236, 15), OW_INK_QUIET, "%s", "SUITS AND WEAPONS...");
}

static void shows_talk(const ow_room_menu *m, const ow_net_session *s, ow_menu_page *p)
{
    const uint32_t last = ow_net_session_chat_count(s);
    uint32_t n;
    int row = TALK_ROWS;
    (void)put(p, OW_MENU_BOX, 0, 12, 236, 576, TALK_ROWS * 10 + 6);
    for (n = last > m->back ? last - m->back : 0u; row > 0 && n > 0u; n--) {
        const ow_net_chat_line *l = ow_net_session_chat(s, n);
        const char *at[8], *from;
        int size[8], rows = 0, i;
        char text[OW_PEER_NAME_CAP + OW_NET_CHAT_MAX_BYTES + 16];
        if (l == NULL) break;
        if (l->slot < 0) copy_text(text, sizeof text, l->text);
        else (void)snprintf(text, sizeof text, "%s%s: %s", l->name, l->team ? " (to the team)" : "", l->text);
        for (from = text; *from != '\0' && rows < 8; rows++) {
            const char *begins = from;
            while (*begins == ' ') begins++;
            from       = ow_text_row(from, TALK_COLUMNS, &size[rows]);
            at[rows]   = begins;
        }
        for (i = rows - 1; i >= 0 && row > 0; i--) {
            row--;
            says(put(p, OW_MENU_TEXT, 0, 18, 240 + row * 10, 568, 8), l->slot < 0 ? OW_INK_QUIET : l->team ? OW_INK_WARN : OW_INK_PLAIN,
                 "%.*s", size[i], at[i]);
        }
    }
}

static void shows_room(const ow_room_menu *m, ow_game *game, const ow_net_session *s, ow_menu_page *p)
{
    const ow_room *r = ow_net_session_room(s);
    const ow_room_state state = ow_net_session_state(s);
    const ow_room_seat *own;
    int hosts, busy, alone, n = 0, x = 12;
    if (r == NULL) {
        copy_text(p->title, sizeof p->title, "WAITING ROOM");
        line(p, 16, 60, OW_INK_PLAIN, state == OW_ROOM_ENTERING ? "Asking the host to come in..." : "There is no room any more.");
        button(p, OW_ROOM_MENU_LEAVE, 12, 372, 144, "LEAVE");
        return;
    }
    own   = &r->seat[r->own];
    hosts = r->own == r->host && ow_net_session_get_role(s) == OW_NET_ROLE_HOST;
    busy  = r->on != 0u;
    alone = ow_room_is_for_one(r);
    if (alone) copy_text(p->title, sizeof p->title, "A NETWORK MISSION ALONE");
    else (void)snprintf(p->title, sizeof p->title, "WAITING ROOM  /  %.40s", r->name);
    shows_players(r, game, hosts, p);
    shows_rules(m, r, hosts && !busy, p);
    if (state == OW_ROOM_LOADING) line(p, 16, 180, OW_INK_WARN, alone ? "It begins." : "The game begins when everybody is there.");
    else if (own->lacks) line(p, 16, 180, OW_INK_WARN, "You have not got this mission yet.");
    else if (busy) line(p, 16, 180, OW_INK_WARN, "The others play. The next game is yours, too.");
    else if (hosts && ow_net_session_signal_url(s)[0] != '\0' && count_of(r) < 2) {
        char where[80];
        const char *port = strrchr(ow_net_session_signal_url(s), ':');
        (void)snprintf(where, sizeof where, "Others can join your address, port %s.", port != NULL ? port + 1 : "27916");
        line(p, 16, 180, OW_INK_QUIET, where);
    }
    if (alone) {
        line(p, 16, 240, OW_INK_QUIET, "Nobody else can come here, and nobody has to be ready but you.");
        line(p, 16, 254, OW_INK_QUIET, "For a game with others open a room in NETWORK GAMES.");
    } else {
        shows_talk(m, s, p);
        field(m, p, OW_ROOM_MENU_SAY, 12, 348, has_teams(r) ? 440 : 576, "SAY", "", "press T or Enter here to talk");
        if (has_teams(r))
            says(put(p, OW_MENU_ROW, OW_ROOM_MENU_TO, 460, 348, 128, 15), OW_INK_PLAIN, "%s", m->to_team ? "to the team" : "to everybody");
    }

    if (state == OW_ROOM_LOADING) {
        button(p, OW_ROOM_MENU_LEAVE, 12, 372, 112, "LEAVE");
        return;
    }
    n = 3 + has_teams(r) + hosts - alone;
    n = (576 - 4 * (n - 1)) / n;
    button(p, OW_ROOM_MENU_ARMOURY, x, 372, n, "ARMORY");
    x += n + 4;
    if (has_teams(r)) {
        ow_menu_item *it = put(p, OW_MENU_BUTTON, OW_ROOM_MENU_TEAM, x, 372, n, 28);
        says(it, ink_of(r, own->looks), "%s", OW_PEER_LOOKS_TEAM(own->looks) == 2 ? "RED TEAM" : "BLUE TEAM");
        x += n + 4;
    }
    if (!alone) {
        button(p, OW_ROOM_MENU_READY, x, 372, n, own->ready ? "NOT READY" : "READY");
        if (own->lacks) p->item[p->count - 1].ink = OW_INK_OFF;
        x += n + 4;
    }
    if (hosts) {
        button(p, OW_ROOM_MENU_LAUNCH, x, 372, n, "LAUNCH");
        if (!ow_net_session_can_launch(s)) p->item[p->count - 1].ink = OW_INK_OFF;
        x += n + 4;
    }
    button(p, OW_ROOM_MENU_LEAVE, x, 372, n, "LEAVE");
}

/* ---- what one can have ------------------------------------------------------------------- */

/* What the bits of ow_room.allowed stand for. The shoulders' weapons are those of the heaviest suit, which has all. */
static const char *thing_name(const ow_game *game, int bit)
{
    if (bit < OW_ROOM_WINGS) return ow_shell_suit_name(game, 1 + bit);
    if (bit >= OW_ROOM_MINES) return ow_shell_weapon_name(game, ow_combat_mount_weapon(4, 2, bit - OW_ROOM_MINES));
    if (bit >= OW_ROOM_RIFLES) return ow_shell_weapon_name(game, ow_combat_mount_weapon(4, 4, bit - OW_ROOM_RIFLES));
    return ow_shell_weapon_name(game, ow_combat_mount_weapon(4, 0, bit - OW_ROOM_SHOULDERS));
}

static void shows_allowed(ow_game *game, const ow_net_session *s, ow_menu_page *p)
{
    static const struct { const char *head; int first, count, x, y; } PART[4] = {
        {"SUITS", OW_ROOM_SUIT, 4, 12, 44},
        {"RIFLE", OW_ROOM_RIFLES, 4, 12, 134},
        {"HIPS", OW_ROOM_MINES, 3, 12, 224},
        {"SHOULDERS", OW_ROOM_SHOULDERS, 8, 304, 44},
    };
    const ow_room *r = ow_net_session_room(s);
    int part, i, hosts;
    if (r == NULL) return;
    hosts = ow_net_session_get_role(s) == OW_NET_ROLE_HOST && r->on == 0u;
    copy_text(p->title, sizeof p->title, "SUITS AND WEAPONS OF THE GAME");
    for (part = 0; part < 4; part++) {
        line(p, PART[part].x + 4, PART[part].y, OW_INK_QUIET, PART[part].head);
        for (i = 0; i < PART[part].count; i++) {
            const int bit = PART[part].first + i, on = (int)(r->allowed >> bit & 1u);
            says(put(p, OW_MENU_ROW, hosts ? OW_ROOM_MENU_BIT + bit : 0, PART[part].x, PART[part].y + 12 + 15 * i, 284, 15),
                 on ? OW_INK_PLAIN : OW_INK_OFF, "[%c] %s", on ? 'x' : ' ', thing_name(game, bit));
        }
    }
    if (hosts) line(p, 16, 300, OW_INK_QUIET, "Whoever has something else on gets the next thing that is allowed.");
    button(p, OW_ROOM_MENU_BACK, 12, 372, 144, "DONE");
}

/* ---- the points ------------------------------------------------------------------------------ */

static void shows_points(const ow_room_menu *m, ow_game *game, ow_menu_page *p)
{
    const ow_sim *sim   = ow_game_sim_const(game);
    const ow_peers *ps  = sim->peers;
    const int teams     = ps != NULL && (ps->set.mode == OW_MP_MODE_TEAM_WAR || ps->set.mode == OW_MP_MODE_CTF);
    int done[OW_PEERS] = {0}, y = 58, n, i, k;
    copy_text(p->title, sizeof p->title, "THE GAME IS OVER");
    button(p, OW_ROOM_MENU_BACK, 12, 372, 200, m->alone ? "BACK" : "TO THE WAITING ROOM");
    if (ps == NULL) return;
    line(p, 16, 42, OW_INK_QUIET, "PLAYER                 POINTS     KILLS     DEATHS");
    for (n = 0; n < OW_PEERS; n++) {
        int best = -1;
        long kills = 0, deaths = 0;
        ow_menu_ink ink = OW_INK_PLAIN;
        for (i = 0; i < OW_PEERS; i++)
            if (ps->set.there[i] && !done[i] && (best < 0 || ow_peers_score(sim, i) > ow_peers_score(sim, best))) best = i;
        if (best < 0) break;
        done[best] = 1;
        for (k = 0; k < OW_PEERS; k++) {
            kills += ps->kills[best][k];
            deaths += ps->kills[k][best];
        }
        if (teams) ink = OW_PEER_LOOKS_TEAM(ps->set.looks[best]) == 2 ? OW_INK_RED : OW_INK_BLUE;
        says(put(p, OW_MENU_TEXT, 0, 16, y, 568, 8), ink, "%d  %-18.18s %7d %9ld %10ld%s", n + 1, ps->set.name[best],
             (int)ow_peers_score(sim, best), kills, deaths, ps->gone[best] ? "   has left" : "");
        y += 16;
    }
    if (!teams) return;
    for (i = 0; i < 2; i++) {
        says(put(p, OW_MENU_TEXT, 0, 16, y + 12, 568, 8), i ? OW_INK_RED : OW_INK_BLUE, "%-21s %7d", i ? "THE RED TEAM" : "THE BLUE TEAM",
             (int)ow_peers_team_score(sim, i));
        y += 16;
    }
}

void ow_room_menu_shows(const ow_room_menu *m, ow_game *game, ow_menu_page *out)
{
    const ow_game_net *net  = ow_game_net_of(game);
    const ow_net_session *s = ow_game_net_session(game);
    memset(out, 0, sizeof *out);
    if (net == NULL) return;
    copy_text(out->foot, sizeof out->foot, m->told[0] ? m->told
              : m->typing ? "Enter: done  |  Esc: as it was" : "Arrows: move  |  Enter: press  |  Esc: back");
    switch (m->place) {
    case OW_ROOM_MENU_GAMES: shows_games(m, net, out); break;
    case OW_ROOM_MENU_ROOM: shows_room(m, game, s, out); break;
    case OW_ROOM_MENU_ALLOWED: shows_allowed(game, s, out); break;
    default: shows_points(m, game, out); break;
    }
}

/* ---- what he writes ------------------------------------------------------------------------------ */

static void remembers(const ow_room_menu *m, const ow_game_net *net)
{
    ow_asset_config *cfg = (ow_asset_config *)calloc(1u, sizeof *cfg);
    if (cfg == NULL) return;
    ow_asset_config_defaults(cfg);
    (void)ow_asset_config_load(cfg);
    copy_text(cfg->callsign, sizeof cfg->callsign, net->callsign);
    copy_text(cfg->lobby_url, sizeof cfg->lobby_url, net->lobby_url);
    copy_text(cfg->net_address, sizeof cfg->net_address, m->address);
    (void)ow_asset_config_save(cfg);
    free(cfg);
}

static void begins_to_write(ow_room_menu *m, const ow_game_net *net, int id)
{
    m->typing = m->focus = id;
    copy_text(m->draft, sizeof m->draft, id == OW_ROOM_MENU_NAME ? net->callsign : id == OW_ROOM_MENU_LOBBY ? net->lobby_url
              : id == OW_ROOM_MENU_ADDRESS ? m->address : id == OW_ROOM_MENU_PASSWORD ? m->password : "");
}

static void does_later(ow_room_menu *m, int id, const char *told)
{
    m->later = id;
    m->wait  = 2;
    copy_text(m->told, sizeof m->told, told);
}

static void has_written(ow_room_menu *m, ow_game *game)
{
    ow_game_net *net = ow_game_net_of(game);
    const int id     = m->typing;
    m->typing        = 0;
    m->told[0]       = '\0';
    switch (id) {
    case OW_ROOM_MENU_NAME:
        m->draft[OW_PEER_NAME_CAP - 1] = '\0';
        if (m->draft[0] != '\0') copy_text(net->callsign, sizeof net->callsign, m->draft);
        remembers(m, net);
        break;
    case OW_ROOM_MENU_PASSWORD: copy_text(m->password, sizeof m->password, m->draft); break;
    case OW_ROOM_MENU_LOBBY:
        copy_text(net->lobby_url, sizeof net->lobby_url, m->draft);
        remembers(m, net);
        break;
    case OW_ROOM_MENU_ADDRESS:
        copy_text(m->address, sizeof m->address, m->draft);
        remembers(m, net);
        if (m->address[0] != '\0') does_later(m, id, "Going there...");
        break;
    case OW_ROOM_MENU_SAY:
        if (m->draft[0] == '\0') break;
        if (ow_net_session_say(ow_game_net_session(game), m->draft, m->to_team) == OW_NET_OK) m->back = 0u;
        m->typing = id; /* and what he says next */
        break;
    default: break;
    }
    m->draft[0] = '\0';
}

void ow_room_menu_write(ow_room_menu *m, char c)
{
    const size_t n = strlen(m->draft);
    if (m->typing == 0 || c < ' ' || c > '~' || n + 1u >= sizeof m->draft) return;
    m->draft[n]      = c;
    m->draft[n + 1u] = '\0';
}

/* ---- what the host chooses -------------------------------------------------------------------------- */

/* The next of them in that direction, wherever one is now, and from one end to the other */
static uint32_t next_of(const uint16_t *list, int count, uint32_t now, int dir)
{
    int i;
    if (dir > 0) {
        for (i = 0; i < count; i++)
            if (list[i] > now) return list[i];
        return list[0];
    }
    for (i = count - 1; i >= 0; i--)
        if (list[i] < now) return list[i];
    return list[count - 1];
}

static int next_mission(ow_room_menu *m, ow_game *game, ow_room *r, int dir)
{
    uint32_t i, at = 0u, tried;
    if (m->mission_count == 0u) m->mission_count = ow_game_net_missions(game, m->missions, OW_ROOM_MENU_MISSIONS);
    for (i = 0u; i < m->mission_count; i++)
        if (strcmp(m->missions[i], r->mission) == 0) at = i;
    for (tried = 0u; tried < m->mission_count; tried++) { /* not everything that is there is for several */
        at = (at + (dir > 0 ? 1u : m->mission_count - 1u)) % m->mission_count;
        if (ow_game_net_mission(game, m->missions[at], r) == 0) return 1;
    }
    return 0;
}

static void chooses(ow_room_menu *m, ow_game *game, int id, int dir)
{
    static const uint16_t MINUTES[] = {0, 5, 10, 15, 20, 30, 45, 60, 90, 120}, POINTS[] = {0, 5, 10, 15, 20, 30, 50, 100, 200, 500};
    ow_net_session *s  = ow_game_net_session(game);
    const ow_room *was = ow_net_session_room(s);
    ow_room *r;
    int bit = -1;
    if (was == NULL || (r = (ow_room *)malloc(sizeof *r)) == NULL) return;
    *r = *was;
    switch (id) {
    case OW_ROOM_MENU_MISSION:
        if (!next_mission(m, game, r, dir)) copy_text(m->told, sizeof m->told, "There is no other mission for several.");
        break;
    case OW_ROOM_MENU_KIND: r->mode = (uint8_t)((r->mode + (dir > 0 ? 1 : OW_MP_MODE_CTF)) % (OW_MP_MODE_CTF + 1)); break;
    case OW_ROOM_MENU_PLAYERS:
        r->max_players = (uint8_t)(2 + (r->max_players - 2 + (dir > 0 ? 1 : OW_PEERS - 2)) % (OW_PEERS - 1));
        if (r->max_players < count_of(r)) r->max_players = (uint8_t)(dir > 0 ? count_of(r) : OW_PEERS);
        break;
    case OW_ROOM_MENU_MINUTES:
        r->rules = (r->rules & ~(0xFFu << OW_PEER_RULE_MINUTES)) |
                   next_of(MINUTES, 10, r->rules >> OW_PEER_RULE_MINUTES & 0xFFu, dir) << OW_PEER_RULE_MINUTES;
        break;
    case OW_ROOM_MENU_SCORE:
        r->rules = (r->rules & ~(0x7FFu << OW_PEER_RULE_POINTS)) |
                   next_of(POINTS, 10, r->rules >> OW_PEER_RULE_POINTS & 0x7FFu, dir) << OW_PEER_RULE_POINTS;
        break;
    case OW_ROOM_MENU_TECH: {
        const int32_t now    = level_of(r->allowed);
        const uint32_t wings = r->allowed & 1u << OW_ROOM_WINGS;
        const int32_t next   = now == 0 ? ow_room_tech(r->allowed) : 1 + (now - 1 + (dir > 0 ? 1 : 3)) % 4;
        r->allowed           = (ow_room_of_tech(next) & ~(1u << OW_ROOM_WINGS)) | wings;
        break;
    }
    case OW_ROOM_MENU_COME_BACK: bit = OW_PEER_RULE_COME_BACK; break;
    case OW_ROOM_MENU_PICKUPS: bit = OW_PEER_RULE_PICKUPS; break;
    case OW_ROOM_MENU_RADAR: bit = OW_PEER_RULE_RADAR; break;
    case OW_ROOM_MENU_NAMES: bit = OW_PEER_RULE_NAMES; break;
    case OW_ROOM_MENU_WINGS: r->allowed ^= 1u << OW_ROOM_WINGS; break;
    default: r->allowed ^= 1u << (id - OW_ROOM_MENU_BIT); break;
    }
    if (bit >= 0) r->rules ^= 1u << bit;
    (void)ow_net_session_set_game(s, r);
    free(r);
}

/* ---- what he presses ----------------------------------------------------------------------------------- */

static ow_room_menu_wish leaves(ow_room_menu *m, ow_game *game, int sure)
{
    ow_net_session *s = ow_game_net_session(game);
    const ow_room *r  = ow_net_session_room(s);
    if (r != NULL && ow_net_session_get_role(s) == OW_NET_ROLE_HOST && count_of(r) > 1 && !sure) {
        m->sure = OW_ROOM_MENU_LEAVE;
        copy_text(m->told, sizeof m->told, "Press it again to close the room for everybody.");
        return OW_ROOM_MENU_STAYS;
    }
    ow_game_net_disconnect(game);
    return ow_room_menu_step(m, game);
}

ow_room_menu_wish ow_room_menu_press(ow_room_menu *m, ow_game *game, int id, int dir)
{
    ow_net_session *s = ow_game_net_session(game);
    const ow_room *r  = ow_net_session_room(s);
    const int sure    = m->sure == id;
    if (id == 0 || m->later != 0 || ow_game_net_of(game) == NULL) return OW_ROOM_MENU_STAYS;
    if (m->typing == id) {
        has_written(m, game);
        return OW_ROOM_MENU_STAYS;
    }
    m->typing  = 0;
    m->sure    = 0;
    m->told[0] = '\0';
    m->focus   = id;
    switch (id) {
    case OW_ROOM_MENU_NAME:
    case OW_ROOM_MENU_PASSWORD:
    case OW_ROOM_MENU_LOBBY:
    case OW_ROOM_MENU_ADDRESS:
    case OW_ROOM_MENU_SAY: begins_to_write(m, ow_game_net_of(game), id); break;
    case OW_ROOM_MENU_LOOK: does_later(m, id, "Looking for rooms..."); break;
    case OW_ROOM_MENU_OPEN: does_later(m, id, "Opening a room..."); break;
    case OW_ROOM_MENU_BACK:
        if (m->place == OW_ROOM_MENU_GAMES) return OW_ROOM_MENU_OUT;
        m->focus = m->place == OW_ROOM_MENU_ALLOWED ? OW_ROOM_MENU_HAVE : m->alone ? OW_ROOM_MENU_LAUNCH : OW_ROOM_MENU_READY;
        m->place = OW_ROOM_MENU_ROOM;
        break;
    case OW_ROOM_MENU_TO: m->to_team = !m->to_team; break;
    case OW_ROOM_MENU_ARMOURY: return OW_ROOM_MENU_ARMS;
    case OW_ROOM_MENU_TEAM:
        if (r != NULL) (void)ow_net_session_set_looks(s, r->seat[r->own].looks ^ 0xC0000000u);
        break;
    case OW_ROOM_MENU_READY:
        if (r != NULL && ow_net_session_set_ready(s, !r->seat[r->own].ready) != OW_NET_OK)
            copy_text(m->told, sizeof m->told, "Not without the mission.");
        break;
    case OW_ROOM_MENU_LAUNCH:
        if (ow_net_session_launch(s) != OW_NET_OK) copy_text(m->told, sizeof m->told, "Not before everybody is ready, you too.");
        break;
    case OW_ROOM_MENU_LEAVE: return leaves(m, game, sure);
    case OW_ROOM_MENU_HAVE:
        m->place = OW_ROOM_MENU_ALLOWED;
        m->focus = OW_ROOM_MENU_BACK;
        break;
    default:
        if (id >= OW_ROOM_MENU_GAME && id < OW_ROOM_MENU_GAME + OW_ROOM_MENU_ROOMS) {
            does_later(m, id, "Going there...");
        } else if (id >= OW_ROOM_MENU_SEAT && id < OW_ROOM_MENU_SEAT + OW_PEERS) {
            const int seat = id - OW_ROOM_MENU_SEAT;
            if (r == NULL || !r->seat[seat].there) break;
            if (sure) {
                (void)ow_net_session_remove(s, seat);
                break;
            }
            m->sure = id;
            (void)snprintf(m->told, sizeof m->told, "Press it again to remove %.24s.", r->seat[seat].name);
        } else {
            chooses(m, game, id, dir);
        }
        break;
    }
    return OW_ROOM_MENU_STAYS;
}

/* The item that is next in a direction: with the least way there, and what is beside it counts four times */
static int next_item(const ow_menu_page *p, int from, int dx, int dy)
{
    const ow_menu_item *at = NULL;
    int i, best = 0, least = 0;
    for (i = 0; i < p->count; i++)
        if (p->item[i].id != 0u && p->item[i].id == from) at = &p->item[i];
    for (i = 0; i < p->count; i++) {
        const ow_menu_item *it = &p->item[i];
        int along, beside, far_off;
        if (it->id == 0u || it == at) continue;
        if (at == NULL) return it->id;
        if (dx != 0) {
            along  = dx > 0 ? it->x - at->x - at->w + 1 : at->x - it->x - it->w + 1;
            beside = abs(2 * it->y + it->h - 2 * at->y - at->h) / 2;
        } else {
            along  = dy > 0 ? it->y - at->y - at->h + 1 : at->y - it->y - it->h + 1;
            beside = it->x > at->x + at->w ? it->x - at->x - at->w : at->x > it->x + it->w ? at->x - it->x - it->w : 0;
        }
        if (along <= 0) continue;
        far_off = along + 4 * beside + (dy != 0 ? abs(it->x - at->x) / 16 : 0);
        if (best == 0 || far_off < least) {
            best  = it->id;
            least = far_off;
        }
    }
    return best != 0 ? best : from;
}

ow_room_menu_wish ow_room_menu_key(ow_room_menu *m, ow_game *game, uint8_t dik)
{
    const ow_menu_item *at = NULL;
    ow_menu_page *p;
    int i, dx = 0, dy = 0, turns = 0;
    if (m->typing != 0) {
        const size_t n = strlen(m->draft);
        if (dik == OW_DIK_RETURN || dik == OW_DIK_NUMPADENTER) has_written(m, game);
        else if (dik == OW_DIK_ESCAPE) m->typing = 0;
        else if (dik == OW_DIK_BACK && n > 0u) m->draft[n - 1u] = '\0';
        return OW_ROOM_MENU_STAYS;
    }
    switch (dik) {
    case OW_DIK_ESCAPE:
        return ow_room_menu_press(m, game, m->place == OW_ROOM_MENU_ROOM ? OW_ROOM_MENU_LEAVE : OW_ROOM_MENU_BACK, 1);
    case OW_DIK_T:
        return m->place == OW_ROOM_MENU_ROOM && !m->alone && ow_net_session_room(ow_game_net_session(game)) != NULL
                   ? ow_room_menu_press(m, game, OW_ROOM_MENU_SAY, 1) : OW_ROOM_MENU_STAYS;
    case OW_DIK_RETURN:
    case OW_DIK_NUMPADENTER:
    case OW_DIK_SPACE: return ow_room_menu_press(m, game, m->focus, 1);
    case OW_DIK_PRIOR:
        if (m->back + 1u < ow_net_session_chat_count(ow_game_net_session(game))) m->back++;
        return OW_ROOM_MENU_STAYS;
    case OW_DIK_NEXT:
        if (m->back > 0u) m->back--;
        return OW_ROOM_MENU_STAYS;
    case OW_DIK_UP:
    case OW_DIK_W: dy = -1; break;
    case OW_DIK_DOWN:
    case OW_DIK_S:
    case OW_DIK_TAB: dy = 1; break;
    case OW_DIK_LEFT:
    case OW_DIK_A: dx = -1; break;
    case OW_DIK_RIGHT:
    case OW_DIK_D: dx = 1; break;
    default: return OW_ROOM_MENU_STAYS;
    }
    p = (ow_menu_page *)malloc(sizeof *p);
    if (p == NULL) return OW_ROOM_MENU_STAYS;
    ow_room_menu_shows(m, game, p);
    for (i = 0; i < p->count; i++)
        if (p->item[i].id != 0u && p->item[i].id == m->focus) at = &p->item[i];
    turns = at != NULL && at->turns && dx != 0;
    if (!turns) {
        m->focus = next_item(p, m->focus, dx, dy);
        m->sure  = 0;
    }
    free(p);
    return turns ? ow_room_menu_press(m, game, m->focus, dx) : OW_ROOM_MENU_STAYS;
}

/* ---- a frame --------------------------------------------------------------------------------------------- */

void ow_room_menu_open(ow_room_menu *m, ow_game *game)
{
    ow_asset_config *cfg = (ow_asset_config *)calloc(1u, sizeof *cfg);
    if (cfg != NULL && m->address[0] == '\0' && ow_asset_config_load(cfg) == OW_ASSET_OK)
        copy_text(m->address, sizeof m->address, cfg->net_address);
    free(cfg);
    m->was = ow_net_session_state(ow_game_net_session(game));
    if (m->was != OW_ROOM_NONE) return;
    m->place = OW_ROOM_MENU_GAMES;
    m->focus = OW_ROOM_MENU_LOOK;
    m->typing = m->sure = m->later = 0;
    m->rooms                       = 0u;
}

static const char *what_went_wrong(int rc, ow_net_refusal why)
{
    switch (rc) {
    case OW_NET_OK: break;
    case OW_NET_ERR_AUTH: return "It wants another password.";
    case OW_NET_ERR_FULL: return "The room is full.";
    case OW_NET_ERR_NOT_FOUND: return "There is nothing of the kind.";
    case OW_NET_ERR_UNSUPPORTED: return "This build cannot do that.";
    default: return "Nobody has answered.";
    }
    switch (why) {
    case OW_REFUSED_VERSION: return "The host has another version of the program.";
    case OW_REFUSED_FULL: return "The room is full.";
    case OW_REFUSED_REMOVED: return "The host has removed you.";
    case OW_REFUSED_GONE: return "The host is gone, and the room with him.";
    default: return "";
    }
}

static void does_it(ow_room_menu *m, ow_game *game, int id)
{
    const ow_game_net *net = ow_game_net_of(game);
    int rc                 = OW_NET_OK;
    uint32_t i;
    m->told[0] = '\0';
    if (id == OW_ROOM_MENU_LOOK) {
        m->rooms = ow_game_net_look(game, m->room, OW_ROOM_MENU_ROOMS, &rc);
        if (rc != OW_NET_OK) copy_text(m->told, sizeof m->told, "The lobby has not answered.");
        else if (m->rooms == 0u) copy_text(m->told, sizeof m->told, "There is no room at the moment.");
        else m->focus = OW_ROOM_MENU_GAME;
        return;
    }
    if (id == OW_ROOM_MENU_OPEN) {
        m->mission_count = ow_game_net_missions(game, m->missions, OW_ROOM_MENU_MISSIONS);
        rc               = OW_NET_ERR_NOT_FOUND;
        for (i = 0u; i < m->mission_count && rc == OW_NET_ERR_NOT_FOUND; i++)
            rc = ow_game_net_host(game, m->missions[i], -1, NULL, NULL, m->password);
        if (rc == OW_NET_ERR_NOT_FOUND) copy_text(m->told, sizeof m->told, "There is no mission for several here.");
        else if (rc != OW_NET_OK && net->lobby_url[0] != '\0') copy_text(m->told, sizeof m->told, "The lobby has not answered.");
        else copy_text(m->told, sizeof m->told, what_went_wrong(rc, OW_REFUSED_NOT));
        return;
    }
    rc = ow_game_net_connect(game, id == OW_ROOM_MENU_ADDRESS ? m->address : m->room[id - OW_ROOM_MENU_GAME].url, net->callsign,
                             m->password);
    copy_text(m->told, sizeof m->told, what_went_wrong(rc, OW_REFUSED_NOT));
}

ow_room_menu_wish ow_room_menu_step(ow_room_menu *m, ow_game *game)
{
    ow_net_session *s = ow_game_net_session(game);
    const ow_room_state was = m->was;
    const ow_room *r;
    if (m->later != 0 && --m->wait <= 0) {
        const int id = m->later;
        m->later     = 0;
        does_it(m, game, id);
    }
    m->was = ow_net_session_state(s);
    r      = ow_net_session_room(s);
    if (r != NULL && strcmp(m->titled, r->mission) != 0) {
        copy_text(m->titled, sizeof m->titled, r->mission);
        ow_game_net_title(game, r, m->title, sizeof m->title);
    }
    if (r != NULL) m->alone = ow_room_is_for_one(r);
    if (r != NULL && m->alone && m->was == OW_ROOM_WAITING && !r->seat[r->own].ready) (void)ow_net_session_set_ready(s, 1);
    if (m->was == was) return OW_ROOM_MENU_STAYS;
    m->typing = m->sure = 0;
    switch (m->was) {
    case OW_ROOM_NONE: {
        const int alone = m->alone;
        m->alone        = 0;
        m->place        = OW_ROOM_MENU_GAMES;
        m->focus        = OW_ROOM_MENU_LOOK;
        m->rooms        = 0u;
        copy_text(m->told, sizeof m->told, what_went_wrong(OW_NET_OK, ow_net_session_why(s)));
        return alone ? OW_ROOM_MENU_SOLO : OW_ROOM_MENU_ENTERS;
    }
    case OW_ROOM_PLAYING: return OW_ROOM_MENU_PLAYS;
    case OW_ROOM_WAITING:
        m->told[0] = '\0';
        m->back    = 0u;
        if (was == OW_ROOM_PLAYING) {
            m->place = OW_ROOM_MENU_POINTS;
            m->focus = OW_ROOM_MENU_BACK;
            return OW_ROOM_MENU_ENTERS;
        }
        break;
    default: break;
    }
    m->place = OW_ROOM_MENU_ROOM;
    m->focus = m->was != OW_ROOM_WAITING ? OW_ROOM_MENU_LEAVE : m->alone ? OW_ROOM_MENU_LAUNCH : OW_ROOM_MENU_READY;
    return OW_ROOM_MENU_ENTERS;
}
