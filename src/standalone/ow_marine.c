/* ow_marine.c - the marines (see the header). */
#include "ow_marine.h"

#include "ow_ai.h"
#include "ow_body_core.h"
#include "ow_collide.h"
#include "ow_combat.h"
#include "ow_proj_core.h"
#include "ow_unit_actors.h"

#include <stdio.h>
#include <string.h>

#define NO_GROUND  (-320000)
#define EYE        96         /* +0x23C, and his height above the ground, +0x154 */
#define SWEEP      113        /* 0x71: one step of the search for a detour */
#define CLIPS      30
#define CLIP_REST  0
#define CLIP_STOP  10
#define CLIP_GLIDE 13
#define CLIP_WAIT  21         /* the first of the idle gestures */

/* One marine's update. */
typedef struct marine_ctx {
    ow_unit_actors   *ua;
    ow_ua_squad      *sq;
    ow_ua_member     *mb;
    ow_marine        *m;
    ow_marine_common *common;
    ow_hy_world      *w;
    ow_hy_ground_fn   ground;
    void             *user;
    uint32_t         *seed;
    int32_t           dt;
    int               turned; /* what the world's turned() said at the beginning */
} marine_ctx;

static const int32_t ZERO3[3] = {0, 0, 0};

static int32_t mr_add(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static int32_t mr_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t mr_mul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }
static int32_t mr_abs(int32_t a) { return a < 0 ? mr_sub(0, a) : a; }
static int32_t mr_past(int32_t t, int32_t dt) { t = mr_sub(t, dt); return t > 0 ? t : 0; }
static void    mr_copy(int32_t to[3], const int32_t from[3]) { memcpy(to, from, 3 * sizeof *to); }

/* A sum that stays within one turn, as the actors keep their yaw */
static int16_t mr_turned(int32_t yaw)
{
    int16_t a = (int16_t)(uint16_t)(uint32_t)yaw;
    if (a < -2048) a = (int16_t)(a + 4096);
    if (a > 2048) a = (int16_t)(a - 4096);
    return a;
}

static int32_t mr_limit(int32_t x, int32_t max)
{
    return x < -max ? -max : x > max ? max : x;
}

int ow_marine_type(int32_t type)
{
    return type >= 100 && type <= 450 && type % 50 == 0;
}

int32_t ow_marine_mate_type(int32_t suit, int32_t id)
{
    const int woman = id == 2 || id == 4;
    if (suit >= 4)
        return 400;
    return (suit < 2 ? 100 : suit * 100) + 50 * woman;
}

/* ---- the lines ------------------------------------------------------------ */

void ow_actor_noise_add(ow_marine_common *c, int32_t id, const int32_t pos[3], int32_t burst)
{
    ow_actor_noise *n = &c->noise[c->noises++ % OW_ACTOR_NOISES];
    memset(n, 0, sizeof *n);
    n->id = id;
    n->burst = burst;
    n->who = -1;
    if (pos != NULL)
        mr_copy(n->pos, pos);
}

void ow_actor_voice(ow_marine_common *c, ow_hy_voice voice, int32_t id, int32_t who, const int32_t pos[3])
{
    ow_actor_noise *n = &c->noise[c->noises % OW_ACTOR_NOISES];
    ow_actor_noise_add(c, id, pos, 0);
    n->voice = voice;
    n->who = voice == OW_HY_THERE ? -1 : who;
}

int ow_marine_line_show(int32_t id, char file[OW_MARINE_LINE_FILE], int32_t strings[3])
{
    static const char *const speakers[10] = {"pap", "hur", "sno", "bub", "dia", "tou", "sil", "hig", "coo", "coo"};
    static const char *const lines[OW_MARINE_LINE_NONE] = { /* 0x4A1E6C */
        "rpf", "iua", "iah", "ihb", "iai", "iad", "ide", "iat", "ead", "rtf",
        "hmp", "iar", "hmf", "ptf", "ric", "dtd", "cst", "ff", "grnt"
    };
    static const char *const his[OW_MARINE_LINE_NONE] = { /* 0x4A2480, 0x4A24CC */
        "idle", "ma", "mf", "res", "die", "bc", "bc", "at", "ee", "rf",
        "hp", "fb", "cf", "fw", "bc", "bc", "bc", "bc", "grnt"
    };
    const int32_t speaker = (id - OW_MARINE_LINES) / 1000, line = (id - OW_MARINE_LINES) % 1000 / 10;
    file[0] = '\0';
    if (id < OW_MARINE_LINES || speaker > OW_MARINE_PLAYER + 1 || line >= OW_MARINE_LINE_NONE)
        return 0;
    if (speaker >= OW_MARINE_PLAYER) {
        snprintf(file, OW_MARINE_LINE_FILE, "voices/%s%s%d.wav", speaker == OW_MARINE_PLAYER ? "judd/jud" : "jet/jet",
                 his[line], (int)(id % 10) + 1);
        return 0;
    }
    if (line == OW_MARINE_LINE_LAST)
        snprintf(file, OW_MARINE_LINE_FILE, "voices/teammate/%s%s.wav", speakers[speaker], lines[line]);
    else
        snprintf(file, OW_MARINE_LINE_FILE, "voices/teammate/%s%s%d.wav", speakers[speaker], lines[line],
                 (int)(id % 10) + 1);
    strings[0] = 210 + speaker;
    strings[1] = 185;
    strings[2] = id;
    return line != OW_MARINE_LINE_LAST && line != OW_MARINE_LINE_SHOOK;
}

int ow_marine_say(ow_marine_common *c, int32_t source, int32_t speaker, int32_t line, int32_t variant)
{
    ow_marine_voice *v = &c->voice;
    if (v->line != OW_MARINE_LINE_NONE && speaker <= 9) {
        const int wound = line >= 1 && line <= 4;
        if (v->elapsed < 60 && v->speaker == speaker && line != 4)
            return 0;
        if (v->elapsed < 60 && line == OW_MARINE_LINE_LAST)
            return 0;
        if (line == v->line && line != OW_MARINE_LINE_WARNING) {
            if (v->speaker == speaker)
                return 0;
            if (!wound && line != OW_MARINE_LINE_SHOOK && v->speaker < 10)
                return 0;
        }
        if (line == 0xE && ((v->line >= 1 && v->line <= 4) || v->line == 6 || v->line == OW_MARINE_LINE_SHOOK))
            return 0;
    }
    v->speaker = speaker;
    v->source = source;
    v->line = line;
    v->variant = variant;
    v->elapsed = 0;
    ow_actor_noise_add(c, OW_MARINE_LINES + 1000 * speaker + 10 * line + variant, NULL, 0);
    return 1;
}

