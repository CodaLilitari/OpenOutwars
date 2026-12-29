/* OpenOutwars: what a network game is about, by the original's own rules: whom an assassin is after,
 * who has the ball or a flag, what that is worth, and when it is over. See ow_peers.h.
 *
 *   - 0x455994, 0x455A54, 0x455B64, 0x4744C8 the victims      ow_peers_hunts
 *   - 0x474460 whom he is up against who has the ball          ow_peers_sides
 *   - 0x455D80, 0x456C84 touching a flag or the ball           ow_peers_touches
 *   - 0x456364 his base                                        ow_peers_base
 *   - 0x45680C, 0x456DE8 dropping them, 0x4569E4, 0x456DAC     ow_peers_drops, ow_peers_leaves
 *   - 0x422754 to 0x42323C the flags and the ball themselves   things_*
 *   - 0x457090, 0x4571A4 what has lain about for too long      things_watch
 *   - 0x436BEC, 0x436E8C, 0x4367CC the points                  ow_peers_score, ow_peers_team_score
 *   - 0x4794AB what it is about                                ow_peers_opening
 *   - 0x434787 to 0x4353E7 when it is over                     peers_rules_step
 *   - 0x4857F8, 0x485973 the same by the mission's script      ow_peers_script_ends
 *   - 0x47A02C to 0x47A5B2 who leads                           rules_leaders
 *
 * The flags lie in a volume of their own (0xC21 blue, 0xC22 red) while they are at home. */
#include "standalone/ow_peers_int.h"

#include "standalone/ow_combat.h"
#include "standalone/ow_hydran.h"
#include "standalone/ow_picture.h"
#include "standalone/ow_sounds.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What points are for, which is told along with them */
enum {
    FOR_LAST_ONE  = 0, /* the last one alive, and the last one of an assassins' game, */
    FOR_ASSASSIN  = 1,
    FOR_VICTIM    = 2, /* his victim */
    FOR_LAST_TEAM = 4,
    FOR_TAKING    = 5, /* the other team's flag, */
    FOR_RETURNING = 6, /* his own, back home, */
    FOR_FINDING   = 8  /* and his own that was lying about */
};

#define BASE_BLUE  0xC21
#define BASE_RED   0xC22
#define LIES_MS    60000u /* and then it goes home by itself */
#define LEADER_MS  120000u
#define TEAMS_MS   60000u
#define END_TICKS  0x1B0  /* from the last word to the points on the screen */
#define SAYS_BLUE  0xC6u
#define SAYS_RED   0xC7u

static int rules_host(const ow_peers *ps)
{
    return ps->set.own == ps->set.host;
}

static int rules_come_back(const ow_peers *ps)
{
    return (int)(ps->set.rules >> OW_PEER_RULE_COME_BACK & 1u);
}

static void rules_voice(ow_sim *sim, int32_t line)
{
    ow_sound_voice(sim, OW_NETWORK_LINES + line);
}

/* 0x457590: a clip that there is not is the first one instead */
static void rules_taunt(ow_sim *sim, int32_t clip, int woman)
{
    ow_sound_voice(sim, OW_TAUNT_LINES + (woman ? 100 : 0) + (clip > 0 && clip < 0x30 ? clip : 1));
}

void ow_peers_taunts(ow_sim *sim, int which)
{
    ow_peers *ps = sim != NULL ? sim->peers : NULL;
    int woman;
    if (ps == NULL || which < 0 || which >= OW_PEER_TAUNTS) return;
    woman = OW_PEER_LOOKS_WOMAN(ps->set.looks[ps->set.own]);
    peers_send(ps, PEER_TAUNT, sim->taunts[woman][which], woman, 0, 0);
    rules_taunt(sim, sim->taunts[woman][which], woman);
}

/* A word of the file, without the comments, or 0 at its end */
static int taunts_word(const char **text, char *word, size_t cap)
{
    const char *p = *text;
    size_t n = 0u;
    while (*p != '\0' && (isspace((unsigned char)*p) || *p == ';')) {
        if (*p == ';') p += strcspn(p, "\r\n");
        else p++;
    }
    for (; *p != '\0' && *p != ';' && !isspace((unsigned char)*p); p++)
        if (n + 1u < cap) word[n++] = (char)toupper((unsigned char)*p);
    word[n] = '\0';
    *text   = p;
    return n > 0u;
}

void ow_peers_read_taunts(const char *text, int32_t clips[2][OW_PEER_TAUNTS])
{
    char word[32];
    int k;
    for (k = 0; k < OW_PEER_TAUNTS; k++) clips[0][k] = clips[1][k] = k;
    while (text != NULL && taunts_word(&text, word, sizeof word) && strcmp(word, "END") != 0) {
        const int woman = strncmp(word, "JETT_T", 6u) == 0;
        const int digit = word[6] - '0';
        if ((!woman && strncmp(word, "JUDD_T", 6u) != 0) || digit < 0 || digit > 9 || word[7] != '\0') continue;
        if (!taunts_word(&text, word, sizeof word)) return;
        clips[woman][digit] = (int32_t)strtol(word, NULL, 10);
    }
}

/* A line of owres.dll about a team, or about two of them */
static void rules_say_team(ow_sim *sim, uint32_t id, int red)
{
    const char *blue = ow_pe_string_table_get(sim->res_strings, SAYS_BLUE);
    const char *name = ow_pe_string_table_get(sim->res_strings, SAYS_RED);
    peers_say(sim, id, red ? name : blue, red ? blue : name, NULL);
}

/* ---- the things ----------------------------------------------------------- */

/* 0x422A18, 0x422E70 */
static void things_home(ow_peers *ps, int k)
{
    ow_peer_thing *t = &ps->thing[k];
    if (!t->exists) return;
    memcpy(t->at, t->home, sizeof t->at);
    memset(t->ang, 0, sizeof t->ang);
    t->shown = t->solid = 1u;
    t->falls = 0;
}

