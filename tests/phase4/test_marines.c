/* test_marines.c - the marines (ow_marine.c) against outwars.exe
 *
 * tools/emulate_marines.py runs squads of marines in the original and prints
 * marines_golden.h; this makes the same scenes from the same seed and
 * compares the hash of what every marine has kept after every tick. With
 * OW_MARINE_ROWS=KIND the records of one kind of scene go to stdout as the
 * tool's --rows KIND prints them. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_formats.h"
#include "standalone/ow_marine.h"
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_units_core.h"

#include "marines_golden.h"

static int g_pass, g_fail;

#define CHECK(cond, ...) do { \
    if (cond) { \
        g_pass++; \
    } else { \
        g_fail++; \
        fprintf(stderr, "FAIL %s:%d: ", __FILE__, __LINE__); \
        fprintf(stderr, __VA_ARGS__); \
        fputc('\n', stderr); \
    } \
} while (0)

/* ---- the scenes' numbers -------------------------------------------------- */

static uint32_t g_scenes;

static int32_t pick(int32_t n)
{
    g_scenes = g_scenes * 0x41C64E6Du + 0x3039u;
    return (int32_t)((g_scenes >> 16) & 0x7FFFu) % n;
}

static int32_t span(int32_t n) { return pick(2 * n + 1) - n; }

static uint32_t mix(const int32_t *v, int n)
{
    uint32_t h = 0x811C9DC5u;
    int i;
    for (i = 0; i < n; i++) {
        h = (h ^ (uint32_t)v[i]) * 0x01000193u;
        h ^= h >> 15;
    }
    return h;
}

/* ---- the records ---------------------------------------------------------- */

static uint32_t g_hash;
static const char *g_rows;    /* the kind to print, or NULL */
static char g_head[40];
static int g_row, g_first;

static void put(int32_t v)
{
    int i;
    for (i = 0; i < 4; i++) {
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * i)) & 0xFFu)) * 0x01000193u;
    }
    if (g_head[0] == '\0')
        return;
    if (g_first)
        printf("%s %d", g_head, g_row);
    g_first = 0;
    printf(" %d", (int)v);
}

static void put3(const int32_t v[3]) { put(v[0]); put(v[1]); put(v[2]); }
static void put3s(const int16_t v[3]) { put(v[0]); put(v[1]); put(v[2]); }

static void begin(const char *kind, int command)
{
    g_hash = 0x811C9DC5u;
    g_scenes = SCENE_SEED + (uint32_t)command; /* other scenes for each order */
    g_row = 0;
    g_first = 1;
    g_head[0] = '\0';
    if (g_rows != NULL && strcmp(g_rows, kind) == 0)
        snprintf(g_head, sizeof g_head, "%s %d", kind, command);
}

static void end_row(void)
{
    if (g_head[0] != '\0') putchar('\n');
    g_row++;
    g_first = 1;
}

/* ---- a scene -------------------------------------------------------------- */

enum { OWN = 2, FOE = 5, NOBODY = 9 };
enum { ORDER_SCENE, MUTINY_SCENE, REST_SCENE, COMMAND_SCENE };

typedef struct scene {
    int mine, glider, cease;
    int32_t suit, mates[3], weapons[5], type, members, formation, side;
    int32_t pos[3], heading, navs[NAVS][3], foes[FOES][3], living, player[3];
    int32_t salt, cover, holes, rise, level;
    ow_mis_bound bottom;
    ow_hy_order_view order;
    uint32_t seed;
    int32_t turn, turn_ticks, quiet[5], unhurt[5];
    int parade, woman; /* the player commands them, a man or a woman */
    int others;        /* so many actors are before them when he does */
    uint8_t own, foe;  /* the numbers of the player's unit and the others' */
} scene;

typedef struct changes {
    int32_t dt, turn, run[3], foe_run[3], target_kind, target, step, arrived;
    int runs, foes_run, targets, steps, arrives, orders, hits;
    ow_hy_order_view order;
    int32_t who, by, weapon, damage, least;
    int commands;
    int32_t command, whom; /* what he wants, and of whom: -1 is nobody */
} changes;

