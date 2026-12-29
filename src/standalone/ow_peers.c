/* OpenOutwars: a network game by the original's own rules. See ow_peers.h. */
#include "standalone/ow_peers_int.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_structures.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What a state has with what has happened: a mark, the sort, and what it says */
enum { NEWS_MARK = 0x2A, NEWS_END = 0x7F };
enum {
    NEWS_KILL     = 3,
    NEWS_HIT      = 4,  /* whose shot has hurt him, and how much */
    NEWS_GOAL     = 5,  /* 5 and 6 */
    NEWS_BALL     = 7,
    NEWS_FELL     = 0xD,
    NEWS_BLOWN    = 0xE,
    NEWS_MARINE   = 0xF,
    NEWS_TAKEN    = 0x10,
    NEWS_BACK     = 0x11
};

#define PEERS_TELL_MS 250u     /* 0x466EB7 */
#define PEERS_WAITING 2048u    /* no more messages than that are kept for the next update */
#define PEERS_FAR     0x400000 /* the largest level goes to 0x10000 */

/* ---- bytes ---------------------------------------------------------------- */

static int32_t get16(const uint8_t *p)
{
    const int32_t v = p[0] | p[1] << 8;
    return v >= 0x8000 ? v - 0x10000 : v;
}

static int32_t get32(const uint8_t *p)
{
    const uint32_t v = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
    int32_t out;
    memcpy(&out, &v, sizeof out);
    return out;
}

static void put16(uint8_t *p, int32_t v)
{
    p[0] = (uint8_t)((uint32_t)v & 0xFFu);
    p[1] = (uint8_t)((uint32_t)v >> 8 & 0xFFu);
}

static void put32(uint8_t *p, int32_t v)
{
    put16(p, v);
    put16(p + 2, (int32_t)((uint32_t)v >> 16));
}

/* ---- the two queues ------------------------------------------------------- */

static ow_peer_message *peers_push(ow_peer_message **list, uint32_t *count, uint32_t *cap)
{
    if (*count == *cap) {
        const uint32_t more = *cap ? *cap * 2u : 16u;
        ow_peer_message *grown = (ow_peer_message *)realloc(*list, (size_t)more * sizeof *grown);
        if (grown == NULL) return NULL;
        *list = grown;
        *cap  = more;
    }
    return &(*list)[(*count)++];
}

int peers_place(const int32_t at[3])
{
    int k;
    for (k = 0; k < 3; k++)
        if (at[k] < -PEERS_FAR || at[k] > PEERS_FAR) return 0;
    return 1;
}

static int peers_comes_in(ow_peers *ps, int32_t slot, const uint8_t *bytes, size_t size)
{
    ow_peer_message *m = peers_push(&ps->in, &ps->in_count, &ps->in_cap);
    if (m == NULL) return -1;
    m->slot = slot;
    m->size = (uint32_t)size;
    memcpy(m->bytes, bytes, size);
    return 0;
}

int ow_peers_receive(ow_sim *sim, int32_t slot, const uint8_t *bytes, size_t size)
{
    ow_peers *ps = sim != NULL ? sim->peers : NULL;
    if (ps == NULL || bytes == NULL || size < 2u || size > OW_PEER_MESSAGE_CAP ||
        (bytes[0] != OW_PEER_EVENT && bytes[0] != OW_PEER_STATE) ||
        slot < 0 || slot >= OW_PEERS || slot == ps->set.own || !ps->set.there[slot] || ps->gone[slot] ||
        ps->in_count >= PEERS_WAITING)
        return -1;
    return peers_comes_in(ps, slot, bytes, size);
}

int ow_peers_hear(ow_sim *sim, int32_t slot, uint8_t what)
{
    const uint8_t bytes[2] = {what, 0u};
    ow_peers *ps = sim != NULL ? sim->peers : NULL;
    if (ps == NULL || slot < 0 || slot >= OW_PEERS || !ps->set.there[slot] || ps->gone[slot] ||
        (what != OW_PEER_HOST && (what != OW_PEER_GONE || slot == ps->set.own)))
        return -1;
    return peers_comes_in(ps, slot, bytes, sizeof bytes);
}

int ow_peers_take(ow_sim *sim, ow_peer_message *out)
{
    ow_peers *ps = sim != NULL ? sim->peers : NULL;
    if (ps == NULL || out == NULL || ps->out_count == 0u) return 0;
    *out = ps->out[0];
    ps->out_count--;
    memmove(ps->out, ps->out + 1, (size_t)ps->out_count * sizeof *ps->out);
    return 1;
}

/* A place for the next one that goes out */
static ow_peer_message *peers_goes_out(ow_peers *ps)
{
    if (ps->alone) ps->out_count = 0u;
    return peers_push(&ps->out, &ps->out_count, &ps->out_cap);
}