void ow_marine_voice_tick(ow_marine_voice *v, int32_t dt)
{
    v->elapsed = mr_add(v->elapsed, dt);
    if (v->elapsed >= 700) {
        v->line = OW_MARINE_LINE_NONE;
        v->speaker = -1;
        v->elapsed = 700;
    }
}

static int32_t marine_id(const ow_marine_common *common, const ow_marine *m)
{
    return m->number >= 0 && m->number < 5 ? common->mates[m->number] : 0;
}

/* 0x4A2B30: a line in one of its three wordings */
static void marine_voice(ow_marine_common *common, int32_t source, int32_t speaker, int32_t line, uint32_t *seed)
{
    const int32_t r = ow_unit_rand(seed) % 9;
    int32_t variant = r < 4 ? 0 : r < 7 ? 1 : 2;
    if (source > 9)
        variant = ow_unit_rand(seed) % 3;
    (void)ow_marine_say(common, source, speaker, line, variant);
}

static void marine_remark(ow_marine_common *common, const ow_marine *m, int32_t line, uint32_t *seed)
{
    marine_voice(common, m->number, marine_id(common, m), line, seed);
}

/* 0x41494C: the place of the first of the player's squad who lives in the list
 * of actors, or -1 */
static int32_t marine_first_mate(const ow_unit_actors *ua, const ow_marine **mate)
{
    uint32_t s;
    int32_t m;
    for (s = 0; s < ua->squad_count; s++)
        for (m = 0; ua->squads[s].escort && m < ua->squads[s].members && m < OW_UA_MAX_MEMBERS; m++)
            if (ua->squads[s].m[m].marine.hp > 0) {
                *mate = &ua->squads[s].m[m].marine;
                return ua->squads[s].first_actor + m;
            }
    return -1;
}

int ow_marine_command(ow_unit_actors *ua, int32_t command, int32_t unit, int32_t player_unit, int woman,
                      ow_hy_order_view *order, int *cease_fire, uint32_t *seed)
{
    const ow_marine *mate = NULL;
    const int32_t index = marine_first_mate(ua, &mate);
    int32_t line;
    if (index < 0)
        return 0;
    switch (command) {
    case OW_ORD_ATTACK:
        if (unit < 0)
            return 0;
        line = OW_MARINE_LINE_ATTACK;
        break;
    case OW_ORD_HUNT:   line = OW_MARINE_LINE_HUNT; break;
    case OW_ORD_ESCORT: line = OW_MARINE_LINE_REJOIN; break;
    case OW_ORD_HOLD:   line = OW_MARINE_LINE_HOLD; break;
    case OW_ORD_FLEE:   line = OW_MARINE_LINE_WITHDRAW; break;
    case OW_SQUAD_FIRE:
        *cease_fire = !*cease_fire;
        line = *cease_fire ? OW_MARINE_LINE_CEASE : OW_MARINE_LINE_FIRE;
        break;
    default:
        return 0;
    }
    if (command == OW_ORD_ATTACK || command == OW_ORD_HUNT)
        *cease_fire = 0;
    if (command != OW_SQUAD_FIRE) {
        const int about = command == OW_ORD_ATTACK || command == OW_ORD_ESCORT;
        order->command = (uint8_t)command;
        order->target = about ? 0 : 5;
        order->len = (uint8_t)about;
        if (about)
            order->nav[0] = (uint8_t)(command == OW_ORD_ATTACK ? unit : player_unit);
    }
    marine_voice(&ua->marines, 0, OW_MARINE_PLAYER + (woman != 0), line, seed);
    marine_voice(&ua->marines, index, marine_id(&ua->marines, mate), line, seed);
    return 1;
}

/* ---- setup ---------------------------------------------------------------- */

void ow_marine_common_init(ow_marine_common *c, const int32_t mates[3])
{
    int i;
    memset(c, 0, sizeof *c);
    c->turn_ticks = 30;
    for (i = 0; i < 3; i++)
        c->mates[i] = mates ? mates[i] : -1;
    c->voice.line = OW_MARINE_LINE_NONE;
    c->voice.speaker = c->voice.source = -1;
    c->voice.elapsed = 700;
}

void ow_marine_loadout(int32_t type, const int32_t picks[3], int32_t weapons[OW_MARINE_GUNS])
{
    weapons[0] = OW_WEAP_PULSE_RIFLE;
    weapons[1] = OW_WEAP_AUTO_RIFLE;
    weapons[2] = weapons[3] = -1;
    if (type < 200 || picks == NULL)
        return;
    weapons[1] = picks[0];
    if (type < 300) {
        weapons[picks[1] == OW_WEAP_GUIDED_MISSILE ? 2 : 3] = picks[1];
        return;
    }
    if (picks[1] == OW_WEAP_GUIDED_MISSILE)
        weapons[2] = picks[1];
    weapons[3] = picks[2]; /* in place of the swarm missiles he may have got */
}

void ow_marine_init(ow_marine *m, int32_t type, const int32_t pos[3], int glider,
                    const int32_t weapons[OW_MARINE_GUNS])
{
    int i;
    memset(m, 0, sizeof *m);
    m->hp = 50;
    m->female = type / 50 & 1;
    mr_copy(m->move, pos);
    mr_copy(m->hold_pos, pos);
    m->sweep = m->offset = SWEEP;
    m->divisor = 1;
    m->mark.actor = -1;
    m->mode = glider ? OW_MARINE_GLIDE : OW_MARINE_WALK;
    m->glide_rate[0] = glider ? 48 : 32;
    m->glide_rate[1] = glider ? 9 : 16;
    m->clip = 0xFFu;
    m->unhurt = 900;
    for (i = 0; i < OW_MARINE_GUNS; i++) {
        const ow_weapon_spec *gun = ow_weapon_get(weapons[i]);
        m->gun[i].weapon = gun ? weapons[i] : -1;
        m->gun[i].ammo = gun ? gun->max_ammo : 0;
    }
}

/* ---- the order (0x49F644) ------------------------------------------------- */

/* Where somebody is, dead or alive */
static int marine_actor_pos(const marine_ctx *c, int32_t actor, int32_t out[3])
{
    if (actor > 0 && actor == c->w->player_actor && c->w->player_pos != NULL) {
        mr_copy(out, c->w->player_pos);
        return 1;
    }
    return ow_ua_actor_pos(c->ua, actor, out);
}

/* The place that +0x158 points at; 0 when it points nowhere */
static int marine_marked(const marine_ctx *c, int32_t out[3])
{
    const ow_marine_mark *k = &c->m->mark;
    if (!k->set)
        return 0;
    if (k->actor < 0 || !marine_actor_pos(c, k->actor, out))
        mr_copy(out, k->pos);
    return 1;
}

static void marine_mark(ow_marine *m, const int32_t *pos, int32_t actor)
{
    m->mark.set = pos != NULL;
    m->mark.actor = actor;
    if (pos != NULL)
        mr_copy(m->mark.pos, pos);
}

