/* test_hydran_squads.c - squads of Hydrans, crafts, turrets, vehicles and the
 * bosses (ow_hy_rules.c, ow_hy_ground_rules.c, ow_hy_flyer_rules.c,
 * ow_hy_vehicle_rules.c, ow_hy_boss_rules.c, ow_hydran.c) against outwars.exe
 *
 * tools/emulate_hydrans.py runs squads of each class in the original and
 * prints hydran_squads_golden.h; this makes the same scenes from the same
 * seed and compares the hash of what every member has kept after every tick.
 * With OW_HYDRAN_ROWS=TYPE the records of one class go to stdout as the
 * tool's --rows TYPE prints them. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "standalone/ow_formats.h"
#include "standalone/ow_music.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_unit_actors.h"
#include "standalone/ow_units_core.h"

#include "hydran_squads_golden.h"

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
static int g_rows, g_row, g_first; /* the class to print, or 0 */
static int32_t g_type;

static void put(int32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * i)) & 0xFFu)) * 0x01000193u;
    if (g_rows != g_type)
        return;
    if (g_first)
        printf("%d %d", (int)g_type, g_row);
    g_first = 0;
    printf(" %d", (int)v);
}

static void put3(const int32_t v[3]) { put(v[0]); put(v[1]); put(v[2]); }
static void put3s(const int16_t v[3]) { put(v[0]); put(v[1]); put(v[2]); }

static void end_row(void)
{
    if (g_rows == g_type) putchar('\n');
    g_row++;
    g_first = 1;
}

/* ---- a scene -------------------------------------------------------------- */

enum { HYDRANS = 8, OWN = 2, FOE = 5, NOBODY = 9 };

typedef struct scene {
    int which; /* in squad_golden */
    int32_t members, formation, side, pos[3], heading;
    int32_t navs[NAVS][3], radius[NAVS], spread[NAVS];
    int32_t foes[FOES][3], living, mates, mate[3], player[3];
    int16_t faces[4][3]; /* which way the player, his marines, the others and their squad look */
    int32_t salt, cover, walls, rise, holes, slopes, level, frame, pace;
    int unarmed, held, female, dies;
    int recalled; /* a script calls the squad back when the last one has died */
    int glides;   /* the player's glider is out */
    int32_t ammo; /* what the mission loads the first weapon of four classes with */
    int32_t guns; /* which of GUNS a turret or a vehicle has in place of its own */
    int32_t sweep, turn, part; /* how long a vehicle has been looking for a way round: 0, it has not */
    int32_t left; /* with how many hit points a boss begins: 0, with all */
    int32_t lean[2]; /* a queen's pitch and roll */
    ow_mis_bound bottom;
    ow_hy_order_view order;
    uint32_t seed;
} scene;

typedef struct changes {
    int32_t dt, run[3], foe_run[3], target_kind, target;
    int runs, foes_run, targets, orders, foes_target, jet, hits;
    ow_hy_order_view order;
    int32_t foe_target, foe_kind, foe_index; /* whom the first of the others is after, and what his
                                                squad's record says */
    int32_t who, damage, least;
    int lines_up;
    int32_t before, reach, side, off;
    int glider, tilts; /* the glider out or in again; and a flyer looks up or down */
    int32_t tilt;
    int32_t lift;      /* how far above a turret or a boss everybody else is put */
    int steps, arrives, there; /* a vehicle's squad goes on to another nav point, and one of it is there */
    int32_t step, first;
} changes;

static const int32_t NEAR_BY[3] = {300, 2500, 12000};

static void span3_from(int32_t out[3], const int32_t from[3], int32_t xy, int32_t z)
{
    out[0] = from[0] + span(xy);
    out[1] = from[1] + span(xy);
    out[2] = from[2] + span(z);
}

static int flies(int32_t type)
{
    return type == 1040 || type == 1060 || type == 1200 || type == 1300 || type == 5012 || type == 5028;
}

static int winged(int32_t type) { return type == 1040 || type == 1060; }

/* The turrets and the vehicles, who have no rules; and those of them who drive */
static int plain(int32_t type) { return ow_hy_vehicle_type(type); }
static int drives(int32_t type) { return plain(type) && type != 1100 && type != 1240; }

static int boss(int32_t type) { return type == 1000 || type == 1140 || ow_hy_queen_type(type); }

/* What a turret or a vehicle never has, but its code knows */
#define GUNS 6
static const int guns[GUNS][2] = {{0, 3}, {12, 13}, {2, 10}, {11, 15}, {18, 0}, {33, 32}};

/* The order of the draws is emulate_hydrans.py's (order). */
static void pick_order(ow_hy_order_view *o, int which)
{
    static const uint8_t units[4] = {OWN, FOE, FOE, NOBODY};
    static const uint8_t route[2] = {2, 3}, whom[4] = {0, 0, 0, 2}, where[4] = {2, 5, 5, 0};
    static const uint8_t about[4] = {0, 0, 2, 3}, behind[4] = {0, 0, 2, 1};
    uint8_t unit;
    int i;
    memset(o, 0, sizeof *o);
    o->command = squad_golden[which].order[pick(squad_golden[which].orders)];
    if (drives(squad_golden[which].type) && (o->command == 3 || o->command == 4 || o->command == 8))
        o->target = o->command == 8 ? behind[pick(4)] : about[pick(4)];
    else
        o->target = o->command <= 2 ? route[pick(2)] : o->command == 3 ? whom[pick(4)] : where[pick(4)];
    unit = units[pick(4)];
    for (i = 0; i < 4; i++)
        o->nav[i] = (uint8_t)pick(NAVS);
    o->len = (uint8_t)(1 + pick(4));
    if (o->command == 3 || o->command == 4 || o->command == 8 || o->command == 9)
        o->nav[0] = unit;
    for (i = o->len; i < 4; i++)
        o->nav[i] = 0;
}

