/* test_target_lock.c - the player's lock on a target (ow_target_lock.c)
 * against outwars.exe
 *
 * tools/emulate_target_lock.py runs that part of the original and prints
 * target_lock_golden.h; this makes the same scenes from the same seed and
 * compares the hash of what is known after every frame. With OW_LOCK_ROWS=1
 * the records go to stdout as the tool's --rows prints them. */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "standalone/ow_collide.h"
#include "standalone/ow_target_lock.h"

#include "target_lock_golden.h"

/* ---- the scenes' numbers -------------------------------------------------- */

static uint32_t g_scenes = 0x2468ACE1u;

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

/* ---- a scene -------------------------------------------------------------- */

typedef struct someone {
    int32_t there, alive, side, signature, turret, at[3], pos[3];
} someone;

static struct {
    int32_t count, percent, cover, salt, from[3], ang[3], sensors, reach, keys;
    someone who[ACTORS];
    int32_t mat[9], calls[64];
    int called;
} g_s;

typedef struct changes {
    int32_t turn[3], go[3], to[3], key, unkey, dead, who, what, signature;
    int sensors;
} changes;

static int world_clear(void *user, const int32_t from[3], const int32_t to[3], ow_lock_ray whose)
{
    int32_t v[7];
    uint32_t h;
    (void)user;
    (void)whose;
    memcpy(v, from, 3 * sizeof *v);
    memcpy(v + 3, to, 3 * sizeof *v);
    v[6] = g_s.salt;
    h = mix(v, 7);
    if (g_s.called + 2 <= 64) {
        g_s.calls[g_s.called++] = 1;
        g_s.calls[g_s.called++] = (int32_t)h;
    }
    return (int32_t)(h % 8u) >= g_s.cover;
}

/* Where an actor is, as he sees it: across, ahead and up */
static void pick_place(int32_t at[3], int32_t near_by)
{
    int32_t wide[4], ahead = near_by != 30000 ? pick(near_by) : 32 * OW_LOCK_RANGE + span(3000), across;
    ahead *= pick(4) < 3 ? 1 : -1;
    ahead += pick(4);
    wide[0] = abs(ahead) / 25 + 2;
    wide[1] = abs(ahead) / 12 + 2;
    wide[2] = abs(ahead) / 8 + 2;
    wide[3] = near_by;
    wide[0] = wide[pick(4)];
    across = span(wide[0]);
    at[0] = across;
    at[1] = ahead;
    at[2] = span(wide[0]);
    at[2] -= pick(2) ? across : 0;
}

static void turn(void)
{
    int16_t ang[3];
    int k;
    for (k = 0; k < 3; k++) ang[k] = (int16_t)g_s.ang[k];
    ow_col_angles_to_matrix(ang, g_s.mat);
}

static void pick_scene(void)
{
    static const int32_t percents[7] = {100, 100, 100, 50, 25, 200, 1000}, covers[4] = {0, 0, 1, 4};
    static const int32_t nears[6] = {900, 3000, 6000, 12000, 20000, 30000}, ranges[4] = {300, 2000, 20000, 64000};
    static const int32_t sides[6] = {1, 1, 1, 1, 0, 2};
    int32_t near_by;
    int i, k;
    memset(&g_s, 0, sizeof g_s);
    g_s.count = pick(ACTORS + 1);
    g_s.percent = percents[pick(7)];
    g_s.cover = covers[pick(4)];
    g_s.salt = pick(0x8000);
    g_s.from[0] = span(16000);
    g_s.from[1] = span(16000);
    g_s.from[2] = span(4000);
    g_s.ang[0] = span(500);
    g_s.ang[1] = span(200);
    g_s.ang[2] = span(2047);
    g_s.sensors = pick(6) == 0;
    g_s.reach = ranges[pick(4)];
    g_s.keys = pick(2) == 0;
    near_by = nears[pick(6)];
    turn();
    for (i = 0; i < ACTORS; i++) {
        someone *w = &g_s.who[i];
        w->there = pick(10) != 0;
        w->alive = pick(8) != 0;
        w->side = sides[pick(6)];
        w->signature = pick(1200);
        w->turret = pick(6) == 0;
        pick_place(w->at, near_by);
        ow_col_mat3_mul_vec_t(g_s.mat, w->at, w->pos);
        for (k = 0; k < 3; k++) w->pos[k] += g_s.from[k];
    }
}