/* 0x4DC328: to everybody */
ow_peer_message *peers_send(ow_peers *ps, uint8_t sort, int32_t d1, int32_t d2, int32_t d3, int32_t d4)
{
    ow_peer_message *m = peers_goes_out(ps);
    if (m == NULL) return NULL;
    m->slot     = -1;
    m->size     = 18u;
    m->bytes[0] = OW_PEER_EVENT;
    m->bytes[1] = sort;
    put32(m->bytes + 2, d1);
    put32(m->bytes + 6, d2);
    put32(m->bytes + 10, d3);
    put32(m->bytes + 14, d4);
    return m;
}

/* ---- the players ---------------------------------------------------------- */

int ow_peers_rule(const ow_sim *sim, int rule)
{
    return sim->peers == NULL || (sim->peers->set.rules >> rule & 1u) != 0u;
}

int ow_peers_is_other(const ow_sim *sim, int slot)
{
    return sim != NULL && sim->peers != NULL && slot != sim->peers->set.own;
}

int peers_is_there(const ow_sim *sim, int32_t slot)
{
    return slot >= 0 && slot < OW_PEERS && sim->peers->set.there[slot];
}

int peers_has_teams(const ow_peers *ps)
{
    return ps->set.mode >= OW_MP_MODE_TEAM_WAR;
}

int32_t peers_team(const ow_peers *ps, int32_t slot)
{
    return OW_PEER_LOOKS_TEAM(ps->set.looks[slot]) - 1;
}

/* 0x472DD3 to 0x472E95: which side he is on. In a free for all whoever sits here has one of
 * his own, and where one is after the other all have the same. */
static int32_t peers_side(const ow_peers *ps, int slot)
{
    if (peers_has_teams(ps)) return peers_team(ps, slot);
    return ps->set.mode == OW_MP_MODE_FFA && slot != ps->set.own;
}

/* 0x483EF6: up to 30 units of the player's kind are marks to start from, and the first ten
 * of the blue side, the red one and of neither are listed. Returns the unit of the k-th. */
static int peers_mark(const ow_sim *sim, int32_t side, int32_t k)
{
    uint32_t i;
    int32_t marks = 0;
    for (i = 0u; i < sim->mission.unit_count && marks < 30; i++) {
        const ow_mis_unit *u = &sim->mission.units[i];
        const int32_t of = u->side == 0 ? 0 : u->side == 1 ? 1 : 2;
        if ((u->flags & 0x20u) == 0u) continue;
        marks++;
        if (of == side && k-- == 0) return (int)i;
    }
    return -1;
}

static int32_t peers_marks_of(const ow_peers *ps, int slot)
{
    return peers_has_teams(ps) ? peers_team(ps, slot) : 2;
}

/* Where a player stands at that mark (0x472C48, 0x473464) */
static void peers_at_mark(const ow_sim *sim, int unit, int32_t pos[3], int16_t ang[3])
{
    const ow_mis_unit *u = &sim->mission.units[unit];
    pos[0] = u->world_pos[0];
    pos[1] = u->world_pos[1];
    pos[2] = u->world_pos[2] + OW_COL_FEET_CLEARANCE;
    ang[0] = ow_body_mis_deg_to_ow(u->angles[1]);
    ang[1] = ow_body_mis_deg_to_ow(u->angles[2]);
    ang[2] = ow_body_mis_deg_to_ow(u->angles[0]);
}

/* 0x42EB0B: whenever a body is made */
static void peers_seed(ow_sim *sim)
{
    const uint32_t seed = sim->peers->set.spawn_seed;
    sim->rng_state = seed != 0u ? seed : (uint32_t)sim->sim_time_us;
}

int ow_peers_begin(ow_sim *sim, const ow_peers_setup *set)
{
    /* 0x47317A: by his suit, and less than what he has after he has come back (0x47384C) */
    static const int32_t armour[6] = {22, 28, 40, 35, 22, 35};
    ow_peers *ps;
    int i, k;
    if (sim == NULL || !sim->loaded || set == NULL || set->own < 0 || set->own >= OW_PEERS || !set->there[set->own] ||
        set->host < 0 || set->host >= OW_PEERS || !set->there[set->host] || set->mode < 0 || set->mode > OW_MP_MODE_RUGBY)
        return -1;
    ow_peers_end(sim);
    ps = (ow_peers *)calloc(1u, sizeof *ps);
    if (ps == NULL) return -1;
    ps->set       = *set;
    ps->scores_ms = set->begun_ms;
    for (i = 0; i < OW_PEERS; i++) ps->set.name[i][OW_PEER_NAME_CAP - 1] = '\0';
    sim->peers             = ps;
    sim->mp_mode           = (uint8_t)set->mode;
    sim->local_player_slot = set->own;
    memset(sim->players, 0, sizeof sim->players);
    for (i = 0; i < OW_PEERS; i++) {
        const uint32_t looks = set->looks[i];
        const int32_t suit = OW_PEER_LOOKS_SUIT(looks);
        int32_t weapons[5], pos[3];
        int16_t ang[3];
        int unit;
        if (!set->there[i]) continue;
        for (k = 0; k < 5; k++) weapons[k] = OW_PEER_LOOKS_WEAPON(looks, k);
        ow_combat_apply_suit_loadout(sim, i, suit, OW_PEER_LOOKS_WOMAN(looks), weapons);
        unit = peers_mark(sim, peers_marks_of(ps, i), i);
        if (unit < 0) continue;
        peers_at_mark(sim, unit, pos, ang);
        ow_combat_place_player(sim, i, pos, ang, armour[suit < 6 ? suit : 5]);
        sim->players[i].combat.team = peers_side(ps, i);
    }
    peers_seed(sim);
    if (set->mode != OW_MP_MODE_TEAM_WAR && set->mode != OW_MP_MODE_CTF) ow_ai_sides_of_nobody(sim);
    peers_rules_begin(sim);
    ow_sim_sync_slot_to_local_player(sim);
    return 0;
}