static void things_free(ow_peers *ps, int k, int slot)
{
    if (slot >= 0) ps->thing[k].has[slot] = 0u;
    else memset(ps->thing[k].has, 0, sizeof ps->thing[k].has);
    ps->thing[k].who = -1;
}

/* 0x455CB0 for the flags and 0x456D70 for the ball: he gets it if nobody has it. Returns who has it, but
 * for a ball that somebody has had already -1. */
static int32_t things_take(ow_sim *sim, int k, int slot)
{
    ow_peer_thing *t = &sim->peers->thing[k];
    if (t->who != -1 && k == OW_PEER_BALL) return -1;
    if (t->who == -1) {
        t->who       = slot;
        t->has[slot] = 1u;
        t->solid     = 0u;
        if (k != OW_PEER_BALL) ow_sound(sim, 0x68, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, sim->players[slot].pos);
    }
    return t->who;
}

/* It lies where somebody has let go of it, or falls from there */
static void things_put(ow_peers *ps, int k, const int32_t at[3], int falls)
{
    ow_peer_thing *t = &ps->thing[k];
    memcpy(t->at, at, sizeof t->at);
    memset(t->ang, 0, sizeof t->ang);
    t->solid = 1u;
    if (falls) t->falls = 1;
}

/* Whether that volume is there (0x4E32A0). It asks as somebody who stands there does, and so the
 * zones on the way give their commands. */
static int things_in(ow_sim *sim, const int32_t at[3], int32_t id)
{
    ow_col_point_query_result q;
    uint32_t z;
    if (!sim->has_dpc) return 0;
    memset(&q, 0, sizeof q);
    if (sim->dpc.raw_data == NULL) {
        for (z = 0u; z < sim->dpc.volume_count; z++)
            if (sim->dpc.volumes[z].special_id == id && ow_dpc_volume_contains(&sim->dpc.volumes[z], at)) return 1;
        return 0;
    }
    ow_col_world_point_query(&sim->dpc, at, &q);
    for (z = 0u; z < q.count; z++)
        if (q.tells >> z & 1u) ow_picture_zone(sim, q.node_offsets[z]);
    return (q.count > 0u && q.tags[0] == id) || (q.count > 1u && q.tags[1] == id);
}

/* 0x42237C: down to the ground, the faster the longer it has fallen */
static void things_fall(ow_sim *sim, ow_peer_thing *t)
{
    ow_hy_ground_ctx level;
    ow_hy_ground under;
    if (!t->exists || t->falls <= 0) return;
    memset(&level, 0, sizeof level);
    memset(&under, 0, sizeof under);
    under.z     = OW_COL_NO_GROUND_Z;
    level.scene = &sim->dpc;
    level.ramps = &sim->ramps;
    level.asked = &sim->ramp_query;
    ow_hy_ground_test(&level, t->at, 0, 0x32, &under);
    if (under.z < -0x7D00 || t->at[2] - t->falls > under.z) {
        t->at[2] -= t->falls;
        t->falls += sim->clock.dt_ticks;
        if (t->falls > 0x60) t->falls = 0x60;
    } else {
        t->at[2] = under.z;
        t->falls = 0;
    }
}

/* 0x422554 shows all that the mission has, and then 0x479C4B hides what this game does not need */
static void things_begin(ow_sim *sim)
{
    static const int32_t types[OW_PEER_THINGS] = {OW_ITEM_FLAG_BLUE, OW_ITEM_FLAG_RED, OW_ITEM_CYBALL};
    ow_peers *ps = sim->peers;
    uint32_t i;
    int k;
    for (i = 0u; i < sim->mission.object_count; i++) {
        for (k = 0; k < OW_PEER_THINGS; k++) {
            ow_peer_thing *t = &ps->thing[k];
            if (sim->mission.objects[i].type_id != types[k] || t->exists) continue;
            t->exists = 1;
            memcpy(t->home, sim->mission.objects[i].world_pos, sizeof t->home);
            things_home(ps, k);
            if (ps->set.mode != (k == OW_PEER_BALL ? OW_MP_MODE_SMEAR_CYBORG : OW_MP_MODE_CTF)) t->shown = t->solid = 0u;
            ps->things[ps->thing_count++] = k;
        }
    }
    for (k = 0; k < OW_PEER_THINGS; k++) ps->thing[k].who = -1;
}

void ow_peers_carries(ow_sim *sim, int slot)
{
    static const int32_t hold[OW_PEER_THINGS][3] = {{-0x19, -0x18, 0}, {0x19, -0x18, 0}, {0x20, 0x60, 0}};
    ow_peers *ps = sim->peers;
    const ow_sim_remote_player *rp = &sim->players[slot];
    int k, i;
    if (ps->set.mode == OW_MP_MODE_SMEAR_CYBORG && !ps->thing[OW_PEER_BALL].has[slot]) { /* 0x423148(0) */
        ow_peer_thing *ball = &ps->thing[OW_PEER_BALL];
        ball->ang[0] = ball->ang[1] = 0;
        ball->ang[2] = (int16_t)(ball->ang[2] + 10);
    }
    for (k = 0; k < OW_PEER_THINGS; k++) {
        ow_peer_thing *t = &ps->thing[k];
        if (!t->has[slot]) continue;
        ow_col_mat3_mul_vec_t(rp->combat.body.rot, hold[k], t->at);
        for (i = 0; i < 3; i++) {
            t->at[i] = (int32_t)((uint32_t)t->at[i] + (uint32_t)rp->pos[i]);
            t->ang[i] = k == OW_PEER_BALL ? (int16_t)(t->ang[i] + 10) : rp->combat.body.angles[i];
        }
    }
}

/* ---- the victims ----------------------------------------------------------- */