static void pick_scene(scene *s, int which)
{
    static const int32_t sides[5] = {1, 1, 1, 0, 2}, covers[4] = {0, 0, 1, 4}, walls[3] = {0, 1, 3};
    static const int32_t rises[3] = {0, 24, 90}, holes[6] = {0, 0, 0, 1, 1, 16};
    static const int32_t slopes[3] = {0, 2, 6}, depths[3] = {2000, 4000, 20000};
    int32_t near_by;
    int i;
    memset(s, 0, sizeof *s);
    s->which = which;
    s->members = 1 + pick(5);
    s->formation = pick(8);
    s->side = sides[pick(5)];
    s->pos[0] = span(16000);
    s->pos[1] = span(16000);
    s->pos[2] = span(2000);
    s->heading = pick(360);
    near_by = NEAR_BY[pick(3)];
    for (i = 0; i < NAVS; i++) {
        span3_from(s->navs[i], s->pos, near_by, 300);
        s->radius[i] = 100 + pick(2000);
        s->spread[i] = 100 + pick(4000);
    }
    for (i = 0; i < FOES; i++) span3_from(s->foes[i], s->pos, near_by, 300);
    s->living = pick(FOES + 1);
    near_by = NEAR_BY[pick(3)];
    s->mates = pick(MATES + 1);
    span3_from(s->mate, s->pos, near_by, 200);
    near_by = NEAR_BY[pick(3)];
    span3_from(s->player, s->pos, near_by, 200);
    for (i = 0; i < 4; i++) {
        s->faces[i][0] = (int16_t)span(300);
        s->faces[i][1] = (int16_t)span(300);
        s->faces[i][2] = (int16_t)span(2047);
    }
    s->salt = pick(0x8000);
    s->cover = covers[pick(4)];
    s->walls = walls[pick(3)];
    s->rise = rises[pick(3)];
    s->holes = holes[pick(6)];
    s->slopes = slopes[pick(3)];
    s->level = s->pos[2] - 96 - pick(2) * 600;
    s->bottom.value = (s->pos[2] - depths[pick(3)]) >> 5;
    s->bottom.type = (uint8_t)(1 + pick(2));
    s->unarmed = pick(8) == 0;
    s->held = pick(8) == 0;
    s->female = pick(2);
    s->dies = pick(6) == 0;
    s->recalled = pick(3) == 0;
    pick_order(&s->order, which);
    s->seed = (uint32_t)pick(0x8000) << 16;
    s->seed |= (uint32_t)pick(0x8000);
    s->frame = pick(1000);
    s->pace = pick(3);
    if (flies(squad_golden[which].type)) { /* on more levels than one */
        static const int32_t heights[3] = {0, 1000, 5000};
        s->glides = pick(3) == 0;
        s->level -= heights[pick(3)];
        for (i = 0; i < NAVS; i++) s->navs[i][2] += span(2500);
        for (i = 0; i < FOES; i++) s->foes[i][2] += span(2500);
        s->mate[2] += span(2500);
        s->player[2] += span(2500);
        for (i = pick(4) == 0 ? 0 : NAVS; i < NAVS; i++) { /* a long way to go */
            s->navs[i][0] += 4 * span(15000);
            s->navs[i][1] += 4 * span(15000);
        }
        if (pick(4) == 0) /* and the player is far off */
            s->player[0] += 4 * span(15000);
        if (pick(4) == 0) /* the world ends where they are */
            s->bottom.value = (s->pos[2] + span(600)) >> 5;
    } else if (plain(squad_golden[which].type)) {
        for (i = 0; i < NAVS; i++) s->navs[i][2] += span(2500);
        for (i = 0; i < FOES; i++) s->foes[i][2] += span(2500);
        s->mate[2] += span(2500);
        s->player[2] += span(2500);
        if (pick(4) == 0)
            s->player[0] += 4 * span(15000);
        if (pick(4) == 0)
            s->bottom.value = (s->pos[2] + span(600)) >> 5;
    }
    s->guns = plain(squad_golden[which].type) ? pick(2 * GUNS) : GUNS;
    if (drives(squad_golden[which].type)) {
        static const int32_t parts[4] = {1, -1, 0x781, -0x781};
        s->sweep = pick(4) ? 1 + pick(18) : 0;
        s->turn = span(s->sweep);
        s->part = parts[pick(4)];
    }
    if (squad_golden[which].type == 1040 || squad_golden[which].type == 1090 ||
        squad_golden[which].type == 1150 || squad_golden[which].type == 1260)
        s->ammo = pick(3);
    if (boss(squad_golden[which].type)) {
        static const int32_t left[5] = {0, 240, 120, 40, 12};
        for (i = 0; i < NAVS; i++) s->navs[i][2] += span(2500);
        for (i = 0; i < FOES; i++) s->foes[i][2] += span(2500);
        s->mate[2] += span(2500);
        s->player[2] += span(2500);
        if (pick(4) == 0)
            s->player[0] += 4 * span(15000);
        s->left = left[pick(5)];
        if (s->left) s->left = 1 + pick(s->left);
        if (squad_golden[which].type != 1000) { /* alone, as in the game */
            s->members = 1;
            s->recalled = 0;
        }
        if (ow_hy_queen_type(squad_golden[which].type)) { /* one hangs from a wall */
            static const int32_t pitches[4] = {0, -90, 90, 25}, rolls[4] = {0, 0, -90, 40};
            s->lean[0] = pitches[pick(4)];
            s->lean[1] = rolls[pick(4)];
        }
    }
}

static void pick_changes(changes *c, const scene *s)
{
    /* one tick in so many by the scene's pace; at pace 0 nobody runs */
    static const int32_t line_ups[3] = {40, 4, 15};
    static const int32_t dts[7] = {1, 1, 2, 2, 2, 3, 4}, none[3] = {0, 0, 0};
    /* the distances and angles that the rules ask for, the last eight only the flyers' */
    static const int32_t edges[28] = {0, 1, 0x38, 0x39, -0x38, -0x39, 0xE2, 0xE3, 0xE4, -0xE2, -0xE3, -0xE4,
                                      0x71, 0x72, -0x71, -0x72, 0x155, 0x156, -0x155, -0x156,
                                      0x11C, 0x11D, -0x11C, -0x11D, 0x200, 0x201, -0x200, -0x201};
    memset(c, 0, sizeof *c);
    c->dt = dts[pick(7)];
    c->runs = pick(8) == 0;
    if (c->runs) span3_from(c->run, none, 50, 4);
    c->foes_run = pick(8) == 0;
    if (c->foes_run) span3_from(c->foe_run, none, 40, 4);
    if (s->pace == 0) c->runs = c->foes_run = 0;
    c->targets = pick(10) == 0;
    if (c->targets) {
        c->target_kind = pick(3) != 0;
        c->target = pick(MATES + FOES + 1);
    }
    c->orders = pick(40) == 0;
    if (c->orders) pick_order(&c->order, s->which);
    c->foes_target = pick(20) == 0;
    if (c->foes_target) {
        c->foe_target = pick(MATES + FOES + 2) - 1;
        c->foe_kind = pick(3);
        c->foe_index = pick(MATES + FOES + 1);
    }
    c->lines_up = pick(line_ups[s->pace]) == 0;
    if (c->lines_up) {
        c->before = pick(s->members);
        c->reach = squad_golden[s->which].reach[pick(squad_golden[s->which].reaches)];
        c->reach += pick(2);
        c->side = 1 - 2 * pick(2);
        c->off = edges[pick(20)];
    }
    c->jet = pick(20) == 0;
    c->hits = pick(12) == 0;
    if (c->hits) {
        c->who = pick(s->members);
        c->damage = pick(12);
        c->least = pick(3);
        if (pick(4) == 0)
            c->damage += 10 + 10 * pick(6);
    }
    if (flies(squad_golden[s->which].type)) {
        c->glider = pick(40) == 0;
        c->tilts = c->lines_up;
        if (c->lines_up) {
            c->off = edges[pick(28)];
            c->tilt = edges[pick(28)];
        }
    }
    if (plain(squad_golden[s->which].type) && c->targets && pick(6) == 0)
        c->target_kind = 2; /* as the rules of other classes leave it */
    if (plain(squad_golden[s->which].type) && c->lines_up) {
        static const int32_t more[18] = {8, 9, -8, -9, 0x10, 0x11, 0x100, 0x101, 0x10C, 0x10D, 0x118, 0x119,
                                         -0x118, -0x119, 0x7FF, 0x800, -0x7FF, -0x800};
        static const int32_t lifts[8] = {0, 0, 300, -300, 1500, -1500, 4000, 12000};
        const int32_t e = pick(38);
        c->off = e < 20 ? edges[e] : more[e - 20];
        c->lift = lifts[pick(8)];
    }
    if (drives(squad_golden[s->which].type)) {
        c->steps = pick(30) == 0;
        if (c->steps) c->step = pick(4);
        c->arrives = pick(15) == 0;
        if (c->arrives) {
            c->first = pick(s->members);
            c->there = pick(2);
        }
    }
    if (boss(squad_golden[s->which].type) && c->lines_up) {
        static const int32_t lifts[2][8] = {{0, 0, 300, -300, 1500, -1500, 4000, 12000},
                                            {-1696, -1696, -1696, 0, 300, -3000, 1500, 4000}};
        c->lift = lifts[ow_hy_queen_type(squad_golden[s->which].type)][pick(8)];
    }
}