int32_t ow_peers_mode_of(const ow_mis_mission *mis)
{
    return mis->multiplayer && mis->game_type >= 0 && mis->game_type <= OW_MP_MODE_CTF ? mis->game_type : OW_MP_MODE_FFA;
}

uint32_t ow_peers_rules_of(const ow_mis_mission *mis)
{
    const uint32_t is = mis->game_options;
    return (is >> 1 & 1u) << OW_PEER_RULE_COME_BACK | (is >> 2 & 1u) << OW_PEER_RULE_PICKUPS | (is & 1u) << 29 |
           (is >> 3 & 1u) << OW_PEER_RULE_RADAR | (is >> 4 & 1u) << OW_PEER_RULE_NAMES;
}

int ow_peers_alone(ow_sim *sim, int32_t mode, const char *name)
{
    ow_peers_setup set;
    int32_t suit;
    int k;
    if (sim == NULL || !sim->loaded) return -1;
    memset(&set, 0, sizeof set);
    suit           = sim->player.combat.suit_class;
    set.mode       = mode >= 0 ? mode : ow_peers_mode_of(&sim->mission);
    set.rules      = ow_peers_rules_of(&sim->mission);
    set.wings      = 1;
    set.there[0]   = 1u;
    set.spawn_seed = (sim->seed * 0x10003u) | 1u;
    set.looks[0]   = (uint32_t)(suit > 1 ? suit - 1 : 0) | (uint32_t)(sim->player.combat.gender != 0) << 4;
    for (k = 0; k < 5; k++) set.looks[0] |= ((uint32_t)sim->mission.weapons[k] & 0x1Fu) << (5 + 5 * k);
    if (set.mode == OW_MP_MODE_TEAM_WAR || set.mode == OW_MP_MODE_CTF) set.looks[0] |= 1u << 30;
    (void)snprintf(set.name[0], sizeof set.name[0], "%s", name != NULL ? name : "");
    if (ow_peers_begin(sim, &set) != 0) return -1;
    sim->peers->alone = 1;
    ow_peers_opening(sim);
    return 0;
}

void ow_peers_end(ow_sim *sim)
{
    if (sim == NULL || sim->peers == NULL) return;
    free(sim->peers->in);
    free(sim->peers->out);
    free(sim->peers);
    sim->peers = NULL;
}

/* ---- a player's state ----------------------------------------------------- */

/* The bits of the word at +0x44 (0x4668E8, 0x466AE0) */
typedef struct peer_flag {
    uint8_t bit;
    size_t  at;
} peer_flag;

#define FLAG(bit, field) {bit, offsetof(ow_body_state, field)}
static const peer_flag FLAGS[] = {
    FLAG(0, motion_female), FLAG(1, glider_active), FLAG(3, in_water), FLAG(4, posture_new), FLAG(5, any_collision),
    FLAG(7, glider_crash), FLAG(8, jet_active), FLAG(9, airborne), FLAG(10, landed_flag), FLAG(11, stop_anim_flag),
    FLAG(12, glider_flip), FLAG(13, glider_inverted), FLAG(14, glider_roll_lock), FLAG(15, glider_stalled),
    FLAG(16, walk_flag), FLAG(17, run_flag), FLAG(18, back_flag), FLAG(19, strafe_l), FLAG(20, strafe_r),
    FLAG(21, turn_l), FLAG(22, turn_r), FLAG(23, quickturn), FLAG(24, roll_l), FLAG(25, roll_r), FLAG(26, dead_init),
    FLAG(27, dead), FLAG(29, pitch_u), FLAG(30, pitch_d)
};
#define FLAG_WINGS (1u << 1)
#define FLAG_CLOAK (1u << 31)
#define PEER_CLOAK 0x12C /* 0x466AC5: for as long as he does not say otherwise */