/* 0x49F44C */
static void marine_hold(marine_ctx *c)
{
    ow_marine *m = c->m;
    if (!m->hold) {
        m->hold = 1;
        mr_copy(m->hold_pos, c->mb->hy.pos);
    }
    mr_copy(m->goal, m->hold_pos);
}

static void marine_go(marine_ctx *c, const int32_t pos[3])
{
    mr_copy(c->m->goal, pos);
    c->m->hold = 0;
}

/* nav_point_get (0x4843A8) of the order's nav point i */
static const int32_t *marine_nav(const marine_ctx *c, int32_t i)
{
    const ow_hy_order_view *o = &c->w->order;
    if (i < 0 || i >= (int32_t)sizeof o->nav || c->w->nav_pos == NULL || o->nav[i] >= c->w->nav_count)
        return NULL;
    return c->w->nav_pos[o->nav[i]];
}

static void marine_go_nav(marine_ctx *c, int32_t i)
{
    const int32_t *nav = marine_nav(c, i);
    if (nav != NULL)
        marine_go(c, nav);
}

/* The unit, or the point of the route, that an order is about: Attack,
 * Defend and Hide Behind find it alike. An area, a model or a unit with
 * nobody left is nowhere. *actor: whose place it is, or -1. */
static const int32_t *marine_subject(const marine_ctx *c, int32_t *actor)
{
    const ow_hy_world *w = c->w;
    *actor = -1;
    if (w->order.target == 2u)
        return marine_nav(c, w->squad_step);
    if (w->order.target != 0u)
        return NULL;
    if (w->order_unit_is_player) {
        *actor = w->player_actor;
        return w->player_pos;
    }
    return w->order_unit_pos;
}

/* from + 1600 units towards to, or on from it: the other side of what he
 * defends, or of what he hides behind */
static void marine_beside(const int32_t from[3], const int32_t to[3], const int32_t base[3], int32_t out[3])
{
    int32_t d[3], n[3];
    int k;
    for (k = 0; k < 3; k++)
        d[k] = mr_sub(to[k], from[k]);
    ow_hy_vec3_normalize(d, n);
    for (k = 0; k < 3; k++)
        out[k] = mr_add(base[k], mr_mul(n[k], 1600) / 4096);
}

/* The squad has nothing to do its order to: the player's comes back to
 * him (0x486364), any other stays where it is. */
static int marine_nowhere(marine_ctx *c)
{
    if (c->sq->escort) {
        c->w->regroup = 1;
        return 1;
    }
    marine_hold(c);
    c->m->blind = 1;
    return 0;
}

static void marine_order(marine_ctx *c)
{
    ow_marine *m = c->m;
    ow_marine_common *common = c->common;
    const ow_ua_squad *sq = c->sq;
    ow_hy_world *w = c->w;
    const int32_t *pos = c->mb->hy.pos, *place;
    int32_t at[3], goal[3], actor;

    switch (w->order.command) {
    case 0: /* Patrol & Evade */
        m->blind = 1;
        marine_go_nav(c, w->squad_step);
        break;
    case 1: /* Patrol & Defend: one after the other stops and fires */
        m->blind = 1;
        marine_go_nav(c, w->squad_step);
        if (!m->mark.set)
            break;
        if (common->turn == c->mb->rank || (w->arrived >> (c->mb - sq->m) & 1u) != 0u) {
            if (m->mode != OW_MARINE_GLIDE)
                marine_hold(c);
            m->blind = 0;
        }
        if (--common->turn_ticks <= 0) {
            common->turn = sq->living > 0 ? (common->turn + 1) % sq->living : 0;
            common->turn_ticks = ow_unit_rand(c->seed) % 30 + 45;
        }
        if (sq->living == 1 || m->mode == OW_MARINE_GLIDE)
            common->turn = sq->living + 1;
        break;
    case 2: /* Search & Destroy */
        m->blind = 0;
        marine_go_nav(c, w->squad_step);
        break;
    case 3: /* Attack */
        if (w->order.target <= 2u) {
            place = marine_subject(c, &actor);
            marine_mark(m, place, actor);
        }
        if (!marine_marked(c, at)) {
            if (sq->escort && m->hp >= 1) {
                marine_remark(common, m, OW_MARINE_LINE_NO_TARGET, c->seed);
                w->regroup = 1;
                break;
            }
            marine_hold(c);
            m->blind = 1;
            break;
        }
        if (ow_proj_dist_approx(at, pos) < 960)
            marine_hold(c);
        else
            marine_go(c, at);
        m->blind = 0;
        break;
    case 4: /* Defend */
        place = marine_subject(c, &actor);
        if (place == NULL) {
            (void)marine_nowhere(c);
        } else if (marine_marked(c, at)) {
            marine_beside(place, at, place, goal);
            marine_go(c, goal);
            m->blind = 0;
        } else {
            marine_hold(c);
            m->blind = 1;
        }
        break;
    case 5: /* Hold */
        if (w->order.target == 2u)
            marine_go_nav(c, 0);
        else
            marine_hold(c);
        m->blind = 0;
        break;
    case 6: /* Freeze */
    case 7: /* Exit Db */
        marine_hold(c);
        m->blind = 1;
        break;
    case 8: /* Hide Behind */
        place = marine_subject(c, &actor);
        if (place == NULL) {
            (void)marine_nowhere(c);
        } else if (marine_marked(c, at)) {
            marine_beside(at, place, place, goal);
            marine_go(c, goal);
        } else {
            marine_hold(c);
        }
        m->blind = 1;
        break;
    case 9: /* Escort */
        if (sq->escort) {
            /* 0x49F378: his place in the formation behind the player, who
             * has the first. Only x and y are turned with him. */
            if (w->player_pos != NULL && w->player_mat != NULL) {
                ow_ua_formation_world(sq->formation, c->mb->rank + 1, 640, w->player_mat, goal);
                goal[0] = mr_add(goal[0], w->player_pos[0]);
                goal[1] = mr_add(goal[1], w->player_pos[1]);
                goal[2] = w->player_pos[2];
                mr_copy(m->goal, goal);
            }
        } else if (w->order_unit_pos != NULL) {
            mr_copy(m->goal, w->order_unit_pos);
        }
        m->hold = 0;
        m->blind = 0;
        break;
    case 10: /* Fire On */
        marine_hold(c);
        marine_mark(m, marine_nav(c, 0), -1);
        m->blind = 0;
        break;
    case 11: /* Hunt */
    case 12: /* Flee */
        if (sq->target_kind == 1u && marine_actor_pos(c, sq->target_index, at)) {
            marine_mark(m, at, sq->target_index);
            if (w->order.command == 12u) {
                int32_t d[3], n[3];
                int k;
                for (k = 0; k < 3; k++)
                    d[k] = mr_sub(pos[k], at[k]);
                ow_hy_vec3_normalize(d, n); /* a step of 4095 units */
                goal[0] = mr_add(pos[0], n[0]);
                goal[1] = mr_add(pos[1], n[1]);
                goal[2] = pos[2];
                marine_go(c, goal);
            } else if (ow_proj_dist_approx(at, pos) < 960) {
                marine_hold(c);
            } else {
                marine_go(c, at);
            }
            m->blind = w->order.command == 12u;
        } else {
            marine_mark(m, NULL, -1);
            if (marine_nowhere(c) && w->order.command == 12u)
                m->blind = 1;
        }
        break;
    default:
        break;
    }
}