/* 0x455994: somebody at random, but never whoever sits here, or -1 when there is nobody else */
static int32_t hunt_somebody(ow_sim *sim, int slot)
{
    ow_peers *ps = sim->peers;
    int32_t list[OW_PEERS], n = 0, first, at, i;
    for (i = 0; i < OW_PEERS; i++)
        if (ps->set.there[i]) list[n++] = i;
    first = at = (int32_t)(ow_sim_next_rand(sim) % (uint32_t)n);
    while (list[at] == ps->set.own) {
        at = at + 1 < n ? at + 1 : 0;
        if (at == first) break;
    }
    ps->victim[slot] = list[at] == ps->set.own ? -1 : list[at];
    return ps->victim[slot];
}

/* 0x455A54: everybody is after the next one, in an order that the host makes up */
static void hunt_ring(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    int32_t first = -1, cur, i, left = 0;
    for (i = 0; i < OW_PEERS; i++) {
        ps->victim[i] = -1;
        if (!ps->set.there[i]) continue;
        if (first < 0) first = i;
        left++;
    }
    for (cur = first; --left > 0;) {
        int32_t list[OW_PEERS], n = 0, next;
        for (i = 0; i < OW_PEERS; i++)
            if (ps->set.there[i] && i != cur && ps->victim[i] == -1) list[n++] = i;
        next = n > 1 ? list[ow_sim_next_rand(sim) % (uint32_t)n] : list[0];
        ps->victim[cur] = next;
        cur = next;
        if (n <= 1) ps->victim[cur] = first;
    }
}

/* 0x455B64: the victim of v, who has been his, or his own when he has not had any. Without one
 * the host makes a new ring, from the next update on, and the others ask for it. */
static int32_t hunt_next(ow_sim *sim, int slot, int32_t v)
{
    ow_peers *ps = sim->peers;
    const int32_t next = ps->victim[v < 0 ? slot : v];
    if (next == -1) {
        if (rules_host(ps)) hunt_ring(sim);
        else peers_send(ps, PEER_ASKS_VICTIM, v < 0 ? slot : v, 0, 0, 0);
    }
    return next;
}

static int hunt_lives(const ow_sim *sim, int32_t slot)
{
    const ow_sim_remote_player *rp = &sim->players[slot];
    return rp->max_hp > 0 && rp->hp * 100 / rp->max_hp > 0;
}

void ow_peers_hunts(ow_sim *sim, int slot)
{
    ow_peers *ps = sim->peers;
    int32_t v = ps->hunts[slot];
    int i;
    if (ps->set.mode != OW_MP_MODE_ASSASSIN) return;
    if (v >= 0 && sim->players[v].active) {
        if (hunt_lives(sim, v)) {
            ps->hunts_seen[slot] = 1u;
            return;
        }
        if (!ps->hunts_seen[slot]) return;
    }
    v = rules_come_back(ps) ? hunt_somebody(sim, slot) : hunt_next(sim, slot, v);
    ps->hunts[slot] = (int8_t)v;
    if (slot == ps->set.own) /* 0x4745BB: he is the only enemy */
        for (i = 0; i < OW_PEERS; i++) sim->players[i].combat.team = i == v;
    if (v >= 0) ps->hunts_seen[slot] = (uint8_t)hunt_lives(sim, v);
}

void ow_peers_sides(ow_sim *sim)
{
    const ow_peers *ps = sim->peers;
    const uint8_t *has = ps->thing[OW_PEER_BALL].has;
    int i;
    if (ps->set.mode != OW_MP_MODE_SMEAR_CYBORG) return;
    for (i = 0; i < OW_PEERS; i++) sim->players[i].combat.team = has[ps->set.own] != 0u ? has[i] == 0u : has[i] != 0u;
}

/* ---- points ---------------------------------------------------------------- */

/* 0x436D84, 0x436E08: what he has done to the others, less what he has done to himself and to his own side */
static int32_t score_sum(const ow_sim *sim, const int32_t row[OW_PEERS], int slot)
{
    uint32_t sum = 0u;
    int i;
    for (i = 0; i < OW_PEERS; i++) {
        const int own = i == slot ||
                        (peers_has_teams(sim->peers) && sim->players[i].combat.team == sim->players[slot].combat.team);
        sum = own ? sum - (uint32_t)row[i] : sum + (uint32_t)row[i];
    }
    return (int32_t)sum;
}

int32_t ow_peers_score(const ow_sim *sim, int slot)
{
    const ow_peers *ps = sim->peers;
    const uint32_t kills = (uint32_t)score_sum(sim, ps->kills[slot], slot), points = (uint32_t)ps->points[slot];
    const uint32_t damage = (uint32_t)score_sum(sim, ps->damage[slot], slot);
    switch (ps->set.mode) {
    case OW_MP_MODE_FFA:
    case OW_MP_MODE_TEAM_WAR:
        return (int32_t)(25u * kills + damage + points);
    case OW_MP_MODE_ASSASSIN:
        return (int32_t)(kills + points);
    case OW_MP_MODE_CTF:
        return (int32_t)(10u * kills + points);
    default:
        return (int32_t)(10u * kills + damage + points);
    }
}

int32_t ow_peers_team_score(const ow_sim *sim, int side)
{
    int32_t sum = 0;
    int i;
    if (!peers_has_teams(sim->peers)) return 0;
    for (i = 0; i < OW_PEERS; i++)
        if (sim->players[i].combat.team == side) peers_add(&sum, ow_peers_score(sim, i));
    return sum;
}

void ow_peers_points(const ow_sim *sim, int slot, ow_peer_points *out)
{
    const ow_peers *ps = sim->peers;
    out->goals  = ps->points[slot];
    out->kills  = score_sum(sim, ps->kills[slot], slot);
    out->damage = score_sum(sim, ps->damage[slot], slot);
    out->score  = ow_peers_score(sim, slot);
}

/* 0x437054, 0x4370E8, 0x437120. The original works out what a team has done to the other one in a game for the flags,
 * too, but forgets to add it up (0x437167). */