static const int32_t NEAR_BY[3] = {200, 1500, 9000};

static void span3(int32_t out[3], int32_t xy, int32_t z)
{
    out[0] = span(xy);
    out[1] = span(xy);
    out[2] = span(z);
}

static void span3_from(int32_t out[3], const int32_t from[3], int32_t xy, int32_t z)
{
    int k;
    span3(out, xy, z);
    for (k = 0; k < 3; k++)
        out[k] += from[k];
}

static void pick_order(ow_hy_order_view *o, int command)
{
    static const uint8_t units[4] = {OWN, FOE, FOE, NOBODY};
    static const uint8_t route[2] = {2, 3}, whom[4] = {0, 0, 1, 2}, where[3] = {0, 2, 5};
    uint8_t unit;
    int i;
    memset(o, 0, sizeof *o);
    o->command = (uint8_t)command;
    if (command <= 2)
        o->target = route[pick(2)];
    else if (command == 3 || command == 4 || command == 8)
        o->target = whom[pick(4)];
    else
        o->target = where[pick(3)];
    unit = units[pick(4)];
    o->len = 4;
    for (i = 0; i < 4; i++)
        o->nav[i] = (uint8_t)pick(NAVS);
    if (o->target != 2 && command > 2 && command != 10)
        o->nav[0] = unit;
}

static void pick_scene(scene *s, int kind, int command)
{
    static const int32_t types[8] = {100, 150, 200, 250, 300, 350, 400, 450};
    static const int32_t covers[5] = {0, 0, 2, 5, 8}, holes[4] = {0, 0, 3, 9}, rises[4] = {0, 40, 130, 500};
    static const int32_t depths[4] = {150, 4000, 20000, 20000};
    int32_t close, below;
    int i;
    memset(s, 0, sizeof *s);
    s->mine = kind == MUTINY_SCENE || kind == COMMAND_SCENE || pick(3) == 0;
    s->glider = s->mine && pick(2) == 0;
    s->cease = pick(4) == 0;
    s->suit = pick(5);
    for (i = 0; i < 3; i++) s->mates[i] = pick(8);
    for (i = 0; i < 5; i++) s->weapons[i] = pick(5) - 1;
    s->type = types[pick(8)];
    s->members = 1 + pick(s->mine ? 3 : 5);
    s->formation = pick(8);
    s->side = s->mine ? 0 : pick(3);
    span3(s->pos, 16000, 2000);
    s->heading = pick(360);
    close = NEAR_BY[pick(3)];
    for (i = 0; i < NAVS; i++) span3_from(s->navs[i], s->pos, close, 300);
    below = pick(2) == 0 ? 1500 : 0;
    for (i = 0; i < FOES; i++) {
        span3_from(s->foes[i], s->pos, close, 300);
        s->foes[i][2] -= below;
    }
    s->living = pick(FOES + 1);
    close = NEAR_BY[pick(3)];
    span3_from(s->player, s->pos, close, 200);
    s->salt = pick(0x8000);
    s->cover = covers[pick(5)];
    s->holes = holes[pick(4)];
    s->rise = rises[pick(4)];
    s->level = s->pos[2] - 96 - pick(3) * 400;
    s->bottom.value = (s->pos[2] - depths[pick(4)]) >> 5;
    s->bottom.type = (uint8_t)(1 + pick(2));
    pick_order(&s->order, command);
    s->seed = (uint32_t)pick(0x8000) << 16;
    s->seed |= (uint32_t)pick(0x8000);
    s->turn = pick(6);
    s->turn_ticks = pick(40) - 2;
    for (i = 0; i < 5; i++) s->quiet[i] = pick(3) == 0 ? 5380 + pick(60) : pick(2000);
    for (i = 0; i < 5; i++) s->unhurt[i] = pick(3) == 0 ? pick(900) : 900;
    if (kind == REST_SCENE) {
        s->cover = s->holes = s->rise = 0;
        s->level = s->pos[2] - 96;
    }
    s->parade = kind == COMMAND_SCENE;
    s->woman = s->parade && pick(2);
    if (s->parade) { /* as a mission begins */
        memset(&s->order, 0, sizeof s->order);
        s->order.command = 9;
        s->order.len = 4;
    }
    s->own = s->parade ? 0 : OWN;
    s->foe = s->parade ? 1 : FOE; /* a command names a unit by its squad's place, which the game has the same */
    if (s->parade) {
        static const int32_t before[4] = {0, 9, 10, 30};
        s->others = (int)before[pick(4)];
    }
}