/* ---- the way there -------------------------------------------------------- */

/* 0x4A08B0: whoever walks needs ground 320 units along the way or, if
 * there is none, at the end of it. */
static int marine_can_walk(const marine_ctx *c, const int32_t to[3])
{
    ow_hy_ground g;
    int32_t probe[3];
    if (c->m->mode != OW_MARINE_WALK)
        return 1;
    ow_hy_point_along(c->mb->hy.pos, to, 320.0f, probe);
    c->ground(c->user, probe, 5, 30, &g);
    if (g.z == NO_GROUND)
        c->ground(c->user, to, 0, 100, &g);
    return g.z != NO_GROUND;
}

static int marine_blocked(const marine_ctx *c, const int32_t from[3], const int32_t to[3])
{
    int id;
    return c->w->ray_hit != NULL && c->w->ray_hit(c->w->ray_user, from, to, &id) != 0;
}

static void marine_new_search(ow_marine *m, int detour)
{
    m->sweep = m->offset = SWEEP;
    m->divisor = 1;
    m->detour = detour;
}

/* 0x4A05E8: straight on where he can, else to the end of the detour he has
 * found, else he tries one more direction (0x4A04B8) and stands still. */
static void marine_route(marine_ctx *c)
{
    ow_marine *m = c->m;
    int32_t *p = c->mb->hy.pos;
    const int32_t from[3] = {p[0], p[1], mr_add(p[2], EYE)};
    int32_t mat[9], ahead[3] = {0, 0, 0}, alt[3];
    int16_t ang[3];
    int k, blocked;
    if (!marine_blocked(c, from, m->goal) && marine_can_walk(c, m->goal)) {
        marine_new_search(m, 0);
        mr_copy(m->move, m->goal);
        return;
    }
    if (m->detour && marine_can_walk(c, m->move) && ow_proj_dist_approx(m->move, p) >= 160) {
        m->hold = 0;
        return;
    }
    ow_hy_look_angles(p, m->goal, ang);
    ang[0] = (int16_t)(ang[0] - (m->sweep - mr_abs(m->offset)));
    ang[2] = (int16_t)(ang[2] + m->offset);
    ow_col_angles_to_matrix(ang, mat);
    ahead[1] = ow_proj_dist_approx(p, m->goal) / m->divisor;
    if (ahead[1] == 0)
        for (k = 0; k < 3; k++)
            p[k] = mr_add(p[k], m->goal[k]) / 2;
    ow_col_mat3_mul_vec_t(mat, ahead, alt);
    for (k = 0; k < 3; k++)
        alt[k] = mr_add(alt[k], p[k]);
    blocked = marine_blocked(c, from, alt);
    marine_hold(c);
    if (!blocked && marine_can_walk(c, alt)) {
        mr_copy(m->move, alt);
        marine_new_search(m, 1);
        m->hold = 0;
        return;
    }
    m->velocity[0] = m->velocity[1] = 0;
    m->offset -= SWEEP;
    if (m->offset < -m->sweep) {
        m->sweep += SWEEP;
        if (m->sweep >= 1024) {
            m->sweep = SWEEP;
            m->divisor = m->divisor < 0x40000000 ? m->divisor * 2 : m->divisor;
        }
        m->offset = m->sweep;
    }
    m->detour = 0;
}

/* 0x4A09A4 */
static void marine_facing(marine_ctx *c)
{
    ow_marine *m = c->m;
    const ow_hy_actor *a = &c->mb->hy;
    int32_t at[3];
    if (!m->blind && marine_marked(c, at))
        ow_hy_look_angles(a->pos, at, m->look);
    else if (ow_proj_dist_approx(a->pos, m->move) > 320)
        ow_hy_look_angles(a->pos, m->move, m->look);
    else
        memcpy(m->look, a->ang, sizeof m->look);
}

/* 0x4A0A2C: away from those nearer than 160 units. It looks at as many
 * members as live, from the first on, whoever of them has died. */
static void marine_separate(marine_ctx *c)
{
    const ow_ua_squad *sq = c->sq;
    const int32_t *p = c->mb->hy.pos;
    int32_t sum[3] = {0, 0, 0};
    int i, k;
    for (i = 0; i < sq->living && i < OW_UA_MAX_MEMBERS; i++) {
        const int32_t *other = sq->m[i].hy.pos;
        int32_t d;
        if (i == c->mb->rank)
            continue;
        d = ow_proj_dist_approx(p, other);
        if (d >= 160)
            continue;
        for (k = 0; k < 3; k++)
            sum[k] = mr_add(sum[k], mr_mul(mr_sub(p[k], other[k]), 160 - d));
    }
    if (sum[0] || sum[1] || sum[2])
        for (k = 0; k < 3; k++)
            c->m->move[k] = mr_add(p[k], sum[k]);
}

/* ---- the actor's tick (0x453C1C) ------------------------------------------ */

/* 0x453CAB: below the world's floor he dies, or stands on it. The dead do
 * the latter too. */
static int marine_falls(marine_ctx *c)
{
    const ow_mis_bound *bottom = c->w->bottom;
    ow_hy_actor *a = &c->mb->hy;
    int32_t z;
    if (c->w->stands != NULL)
        c->w->stands(c->w->ray_user, a->model.pos);
    if (bottom == NULL)
        return 0;
    z = mr_mul(bottom->value, 32);
    if (a->pos[2] >= z)
        return 0;
    if (bottom->type != 2u) {
        a->pos[2] = a->model.pos[2] = z;
        return 0;
    }
    return c->m->hp >= 1;
}

/* What the sight (0x49EA18) leaves on the stack decides how marine_steer
 * divides a step that is shorter than its limit. */
typedef enum marine_sight_result {
    SIGHT_NOBODY, SIGHT_HIDDEN, SIGHT_CLEAR
} marine_sight_result;