void ow_peers_team_points(const ow_sim *sim, int side, ow_peer_points *out)
{
    int i;
    memset(out, 0, sizeof *out);
    for (i = 0; i < OW_PEERS; i++) {
        ow_peer_points his;
        if (sim->players[i].combat.team != side) continue;
        ow_peers_points(sim, i, &his);
        peers_add(&out->goals, his.goals);
        peers_add(&out->kills, his.kills);
        if (sim->peers->set.mode != OW_MP_MODE_CTF) peers_add(&out->damage, his.damage);
    }
    out->score = ow_peers_team_score(sim, side);
}

int ow_peers_leads(const ow_sim *sim, int slot)
{
    const int32_t his = peers_is_there(sim, slot) ? ow_peers_score(sim, slot) : 0;
    int i, rank = 1;
    if (!peers_is_there(sim, slot)) return 0;
    for (i = 0; i < OW_PEERS; i++) {
        if (i == slot || !peers_is_there(sim, i)) continue;
        if (ow_peers_score(sim, i) > his) return 0;
        if (ow_peers_score(sim, i) == his) rank = 2;
    }
    return rank;
}

/* He gets points, and the others hear what for (0x455C84) */
static void rules_points(ow_sim *sim, int32_t points, int32_t what)
{
    ow_peers *ps = sim->peers;
    peers_add(&ps->points[ps->set.own], points);
    peers_send(ps, PEER_POINTS, ps->set.own, points, what, peers_team(ps, ps->set.own));
}

/* ---- the flags ------------------------------------------------------------- */

/* He has a flag now that nobody had: his own one that lay about, or the other team's */
static void flag_is_his(ow_sim *sim, int team)
{
    const int own = peers_team(sim->peers, sim->peers->set.own) == team;
    rules_voice(sim, own ? (team ? OW_NET_RED_RECOVERED : OW_NET_BLUE_RECOVERED)
                         : (team ? OW_NET_RED_TAKEN : OW_NET_BLUE_TAKEN));
    rules_points(sim, own ? 0 : 10, own ? FOR_FINDING : FOR_TAKING);
    rules_say_team(sim, own ? 0x74Au : 0x747u, team);
}

/* 0x455D80 */
static void flag_touched(ow_sim *sim, int team)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    ow_peer_thing *flag = &ps->thing[team];
    if (peers_team(ps, own) == team && ps->in_base[team]) {
        peers_say(sim, 0x74Bu, NULL, NULL, NULL);
    } else if (!rules_host(ps)) {
        peers_send(ps, PEER_ASKS_FLAG, own, team, 0, 0);
    } else {
        const int fresh = flag->who == -1;
        if (things_take(sim, team, own) != own) return;
        peers_send(ps, PEER_FLAG_TAKEN, flag->who, team, 0, 0);
        if (fresh) flag_is_his(sim, team);
    }
}

/* It is home again: brought there by who, or by itself (0x37) */
static void flag_home(ow_sim *sim, int team, int32_t who)
{
    ow_peers *ps = sim->peers;
    things_free(ps, team, who == 0x37 ? -1 : (int)who);
    things_home(ps, team);
}

static void flag_home_heard(ow_sim *sim, int team)
{
    rules_voice(sim, team ? OW_NET_RED_RETURNED : OW_NET_BLUE_RETURNED);
    rules_say_team(sim, 0x74Cu, team);
}

/* One team has brought the other's flag to its base */
static void flag_captured(ow_sim *sim, int team, int32_t who)
{
    ow_peers *ps = sim->peers;
    things_free(ps, team, (int)who);
    things_home(ps, team);
}

void ow_peers_base(ow_sim *sim, int slot, int team, int in)
{
    ow_peers *ps = sim->peers;
    const int other = !team;
    if (slot != ps->set.own) return;
    ps->in_base[team] = in != 0;
    if (!in || ps->set.mode != OW_MP_MODE_CTF || peers_team(ps, slot) != team) return;
    if (ps->thing[team].has[slot]) { /* 0x4563AC: his own */
        flag_home(sim, team, slot);
        peers_send(ps, PEER_FLAG_HOME, team, slot, 0, 0);
        rules_voice(sim, team ? OW_NET_RED_RETURNED : OW_NET_BLUE_RETURNED);
        rules_points(sim, 10, FOR_RETURNING);
        rules_say_team(sim, 0x74Cu, team);
    }
    if (!ps->thing[other].has[slot]) return;
    if (!things_in(sim, ps->thing[team].at, team ? BASE_RED : BASE_BLUE)) {
        peers_say(sim, 0x74Du, NULL, NULL, NULL);
    } else if (ps->thing[team].who == -1) { /* 0x4564F0 */
        flag_captured(sim, other, slot);
        rules_voice(sim, team ? OW_NET_BLUE_CAPTURED : OW_NET_RED_CAPTURED);
        peers_send(ps, team ? PEER_BLUE_WON : PEER_RED_WON, slot, team, 0, 0);
        peers_add(&ps->points[slot], 15);
        rules_say_team(sim, 0x749u, team);
    }
}

/* 0x457008 and 0x456B14: a flag that lies about, and what the host does about it after a minute */
static void flag_watch(ow_sim *sim, int team)
{
    ow_peers *ps = sim->peers;
    ow_peer_thing *t = &ps->thing[team];
    const int32_t base = team ? BASE_RED : BASE_BLUE;
    if (t->who == -1 && !things_in(sim, t->at, base) && !t->lies) {
        t->lies     = 1u;
        t->lies_ms  = peers_now_ms(sim);
    } else if (t->who != -1 || things_in(sim, t->at, base)) {
        t->lies = 0u;
    }
}

static void flag_forgotten(ow_sim *sim, int team)
{
    ow_peers *ps = sim->peers;
    ow_peer_thing *t = &ps->thing[team];
    if (!t->lies || peers_now_ms(sim) - t->lies_ms <= LIES_MS) return;
    flag_home(sim, team, 0x37);
    peers_send(ps, PEER_FLAG_HOME, team, 0x37, 0, 0);
    flag_home_heard(sim, team);
    t->lies_ms = peers_now_ms(sim);
}