/* ---- the world ------------------------------------------------------------ */

/* Somebody who is not of the squad, as his record says, which stays as it is
 * while a flying berzerker has him */
typedef struct other {
    int32_t pos[3];
    int16_t ang[3];
    int held;
} other;

typedef struct world {
    ow_unit_actors ua;
    ow_hy_world w;
    ow_hy_captive captive;
    ow_hy_ward foe;
    scene s;
    uint32_t seed;
    int32_t player[3], run[3], foe_run[3], foe_at[FOES][3];
    int32_t own_at[3]; /* his marines' squad: where he was after the last update */
    other others[MATES + FOES + 1]; /* in the order of the list of actors: the player is the last */
    int32_t calls[4096];
    int called;
    uint32_t heard; /* how many of the actors' noises the records have */
    struct {
        int32_t beat[2], glide;
        uint32_t seed;
    } flap; /* what the models of those with wings keep for them */
} world;

static world g_w;

/* The list of actors: the squad, the player's marines, the others, the player */
static int32_t actor_mate(void) { return g_w.s.members; }
static int32_t actor_player(void) { return g_w.s.members + MATES + FOES; }

static other *other_of(int32_t index)
{
    index -= g_w.s.members;
    return index >= 0 && index <= MATES + FOES ? &g_w.others[index] : NULL;
}

static void called(int32_t what, uint32_t h)
{
    if (g_w.called + 2 <= (int)(sizeof g_w.calls / sizeof g_w.calls[0])) {
        g_w.calls[g_w.called++] = what;
        g_w.calls[g_w.called++] = (int32_t)h;
    }
}

static int world_ray(void *user, const int32_t a[3], const int32_t b[3], int *id)
{
    static const int ids[4] = {0, 0, 4321, 77};
    int32_t v[7];
    uint32_t h;
    (void)user;
    memcpy(v, a, 3 * sizeof *v);
    memcpy(v + 3, b, 3 * sizeof *v);
    v[6] = g_w.s.salt;
    h = mix(v, 7);
    called(1, h);
    *id = ids[h >> 4 & 3u];
    return (int32_t)(h % 8u) < g_w.s.cover;
}

static void world_probe(void *user, const int32_t a[3], const int32_t b[3], int32_t margin, ow_hy_ray *out)
{
    int32_t v[8];
    uint32_t h;
    int k;
    (void)user;
    memcpy(v, a, 3 * sizeof *v);
    memcpy(v + 3, b, 3 * sizeof *v);
    v[6] = margin;
    v[7] = g_w.s.salt;
    h = mix(v, 8);
    called(2, h);
    memset(out, 0, sizeof *out);
    if ((int32_t)(h % 8u) >= g_w.s.walls)
        return;
    out->flags = (uint8_t)(1u | 4u * (h >> 4 & 1u));
    out->normal[0] = (int32_t)((h >> 5) % 8193u) - 4096;
    out->normal[1] = (int32_t)((h >> 9) % 8193u) - 4096;
    out->normal[2] = -(int32_t)((h >> 13) % 4097u);
    for (k = 0; k < 3; k++)
        out->pos[k] = (a[k] + b[k]) >> 1;
}

static void world_ground(void *user, const int32_t p[3], int32_t up, int32_t down, ow_hy_ground *out)
{
    int32_t v[5], square[3], z;
    uint32_t h;
    (void)user;
    memcpy(v, p, 3 * sizeof *v);
    v[3] = up;
    v[4] = down;
    called(3, mix(v, 5));
    square[0] = p[0] >> 9;
    square[1] = p[1] >> 9;
    square[2] = g_w.s.salt;
    h = mix(square, 3);
    z = g_w.s.level + ((int32_t)((h >> 8) % 5u) - 2) * g_w.s.rise;
    memset(out, 0, sizeof *out);
    if ((int32_t)(h % 16u) < g_w.s.holes || z < p[2] - 32 * down || z > p[2] + 32 * up) {
        out->z = -320000;
        out->n[2] = -4096;
        return;
    }
    out->z = z;
    out->n[0] = (int16_t)((int32_t)((h >> 16) % 1201u) - 600);
    out->n[1] = (int16_t)((int32_t)((h >> 20) % 1201u) - 600);
    out->n[2] = (int32_t)((h >> 12) % 16u) < g_w.s.slopes ? -700 : -3900;
    out->heightfield = (int32_t)(h >> 28 & 1u);
}

static void world_event(ow_hy_world *w, int32_t kind, int32_t a, int32_t b, int32_t c, int32_t d)
{
    const int32_t v[5] = {kind, a, b, c, d};
    (void)w;
    called(4, mix(v, 5));
}