static marine_sight_result marine_sight(marine_ctx *c)
{
    const int32_t *p = c->mb->hy.pos;
    const int32_t eye[3] = {p[0], p[1], mr_add(p[2], EYE)};
    int32_t at[3];
    if (c->sq->target_kind != 1u || !marine_actor_pos(c, c->sq->target_index, at)) {
        marine_mark(c->m, NULL, -1);
        return SIGHT_NOBODY;
    }
    if (marine_blocked(c, eye, at)) {
        marine_mark(c->m, NULL, -1);
        return SIGHT_HIDDEN;
    }
    marine_mark(c->m, at, c->sq->target_index);
    return SIGHT_CLEAR;
}

/* marine_steer divides a step by a variable that it only sets when the step
 * is longer than its limit. Otherwise it finds what was in the register or
 * on the stack: his stun timer +0x1C, which is 0, dt, his x, or something
 * that the sight has pushed. A jet that goes sideways with nobody in sight
 * finds what the point query at the beginning of his update or, more often,
 * the actor before him has left (docs/reverse-engineering.md#marines).
 * Addresses are far longer than any step. 0 leaves the step as it is. */
static int32_t marine_stale(const marine_ctx *c, int forward, marine_sight_result sight, int32_t ebx)
{
    const int32_t address = OW_MARINE_LEFT_ADDRESS;
    switch (c->m->mode) {
    case OW_MARINE_WALK:
        return forward || sight == SIGHT_HIDDEN ? 0 : sight == SIGHT_CLEAR ? address : ebx;
    case OW_MARINE_JET:
        if (forward)
            return c->dt;
        return sight != SIGHT_NOBODY || c->turned ? address : c->common->left;
    default:
        return !forward ? c->mb->hy.pos[0] : sight == SIGHT_HIDDEN ? 1 : address;
    }
}

/* 0x4A0CE4. On foot and with the jet he moves by the angles he had, then
 * turns. In a glider he turns by the roll he had, and moves by the new
 * angles. */
static void marine_steer(marine_ctx *c, marine_sight_result sight, int32_t ebx)
{
    ow_marine *m = c->m;
    ow_hy_actor *a = &c->mb->hy;
    ow_hy_model *v = &a->model;
    const int32_t dt = c->dt;
    int32_t delta[3], local[3], step[3], turn, dist, limit, rate, divisor;
    int forward, k;

    for (k = 0; k < 3; k++)
        delta[k] = mr_sub(m->move[k], a->pos[k]);
    if (m->mode == OW_MARINE_GLIDE) {
        int32_t roll, pitch, dive;
        ow_hy_look_angles(a->pos, m->move, m->look);
        turn = ow_hy_turn_wrap((int32_t)m->look[2] - a->ang[2]);
        dive = ow_hy_turn_wrap((int32_t)m->look[0] - a->ang[0]);
        roll = a->ang[1];
        pitch = a->ang[0];
        a->ang[2] = mr_turned(a->ang[2] + -roll / 40 * dt);
        if (-roll > turn) roll = (int16_t)(roll + 20 * dt);
        if (-roll < turn) roll = (int16_t)(roll - 20 * dt);
        a->ang[1] = (int16_t)mr_limit(roll, 683);
        if (pitch > dive) pitch = (int16_t)(pitch - 20 * dt);
        if (pitch < dive) pitch = (int16_t)(pitch + 20 * dt);
        a->ang[0] = (int16_t)pitch;
        memcpy(v->ang, a->ang, sizeof v->ang);
        ow_col_angles_to_matrix(v->ang, v->mat);
    } else {
        memcpy(v->ang, a->ang, sizeof v->ang);
        ow_col_angles_to_matrix(v->ang, v->mat);
        turn = ow_hy_turn_wrap((int32_t)m->look[2] - a->ang[2]);
        a->ang[2] = mr_turned(a->ang[2] + mr_limit(turn, 24 * dt));
    }
    ow_col_mat3_mul_vec(v->mat, delta, local);
    forward = local[1] > 0 && local[1] > mr_abs(local[0]);
    if (m->mode == OW_MARINE_GLIDE)
        rate = m->glide_rate[!forward];
    else
        rate = (forward ? 19 : 9) * (m->mode == OW_MARINE_JET ? 3 : 1);
    limit = rate * dt;
    if (limit == 0)
        memset(local, 0, sizeof local);
    dist = ow_proj_dist_approx(local, ZERO3);
    divisor = dist > limit ? dist / limit : marine_stale(c, forward, sight, ebx);
    if (divisor != 0)
        for (k = 0; k < 3; k++)
            local[k] /= divisor;
    for (k = 0; k < 3; k++) {
        if (k == (m->mode == OW_MARINE_GLIDE ? 0 : m->mode == OW_MARINE_WALK ? 2 : -1))
            continue;
        m->velocity[k] = mr_add(mr_mul(m->velocity[k], 3), local[k]) / 4;
    }
    ow_col_mat3_mul_vec_t(v->mat, m->velocity, step);
    for (k = 0; k < 3; k++)
        a->pos[k] = mr_add(a->pos[k], step[k]);
}

/* 0x4A170C, 0x4A1620 and 0x4A19C0: whether he walks, flies or glides, then
 * what lifts and pulls him. The two queries of the first share their
 * result, so the ground below the next place decides. */
static void marine_ground(marine_ctx *c)
{
    ow_marine *m = c->m;
    int32_t *p = c->mb->hy.pos;
    const int32_t down = m->mode == OW_MARINE_WALK ? 20 : 30, dt = c->dt;
    const int glider = c->sq->drop && c->sq->escort;
    int32_t above;
    ow_hy_ground g;
    c->ground(c->user, p, 5, down, &g);
    c->ground(c->user, m->move, 5, down, &g);
    above = mr_sub(mr_sub(p[2], EYE), g.z);
    if (m->mode == OW_MARINE_WALK) {
        if (g.z == NO_GROUND || mr_sub(m->move[2], g.z) > 640 || above > 480 || above < -96) {
            m->mode = glider && g.z == NO_GROUND ? OW_MARINE_GLIDE : OW_MARINE_JET;
            m->thrust = 1;
        }
    } else if (g.z != NO_GROUND && above >= 0 && above <= 480) {
        if (m->mode == OW_MARINE_GLIDE)
            c->mb->hy.ang[0] = c->mb->hy.ang[1] = 0;
        m->mode = OW_MARINE_WALK;
        m->thrust = 0;
    } else if (m->mode == OW_MARINE_JET && glider && g.z == NO_GROUND) {
        m->mode = OW_MARINE_GLIDE;
        m->thrust = 0;
    }

    c->ground(c->user, p, 5, 20, &g);
    if (m->thrust) {
        if (m->mode == OW_MARINE_GLIDE) {
            m->velocity[2] += (dt + 1) / 2;
            if (m->velocity[2] < 0)
                m->velocity[2] = (m->velocity[2] * 7) >> 3;
        } else {
            m->velocity[2] += (dt + 1) / 4;
        }
    } else {
        const int32_t pull = dt / (m->mode == OW_MARINE_GLIDE ? 3 : 2);
        m->velocity[2] -= pull > 1 ? pull : 1;
    }
    if (p[2] < g.z + EYE) {
        m->velocity[2] = 0;
        p[2] = g.z + EYE;
    }
    m->thrust = m->mode == OW_MARINE_JET || m->velocity[2] < -16;
}