static void pick_changes(changes *c, const scene *s, int kind)
{
    static const int32_t dts[7] = {0, 1, 2, 2, 3, 4, 7}, wants[7] = {3, 3, 5, 8, 9, 11, 12};
    memset(c, 0, sizeof *c);
    c->dt = dts[pick(7)];
    c->turn = span(60);
    c->runs = pick(8) == 0;
    if (c->runs) span3(c->run, 50, 8);
    c->foes_run = pick(8) == 0;
    if (c->foes_run) span3(c->foe_run, 40, 6);
    c->targets = pick(10) == 0 && kind != REST_SCENE;
    if (c->targets) {
        c->target_kind = pick(4) != 0;
        c->target = pick(FOES + 1);
    }
    c->steps = pick(12) == 0;
    if (c->steps) c->step = pick(4);
    c->arrives = pick(15) == 0;
    if (c->arrives) c->arrived = pick(32);
    c->orders = kind == ORDER_SCENE && pick(25) == 0;
    if (c->orders) pick_order(&c->order, pick(13));
    c->hits = kind != REST_SCENE && pick(kind == MUTINY_SCENE ? 2 : 9) == 0;
    if (c->hits) {
        c->who = pick(s->members);
        c->by = kind == MUTINY_SCENE || pick(3) == 0 ? 0 : 1 + pick(FOES);
        c->weapon = pick(20);
        c->damage = pick(kind == MUTINY_SCENE ? 4 : 16);
        c->least = pick(3);
        if (kind != MUTINY_SCENE && pick(6) == 0)
            c->damage += 24; /* worth a cry */
    }
    c->commands = kind == COMMAND_SCENE && pick(12) == 0;
    if (c->commands) {
        c->command = wants[pick(7)];
        c->whom = pick(FOES + 1) - 1;
    }
}

/* ---- the world ------------------------------------------------------------ */

typedef struct world {
    ow_unit_actors ua;
    ow_hy_world w;
    scene s;
    uint32_t seed;
    int32_t player[3], heading, run[3], foe_run[3], foe_at[FOES][3];
    int32_t calls[4096];
    int called;
    uint32_t heard; /* how many of the actors' noises the records have */
    ow_hy_order_view wanted; /* what the player wants of his squad */
} world;

static world g_w;

static void called(int32_t what, uint32_t h)
{
    if (g_w.called + 2 <= (int)(sizeof g_w.calls / sizeof g_w.calls[0])) {
        g_w.calls[g_w.called++] = what;
        g_w.calls[g_w.called++] = (int32_t)h;
    }
}

static int world_ray(void *user, const int32_t a[3], const int32_t b[3], int *id)
{
    int32_t v[7];
    uint32_t h;
    (void)user;
    memcpy(v, a, 3 * sizeof *v);
    memcpy(v + 3, b, 3 * sizeof *v);
    v[6] = g_w.s.salt;
    h = mix(v, 7);
    called(1, h);
    *id = 0;
    return (int32_t)(h % 8u) < g_w.s.cover;
}

static void world_ground(void *user, const int32_t p[3], int32_t up, int32_t down, ow_hy_ground *out)
{
    int32_t v[5], square[3], z;
    uint32_t h;
    (void)user;
    memcpy(v, p, 3 * sizeof *v);
    v[3] = up;
    v[4] = down;
    called(2, mix(v, 5));
    square[0] = p[0] >> 9;
    square[1] = p[1] >> 9;
    square[2] = g_w.s.salt;
    h = mix(square, 3);
    z = g_w.s.level + ((int32_t)((h >> 8) % 5u) - 2) * g_w.s.rise;
    memset(out, 0, sizeof *out);
    out->z = (int32_t)(h % 16u) < g_w.s.holes || z < p[2] - 32 * down || z > p[2] + 32 * up ? -320000 : z;
}