static void world_puff(void *user, const int32_t pos[3], int32_t size, int32_t light)
{
    const int32_t v[6] = {pos[0], pos[1], pos[2], size, 2, light}; /* always of the second kind */
    (void)user;
    called(7, mix(v, 6));
}

/* What his unit's events hear of a member, as ow_sim_unit_hit and
 * ow_sim_unit_dies tell it: hurt (2) or only hit (1), and the last one's death */
static void member_hit(void *user, int32_t lost)
{
    (void)user;
    world_event(NULL, 1, HYDRANS, lost > 0 ? 2 : 1, 0, 0);
}

static void last_died(ow_hy_world *w)
{
    world_event(w, 1, HYDRANS, 3, 0, 0);
    if (g_w.s.recalled)
        ow_ua_revive(&g_w.ua, 0u, g_w.s.pos, ow_units_core_stats_get((uint16_t)g_type).max_hp);
}

static void member_died(void *user)
{
    ow_hy_laborer *l = &((ow_ua_member *)user)->lab;
    if (!l->flyer) /* ai_member_died; the original's flying berzerker keeps whom it has */
        ow_hy_assassin_release(l, &g_w.captive);
    if (g_w.ua.squads[0].over)
        last_died(NULL);
}

/* The player's damage slot, and what is heard of him */
static int player_hurt(void *user, int32_t damage, int32_t least)
{
    const int32_t v[3] = {actor_player(), damage, least};
    (void)user;
    called(6, mix(v, 3));
    return g_w.s.dies;
}

static void player_sound(void *user, int32_t id)
{
    (void)user;
    ow_actor_noise_add(&g_w.ua.marines, id, g_w.captive.pos, 0);
}

/* Whose place that is, by the list of actors; a nav point's is below -9 */
static int32_t whom(int32_t kind, int32_t actor)
{
    switch (kind) {
    case 1: return actor_player();
    case 3: return actor;
    case 4: return -10 - actor;
    case 5: return -2;
    default: return 0x7FFF;
    }
}

static int world_launch(const ow_hy_world *w, const ow_hy_shot *shot)
{
    int32_t v[8];
    uint32_t h;
    (void)w;
    v[0] = shot->weapon;
    memcpy(v + 1, shot->from, 3 * sizeof *v);
    v[4] = shot->ang[0];
    v[5] = shot->ang[1];
    v[6] = shot->ang[2];
    v[7] = shot->target_kind != 0 ? whom(shot->target_kind, shot->target_actor) : 0;
    h = mix(v, 8);
    called(5, h);
    if (h % 8u == 0u)
        return 0;
    ow_unit_rand_skip(&g_w.seed, h >> 8 & 3u);
    return 1;
}

static int world_actor(void *user, int32_t index, int32_t out[3])
{
    const other *o = other_of(index);
    (void)user;
    if (index < g_w.s.members) /* one of its own, as long as the squad's record names nobody */
        return ow_ua_actor_pos(&g_w.ua, index, out);
    if (o == NULL || index == actor_player())
        return 0;
    memcpy(out, o->pos, sizeof o->pos);
    return 1;
}

static int world_actor_faces(void *user, int32_t index, int16_t out[3])
{
    const other *o = other_of(index);
    (void)user;
    if (index < g_w.s.members)
        return ow_ua_actor_ang(&g_w.ua, index, out);
    if (o == NULL || index == actor_player())
        return 0;
    memcpy(out, o->ang, sizeof o->ang);
    return 1;
}

static int world_grip(void *user, int32_t index, int hold)
{
    other *o = other_of(index);
    (void)user;
    if (index < g_w.s.members)
        return ow_ua_grip(&g_w.ua, index, hold);
    if (o == NULL)
        return 0;
    if (hold >= 0)
        o->held = hold;
    return o->held;
}

static void world_carry(void *user, int32_t index, const int32_t pos[3], const int16_t ang[3])
{
    other *o = other_of(index);
    (void)user;
    if (index < g_w.s.members)
        ow_ua_carry(&g_w.ua, index, pos, ang);
    if (o == NULL)
        return;
    memcpy(o->pos, pos, sizeof o->pos);
    memcpy(o->ang, ang, sizeof o->ang);
}

static int world_unit(void *user, int32_t unit, int32_t out[3])
{
    (void)user;
    if (unit != FOE && unit != OWN)
        return 0;
    memcpy(out, unit == FOE ? g_w.foe_at[0] : g_w.own_at, sizeof g_w.own_at);
    return 1;
}

static int world_unit_faces(void *user, int32_t unit, int16_t out[3])
{
    (void)user;
    if (unit != FOE)
        return 0;
    memcpy(out, g_w.s.faces[3], sizeof g_w.s.faces[3]);
    return 1;
}

static int world_ward(void *user, int32_t unit, ow_hy_ward *out)
{
    (void)user;
    *out = g_w.foe;
    return unit == FOE;
}

/* The damage slot of one of the squad */
static void hurt(int32_t who, int32_t damage, int32_t least)
{
    ow_ua_squad *sq = &g_w.ua.squads[0];
    const ow_ua_witness told = {member_hit, member_died, &sq->m[who], NULL};
    (void)ow_ua_member_damage(&g_w.ua, 0, who, damage, least, ow_units_core_stats_get((uint16_t)sq->type).armor, 0,
                              &g_w.seed, &told);
}

/* The first in the list is one of its own here too. */
static void world_strike(ow_hy_world *w, int32_t actor, int32_t damage, int32_t least)
{
    const int32_t v[3] = {actor, damage, least};
    (void)w;
    if (actor < g_w.s.members)
        hurt(actor, damage, least);
    else
        called(6, mix(v, 3));
}

static void set_order(const ow_hy_order_view *o)
{
    ow_hy_world *w = &g_w.w;
    w->order = *o;
    w->order_unit_is_player = o->nav[0] == OWN;
    w->order_unit_pos = o->nav[0] == FOE && g_w.s.living > 0 ? g_w.foe_at[0] : NULL;
    w->order_actor = (int16_t)(g_w.s.members + MATES); /* the first of them */
}

/* What they tell the music, which has nobody else to go by here */
static ow_sim g_listens;

static void world_enemy(void *user, int32_t kind, int32_t away, int32_t range, int sees)
{
    ow_music_enemy((ow_sim *)user, kind, away, range, sees);
}

static void world_last_fight(void *user) { ((ow_sim *)user)->sounds.sting = 1; }