/* 0x466D50 */
static void peers_own_state(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    const ow_sim_remote_player *rp = &sim->players[own];
    const ow_body_state *b = &rp->combat.body;
    uint8_t *st = ps->state[own];
    uint32_t flags = 0u;
    size_t i;
    int k;
    st[0] = (uint8_t)(rp->hp > 0 ? rp->hp : 0);
    st[1] = (uint8_t)rp->armor;
    st[2] = b->posture;
    put16(st + 4, own);
    put16(st + 6, b->angles[2]);
    put16(st + 8, b->vel[2]);
    put16(st + 0xA, b->glider_active ? b->angles[0] : b->vel[0]);
    put16(st + 0xC, b->glider_active ? b->angles[1] : b->vel[1]);
    put16(st + 0xE, b->ang_vel[2]);
    put16(st + 0x10, b->ang_vel[0]);
    put16(st + 0x12, b->ang_vel[1]);
    for (k = 0; k < 3; k++) {
        put32(st + 0x14 + 4 * k, rp->pos[k]);
        put32(st + 0x20 + 4 * k, b->aim[k]);
    }
    put32(st + 0x2C, b->aim_off[0]);
    put32(st + 0x30, b->aim_off[2]);
    for (i = 0u; i < sizeof FLAGS / sizeof FLAGS[0]; i++)
        if (*((const uint8_t *)b + FLAGS[i].at) != 0u) flags |= 1u << FLAGS[i].bit;
    if (rp->combat.cloak_ticks > 0) flags |= FLAG_CLOAK;
    put32(st + 0x44, (int32_t)flags);
}

uint64_t peers_now_ms(const ow_sim *sim)
{
    return (sim->peers->set.clock_us + sim->sim_time_us) / 1000u;
}

/* 0x466E94: four times a second, with what has happened since then */
static void peers_tell(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    ow_peer_message *m;
    if (ps->has_told && peers_now_ms(sim) - ps->told_ms <= PEERS_TELL_MS) return;
    ps->has_told = 1;
    ps->told_ms  = peers_now_ms(sim);
    m = peers_goes_out(ps);
    if (m == NULL) return;
    m->slot     = -1;
    m->size     = 2u + OW_PEER_STATE_SIZE + ps->news_size + 1u;
    m->bytes[0] = OW_PEER_STATE;
    m->bytes[1] = 0u;
    memcpy(m->bytes + 2, ps->state[ps->set.own], OW_PEER_STATE_SIZE);
    memcpy(m->bytes + 2 + OW_PEER_STATE_SIZE, ps->news, ps->news_size);
    m->bytes[m->size - 1u] = NEWS_END;
    ps->news_size = 0u;
}

/* Something for the others to know, with the next state (0x466F28 to 0x4672F4) */
static void peers_news(ow_peers *ps, uint8_t sort, const uint8_t *bytes, uint32_t size)
{
    if (ps->news_size + size + 3u > OW_PEER_NEWS_CAP) return;
    ps->news[ps->news_size++] = NEWS_MARK;
    ps->news[ps->news_size++] = sort;
    memcpy(ps->news + ps->news_size, bytes, size);
    ps->news_size += size;
}

/* The rest of 0x467504: what has happened there since his last state */
static void peers_news_come(ow_sim *sim, int slot, const uint8_t *p, size_t size)
{
    ow_peers *ps = sim->peers;
    size_t at = 0u;
    while (at + 1u < size && p[at] == NEWS_MARK) {
        /* 0x4674B0: 0xB and 0xC are other ways to tell of a shot, which nobody uses (0x467040) */
        static const uint8_t sizes[] = {0, 0, 0, 6, 6, 6, 6, 2, 0, 0, 0, 6, 3, 2, 2, 4, 2, 2};
        const uint8_t sort = p[at + 1u];
        const uint8_t *d = p + at + 2u;
        const uint8_t length = sort < sizeof sizes ? sizes[sort] : 0u;
        if (length == 0u || at + 2u + length > size) return;
        switch (sort) {
        case NEWS_KILL: /* 0x467855: nobody ever tells this */
            if (get16(d) < 0 || get16(d) >= OW_PEERS) break;
            if (peers_is_there(sim, get16(d))) peers_say_of(sim, 0x75Au, slot, ps->set.name[get16(d)]);
            peers_add(&ps->damage[get16(d)][slot], get32(d + 2));
            peers_add(&ps->kills[get16(d)][slot], 1);
            break;
        case NEWS_HIT:
            if (get16(d) >= 0 && get16(d) < OW_PEERS) peers_add(&ps->damage[get16(d)][slot], get32(d + 2));
            break;
        case NEWS_GOAL:
        case NEWS_GOAL + 1:
            if (get16(d) >= 0 && get16(d) < OW_PEERS) peers_add(&ps->points[get16(d)], get32(d + 2));
            break;
        case NEWS_BLOWN: /* 0x426C04 */
            ow_struct_destroy(sim, d[0]);
            break;
        case NEWS_MARINE:
            ow_ai_member_dies(sim, get16(d), get16(d + 2));
            break;
        case NEWS_TAKEN:
        case NEWS_BACK:
            if (d[0] < sim->pickup_count) sim->pickups[d[0]].active = sort == NEWS_BACK;
            break;
        default:
            break;
        }
        at += 2u + length;
    }
}