static void pick_changes(changes *c)
{
    static const int32_t turns[4] = {4, 4, 4, 100};
    c->turn[0] = span(5);
    c->turn[1] = 0;
    c->turn[2] = span(turns[pick(4)]);
    c->go[0] = span(60);
    c->go[1] = span(60);
    c->go[2] = span(20);
    c->key = pick(5) == 0;
    c->unkey = pick(4) == 0;
    c->dead = pick(25) == 0;
    if (!g_s.keys) c->key = 0;
    c->who = pick(ACTORS);
    c->what = pick(8);
    c->signature = pick(1200);
    c->to[0] = span(400);
    c->to[1] = span(400);
    c->to[2] = span(100);
    c->sensors = pick(30) == 0;
}

/* ---- against the original ------------------------------------------------- */

static uint32_t g_hash = 0x811C9DC5u;
static int g_rows, g_row;

static void put(int32_t v)
{
    int i;
    for (i = 0; i < 4; i++)
        g_hash = (g_hash ^ (((uint32_t)v >> (8 * i)) & 0xFFu)) * 0x01000193u;
    if (g_rows) printf(" %d", (int)v);
}

static void frame(ow_lock *lock, const changes *c)
{
    ow_lock_actor actors[ACTORS];
    const ow_lock_keys keys = {(int)c->dead, (int)c->key, (int)c->unkey};
    ow_lock_view view;
    int32_t sounds[OW_LOCK_SOUNDS];
    someone *w = &g_s.who[c->who];
    int i, k, heard;
    g_s.called = 0;
    for (k = 0; k < 3; k++) {
        g_s.ang[k] += c->turn[k];
        g_s.from[k] += c->go[k];
    }
    g_s.sensors ^= c->sensors;
    turn();
    if (c->what == 0) w->there ^= 1;
    else if (c->what == 1) w->alive ^= 1;
    else if (c->what == 2) w->signature = c->signature;
    else if (c->what == 3) { /* he can just be seen, or just not */
        int32_t away = 0;
        for (k = 0; k < 3; k++)
            if (abs(w->pos[k] - g_s.from[k]) > away) away = abs(w->pos[k] - g_s.from[k]);
        away = away / 32 < 32000 ? away / 32 : 32000;
        w->signature = away > c->signature % 3 ? away - c->signature % 3 : 0;
    } else for (k = 0; k < 3; k++) w->pos[k] += c->to[k];
    memset(actors, 0, sizeof actors);
    for (i = 0; i < ACTORS; i++) {
        w = &g_s.who[i];
        actors[i].there = w->there && w->alive;
        actors[i].friendly = w->side == 0;
        actors[i].turret = (int)w->turret;
        actors[i].signature = w->signature;
        memcpy(actors[i].pos, w->pos, sizeof actors[i].pos);
    }
    memset(&view, 0, sizeof view);
    view.mat = g_s.mat;
    view.from = g_s.from;
    view.percent = g_s.percent;
    view.sensors = (int)g_s.sensors;
    view.clear = world_clear;
    heard = ow_lock_step(lock, &view, actors, g_s.count, &keys, sounds);
    if (g_rows) printf("lock %d", g_row++);
    put(lock->actor >= 0);
    put(lock->actor);
    put(lock->locked);
    put(lock->actor >= 0 && ow_lock_in_range(g_s.from, g_s.who[lock->actor].pos, g_s.reach));
    put(heard);
    put((int32_t)mix(sounds, heard));
    put(g_s.called / 2);
    put((int32_t)mix(g_s.calls, g_s.called));
    if (g_rows) putchar('\n');
}

int main(void)
{
    int i, f, bad;
    g_rows = getenv("OW_LOCK_ROWS") != NULL;
    for (i = 0; i < SCENES; i++) {
        ow_lock lock = {-1, 0};
        pick_scene();
        for (f = 0; f < FRAMES; f++) {
            changes c;
            pick_changes(&c);
            frame(&lock, &c);
        }
    }
    bad = g_hash != lock_golden;
    if (bad) fprintf(stderr, "FAIL the lock's records: 0x%08X, not 0x%08X\n", (unsigned)g_hash, (unsigned)lock_golden);
    fprintf(g_rows ? stderr : stdout, "test_target_lock: %d passed, %d failed\n", !bad, bad);
    return bad;
}