static int world_turned(void *user, const int32_t pos[3])
{
    int32_t v[5];
    (void)user;
    memcpy(v, pos, 3 * sizeof *v);
    v[3] = g_w.s.salt;
    v[4] = 5;
    return mix(v, 5) % 4u == 0u;
}

static int world_launch(const ow_hy_world *w, const ow_hy_shot *shot)
{
    int32_t v[7];
    uint32_t h;
    (void)w;
    v[0] = shot->weapon;
    memcpy(v + 1, shot->from, 3 * sizeof *v);
    v[4] = shot->ang[0];
    v[5] = shot->ang[1];
    v[6] = shot->ang[2];
    h = mix(v, 7);
    called(3, h);
    if (h % 8u == 0u)
        return 0;
    ow_unit_rand_skip(&g_w.seed, h >> 8 & 3u);
    return 1;
}

static void set_order(const ow_hy_order_view *o)
{
    ow_hy_world *w = &g_w.w;
    w->order = *o;
    w->order_unit_is_player = o->nav[0] == g_w.s.own;
    w->order_unit_pos = o->nav[0] == g_w.s.foe && g_w.s.living > 0 ? g_w.foe_at[0] : NULL;
}

static void begin_scene(void)
{
    static ow_mis_mission mis;
    const scene *s = &g_w.s;
    ow_unit_actors *ua = &g_w.ua;
    ow_hy_world *w = &g_w.w;
    int i;
    ow_mis_unit *u = &mis.units[0], *foe = &mis.units[1];
    memset(&mis, 0, sizeof mis);
    mis.unit_count = 2;
    mis.suit = s->suit;
    memcpy(mis.squadmates, s->mates, sizeof mis.squadmates);
    memcpy(mis.weapons, s->weapons, sizeof mis.weapons);
    mis.mission_start = s->glider ? 2 : 0;
    u->type_id = (uint16_t)(s->mine ? 100 : s->type);
    u->flags = s->mine ? 0x20u : 0u;
    u->squad_size = (uint8_t)s->members;
    u->side = (uint8_t)s->side;
    u->formation = (uint8_t)s->formation;
    u->angles[0] = s->heading;
    memcpy(u->world_pos, s->pos, sizeof u->world_pos);
    foe->type_id = 1020;
    foe->squad_size = FOES;
    foe->side = 1;
    foe->angles[0] = s->heading;
    memcpy(foe->world_pos, s->foes[0], sizeof foe->world_pos);
    g_w.seed = s->seed;
    (void)ow_ua_build(ua, &mis, s->mine ? s->members : 0, &g_w.seed);
    g_w.heard = ua->marines.noises;
    (void)ow_ua_materialize(ua, 0, s->pos, ua->squads[0].ang);
    ua->marines.turn = s->turn;
    ua->marines.turn_ticks = s->turn_ticks;
    for (i = 0; i < s->members; i++) {
        ua->squads[0].m[i].marine.quiet = s->quiet[i];
        ua->squads[0].m[i].marine.unhurt = s->unhurt[i];
    }
    memcpy(g_w.player, s->player, sizeof g_w.player);
    memcpy(g_w.foe_at, s->foes, sizeof g_w.foe_at);
    memset(g_w.run, 0, sizeof g_w.run);
    memset(g_w.foe_run, 0, sizeof g_w.foe_run);
    g_w.heading = 0;
    memset(w, 0, sizeof *w);
    w->nav_pos = (const int32_t (*)[3])g_w.s.navs;
    w->nav_count = NAVS;
    w->ray_hit = world_ray;
    w->turned = world_turned;
    w->launch = world_launch;
    w->player_pos = g_w.player;
    w->player_actor = (int16_t)(s->members + FOES);
    w->cease_fire = s->cease;
    w->bottom = &g_w.s.bottom;
    set_order(&s->order);
    g_w.wanted = s->order;
}