/* 0x467504 */
static void peers_state_comes(ow_sim *sim, int slot, const uint8_t *st, size_t size)
{
    ow_peers *ps = sim->peers;
    ow_sim_remote_player *rp = &sim->players[slot];
    ow_body_state *b = &rp->combat.body;
    int32_t at[3] = {0, 0, 0};
    uint32_t flags;
    size_t i;
    int k;
    for (k = 0; k < 3 && size >= OW_PEER_STATE_SIZE; k++) at[k] = get32(st + 0x14 + 4 * k);
    if (size < OW_PEER_STATE_SIZE || get16(st + 4) != slot || st[2] >= 30u || !peers_place(at)) return;
    memcpy(ps->state[slot], st, OW_PEER_STATE_SIZE);
    if (rp->hp > 0 && st[0] < 1u) ow_combat_peer_died(sim, slot);
    if (rp->hp > st[0] && (sim->picture.panel.seen >> slot & 1u) != 0u)
        ow_panel_note_hit(&sim->picture.panel, OW_HIT_ACTOR, ow_ai_player_actor(sim, slot)); /* 0x4675E0 */
    rp->hp    = st[0];
    rp->armor = st[1];
    rp->alive = rp->hp > 0;
    flags     = (uint32_t)get32(st + 0x44);
    b->angles[2] = (int16_t)get16(st + 6);
    b->vel[2]    = get16(st + 8);
    if (flags & FLAG_WINGS) {
        b->angles[0] = (int16_t)get16(st + 0xA);
        b->angles[1] = (int16_t)get16(st + 0xC);
    } else {
        b->vel[0] = get16(st + 0xA);
        b->vel[1] = get16(st + 0xC);
    }
    b->ang_vel[2] = get16(st + 0xE);
    b->ang_vel[0] = get16(st + 0x10);
    b->ang_vel[1] = get16(st + 0x12);
    for (k = 0; k < 3; k++) {
        rp->pos[k] = at[k];
        b->aim[k]  = (int16_t)get16(st + 0x20 + 4 * k);
    }
    b->aim_off[0] = get32(st + 0x2C);
    b->aim_off[2] = get32(st + 0x30);
    for (i = 0u; i < sizeof FLAGS / sizeof FLAGS[0]; i++)
        *((uint8_t *)b + FLAGS[i].at) = (uint8_t)(flags >> FLAGS[i].bit & 1u);
    rp->combat.cloak_ticks = flags & FLAG_CLOAK ? PEER_CLOAK : 0;
    if (b->posture != st[2] || b->posture_new) ow_body_motion_begin(b, st[2]);
    memcpy(ps->told[slot], st + 0x34, OW_PEER_WEAPONS);
    memcpy(ps->kind[slot], st + 0x3A, OW_PEER_WEAPONS);
    ps->aim[slot][0] = (int16_t)get16(st + 0x40);
    ps->aim[slot][1] = (int16_t)get16(st + 0x42);
    peers_news_come(sim, slot, st + OW_PEER_STATE_SIZE, size - OW_PEER_STATE_SIZE);
}

/* ---- the others' shots ---------------------------------------------------- */

/* 0x4673E0: one of each weapon in an update, until all of which he has told have left here.
 * Too many are none. */
static void peers_shots(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    int slot, k;
    for (slot = 0; slot < OW_PEERS; slot++) {
        if (slot == ps->set.own) continue;
        for (k = 0; k < OW_PEER_WEAPONS; k++) {
            const uint8_t more = (uint8_t)(ps->told[slot][k] - ps->seen[slot][k]);
            if (more >= 0x20u) {
                ps->seen[slot][k] = ps->told[slot][k];
            } else if (more > 0u) {
                ow_combat_peer_fires(sim, slot, k, ps->kind[slot][k], ps->aim[slot]);
                ps->seen[slot][k]++;
            }
        }
    }
}

void ow_peers_squeeze(ow_sim *sim, int slot, int before)
{
    int32_t *his = sim->players[slot].combat.body.squeeze, *all = sim->peers->squeeze;
    memcpy(before ? his : all, before ? all : his, sizeof sim->peers->squeeze);
}

/* ---- the player who sits here ---------------------------------------------- */

void peers_say(ow_sim *sim, uint32_t id, const char *a, const char *b, const char *c)
{
    const char *const with[3] = {a, b, c};
    const char *from = ow_pe_string_table_get(sim->res_strings, id);
    char line[OW_MIS_STR_CAP];
    size_t at = 0u;
    if (from == NULL) {
        ow_sim_push_text_resource(sim, id);
        return;
    }
    while (*from != '\0' && at + 1u < sizeof line) {
        if (*from == '%' && from[1] >= '1' && from[1] <= '3') {
            const char *s = with[from[1] - '1'];
            from += 2;
            if (*from == '!') { /* how a number is written: !i! */
                const char *end = strchr(from + 1, '!');
                if (end != NULL) from = end + 1;
            }
            while (s != NULL && *s != '\0' && at + 1u < sizeof line) line[at++] = *s++;
        } else {
            line[at++] = *from++;
        }
    }
    line[at] = '\0';
    ow_sim_push_text_message(sim, line);
}