/* marine_fire_weapon (0x49F194): with the gun he has in use, at the angles
 * he wants to turn to. The muzzle turns with the visual. */
static void marine_fire(marine_ctx *c, int32_t pitch)
{
    static const int32_t muzzle[OW_MARINE_GUNS][3] = {{16, 128, 16}, {10, 128, 12}, {-32, 16, 80}, {32, 16, 80}};
    ow_marine *m = c->m;
    ow_marine_gun *gun = &m->gun[m->in_use];
    const ow_weapon_spec *spec = ow_weapon_get(gun->weapon);
    ow_hy_shot *shot = &m->shot;
    int k;
    memset(shot, 0, sizeof *shot); /* not even his missiles are guided (0x49F22D) */
    shot->weapon = gun->weapon;
    shot->member = (int32_t)(c->mb - c->sq->m);
    shot->ang[0] = (int16_t)(pitch + (ow_unit_rand(c->seed) & 63) - 32);
    shot->ang[2] = (int16_t)(m->look[2] + (ow_unit_rand(c->seed) & 127) - 64);
    ow_col_mat3_mul_vec_t(c->mb->hy.model.mat, muzzle[m->in_use], shot->from);
    for (k = 0; k < 3; k++)
        shot->from[k] = mr_add(shot->from[k], c->mb->hy.pos[k]);
    (void)marine_marked(c, shot->target);
    if (!c->w->launch || c->w->launch(c->w, shot)) {
        gun->recharge = 0;
        gun->cooldown = spec->cooldown_ticks;
        gun->ammo--;
    }
    m->shots++;
}

/* A draw of the weapons' leaves an address for the next marine (0x4C65DA) */
static int32_t marine_draw(marine_ctx *c)
{
    c->common->left = OW_MARINE_LEFT_ADDRESS;
    return ow_unit_rand(c->seed);
}

/* marine_weapon_tick (0x49EB14). The cooldowns and the distance leave the
 * frame's ticks (0x475809, 0x4C68B9). */
static void marine_weapons(marine_ctx *c)
{
    ow_marine *m = c->m;
    const ow_weapon_spec *spec;
    const ow_marine_gun *gun;
    int32_t at[3], dist, yaw, pitch;
    int i, fifths;
    for (i = 0; i < OW_MARINE_GUNS; i++) {
        ow_marine_gun *g = &m->gun[i];
        spec = ow_weapon_get(g->weapon);
        if (spec != NULL)
            ow_proj_weapon_cooldown_tick(&g->cooldown, &g->ammo, spec->max_ammo, spec->regen_ticks,
                                         &g->recharge, c->dt);
    }
    c->common->left = c->dt;
    if (m->burst_wait > 0)
        m->burst_wait -= c->dt;
    if (!marine_marked(c, at))
        return;
    if (!(marine_draw(c) & 3) && m->in_use != 1)
        return;
    if (m->blind || (c->sq->escort && c->w->cease_fire))
        return;
    dist = ow_proj_dist_approx(c->mb->hy.pos, at);
    c->common->left = c->dt;
    for (i = 0; i < OW_MARINE_GUNS; i++) {
        gun = &m->gun[i];
        spec = ow_weapon_get(gun->weapon);
        if (spec != NULL && gun->ammo > 0 && gun->cooldown < 1 && dist < spec->range * 7 / 8 &&
            (marine_draw(c) & 1)) {
            m->in_use = i;
            break;
        }
    }
    if (m->burst_wait > 0 && (m->in_use > 1 || (marine_draw(c) & 1)))
        return;
    gun = &m->gun[m->in_use];
    spec = ow_weapon_get(gun->weapon);
    if (spec == NULL || gun->ammo <= 0 || gun->cooldown >= 1)
        return;
    fifths = spec->id == OW_WEAP_PULSE_RIFLE || spec->id == OW_WEAP_SWARM_MISSILE ||
             spec->id == OW_WEAP_ANTI_JUMP || spec->id == OW_WEAP_GUIDED_MISSILE ? 4 : 3;
    if (dist > spec->range * fifths / 5)
        return;
    yaw = mr_abs((int32_t)m->look[2] - c->mb->hy.ang[2]);
    if ((yaw > 256 && yaw < 3840) || yaw > 4352)
        return;
    pitch = m->look[0];
    if (pitch >= 500) { /* a grenade thrown down is thrown less so */
        if (spec->id == OW_WEAP_FRAG_GRENADE || spec->id == OW_WEAP_FLARE ||
            spec->id == OW_WEAP_NAPALM_GRENADE || spec->id == OW_WEAP_ECM_GRENADE)
            pitch = pitch - 128 > 500 ? pitch - 128 : 500;
        else if (spec->id == OW_WEAP_CLUSTER_GRENADE)
            pitch = pitch - 172 > 500 ? pitch - 172 : 500;
    }
    marine_fire(c, pitch);
    if (m->in_use == 0)
        m->fired = 1;
    m->burst_wait = spec->ttl_ticks + marine_draw(c) % (spec->ttl_ticks / 2 + 1);
}

/* ---- his motion (0x49E708) ------------------------------------------------ */

int ow_marine_clip_frames(int female, int clip)
{
    static const uint16_t frames[2][CLIPS] = {
        {221, 14, 14, 14, 33, 35, 18, 19, 17, 20, 61, 66, 39, 77, 26,
         36, 65, 124, 90, 55, 141, 233, 114, 89, 136, 136, 133, 131, 93, 233},
        {326, 17, 17, 17, 28, 20, 17, 17, 18, 20, 45, 115, 28, 81, 42,
         36, 49, 241, 111, 61, 189, 262, 61, 43, 60, 360, 240, 490, 311, 306},
    };
    return clip >= 0 && clip < CLIPS ? frames[female != 0][clip] : 0;
}

/* The length of a motion, two ticks a frame. All but those that end in
 * another start again. */
static int32_t clip_length(const ow_marine *m)
{
    return ow_marine_clip_frames(m->female, m->clip) * 2 - 1;
}

static int clip_loops(int clip)
{
    return clip < 15 && clip != 3 && clip != 10 && clip != 12;
}