/* ---- the ball -------------------------------------------------------------- */

/* 0x456C84 */
static void ball_touched(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    if (!rules_host(ps)) {
        peers_send(ps, PEER_ASKS_BALL, own, 0, 0, 0);
    } else if (things_take(sim, OW_PEER_BALL, own) == own) {
        peers_send(ps, PEER_BALL_TAKEN, own, 0, 0, 0);
        rules_voice(sim, OW_NET_YOU_ARE_CYBORG);
        peers_say_of(sim, 0x732u, own, NULL);
    }
}

static void ball_home_heard(ow_sim *sim)
{
    rules_voice(sim, OW_NET_REGENERATED);
    rules_say_team(sim, 0x756u, 0);
}

/* 0x4571A4 */
static void ball_watch(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    ow_peer_thing *t = &ps->thing[OW_PEER_BALL];
    if (t->who == -1 && !t->lies) {
        t->lies    = 1u;
        t->lies_ms = peers_now_ms(sim);
    } else if (t->who != -1) {
        t->lies = 0u;
    }
    if (!t->lies || peers_now_ms(sim) - t->lies_ms <= LIES_MS) return;
    if (memcmp(t->at, t->home, sizeof t->at) != 0) {
        things_free(ps, OW_PEER_BALL, -1);
        things_home(ps, OW_PEER_BALL);
        peers_send(ps, PEER_BALL_HOME, 0, 0, 0, 0);
        ball_home_heard(sim);
    }
    t->lies_ms = peers_now_ms(sim);
}

/* ---- what he does ---------------------------------------------------------- */

void ow_peers_touches(ow_sim *sim, int slot, int k)
{
    const ow_peers *ps = sim->peers;
    if (slot != ps->set.own || sim->players[slot].combat.body.dead != 0u) return;
    if (k == OW_PEER_BALL) {
        if (ps->set.mode == OW_MP_MODE_SMEAR_CYBORG) ball_touched(sim);
    } else if (ps->set.mode == OW_MP_MODE_CTF) {
        flag_touched(sim, k);
    }
}

/* 0x45680C, 0x456DE8 */
static void things_drop(ow_sim *sim, int slot)
{
    ow_peers *ps = sim->peers;
    const ow_sim_remote_player *rp = &sim->players[slot];
    const ow_body_state *b = &rp->combat.body;
    const int air = b->airborne != 0u;
    int k;
    for (k = 0; k < OW_PEER_THINGS; k++) {
        ow_peer_thing *t = &ps->thing[k];
        int32_t at[3];
        if (!t->has[slot] || ps->set.mode != (k == OW_PEER_BALL ? OW_MP_MODE_SMEAR_CYBORG : OW_MP_MODE_CTF)) continue;
        /* a flag where he has carried it, and the ball where he is himself, but both on the ground or as high as he is */
        memcpy(at, k == OW_PEER_BALL ? rp->pos : t->at, sizeof at);
        at[2] = air ? rp->pos[2] : b->ground_z + (k == OW_PEER_BALL ? 5 : 0);
        things_free(ps, k, slot);
        things_put(ps, k, at, air);
        if (k == OW_PEER_BALL) peers_send(ps, PEER_BALL_FALLS, slot, at[0], at[1], at[2]);
        else peers_send(ps, PEER_FLAG_FALLS, (air ? 2 : 0) + k, at[0], at[1], at[2]);
    }
}

void ow_peers_drops(ow_sim *sim)
{
    things_drop(sim, sim->peers->set.own);
}

void peers_rules_gone(ow_sim *sim, int slot)
{
    things_drop(sim, slot);
}

void ow_peers_leaves(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    int k;
    for (k = 0; k < OW_PEER_THINGS; k++) {
        if (!ps->thing[k].has[own] || ps->set.mode != (k == OW_PEER_BALL ? OW_MP_MODE_SMEAR_CYBORG : OW_MP_MODE_CTF))
            continue;
        things_free(ps, k, own);
        things_home(ps, k);
        if (k == OW_PEER_BALL) peers_send(ps, PEER_BALL_HOME, own, 0, 0, 0);
        else peers_send(ps, PEER_FLAG_HOME, k, own, 0, 0);
    }
}

/* ---- what the others say --------------------------------------------------- */

/* 0x457E..: somebody has died. In an assassins' game that can have been a victim, and the ball's owner is
 * worth a hundred. */
static void event_died(ow_sim *sim, int dead, int32_t by, int32_t points)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    if (peers_is_there(sim, by) && peers_is_there(sim, dead)) {
        if (by == dead) peers_say_of(sim, 0x754u, dead, NULL);
        else peers_say_of(sim, 0x75Au, dead, ps->set.name[by]);
    }
    if (by < 0 || by >= OW_PEERS) return;
    peers_add(&ps->damage[by][dead], points);
    peers_add(&ps->kills[by][dead], 1);
    if (ps->set.mode == OW_MP_MODE_ASSASSIN) {
        if (dead == ps->hunts[by] && by == own) {
            rules_points(sim, 10, FOR_VICTIM);
            rules_voice(sim, OW_NET_TARGET_TERMINATED);
            peers_say(sim, 0x72Bu, NULL, NULL, NULL);
            return;
        }
        if (dead == ps->hunts[by]) peers_say_of(sim, 0x729u, by, NULL);
        if (dead == ps->hunts[own]) peers_say(sim, 0x718u, NULL, NULL, NULL);
    } else if (ps->set.mode == OW_MP_MODE_SMEAR_CYBORG && dead == ps->thing[OW_PEER_BALL].who && by != dead) {
        peers_add(&ps->points[by], 100);
        rules_voice(sim, OW_NET_TARGET_TERMINATED);
        peers_say_of(sim, 0x733u, by, NULL);
    }
}