static void begin_scene(void)
{
    static ow_mis_mission mis;
    const scene *s = &g_w.s;
    ow_unit_actors *ua = &g_w.ua;
    ow_hy_world *w = &g_w.w;
    int i;
    ow_mis_unit *u = &mis.units[0], *own = &mis.units[1], *foe = &mis.units[2];
    memset(&mis, 0, sizeof mis);
    mis.unit_count = 3;
    u->type_id = (uint16_t)squad_golden[s->which].type;
    u->squad_size = (uint8_t)s->members;
    u->side = (uint8_t)s->side;
    u->formation = (uint8_t)s->formation;
    u->angles[0] = s->heading;
    u->angles[1] = s->lean[0];
    u->angles[2] = s->lean[1];
    u->ammunition_type = s->ammo;
    memcpy(u->world_pos, s->pos, sizeof u->world_pos);
    own->type_id = foe->type_id = 100;
    own->squad_size = MATES;
    foe->squad_size = FOES;
    foe->side = s->side ? 0 : 1;
    memcpy(own->world_pos, s->mate, sizeof own->world_pos);
    memcpy(foe->world_pos, s->foes[0], sizeof foe->world_pos);
    g_w.seed = s->seed;
    (void)ow_ua_build(ua, &mis, 0, &g_w.seed);
    memset(&g_w.flap, 0, sizeof g_w.flap);
    for (i = 0; i < s->members; i++) {
        ow_hy_laborer *l = &ua->squads[0].m[i].lab;
        if (s->guns < GUNS)
            ow_hy_arm(l, guns[s->guns][0], guns[s->guns][1]);
        if (s->sweep) {
            l->drive.sweep = 0x71 * s->sweep;
            l->drive.turn = 0x71 * s->turn;
            l->drive.part = s->part;
        }
        if (s->left && s->left < l->hp)
            l->hp = s->left;
    }
    g_w.heard = ua->marines.noises;
    (void)ow_ua_materialize(ua, 0, s->pos, ua->squads[0].ang);
    memcpy(g_w.player, s->player, sizeof g_w.player);
    memcpy(g_w.foe_at, s->foes, sizeof g_w.foe_at);
    memcpy(g_w.own_at, s->mate, sizeof g_w.own_at);
    memset(g_w.run, 0, sizeof g_w.run);
    memset(g_w.foe_run, 0, sizeof g_w.foe_run);
    memset(w, 0, sizeof *w);
    w->nav_pos = (const int32_t (*)[3])g_w.s.navs;
    w->nav_radius = g_w.s.radius;
    w->nav_deviation = g_w.s.spread;
    w->nav_count = NAVS;
    w->ray_hit = world_ray;
    w->probe = world_probe;
    w->launch = world_launch;
    w->post_event = world_event;
    w->puff = world_puff;
    w->last_died = last_died;
    w->strike = world_strike;
    w->actor_pos = world_actor;
    w->actor_ang = world_actor_faces;
    w->grip = world_grip;
    w->carry = world_carry;
    w->unit_pos = world_unit;
    w->unit_ang = world_unit_faces;
    w->ward = world_ward;
    memset(&g_w.foe, 0, sizeof g_w.foe);
    g_w.foe.living = s->living;
    g_w.foe.actor = s->members + MATES;
    memset(g_w.others, 0, sizeof g_w.others);
    w->player_pos = g_w.others[MATES + FOES].pos;
    w->player_ang = g_w.others[MATES + FOES].ang;
    w->listener_pos = g_w.player;
    w->enemy = world_enemy;
    w->last_fight = world_last_fight;
    w->music_user = &g_listens;
    w->player_actor = actor_player();
    w->player_gliding = s->glides;
    w->has_mate = s->mates > 0;
    w->mate_actor = actor_mate();
    w->unarmed = s->unarmed;
    memset(&g_w.captive, 0, sizeof g_w.captive);
    g_w.captive.held = (uint8_t)s->held;
    g_w.captive.female = (uint8_t)s->female;
    g_w.captive.hurt = player_hurt;
    g_w.captive.sound = player_sound;
    w->captive = &g_w.captive;
    w->unit_id = HYDRANS;
    w->frame_count = (uint32_t)s->frame;
    w->bottom = &g_w.s.bottom;
    set_order(&s->order);
}

static void put_guns(const ow_hy_laborer *l, int count)
{
    int k;
    for (k = 0; k < count; k++) {
        const int armed = k == 0 ? l->capacity > 0 : l->second.capacity > 0;
        put(!armed ? 0 : k == 0 ? l->magazine : l->second.magazine);
        put(!armed ? 0 : k == 0 ? l->cooldown : l->second.cooldown);
        put(!armed ? 0 : k == 0 ? l->recharge : l->second.recharge);
    }
}

/* What only some of the flyers keep */
static void put_craft(const ow_hy_laborer *l)
{
    switch (l->type) {
    case 1040:
    case 1060:
        put(l->growl_timer);
        put(l->growl_sound);
        put(l->beat_frame);
        put(l->wing_motion);
        if (l->type == 1060) break;
        put(l->holding);
        put(l->captive);
        break;
    case 1300:
        put(l->started);
        break;
    case 5012:
    case 5028:
        put(l->engine_was);
        put(l->engine_on);
        break;
    default:
        break;
    }
}

static void put_hover(const ow_hy_hover_counter *h)
{
    put(h->fresh);
    put(h->returning);
    put(h->direction);
    put(h->count);
    put(h->limit);
}

/* A queen's target, her weapons, her shell and her gun, what all of her class
 * share, and what is left of her model */
static void put_queen(const ow_hy_laborer *l, const ow_hy_actor *a)
{
    const ow_hy_queen *q = &l->queen;
    const ow_hy_queens *all = &g_w.ua.queens[l->type == 1270];
    put(whom(l->target, l->target_actor));
    put_guns(l, l->type == 1270 ? 2 : 1);
    put(q->mode);
    put(q->frame);
    put(q->open);
    put(q->ready);
    put(q->hurt);
    put(q->aimed);
    put(q->open_frames);
    put3s(q->gun);
    put3(q->muzzle);
    put(l->last_hp);
    put_hover(&l->hover[0]);
    put_hover(&l->hover[1]);
    put(all->cried);
    put(all->burst);
    put(all->wait);
    put(all->cry);
    put(all->sunk);
    put(q->stage);
    put(a->motion.shown_frame);
}