static uint8_t marine_idle_clip(marine_ctx *c)
{
    static const uint8_t waits[16] = {0, 0, 0, 0, 0, 27, 28, 25, 21, 22, 22, 23, 26, 24, 21, 21};
    ow_marine *m = c->m;
    const int clip = m->clip < CLIPS ? m->clip : -1;
    int over = clip < 0 || m->clip_time >= clip_length(m), next = clip;
    const int32_t limit = 600 + (ow_unit_rand(c->seed) & 511);
    if (m->idle < 1 || m->idle > limit)
        over = 1;
    if (clip != CLIP_REST && clip != CLIP_STOP && clip < CLIP_WAIT)
        over = 1; /* he was moving */
    if (over) {
        if (clip == 8) {
            next = CLIP_STOP;
        } else if (clip == CLIP_REST) {
            next = waits[ow_unit_rand(c->seed) & 15];
            if (next == 28 && !(ow_unit_rand(c->seed) & 1))
                next = 29;
        } else {
            next = CLIP_REST;
        }
    }
    if (next != clip)
        m->idle = 1;
    else
        m->idle = mr_add(m->idle, c->dt > 0 ? c->dt : 1);
    if (m->fired) {
        m->idle = 1;
        next = CLIP_REST;
    }
    return (uint8_t)next;
}

static void marine_motion(marine_ctx *c, const int32_t was[3], int32_t yaw)
{
    ow_marine *m = c->m;
    ow_hy_actor *a = &c->mb->hy;
    const int32_t dt = c->dt > 0 ? c->dt : 1, turn = a->ang[2] - yaw;
    int32_t moved[3], local[3];
    int k;
    uint8_t clip;
    for (k = 0; k < 3; k++)
        moved[k] = mr_sub(a->pos[k], was[k]);
    ow_col_mat3_mul_vec(a->model.mat, moved, local);
    if (local[1] > 0) {
        clip = local[1] > 8 * dt ? 8 : 4;
    } else if (local[1] || turn || local[0]) {
        m->idle = 0;
        if (local[1])
            clip = local[1] < -4 * dt ? 9 : 5;
        else if (turn)
            clip = turn < 2048 ? 2 : 1; /* also when he turns the other way */
        else
            clip = local[0] > 0 ? 7 : 6;
    } else {
        clip = marine_idle_clip(c);
    }
    if (m->mode == OW_MARINE_GLIDE)
        clip = CLIP_GLIDE;
    if (m->hp < 1) {
        a->pos[2] = mr_sub(a->pos[2], 10);
        clip = OW_MARINE_CLIP_DEAD;
    }
    if (clip != m->clip) {
        m->clip = clip;
        m->clip_time = -ow_body_motion_delay(clip);
        return;
    }
    /* motion_advance (0x41580C). On the way to its first frame it leaves an
     * address where the next marine may look (0x41514D). */
    if (m->clip_time < 0)
        c->common->left = OW_MARINE_LEFT_ADDRESS;
    if (m->clip_time >= clip_length(m))
        m->clip_time = clip_loops(clip) ? m->clip_time - clip_length(m) : clip_length(m);
    m->clip_time = mr_add(m->clip_time, c->dt);
}

/* ---- marine_tick (0x49EEC8) ----------------------------------------------- */

static void marine_tick(marine_ctx *c)
{
    ow_marine *m = c->m;
    ow_ua_member *mb = c->mb;
    ow_hy_actor *a = &mb->hy;
    ow_marine_common *common = c->common;
    const int32_t dt = c->dt;
    int32_t was[3], yaw, ebx;
    int near_player;

    m->quiet = mr_add(m->quiet, dt);
    m->unhurt = mr_add(m->unhurt, dt);
    m->grudge = mr_past(m->grudge, dt);
    m->warned = mr_past(m->warned, dt);
    ebx = m->unhurt; /* marine_steer finds it on the stack */
    if (c->sq->escort) {
        if (m->hp >= 1 && m->quiet > 1800 && c->w->cease_fire && !(ow_unit_rand(c->seed) & 3)) {
            marine_remark(common, m, OW_MARINE_LINE_READY, c->seed);
            m->quiet = 0;
            ebx = OW_MARINE_LINE_READY;
        }
        if (m->quiet > 5400 && !m->told && common->voice.line == OW_MARINE_LINE_NONE) {
            m->told = 1;
            if (m->hp >= 1 && !(ow_unit_rand(c->seed) & 1)) {
                m->quiet = 0;
                marine_remark(common, m, OW_MARINE_LINE_QUIET, c->seed);
                ebx = OW_MARINE_LINE_QUIET;
            }
        }
    }
    m->fired = m->shots = 0;
    near_player = c->w->player_pos == NULL || ow_proj_dist_approx(a->pos, c->w->player_pos) < 64000;
    mr_copy(was, a->pos);
    yaw = a->ang[2];
    marine_order(c);
    marine_route(c);
    marine_facing(c);
    if (near_player)
        marine_separate(c);

    c->turned = c->w->turned != NULL && c->w->turned(c->w->ray_user, a->model.pos);
    if (marine_falls(c)) {
        c->w->hp_lost += m->hp;
        ow_marine_die(c->ua, (uint32_t)(c->sq - c->ua->squads), (int32_t)(mb - c->sq->m));
        if (c->sq->over && c->w->last_died != NULL)
            c->w->last_died(c->w);
        if (mb->visual < 0)
            return; /* the script has called his squad back, which no mission does with marines */
    }
    if (m->hp >= 1) {
        const marine_sight_result sight = marine_sight(c);
        marine_steer(c, sight, ebx);
        marine_ground(c);
        a->model.dirty = 1;
        mr_copy(a->model.pos, a->pos);
        marine_weapons(c);
        ow_ua_member_signature(c->ua, mb, dt);
        if (c->w->radar != NULL) c->w->radar(c->w, mb->hy.pos, mb->signature, c->sq->side);
        if (c->w->burns != NULL) {
            c->w->member = (int32_t)(mb - c->sq->m);
            (void)c->w->burns(c->w);
        }
    } else {
        if (c->turned)
            common->left = OW_MARINE_LEFT_ADDRESS;
        mb->signature = 0;
    }
    if (c->sq->escort)
        common->left = OW_MARINE_LEFT_ADDRESS; /* 0x441385: the name over his head */
    marine_motion(c, was, yaw);
}