static void event_points(ow_sim *sim, const int32_t v[4])
{
    const int red = v[3] == 1;
    if (v[3] == 0 || red) {
        if (v[2] == FOR_FINDING) {
            rules_voice(sim, red ? OW_NET_RED_RECOVERED : OW_NET_BLUE_RECOVERED);
            rules_say_team(sim, 0x74Au, red);
        } else if (v[2] == FOR_TAKING) {
            rules_voice(sim, red ? OW_NET_BLUE_TAKEN : OW_NET_RED_TAKEN);
            rules_say_team(sim, 0x747u, !red);
        } else if (v[2] == FOR_RETURNING) {
            flag_home_heard(sim, red);
        }
    }
    if (v[0] >= 0 && v[0] < OW_PEERS) peers_add(&sim->peers->points[v[0]], v[1]);
}

/* 0x458669: the host says who has a flag */
static void event_flag_taken(ow_sim *sim, int32_t who, int32_t team)
{
    ow_peers *ps = sim->peers;
    ow_peer_thing *t;
    if (rules_host(ps) || team < 0 || team > 1) return;
    t = &ps->thing[team];
    if (who == -1) {
        things_free(ps, (int)team, -1);
        t->solid = 1u;
    } else if (peers_is_there(sim, who)) {
        const int fresh = t->who != who;
        t->who      = who;
        t->has[who] = 1u;
        t->solid    = 0u;
        if (fresh && who == ps->set.own) flag_is_his(sim, (int)team);
    }
}

/* 0x458EE9: and who has the ball. got: whoever has just got it, -1 for nobody, or 0 when it is the host himself */
static void event_ball_taken(ow_sim *sim, int32_t who, int32_t got)
{
    ow_peers *ps = sim->peers;
    ow_peer_thing *t = &ps->thing[OW_PEER_BALL];
    if (rules_host(ps) || ps->set.mode != OW_MP_MODE_SMEAR_CYBORG || !peers_is_there(sim, who)) return;
    t->who      = who;
    t->has[who] = 1u;
    t->solid    = 0u;
    if (got != who) return;
    rules_voice(sim, who == ps->set.own ? OW_NET_YOU_ARE_CYBORG : OW_NET_NEW_CYBORG);
    peers_say_of(sim, 0x732u, (int)who, NULL);
}

void peers_rules_event(ow_sim *sim, int slot, uint8_t sort, const int32_t v[4])
{
    ow_peers *ps = sim->peers;
    const int flags = ps->set.mode == OW_MP_MODE_CTF, ball = ps->set.mode == OW_MP_MODE_SMEAR_CYBORG;
    int i;
    switch (sort) {
    case PEER_DIED:
        event_died(sim, slot, v[0], v[1]);
        break;
    case PEER_POINTS:
        event_points(sim, v);
        break;
    case PEER_ASKS_VICTIM:
        if (!rules_host(ps) || v[0] < 0 || v[0] >= OW_PEERS) break;
        peers_send(ps, PEER_VICTIM, v[0], ps->victim[v[0]], 0, 0);
        for (i = 0; i < OW_PEERS; i++) peers_send(ps, PEER_VICTIM, i, ps->victim[i], 0, 0);
        break;
    case PEER_VICTIM:
        if (!rules_host(ps) && v[0] >= 0 && v[0] < OW_PEERS && v[1] >= -1 && v[1] < OW_PEERS) ps->victim[v[0]] = v[1];
        break;
    case PEER_ASKS_FLAG:
        if (!rules_host(ps) || !peers_is_there(sim, v[0]) || v[1] < 0 || v[1] > 1) break;
        (void)things_take(sim, (int)v[1], (int)v[0]);
        peers_send(ps, PEER_FLAG_TAKEN, ps->thing[v[1]].who, v[1], 0, 0);
        break;
    case PEER_FLAG_TAKEN:
        event_flag_taken(sim, v[0], v[1]);
        break;
    case PEER_FLAG_HOME:
        if (v[0] < 0 || v[0] > 1 || (v[1] != 0x37 && (v[1] < 0 || v[1] >= OW_PEERS))) break;
        flag_home(sim, (int)v[0], v[1]);
        flag_home_heard(sim, (int)v[0]);
        break;
    case PEER_FLAG_FALLS:
        if (!peers_place(v + 1)) break;
        things_free(ps, (int)(v[0] & 1), slot);
        things_put(ps, (int)(v[0] & 1), v + 1, (v[0] & 2) != 0);
        break;
    case PEER_RED_WON:
    case PEER_BLUE_WON: {
        const int team = sort == PEER_BLUE_WON; /* whoever has won by it */
        if (!flags || v[0] < 0 || v[0] >= OW_PEERS) break;
        flag_captured(sim, !team, v[0]);
        rules_voice(sim, team ? OW_NET_RED_TEAM : OW_NET_BLUE_TEAM);
        peers_add(&ps->points[v[0]], 15);
        rules_say_team(sim, 0x749u, team);
        break;
    }
    case PEER_ASKS_BALL:
        if (!rules_host(ps) || !ball || !peers_is_there(sim, v[0])) break;
        i = (int)things_take(sim, OW_PEER_BALL, (int)v[0]);
        peers_send(ps, PEER_BALL_TAKEN, ps->thing[OW_PEER_BALL].who, i, 0, 0); /* 0x4597CC */
        if (i != v[0]) break;
        rules_voice(sim, OW_NET_NEW_CYBORG);
        peers_say_of(sim, 0x732u, i, NULL);
        break;
    case PEER_BALL_TAKEN:
        event_ball_taken(sim, v[0], v[1]);
        break;
    case PEER_BALL_HOME:
        if (!ball || v[0] < 0 || v[0] >= OW_PEERS) break;
        things_free(ps, OW_PEER_BALL, (int)v[0]);
        things_home(ps, OW_PEER_BALL);
        ball_home_heard(sim);
        break;
    case PEER_BALL_FALLS:
        if (!ball || v[0] < 0 || v[0] >= OW_PEERS || !peers_place(v + 1)) break;
        things_free(ps, OW_PEER_BALL, (int)v[0]);
        things_put(ps, OW_PEER_BALL, v + 1, sim->players[v[0]].combat.body.airborne != 0u);
        break;
    case PEER_TAUNT:
        rules_taunt(sim, v[0], v[1] == 1);
        break;
    default:
        break;
    }
}