static void put_marine(const ow_unit_actors *ua, const ow_ua_member *mb)
{
    static const int16_t nowhere[3] = {0, 0, 0};
    const ow_marine *m = &mb->marine;
    int i;
    put(m->hp);
    put(mb->rank);
    put(mb->signature);
    put3(mb->hy.pos);
    put3s(mb->hy.ang);
    put3(m->goal);
    put(m->hold);
    put3(m->hold_pos);
    put(m->blind);
    put3s(m->hp >= 1 ? m->look : nowhere);
    put(m->mark.set);
    put(m->mark.set ? m->mark.actor : -1);
    put3(m->move);
    put(m->detour);
    put(m->sweep);
    put(m->offset);
    put(m->divisor);
    put3(m->velocity);
    put((int32_t)m->mode);
    put(m->thrust);
    put(m->burst_wait);
    put(m->in_use);
    for (i = 0; i < OW_MARINE_GUNS; i++) {
        put(m->gun[i].ammo);
        put(m->gun[i].cooldown);
        put(m->gun[i].recharge);
    }
    put(m->fired);
    put(m->idle);
    put(m->clip);
    put(m->clip_time);
    put(m->quiet);
    put(m->unhurt);
    put(m->told);
    put(m->insults);
    put(m->grudge);
    put(m->anger);
    put(m->warned);
    put3s(ua->vis_ang[mb->visual]);
    put3(mb->hy.model.pos);
    put(mb->hy.model.dirty);
}

static void put_squad(void)
{
    const ow_unit_actors *ua = &g_w.ua;
    const ow_ua_squad *sq = &ua->squads[0];
    const ow_marine_common *common = &ua->marines;
    const int noises = (int)(common->noises - g_w.heard);
    int32_t heard[4 * OW_ACTOR_NOISES];
    int i;
    for (i = 0; i < noises && i < OW_ACTOR_NOISES; i++) {
        const ow_actor_noise *n = &common->noise[(g_w.heard + (uint32_t)i) % OW_ACTOR_NOISES];
        heard[4 * i] = n->id;
        memcpy(&heard[4 * i + 1], n->pos, sizeof n->pos);
    }
    g_w.heard = common->noises;
    put((int32_t)g_w.seed);
    put((int32_t)mix(g_w.calls, g_w.called));
    put(g_w.called / 2);
    put((int32_t)mix(heard, 4 * noises));
    put(noises);
    put(sq->living);
    put(sq->escort);
    put(sq->side);
    put(g_w.w.order.command);
    put(g_w.w.order.target);
    put(common->turn);
    put(common->turn_ticks);
    put(common->voice.line);
    put(common->voice.elapsed);
    put(common->voice.speaker);
    put(common->voice.source);
    put(common->voice.variant);
    for (i = 0; i < sq->members; i++)
        put_marine(ua, &sq->m[i]);
    if (g_w.s.parade) {
        put(g_w.wanted.command);
        put(g_w.wanted.target);
        put(g_w.wanted.len);
        put(g_w.wanted.nav[0]);
        put(g_w.w.cease_fire);
    }
}