void peers_say_of(ow_sim *sim, uint32_t id, int slot, const char *other)
{
    char number[12];
    snprintf(number, sizeof number, "%d", slot);
    peers_say(sim, id, number, sim->peers->set.name[slot], other);
}

/* 0x455BC4: he has died, and by has got the points for it. It is he who tells the others. */
static void peers_dies(ow_sim *sim, int by, int32_t points)
{
    ow_peers *ps = sim->peers;
    if (by == ps->set.own)
        peers_say_of(sim, 0x754u, by, NULL);
    else
        peers_say_of(sim, 0x75Au, ps->set.own, ps->set.name[by]);
    peers_send(ps, PEER_DIED, by, points, 0, 0);
}

void ow_peers_hurt(ow_sim *sim, int by, int32_t before, int32_t after)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    const int32_t taken = before - after > before ? before : before - after;
    /* 0x4727A2: a structure names the first of the actors, and where there are no squads that is the first
     * player. But if he dies of it that is nobody's work (0x4727F1). */
    const int blown = by == OW_HIT_BY_A_STRUCTURE;
    uint8_t d[6];
    if (blown) by = ow_ai_actor_player(sim, 0);
    if (!peers_is_there(sim, by)) return;
    if (after >= 1 || blown) {
        put16(d, by);
        put32(d + 2, taken);
        peers_news(ps, NEWS_HIT, d, sizeof d);
        peers_add(&ps->damage[by][own], taken);
        return;
    }
    peers_dies(sim, by, taken);
    peers_add(&ps->damage[by][own], taken);
    peers_add(&ps->kills[by][own], 1);
    if (ps->set.mode != OW_MP_MODE_SMEAR_CYBORG || ps->thing[OW_PEER_BALL].who != own || by == own) return;
    peers_add(&ps->points[by], 100);
    peers_say_of(sim, 0x733u, by, NULL);
}

void ow_peers_keep_view(ow_sim *sim)
{
    sim->peers->view = sim->camera.view;
}

void ow_peers_aims(ow_sim *sim, int32_t number)
{
    int16_t *aim;
    if (sim->peers == NULL) return;
    aim    = sim->peers->aim[sim->peers->set.own];
    aim[0] = number >= 0;
    if (number >= 0) aim[1] = (int16_t)number; /* 0x44F1E0 leaves it as it is */
}

void ow_peers_breaks(ow_sim *sim, int32_t structure)
{
    const uint8_t d[2] = {(uint8_t)structure, 0u};
    if (sim->peers != NULL) peers_news(sim->peers, NEWS_BLOWN, d, sizeof d);
}

void ow_peers_kills(ow_sim *sim, int32_t type, int32_t actor)
{
    uint8_t d[4];
    if (sim->peers == NULL) return;
    put16(d, type);
    put16(d + 2, actor);
    peers_news(sim->peers, NEWS_MARINE, d, sizeof d);
}

void ow_peers_takes(ow_sim *sim, int32_t pickup)
{
    const uint8_t d[2] = {(uint8_t)pickup, 0u};
    if (sim->peers != NULL) peers_news(sim->peers, NEWS_TAKEN, d, sizeof d);
}

void ow_peers_pickups(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    uint8_t d[2] = {0u, 0u};
    ow_sim_pickup *pk;
    if (!ow_peers_rule(sim, OW_PEER_RULE_PICKUPS) || sim->pickup_count == 0u || ps->set.own != ps->set.host) return;
    ps->pickup_ticks += sim->clock.dt_ticks;
    if (ps->pickup_ticks < 1200) return;
    ps->pickup_ticks = 0;
    d[0] = (uint8_t)(ow_sim_next_rand(sim) % sim->pickup_count);
    pk = &sim->pickups[d[0]];
    if (pk->active) { /* that one is there, and half the time is up already */
        ps->pickup_ticks = 600;
        return;
    }
    pk->active = 1;
    pk->hidden = 0;
    peers_news(ps, NEWS_BACK, d, sizeof d);
}

void ow_peers_fires(ow_sim *sim, int mount, int32_t weapon)
{
    ow_peers *ps = sim->peers;
    uint8_t *st;
    if (ps == NULL || mount < 0 || mount >= OW_PEER_WEAPONS) return;
    st = ps->state[ps->set.own];
    st[0x34 + mount] = ++ps->seen[ps->set.own][mount];
    st[0x3A + mount] = (uint8_t)weapon;
    put16(st + 0x40, ps->aim[ps->set.own][0]);
    put16(st + 0x42, ps->aim[ps->set.own][1]);
}