int ow_marine_squad_tick(ow_unit_actors *ua, uint32_t s, ow_hy_world *w,
                         ow_hy_ground_fn ground, void *user, uint32_t *seed,
                         int32_t pos[3], int16_t ang[3])
{
    marine_ctx c;
    ow_ua_squad *sq;
    int32_t i;
    if (ua == NULL || s >= ua->squad_count || w == NULL || ground == NULL || seed == NULL)
        return 0;
    sq = &ua->squads[s];
    if (sq->living <= 0)
        return 0;
    c.ua = ua;
    c.sq = sq;
    c.common = &ua->marines;
    c.w = w;
    c.ground = ground;
    c.user = user;
    c.seed = seed;
    c.dt = w->dt_ticks;
    for (i = 0; i < sq->members && i < OW_UA_MAX_MEMBERS; i++) {
        ow_ua_member *mb = &sq->m[i];
        if (mb->visual < 0 || mb->visual >= OW_UA_VISUALS)
            continue;
        c.mb = mb;
        c.m = &mb->marine;
        /* two members can share a visual (see vis_owner) */
        memcpy(mb->hy.model.ang, ua->vis_ang[mb->visual], sizeof mb->hy.model.ang);
        ow_col_angles_to_matrix(mb->hy.model.ang, mb->hy.model.mat);
        marine_tick(&c);
        if (mb->visual >= 0)
            memcpy(ua->vis_ang[mb->visual], mb->hy.model.ang, sizeof mb->hy.model.ang);
        else
            w->hp_lost = 0; /* all of them are whole again */
    }
    sq->living = 0;
    for (i = 0; i < sq->members && i < OW_UA_MAX_MEMBERS; i++) {
        ow_ua_member *mb = &sq->m[i];
        if (!mb->alive)
            continue;
        if (sq->living == 0) {
            memcpy(sq->ang, mb->hy.ang, sizeof sq->ang);
            if (pos != NULL) mr_copy(pos, mb->hy.pos);
            if (ang != NULL) memcpy(ang, mb->hy.ang, sizeof mb->hy.ang);
        }
        mb->rank = sq->living++;
    }
    return sq->living;
}

/* ---- being shot at -------------------------------------------------------- */

void ow_marine_die(ow_unit_actors *ua, uint32_t s, int32_t m)
{
    ow_ua_squad *sq = &ua->squads[s];
    ow_ua_member *mb = &sq->m[m];
    if (!mb->alive)
        return;
    mb->alive = 0;
    mb->marine.hp = 0;
    sq->over = --sq->living == 0;
    if (mb->hy.has_model && mb->hy.model.dirty) {
        /* 0x454185: whoever stood on the ground stays there to be seen */
        mb->hy.pos[2] = mr_add(mb->hy.pos[2], 160);
        (void)ow_fx_burst(ua->effects, mb->hy.pos, 0x280, OW_CLOUD_BLAST, 0x19);
        ow_actor_noise_add(&ua->marines, OW_MARINE_SOUND_BURST, mb->hy.pos, 0x280);
        ow_actor_noise_add(&ua->marines, OW_MARINE_SOUND_BLAST, mb->hy.pos, 0);
        if (!sq->escort)
            ow_actor_noise_add(&ua->marines, OW_MARINE_SOUND_DEATH + !mb->marine.female, mb->hy.pos, 0);
        mb->marine.fallen = mb->hy.model.dirty = mb->marine.mode == OW_MARINE_WALK;
    }
}

/* player_squad_turns (0x414804): from here on the player's squad, or both of
 * them, is one like any other, on nobody's side, with the order to attack
 * the player's unit. */
static void mates_turn(ow_unit_actors *ua)
{
    uint32_t s;
    int32_t i;
    for (s = 0; s < ua->squad_count; s++) {
        ow_ua_squad *sq = &ua->squads[s];
        if (!sq->escort)
            continue;
        sq->escort = 0;
        sq->side = 2;
        for (i = 0; i < sq->members && i < OW_UA_MAX_MEMBERS; i++)
            sq->m[i].rank = sq->m[i].marine.number = i;
    }
}

int ow_marine_notice(ow_unit_actors *ua, uint32_t s, int32_t i, int32_t weapon,
                     int by_player, int32_t shooter_side, uint32_t *seed)
{
    ow_ua_squad *sq = &ua->squads[s];
    ow_marine *m = &sq->m[i].marine;
    ow_marine_common *common = &ua->marines;
    int32_t level;
    int worse;
    if (weapon >= OW_WEAP_TIMED_MINE && weapon <= OW_WEAP_PROX_MINE + 1) {
        const int32_t variant = (ow_unit_rand(seed) & 1) + 1;
        (void)ow_marine_say(common, sq->first_actor + i, marine_id(common, m), OW_MARINE_LINE_SHOOK, variant);
        return 0;
    }
    if (!sq->escort || !by_player || shooter_side != sq->side)
        return 0;
    m->insults += m->grudge != 0 && m->warned <= 0 ? 2 : 1;
    level = (m->insults - 1) / 2;
    worse = level > m->anger;
    if (worse) m->anger++;
    if (m->anger > 3) m->anger = 3;
    if (m->anger < 1) m->anger = 1;
    if (m->warned < 1 || worse) {
        (void)ow_marine_say(common, sq->first_actor + i, marine_id(common, m), OW_MARINE_LINE_WARNING, m->anger - 1);
        m->warned = 120;
    }
    if (m->grudge < 1)
        m->grudge = 1200;
    if (m->anger != 3)
        return 0;
    mates_turn(ua);
    return 1;
}

static int marine_health(int32_t hp)
{
    return hp > 25 ? 0 : hp > 12 ? 1 : hp > 0 ? 2 : 3;
}

int32_t ow_marine_damage(ow_unit_actors *ua, uint32_t s, int32_t i, int32_t damage,
                         int invulnerable, uint32_t *seed, const ow_ua_witness *told)
{
    ow_ua_squad *sq = &ua->squads[s];
    ow_ua_member *mb = &sq->m[i];
    ow_marine *m = &mb->marine;
    const int before = marine_health(m->hp);
    int32_t lost = 0;
    int after;
    if (m->hp >= 1 && !invulnerable) {
        int type, count;
        lost = damage < m->hp ? damage : m->hp;
        m->hp -= damage;
        if (told != NULL)
            told->hit(told->user, lost);
        if (m->hp < 1) {
            ow_marine_die(ua, s, i);
            if (told != NULL)
                told->died(told->user);
        } else if (!sq->escort && damage >= 25)
            ow_actor_noise_add(&ua->marines, OW_MARINE_SOUND_HURT + !m->female, mb->hy.pos, 0);
        /* 0x4549BA: a marine's hits always show */
        type = (ow_unit_rand(seed) & 1) * 5;
        count = (ow_unit_rand(seed) & 1) + 1;
        ow_ua_spawn_impacts(ua, mb->hy.pos, count, type, seed);
    }
    if (!sq->escort)
        return lost;
    after = marine_health(m->hp);
    if (after == 3)
        m->told = 1;
    if (after != before || (m->unhurt >= 900 && m->hp >= 1)) {
        if (after == 3)
            marine_remark(&ua->marines, m, OW_MARINE_LINE_LAST, seed);
        marine_remark(&ua->marines, m, OW_MARINE_LINE_HURT + after, seed);
        m->unhurt = m->quiet = 0;
    }
    return lost;
}