static void tick(const changes *c)
{
    static const ow_hy_order_view regroup = {9, 0, 1, {0}};
    const ow_hy_order_view revenge = {3, 0, 0, {g_w.s.own}};
    ow_unit_actors *ua = &g_w.ua;
    ow_ua_squad *sq = &ua->squads[0];
    ow_hy_world *w = &g_w.w;
    int16_t ang[3] = {0, 0, 0};
    int32_t mat[9];
    int i, k;
    g_w.called = 0;
    w->dt_ticks = c->dt;
    if (c->runs) memcpy(g_w.run, c->run, sizeof g_w.run);
    if (c->foes_run) memcpy(g_w.foe_run, c->foe_run, sizeof g_w.foe_run);
    for (k = 0; k < 3; k++) {
        g_w.player[k] += g_w.run[k];
        for (i = 0; i < FOES; i++)
            g_w.foe_at[i][k] += g_w.foe_run[k];
    }
    g_w.heading += c->turn;
    ang[2] = (int16_t)g_w.heading;
    w->player_ang = ang;
    ow_col_angles_to_matrix(ang, mat);
    w->player_mat = mat;
    for (i = 0; i < FOES; i++)
        memcpy(ua->squads[1].m[i].hy.pos, g_w.foe_at[i], sizeof g_w.foe_at[i]);
    if (c->targets) {
        sq->target_kind = (uint8_t)c->target_kind;
        sq->target_index = (int16_t)(g_w.s.members + c->target);
    }
    if (c->steps) w->squad_step = c->step;
    if (c->arrives) w->arrived = (uint32_t)c->arrived;
    if (c->orders && sq->side == g_w.s.side) set_order(&c->order);
    if (c->commands) {
        sq->first_actor += g_w.s.others;
        (void)ow_marine_command(ua, c->command, c->whom < 0 ? -1 : g_w.s.foe, g_w.s.own, g_w.s.woman, &g_w.wanted,
                                &w->cease_fire, &g_w.seed);
        sq->first_actor -= g_w.s.others;
    }
    if (c->hits) {
        const int32_t armour = (int32_t)ow_units_core_stats_get((uint16_t)(g_w.s.mine
            ? ow_marine_mate_type(g_w.s.suit, g_w.s.mates[c->who]) : g_w.s.type)).armor;
        const int32_t damage = c->damage - armour > c->least ? c->damage - armour : c->least;
        if (ow_marine_notice(ua, 0, c->who, c->weapon, c->by == 0, c->by == 0 ? 0 : 1, &g_w.seed))
            set_order(&revenge);
        (void)ow_marine_damage(ua, 0, c->who, damage, 0, &g_w.seed, NULL);
    }
    w->regroup = w->hp_lost = 0;
    ua->marines.left = 0;
    (void)ow_ua_tick(ua, 0, world_ground, NULL, 20, w, &g_w.seed, NULL, NULL);
    if (w->regroup) {
        ow_hy_order_view o = w->order;
        o.command = regroup.command;
        o.target = regroup.target;
        o.len = regroup.len;
        o.nav[0] = g_w.s.own;
        set_order(&o);
        g_w.wanted = o;
    } else if (g_w.s.parade && sq->escort) { /* 0x4121A7 */
        set_order(&g_w.wanted);
    }
    ow_marine_voice_tick(&ua->marines.voice, c->dt);
    ow_ua_impact_step(ua, c->dt);
    put_squad();
    end_row();
}

static void run(int kind, int command, int scenes, int ticks)
{
    changes c;
    int i, t;
    for (i = 0; i < scenes; i++) {
        pick_scene(&g_w.s, kind, command);
        begin_scene();
        for (t = 0; t < ticks; t++) {
            pick_changes(&c, &g_w.s, kind);
            tick(&c);
        }
    }
}

static void test_against_the_original(void)
{
    int i;
    for (i = 0; i < (int)(sizeof order_golden / sizeof order_golden[0]); i++) {
        begin("orders", i);
        run(ORDER_SCENE, i, SCENES, TICKS);
        CHECK(g_hash == order_golden[i].want, "%s: 0x%08X", order_golden[i].name, (unsigned)g_hash);
    }
    begin("mutiny", 5);
    run(MUTINY_SCENE, 5, MUTINIES, MUTINY_TICKS);
    CHECK(g_hash == mutiny_golden, "the mutinies: 0x%08X", (unsigned)g_hash);
    begin("rest", 5);
    run(REST_SCENE, 5, RESTS, REST_TICKS);
    CHECK(g_hash == rest_golden, "the rests: 0x%08X", (unsigned)g_hash);
    begin("commands", 5);
    run(COMMAND_SCENE, 5, PARADES, PARADE_TICKS);
    CHECK(g_hash == commands_golden, "the commands: 0x%08X", (unsigned)g_hash);
}

int main(void)
{
    g_rows = getenv("OW_MARINE_ROWS");
    test_against_the_original();
    fprintf(g_rows != NULL ? stderr : stdout, "test_marines: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