void ow_peers_lost(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    peers_dies(sim, ps->set.own, 0);
    peers_add(&ps->kills[ps->set.own][ps->set.own], 1);
}

void ow_peers_down(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    if (ow_peers_rule(sim, OW_PEER_RULE_COME_BACK)) {
        ps->waits   = 1;
        ps->down_ms = peers_now_ms(sim);
    } else {
        ow_sim_ends(sim, OW_MISSION_PLAYER_DEAD, 0); /* 0x470DB3 */
    }
}

/* 0x46E5C8: one of the ten marks of his side, and the next one as long as somebody else is near */
static int peers_start_point(ow_sim *sim, int slot)
{
    const int32_t side = peers_marks_of(sim->peers, slot);
    int32_t k = (int32_t)(ow_sim_next_rand(sim) % 10u);
    int tries, i, unit = -1;
    for (tries = 0; tries < 10; tries++) {
        int taken = 0;
        unit = peers_mark(sim, side, k);
        for (i = 0; i < OW_PEERS && unit >= 0; i++)
            if (i != slot && sim->players[i].active &&
                ow_proj_dist_approx(sim->mission.units[unit].world_pos, sim->players[i].pos) < 0x3C0)
                taken = 1;
        if (!taken) break;
        k = k < 9 ? k + 1 : 0;
    }
    return unit;
}

void ow_peers_comes_back(ow_sim *sim, int any_key)
{
    static const int32_t armour[6] = {20, 25, 40, 35, 20, 35}; /* 0x47384C */
    ow_peers *ps = sim->peers;
    const int own = ps->set.own;
    const int32_t suit = sim->players[own].combat.suit_class;
    int32_t weapons[5], pos[3];
    int16_t ang[3];
    int k, unit;
    if (!ps->waits || !any_key || peers_now_ms(sim) - ps->down_ms <= 2000u) return;
    ps->waits      = 0;
    ps->hunts[own] = -1;
    peers_seed(sim);
    unit = peers_start_point(sim, own);
    if (unit < 0) return;
    for (k = 0; k < 5; k++) weapons[k] = OW_PEER_LOOKS_WEAPON(ps->set.looks[own], k);
    peers_at_mark(sim, unit, pos, ang);
    ow_combat_revive_player(sim, own, weapons, pos, ang, armour[suit]);
    sim->camera.view = ps->view;
}

/* The clock of the countdown (0xA03900), which stands still without one */
static int32_t peers_clock(const ow_sim *sim)
{
    return sim->countdown_active ? (int32_t)(sim->peers->limit_us - sim->countdown_remaining_us) : 0;
}

#define PEER_BOARD_SIZE 0x49u /* he sends 0x48 bytes and one that says nothing */

/* 0x4573A8: every five seconds what he has got, and from the host how long the mission has taken */
static void peers_scores(ow_sim *sim)
{
    ow_peers *ps = sim->peers;
    const int own = ps->set.own, host = own == ps->set.host;
    ow_peer_message *m;
    int i;
    if (peers_now_ms(sim) - ps->scores_ms <= 5000u) return;
    ps->scores_ms = peers_now_ms(sim);
    ps->scores_sent++;
    m = peers_send(ps, PEER_SCORES, ps->scores_sent, host, host ? peers_clock(sim) : 0, 0);
    if (m == NULL) return;
    memset(m->bytes + m->size, 0, PEER_BOARD_SIZE);
    m->bytes[m->size] = (uint8_t)own;
    put32(m->bytes + m->size + 4, ps->points[own]);
    for (i = 0; i < OW_PEERS; i++) {
        put32(m->bytes + m->size + 8 + 4 * i, ps->damage[i][own]);
        put32(m->bytes + m->size + 0x28 + 4 * i, ps->kills[i][own]);
    }
    m->size += PEER_BOARD_SIZE;
}

/* ---- the events ----------------------------------------------------------- */

/* 0x457DF0. Whatever is not here has to do with the rooms before a game, or with talking. */
static void peers_event_comes(ow_sim *sim, int slot, uint8_t sort, const uint8_t *d, size_t size)
{
    ow_peers *ps = sim->peers;
    ow_peer_message *m;
    int32_t v[4] = {0, 0, 0, 0};
    size_t k;
    for (k = 0u; k < 4u && 4u * k + 4u <= size; k++) v[k] = get32(d + 4u * k);
    switch (sort) {
    case PEER_SCORES: /* 0x459517 */
        if (size < 16u + PEER_BOARD_SIZE - 1u) break;
        m = peers_send(ps, PEER_HEARD, ps->set.own, v[0], 0, 0);
        if (m != NULL) m->slot = slot;
        if (v[1] == 1) sim->countdown_remaining_us = ps->limit_us - v[2];
        ps->points[slot] = get32(d + 16 + 4);
        for (k = 0u; k < OW_PEERS; k++) {
            ps->damage[k][slot] = get32(d + 16 + 8 + 4u * k);
            ps->kills[k][slot]  = get32(d + 16 + 0x28 + 4u * k);
        }
        break;
    case PEER_HEARD: /* 0x459331 */
        if (v[1] == ps->scores_sent && peers_is_there(sim, v[0]))
            ps->latency_ms[v[0]] = (int32_t)(peers_now_ms(sim) - ps->scores_ms);
        break;
    default:
        peers_rules_event(sim, slot, sort, v);
        break;
    }
}