/* ---- the course of a game --------------------------------------------------- */

void peers_rules_begin(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int32_t minutes = (int32_t)(ps->set.rules >> OW_PEER_RULE_MINUTES & 0xFFu);
    int i;
    for (i = 0; i < OW_PEERS; i++) {
        ps->victim[i] = ps->set.has_victims ? ps->set.victim[i] : -1;
        ps->hunts[i]  = -1;
    }
    things_begin(sim);
    ps->leader_ms = (ps->set.clock_us) / 1000u;
    if (ps->set.mode == OW_MP_MODE_ASSASSIN && rules_host(ps) && !ps->set.has_victims) hunt_ring(sim); /* 0x46657C */
    ps->limit_us = minutes > 0 ? (int64_t)(minutes * 60 + 1) * 1000000 : 0; /* 0x486EFC */
    if (ps->limit_us > 0) {
        sim->countdown_active       = 1;
        sim->countdown_remaining_us = ps->limit_us;
    }
}

/* 0x4794AB: what it is about. The original says so as soon as it has loaded the mission, while it
 * waits for the others, and has the lines on the screen for as long as that takes. */
void ow_peers_opening(ow_sim *sim)
{
    static const struct {
        int8_t   voice[2];
        uint16_t line[6];
    } TELLS[OW_MP_MODE_RUGBY + 1] = {
        {{OW_NET_FREE_FOR_ALL, OW_NET_RULES_ARE_SIMPLE}, {0x14, 0x726, 0x712, 0x716}},
        {{OW_NET_ASSASSIN, OW_NET_SEEK_AND_DESTROY}, {0x15, 0x726, 0x727, 0x715, 0x725, 0x717}},
        {{OW_NET_SMEAR, -1}, {0x16, 0x726, 0x730, 0x731, 0x72F}},
        {{OW_NET_TEAM_WAR, -1}, {0x17, 0x726, 0x73C, 0x73D}},
        {{OW_NET_CAPTURE, OW_NET_CAPTURE_FLAG}, {0x18, 0x744, 0x745, 0x746, 0x73E}},
        {{OW_NET_COMBAT_BALL, OW_NET_SHOOT_BALL}, {0x19, 0x74E, 0x74F, 0x750}}
    };
    const ow_peers *ps = sim != NULL ? sim->peers : NULL;
    size_t i;
    if (ps == NULL) return;
    for (i = 0u; i < 2u; i++)
        if (TELLS[ps->set.mode].voice[i] >= 0) rules_voice(sim, TELLS[ps->set.mode].voice[i]);
    for (i = 0u; i < 6u && TELLS[ps->set.mode].line[i] != 0u; i++) {
        uint32_t line = TELLS[ps->set.mode].line[i];
        if (line == 0x716u && !rules_come_back(ps)) line = 0x715u; /* "Be the last to survive." */
        if (line == 0x715u && ps->set.mode == OW_MP_MODE_ASSASSIN && rules_come_back(ps)) continue;
        peers_say(sim, line, NULL, NULL, NULL);
    }
}

/* 0x47A131: whoever is alone in the lead */
static void rules_leader_line(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    char points[12];
    int i;
    for (i = 0; i < OW_PEERS; i++) {
        char number[12];
        if (ow_peers_leads(sim, i) != 1) continue;
        snprintf(points, sizeof points, "%d", (int)ow_peers_score(sim, i));
        snprintf(number, sizeof number, "%d", i);
        peers_say(sim, 0x71Cu, number, ps->set.name[i], points);
    }
    ps->leader_ms = peers_now_ms(sim);
}

static void rules_leaders(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    const uint64_t since = peers_now_ms(sim) - ps->leader_ms;
    if (peers_has_teams(ps)) {
        const int32_t blue = since > TEAMS_MS ? ow_peers_team_score(sim, 0) : 0;
        const int32_t red  = since > TEAMS_MS ? ow_peers_team_score(sim, 1) : 0;
        char points[12];
        if (ps->set.mode == OW_MP_MODE_RUGBY || blue == red) return;
        snprintf(points, sizeof points, "%d", (int)(blue > red ? blue : red));
        rules_voice(sim, blue > red ? OW_NET_BLUE_LEADS : OW_NET_RED_LEADS);
        peers_say(sim, blue > red ? 0x73Au : 0x73Bu, NULL, NULL, NULL);
        peers_say(sim, 0x71Du, ow_pe_string_table_get(sim->res_strings, blue > red ? SAYS_BLUE : SAYS_RED), points, NULL);
        ps->leader_ms = peers_now_ms(sim);
        return;
    }
    if (since <= LEADER_MS) return;
    if (ps->set.mode == OW_MP_MODE_FFA) {
        const int leads = ow_peers_leads(sim, own);
        if (leads == 1) {
            rules_voice(sim, OW_PEER_LOOKS_WOMAN(ps->set.looks[own]) ? OW_NET_SHE_LEADS : OW_NET_HE_LEADS);
            peers_say(sim, 0x734u, NULL, NULL, NULL);
        } else if (leads == 0) {
            rules_voice(sim, OW_NET_LETS_GO);
            rules_voice(sim, OW_NET_PICK_IT_UP);
            peers_say(sim, 0x723u, NULL, NULL, NULL);
        }
    } else if (ps->set.mode == OW_MP_MODE_ASSASSIN) {
        rules_voice(sim, OW_NET_SEEK_AND_DESTROY);
        peers_say(sim, 0x72Cu, NULL, NULL, NULL);
        peers_say(sim, 0x728u, ps->hunts[own] >= 0 ? ps->set.name[ps->hunts[own]] : NULL, NULL, NULL);
        peers_say(sim, 0x725u, NULL, NULL, NULL);
        peers_say(sim, 0x717u, NULL, NULL, NULL);
    } else {
        rules_voice(sim, OW_NET_SMEAR);
    }
    rules_leader_line(sim);
}