/* What only some classes keep, and the motion and its frame */
static void put_special(const ow_hy_laborer *l, const ow_hy_actor *a)
{
    int i;
    if (l->flyer) {
        put_craft(l);
        return;
    }
    switch (l->type) {
    case 1000:
        put(l->cried);
        break;
    case 1140:
        put(l->growl_timer);
        put(l->growl_sound);
        put3(l->hunt_seen_at);
        for (i = 0; i < OW_HY_RAIL_GUNS; i++) put(l->rail.fires[i]);
        for (i = 0; i < OW_HY_RAIL_GUNS; i++) {
            put(l->rail.gun[i].magazine);
            put(l->rail.gun[i].cooldown);
            put(l->rail.gun[i].recharge);
        }
        for (i = 0; i < 3; i++) put_hover(&l->hover[i]);
        put(l->rail.roared);
        break;
    case 1250:
        put(l->dashed);
        put(l->motion_was);
        break;
    case 1260:
        put(whom(l->ward, l->ward_actor));
        put(l->first_guard);
        put(l->promoted);
        put(l->growl_timer);
        put(l->growl_sound);
        break;
    default:
        put(l->growl_timer);
        if (l->type != 1190) put(l->growl_sound);
        if (l->type != 1150 && l->type != 1160) break;
        put(l->growl_other);
        put(l->rage);
        put(l->rage_was);
        put(l->rage_changed);
        break;
    }
    put(a->motion.now);
    put(a->motion.next);
    put(a->motion.now >= 0 ? a->motion.frame : 0);
    if (l->assassin) {
        put(l->holding);
        put(l->hold_frames);
        put(l->hold_limit);
        put3(l->hold_point);
        put(g_w.captive.held);
        put3(g_w.captive.pos);
        put3(g_w.captive.vel);
        put3(g_w.captive.ang_vel);
    }
}

/* What the steering of both kinds has in common */
static void put_aims(const ow_hy_laborer *l)
{
    const ow_hy_steer *s = &l->steer;
    put(s->probe);
    put(s->probe_base);
    put(s->avoid);
    put(s->avoid_step);
    put(s->side);
    put3s(s->heading);
    put3(s->point);
    put(s->state);
    put(s->active);
    put(l->steer_target == 1 ? 1 : l->steer_target == 2 ? whom(4, l->steer_nav)
        : l->steer_target == 3 ? whom(l->steer_tkind, l->steer_tidx) : 0x7FFF);
    put(s->mode);
    put(s->frames);
    put(s->duration);
    put3(s->wander);
}

static void put_walking(const ow_hy_laborer *l, const ow_hy_actor *a)
{
    const ow_hy_steer *s = &l->steer;
    put(l->en178);
    put(l->en17c);
    put(l->en180);
    put(l->en184);
    put(l->f168);
    put(l->threatened);
    put(l->route_step);
    put3(l->nav_pos);
    put(l->facing_target);
    put(l->last_hp);
    put(l->damaged);
    put3(l->hunt_point);
    put(a->falling);
    put(l->sight);
    put(l->threat_frames);
    put(l->hunt_frames);
    put(l->hunt_wait);
    put(l->hunt_kind);
    put(l->second_in_use);
    put(l->sees_target);
    put(a->body.mode);
    put(a->fall_frames);
    put(a->fell_long);
    put(a->body.ground_z);
    put3(a->body.neg_normal);
    put_aims(l);
    put(s->since_check);
    put(s->evade_frame);
    put(s->evade_frames);
    put(s->last_dist);
    put(s->evading);
    put3(s->last_pos);
    put(s->stuck);
}

/* The same for those who fly, who have most of it elsewhere */
static void put_flying(const ow_hy_laborer *l, const ow_hy_actor *a)
{
    int k;
    put(l->en178);
    put(l->en17c);
    put(l->en180);
    put(l->threatened);
    put(l->route_step);
    put3(l->nav_pos);
    put(l->facing_target);
    put(l->last_hp);
    put(l->damaged);
    put(l->low_hp);
    put(l->sight);
    put(l->threat_frames);
    put(l->hunt_frames);
    put(l->hunt_wait);
    put3(l->hunt_point);
    put(l->hunt_kind);
    put(l->sees_target);
    put(l->air_hunt);
    put(l->circling);
    put(a->placed);
    for (k = 0; k < 3; k++) put_hover(&l->hover[k]);
    put_aims(l);
    put(l->steer.pitch_offset);
}

/* A turret or a vehicle: its target, its weapons and its way */
static void put_plain(const ow_hy_laborer *l)
{
    const ow_hy_drive *v = &l->drive;
    put(whom(l->target, l->target_actor));
    put_guns(l, 2);
    if (!drives(l->type))
        return;
    put(v->wait);
    put3(v->goal);
    put3s(v->look);
    put(v->round);
    put3(v->way);
    put(v->sweep);
    put(v->turn);
    put(v->part);
    put(v->vel[0]);
    put(v->vel[1]);
    put(v->hold);
}

/* One who is dead keeps no more than his place and what his class has. */
static void put_member(const ow_unit_actors *ua, const ow_ua_member *mb)
{
    static const int32_t nowhere[3] = {0, 0, 0};
    static const int16_t none[3] = {0, 0, 0};
    const ow_hy_laborer *l = &mb->lab;
    const ow_hy_actor *a = &mb->hy;
    const ow_hy_brain *br = &a->brain;
    int i;
    put(mb->alive || ow_hy_queen_type(l->type) ? l->hp : 0);
    put(mb->rank);
    put(ow_hy_queen_type(l->type) && l->hp < 1 ? 0 : mb->signature);
    put3(a->pos);
    put3s(a->ang);
    put3s(mb->visual < 0 ? none : ua->vis_ang[mb->visual]);
    put3(mb->visual < 0 ? nowhere : a->model.pos);
    put(mb->visual >= 0 && a->model.dirty);
    if (plain(l->type)) {
        put_plain(l);
        return;
    }
    if (ow_hy_queen_type(l->type)) {
        put_queen(l, a);
        return;
    }
    if (!mb->alive) {
        put_special(l, a);
        return;
    }
    put(whom(l->target, l->target_actor));
    if (l->flyer)
        put_flying(l, a);
    else
        put_walking(l, a);
    /* the brain and the body */
    put(br->count);
    for (i = 0; i < br->count; i++) {
        const ow_hy_entry *e = &br->entry[i];
        put(br->state[i]);
        put(br->priority[i]);
        put(br->tag[i]);
        put3(e->vel);
        put(e->turn_rate);
        put(e->rate);
        put3s(e->ang);
        put(e->count);
        put(e->duration);
        put(e->f24);
    }
    put3(a->body.vel);
    put(a->body.rate);
    put3(a->body.world_vel);
    put3s(a->body.ang_vel);
    put(a->body.mode);
    put_guns(l, 2);
    put(mb->visual < 0 ? 0 : a->motion.shown);
    if (!l->flyer)
        put(mb->visual < 0 ? 0 : a->motion.shown_frame);
    put_special(l, a);
}

/* The player's body, and who hangs where, for the class that carries them off */
static void put_the_others(void)
{
    int i;
    put(g_w.captive.held);
    put3(g_w.captive.pos);
    put3s(g_w.captive.ang);
    put3(g_w.captive.vel);
    put3(g_w.captive.ang_vel);
    for (i = 0; i <= MATES + FOES; i++) {
        put(g_w.others[i].held);
        put3(g_w.others[i].pos);
        put3s(g_w.others[i].ang);
    }
}