/* 0x457B6C: he has left the game. What he has carried falls where he is, on every machine that hears of it. */
static void peers_gone(ow_sim *sim, int slot)
{
    sim->players[slot].active = 0;
    sim->pilot_shown[slot] = 0u; /* and his shadow goes with him (+0x140) */
    peers_say_of(sim, 0x758u, slot, NULL);
    peers_rules_gone(sim, slot);
    sim->peers->gone[slot] = 1u;
}

/* ---- an update ------------------------------------------------------------ */

void ow_peers_before(ow_sim *sim)
{
    if (sim == NULL || sim->peers == NULL) return;
    sim->picture.panel.yaw = sim->players[sim->peers->set.own].combat.body.angles[2]; /* 0x47AA78 */
    peers_scores(sim);
    peers_rules_watch(sim);
}

void ow_peers_step(ow_sim *sim)
{
    ow_peers *ps = sim != NULL ? sim->peers : NULL;
    uint32_t i;
    if (ps == NULL) return;
    peers_own_state(sim);
    for (i = 0u; i < ps->in_count; i++) {
        const ow_peer_message *m = &ps->in[i];
        if (ps->gone[m->slot]) continue;
        if (m->bytes[0] == OW_PEER_GONE)
            peers_gone(sim, m->slot);
        else if (m->bytes[0] == OW_PEER_HOST)
            ps->set.host = m->slot;
        else if (m->bytes[0] == OW_PEER_STATE)
            peers_state_comes(sim, m->slot, m->bytes + 2, m->size - 2u);
        else if (m->bytes[0] == OW_PEER_EVENT)
            peers_event_comes(sim, m->slot, m->bytes[1], m->bytes + 2, m->size - 2u);
    }
    ps->in_count   = 0u;
    sim->shot_left = 0; /* the calls of Windows that read them have gone over what the shots have left */
    peers_shots(sim);
    peers_tell(sim);
    peers_rules_step(sim);
}

/* ---- for a recording ------------------------------------------------------ */

size_t ow_peers_text(const ow_sim *sim, char what, char *out, size_t cap)
{
    const ow_peers *ps = sim != NULL ? sim->peers : NULL;
    size_t at = 0u;
    int i, j, k, n;
    if (ps == NULL || out == NULL || cap == 0u) return 0u;
    out[0] = '\0';
#define PUT(...)                                                    \
    do {                                                            \
        n = snprintf(out + at, cap - at, __VA_ARGS__);              \
        if (n < 0 || (size_t)n >= cap - at) return 0u;              \
        at += (size_t)n;                                            \
    } while (0)
    if (what == 'q') {
        for (i = 0; i < OW_PEERS; i++) {
            const ow_sim_remote_player *rp = &sim->players[i];
            const ow_body_state *b = &rp->combat.body;
            if (i == ps->set.own || !rp->active) continue;
            PUT("%s%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,0x%x", at ? ";" : "", i, (int)rp->pos[0], (int)rp->pos[1],
                (int)rp->pos[2], b->angles[0], b->angles[1], b->angles[2], (int)b->vel[0], (int)b->vel[1], (int)b->vel[2],
                (int)rp->hp, (int)rp->armor, b->posture, (unsigned)get32(ps->state[i] + 0x44));
        }
    } else if (what == 'b') {
        for (k = 0; k < 2; k++) {
            const int32_t (*t)[OW_PEERS] = k ? ps->damage : ps->kills;
            for (i = 0; i < OW_PEERS; i++)
                for (j = 0; j < OW_PEERS; j++)
                    if (t[i][j]) PUT("%s%c%d%d:%d", at ? "," : "", k ? 's' : 'k', i, j, (int)t[i][j]);
        }
        for (i = 0; i < OW_PEERS; i++)
            if (ps->points[i]) PUT("%sp%d:%d", at ? "," : "", i, (int)ps->points[i]);
    } else {
        PUT("%d,%d,%d", (int)ps->thing[OW_PEER_BLUE].who, (int)ps->thing[OW_PEER_RED].who, (int)ps->thing[OW_PEER_BALL].who);
        for (i = 0; i < ps->thing_count; i++) {
            const ow_peer_thing *t = &ps->thing[ps->things[i]];
            PUT(";%d%d,%d,%d,%d,%d,%d,%d,%d", t->shown, t->solid, (int)t->falls, (int)t->at[0], (int)t->at[1], (int)t->at[2],
                t->ang[0], t->ang[1], t->ang[2]);
        }
    }
    if (at == 0u) PUT("-");
#undef PUT
    return at;
}