void ow_peers_marks(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    if (ps->set.mode == OW_MP_MODE_SMEAR_CYBORG && ps->thing[OW_PEER_BALL].exists)
        ow_panel_waypoint(&sim->picture.panel, ps->thing[OW_PEER_BALL].at);
}

void peers_rules_watch(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    ow_peers_marks(sim);
    rules_leaders(sim);
    if (!rules_host(ps)) return;
    if (ps->set.mode == OW_MP_MODE_CTF) {
        flag_watch(sim, 0);
        flag_watch(sim, 1);
        flag_forgotten(sim, 0);
        flag_forgotten(sim, 1);
    } else if (ps->set.mode == OW_MP_MODE_SMEAR_CYBORG) {
        ball_watch(sim);
    }
}

/* It is over, and in seven seconds the points are on the screen (0x47AC6C(4, 0x1B0)) */
static void rules_end(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    ps->over[ps->set.own]++;
    ow_sim_ends(sim, OW_MISSION_VICTORY, END_TICKS);
}

/* 0x455454, 0x4554BC: nobody else is alive, or nobody of another side */
static int rules_last_one(const ow_sim *sim, int side)
{
    const ow_peers *ps = sim->peers;
    int i, n = 0;
    for (i = 0; i < OW_PEERS; i++) n += ps->set.there[i] != 0u;
    if (side && n <= 1) return 0;
    for (i = 0; i < OW_PEERS; i++) {
        if (i == ps->set.own || !sim->players[i].active || sim->players[i].hp <= 0) continue;
        if (!side || sim->players[i].combat.team != sim->players[ps->set.own].combat.team) return 0;
    }
    return 1;
}

void ow_peers_script_ends(ow_sim *sim, int done)
{
    const int wins = peers_team(sim->peers, sim->peers->set.own) == !done;
    if (sim->peers->set.mode != OW_MP_MODE_TEAM_WAR) return;
    rules_voice(sim, OW_NET_GAME_OVER);
    rules_voice(sim, wins ? OW_NET_YOU_WIN : OW_NET_YOU_LOSE);
    peers_say(sim, done ? (wins ? 0x6E8Du : 0x6E90u) : wins ? 0x6E8Fu : 0x6E8Eu, NULL, NULL, NULL);
    if (wins) rules_points(sim, 50, FOR_LAST_TEAM);
    ow_sim_ends(sim, done ? OW_MISSION_VICTORY : OW_MISSION_FAILED, OW_SIM_SCRIPT_END_TICKS);
}

static void rules_limits(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own, mode = ps->set.mode;
    const int32_t most = (int32_t)(ps->set.rules >> OW_PEER_RULE_POINTS & 0x7FFu) * 10; /* 0x455790 */
    char points[12];
    int i;
    if (ps->limit_us > 0 && ps->over[own] == 0 && sim->countdown_remaining_us < 1000000) { /* 0x4347AC */
        rules_end(sim);
        rules_voice(sim, OW_NET_GAME_OVER);
        rules_voice(sim, OW_NET_TIME_EXPIRED);
        peers_say(sim, 0x724u, NULL, NULL, NULL);
    }
    if (most > 0 && ps->over[own] == 0) {
        const int by_team = mode == OW_MP_MODE_TEAM_WAR || mode == OW_MP_MODE_CTF;
        for (i = 0; i < (by_team ? 2 : OW_PEERS); i++) {
            if ((by_team ? ow_peers_team_score(sim, i) : ow_peers_score(sim, i)) < most) continue;
            rules_end(sim);
            rules_voice(sim, OW_NET_GAME_OVER);
            rules_voice(sim, OW_NET_SCORE_LIMIT);
            peers_say(sim, 0x71Eu, NULL, NULL, NULL);
            snprintf(points, sizeof points, "%d", (int)most);
            peers_say(sim, 0x71Fu, points, NULL, NULL);
            break;
        }
    }
    if (rules_come_back(ps)) return;
    if (ps->over[own] == 0 && mode != OW_MP_MODE_CTF && mode != OW_MP_MODE_SMEAR_CYBORG && mode != OW_MP_MODE_RUGBY &&
        rules_last_one(sim, 0)) {
        rules_voice(sim, OW_NET_GAME_OVER);
        rules_voice(sim, OW_NET_SOLE_SURVIVOR);
        peers_say(sim, 0x71Eu, NULL, NULL, NULL);
        peers_say(sim, 0x72Au, NULL, NULL, NULL);
        rules_points(sim, mode == OW_MP_MODE_ASSASSIN ? 20 : 50,
                     mode == OW_MP_MODE_TEAM_WAR ? FOR_LAST_TEAM : mode == OW_MP_MODE_ASSASSIN ? FOR_ASSASSIN : FOR_LAST_ONE);
        rules_end(sim);
    }
    if (ps->over[own] == 0 && (mode == OW_MP_MODE_TEAM_WAR || mode == OW_MP_MODE_CTF) && rules_last_one(sim, 1)) {
        const int team = peers_team(ps, own);
        rules_points(sim, 50, FOR_LAST_TEAM);
        rules_end(sim);
        if (ow_peers_team_score(sim, team) > ow_peers_team_score(sim, !team)) {
            rules_voice(sim, OW_NET_GAME_OVER);
            peers_say(sim, 0x71Eu, NULL, NULL, NULL);
        }
    }
}

void peers_rules_step(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    int i;
    for (i = 0; i < ps->thing_count; i++) things_fall(sim, &ps->thing[ps->things[i]]); /* 0x42323C */
    rules_limits(sim);
}