/* The wings beat in their models (ow_anim.h), which are not here: ten frames
 * one after the other, each until 4 ticks are over, and for the assassin's
 * glide one of four until 9 are. */
static void flap(int32_t dt)
{
    int i;
    for (i = 0; i < 2; i++) {
        g_w.flap.beat[i] += dt;
        if (g_w.flap.beat[i] <= 4) continue;
        g_w.ua.wings[i].beat = (g_w.ua.wings[i].beat + 1) % 10;
        g_w.flap.beat[i] = 0;
    }
    g_w.flap.glide += dt;
    if (g_w.flap.glide <= 9) return;
    g_w.ua.wings[1].glide = ow_unit_rand(&g_w.flap.seed) % 4;
    g_w.flap.glide = 0;
}

static void put_music(void)
{
    ow_music *const m = &g_listens.music;
    int i;
    for (i = 0; i < 4; i++) put(m->enemies[i]);
    put(m->big);
    put(m->assassins);
    put(m->flyer);
    put(g_listens.sounds.sting);
    memset(m->enemies, 0, sizeof m->enemies);
    m->big = m->assassins = m->flyer = 0u;
    g_listens.sounds.sting = 0;
}

static void put_squad(void)
{
    ow_ua_squad *sq = &g_w.ua.squads[0];
    const ow_marine_common *common = &g_w.ua.marines;
    int32_t heard[4 * (OW_ACTOR_NOISES + OW_UA_MAX_MEMBERS)];
    int i, noises = 0;
    for (; g_w.heard != common->noises && noises < OW_ACTOR_NOISES; g_w.heard++) {
        const ow_actor_noise *n = &common->noise[g_w.heard % OW_ACTOR_NOISES];
        if (n->id < 0 || (n->voice != OW_HY_THERE && n->voice != OW_HY_HIS)) continue; /* it does not begin */
        heard[4 * noises] = n->id;
        memcpy(&heard[4 * noises + 1], n->pos, sizeof n->pos);
        noises++;
    }
    for (i = 0; i < sq->members; i++) { /* and as they are drawn, the beats of their wings */
        if (sq->m[i].lab.beats) {
            heard[4 * noises] = 0x6B;
            memcpy(&heard[4 * noises + 1], sq->m[i].hy.pos, sizeof sq->m[i].hy.pos);
            noises++;
        }
        sq->m[i].lab.beats = 0;
    }
    put((int32_t)g_w.seed);
    put((int32_t)mix(g_w.calls, g_w.called));
    put(g_w.called / 2);
    put((int32_t)mix(heard, 4 * noises));
    put(noises);
    put_music();
    put(sq->living);
    put(sq->target_kind);
    put(sq->target_index);
    if (winged(sq->type)) {
        put(g_w.ua.wings[sq->type == 1060].beat);
        put(g_w.ua.wings[sq->type == 1060].glide);
    }
    if (drives(sq->type)) {
        put(g_w.ua.convoy.who);
        put(g_w.ua.convoy.wait);
    }
    for (i = 0; i < sq->members; i++)
        put_member(&g_w.ua, &sq->m[i]);
    if (sq->type == 1040)
        put_the_others();
}

/* Everybody else in one place, due north or south of a member, and still. A
 * flyer looks up or down as well. */
static void line_up(const changes *c)
{
    ow_hy_actor *a = &g_w.ua.squads[0].m[c->before].hy;
    const int32_t yaw = (c->side > 0 ? 0 : 2047) - c->off;
    int i;
    memcpy(g_w.player, a->pos, sizeof g_w.player);
    g_w.player[1] += c->side * c->reach;
    g_w.player[2] += c->lift;
    memcpy(g_w.s.mate, g_w.player, sizeof g_w.player);
    for (i = 0; i < FOES; i++) memcpy(g_w.foe_at[i], g_w.player, sizeof g_w.player);
    memset(g_w.run, 0, sizeof g_w.run);
    memset(g_w.foe_run, 0, sizeof g_w.foe_run);
    a->ang[2] = (int16_t)(yaw > 2047 ? yaw - 4096 : yaw < -2048 ? yaw + 4096 : yaw);
    if (c->tilts)
        a->ang[0] = (int16_t)c->tilt;
}

static void place(int i, const int32_t pos[3], int32_t aside, const int16_t faces[3])
{
    other *o = &g_w.others[i];
    memcpy(o->pos, pos, sizeof o->pos);
    o->pos[0] += aside;
    memcpy(o->ang, faces, sizeof o->ang);
}

/* The records of all the others for this tick: who hangs somewhere stays
 * there, but the player's is made anew from his body. */
static void place_the_others(void)
{
    int i, k;
    for (i = 0; i < MATES; i++)
        if (!g_w.others[i].held) place(i, g_w.s.mate, 300 * i, g_w.s.faces[1]);
    for (i = 0; i < FOES; i++)
        if (!g_w.others[MATES + i].held) place(MATES + i, g_w.foe_at[i], 0, g_w.s.faces[2]);
    place(MATES + FOES, g_w.player, 0, g_w.s.faces[0]);
    memcpy(g_w.w.mate_pos, g_w.others[0].pos, sizeof g_w.w.mate_pos);
    for (k = 0; k < 3; k++) {
        g_w.captive.pos[k] = g_w.player[k];
        g_w.captive.ang[k] = (int16_t)(7 + k);
        g_w.captive.vel[k] = 1 + k;
        g_w.captive.ang_vel[k] = 4 + k;
    }
}

static void tick(const changes *c)
{
    ow_unit_actors *ua = &g_w.ua;
    ow_ua_squad *sq = &ua->squads[0];
    ow_hy_world *w = &g_w.w;
    int i, k;
    g_w.called = 0;
    w->dt_ticks = c->dt;
    w->frame_count++;
    if (c->runs) memcpy(g_w.run, c->run, sizeof g_w.run);
    if (c->foes_run) memcpy(g_w.foe_run, c->foe_run, sizeof g_w.foe_run);
    g_w.captive.jet = (uint8_t)c->jet;
    for (k = 0; k < 3; k++) {
        if (g_w.captive.held && !g_w.s.held) /* somebody has him */
            g_w.player[k] = g_w.captive.pos[k];
        else
            g_w.player[k] += g_w.run[k];
        for (i = 0; i < FOES; i++)
            g_w.foe_at[i][k] += g_w.foe_run[k];
    }
    if (c->lines_up) line_up(c);
    if (c->steps) w->squad_step = c->step;
    if (c->arrives) w->arrived = (w->arrived & ~(1u << c->first)) | (uint32_t)c->there << c->first;
    place_the_others();
    w->player_gliding ^= c->glider;
    if (c->targets) {
        sq->target_kind = (uint8_t)c->target_kind;
        sq->target_index = (int16_t)(g_w.s.members + c->target);
    }
    if (c->foes_target) {
        g_w.foe.target_actor = g_w.s.members + c->foe_target;
        g_w.foe.target = c->foe_target < 0 ? 0 : g_w.foe.target_actor == actor_player() ? 1 : 3;
        g_w.foe.squad_kind = (uint8_t)c->foe_kind;
        g_w.foe.squad_index = (int16_t)(g_w.s.members + c->foe_index);
    }
    if (c->orders) set_order(&c->order);
    if (c->hits) hurt(c->who, c->damage, c->least);
    if (sq->materialized)
        (void)ow_ua_tick(ua, 0, world_ground, NULL, 20, w, &g_w.seed, NULL, NULL);
    memcpy(g_w.own_at, g_w.player, sizeof g_w.own_at);
    ow_ua_impact_step(ua, c->dt);
    flap(c->dt);
    put_squad();
    end_row();
}

static void test_what_the_setups_register(void)
{
    int i, k;
    for (i = 0; i < (int)(sizeof squad_golden / sizeof squad_golden[0]); i++) {
        const int32_t type = squad_golden[i].type;
        ow_hy_brain br;
        int same = 1;
        ow_hy_brain_reset(&br);
        if (flies(type)) /* whose brain has no motions */
            ow_hy_flyer_behaviors(&br);
        else if (!plain(type) && !ow_hy_queen_type(type)) /* who have none at all */
            ow_hy_ground_behaviors(&br, type);
        for (k = 0; k < OW_HY_MAX_STATES; k++) {
            const int motion = k < STATES ? squad_golden[i].motion[k] : -1;
            same &= (br.handler[k] != NULL) == (motion >= 0);
            same &= motion < 0 || flies(type) || br.anim[k] == motion;
        }
        CHECK(same, "class %d: the motions of the brain's states", (int)type);
        if (flies(type) || plain(type) || ow_hy_queen_type(type))
            continue;
        for (same = 1, k = 0; k < MOTIONS; k++) {
            int32_t frames = 0, pace = 0;
            same &= ow_hy_motion_info(type, k, &frames, &pace) && frames == squad_golden[i].frames[k] &&
                    pace == squad_golden[i].pace[k];
        }
        CHECK(same, "class %d: the frames of its motions", (int)type);
    }
}

/* Where a motion goes from any of its frames, at any speed */
static void test_the_steps_of_the_motions(void)
{
    int i, n;
    for (i = 0; i < (int)(sizeof squad_golden / sizeof squad_golden[0]); i++) {
        const int32_t type = squad_golden[i].type;
        if (squad_golden[i].moves == 0u) /* who has none */
            continue;
        g_type = -1; /* these are no records to print */
        g_hash = 0x811C9DC5u;
        g_scenes = SCENE_SEED + (uint32_t)type;
        for (n = 0; n < MOVES; n++) {
            ow_hy_actor a;
            ow_hy_motion *m = &a.motion;
            memset(&a, 0, sizeof a);
            m->now = pick(MOTIONS);
            m->next = pick(4) == 0 ? pick(MOTIONS) : -1;
            m->frame = pick(squad_golden[i].frames[m->now]);
            a.body.vel[1] = span(3) * squad_golden[i].pace[m->now];
            a.body.vel[1] += span(1);
            a.body.ang_vel[2] = (int16_t)span(2);
            ow_hy_motion_step(&a, type);
            put(m->shown);
            put(m->shown_frame);
            put(m->now);
            put(m->next);
            put(m->frame);
        }
        CHECK(g_hash == squad_golden[i].moves, "class %d: the steps of its motions: 0x%08X", (int)type,
              (unsigned)g_hash);
    }
}

/* Run the same selector nodes as tools/emulate_hydrans.py --queen-poses.
 * Keep the actor hash independent of the picture, and include the last
 * transform of a part even while a different one is showing. */
static uint32_t queen_picture(uint32_t hash)
{
    static const int parts[] = {3, 6, 8};
    static ow_dpc_scene scene_file;
    static ow_anim_model model;
    static uint8_t raw[9 * 0x60], source[sizeof raw];
    int i, j;
    scene_file.raw_size = sizeof raw;
    scene_file.raw_data = source;
    model.raw = raw;
    model.scene = &scene_file;
    memcpy(raw, source, sizeof raw);
    for (i = 0; i < 3; i++) {
        const uint32_t at = (uint32_t)parts[i] * 0x60u;
        model.parts[parts[i]] = at;
        raw[at] = 5; /* TURN */
    }
    ow_anim_model_queen(&model, &g_w.ua.queens[g_type == 1270]);
    for (i = 0; i < 3; i++) {
        const uint8_t *matrix = raw + model.parts[parts[i]] + 4;
        for (j = 0; j < 48; j++) hash = (hash ^ matrix[j]) * 0x01000193u;
    }
    return hash;
}

static void test_against_the_original(void)
{
    changes c;
    int i, n, t;
    for (i = 0; i < (int)(sizeof squad_golden / sizeof squad_golden[0]); i++) {
        uint32_t picture = 0x811C9DC5u;
        g_type = squad_golden[i].type;
        g_hash = 0x811C9DC5u;
        g_scenes = SCENE_SEED + (uint32_t)g_type; /* other scenes for each class */
        g_row = 0;
        g_first = 1;
        for (n = 0; n < squad_golden[i].scenes; n++) {
            pick_scene(&g_w.s, i);
            begin_scene();
            for (t = 0; t < squad_golden[i].ticks; t++) {
                pick_changes(&c, &g_w.s);
                tick(&c);
                if (ow_hy_queen_type(g_type)) picture = queen_picture(picture);
            }
        }
        if (ow_hy_queen_type(g_type)) {
            const uint32_t expected = g_type == 1170 ? 0x1FA3F75Du : 0xB4AE6D06u;
            CHECK(picture == expected, "class %d model matrices: 0x%08X", (int)g_type, (unsigned)picture);
        }
        CHECK(g_hash == squad_golden[i].want, "class %d: 0x%08X", (int)g_type, (unsigned)g_hash);
    }
}

int main(void)
{
    const char *rows = getenv("OW_HYDRAN_ROWS");
    g_rows = rows != NULL ? atoi(rows) : 0;
    test_what_the_setups_register();
    test_the_steps_of_the_motions();
    test_against_the_original();
    fprintf(g_rows != 0 ? stderr : stdout, "test_hydran_squads: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
