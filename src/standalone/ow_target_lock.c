/* ow_target_lock.c - whom a player has as his target (see the header). */
#include "ow_target_lock.h"

#include "ow_collide.h"
#include "ow_proj_core.h"

static int32_t lk_sub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static int32_t lk_abs(int32_t a) { return a < 0 ? lk_sub(0, a) : a; }

/* How many times his signature somebody can be away, as the float that it is */
static float lk_scale(const ow_lock_view *v)
{
    return (float)((v->sensors ? 50.0 : 0.0) + (double)v->percent * 0.01);
}

/* 0x436554 and 0x436390: whoever is nearest to the middle of the view */
static int32_t lk_scan(const ow_lock_view *v, const ow_lock_actor *actors, int32_t count, int by_key)
{
    int32_t best = -1, best_off = 0, i;
    for (i = 0; i < count; i++) {
        const ow_lock_actor *a = &actors[i];
        int32_t d[3], at[3], dist, off;
        int k;
        if (!a->there || (a->friendly && !(by_key && a->by_key)))
            continue;
        dist = ow_proj_dist_approx(a->pos, v->from);
        if ((double)dist > (double)(a->signature * 32) * (double)lk_scale(v) || dist > OW_LOCK_RANGE * 32)
            continue;
        for (k = 0; k < 3; k++) d[k] = lk_sub(a->pos[k], v->from[k]);
        ow_col_mat3_mul_vec(v->mat, d, at);
        off = lk_abs(at[0]) + lk_abs(at[2]);
        if (at[1] <= 1 || (!by_key && off * 8 / at[1] > 0))
            continue;
        if (best < 0 || off < best_off) {
            best = i;
            best_off = off;
        }
    }
    return best;
}

/* target_validate (0x44F21C) */
static int lk_holds(const ow_lock_view *v, const ow_lock_actor *a, ow_lock_ray whose)
{
    int32_t to[3], away = 0, seen;
    int k;
    if (!a->there)
        return 0;
    seen = (int32_t)((double)a->signature * ((double)lk_scale(v) + 0.01));
    for (k = 0; k < 3; k++) {
        const int32_t d = lk_abs(lk_sub(a->pos[k], v->from[k]));
        if (d > away) away = d;
        to[k] = a->pos[k];
    }
    away = away / 32 < 1 ? 1 : away / 32;
    if (away > OW_LOCK_RANGE || away > seen)
        return 0;
    if (a->turret)
        to[2] += 480;
    return v->clear(v->user, v->from, to, whose);
}

static void lk_heard(int32_t sounds[OW_LOCK_SOUNDS], int *n, int32_t id)
{
    if (*n < OW_LOCK_SOUNDS)
        sounds[(*n)++] = id;
}

int ow_lock_step(ow_lock *lock, const ow_lock_view *view, const ow_lock_actor *actors, int32_t count,
                 const ow_lock_keys *keys, int32_t sounds[OW_LOCK_SOUNDS])
{
    int pass, n = 0;
    for (pass = 0; pass < 2; pass++) {
        const int32_t was = lock->actor;
        if (was >= 0 && (was >= count || !lk_holds(view, &actors[was], OW_LOCK_RAY_KEPT)))
            lock->actor = -1;
        if (lock->actor < 0) {
            if (lock->locked)
                lk_heard(sounds, &n, OW_LOCK_SOUND_LOST);
            lock->locked = 0;
        }
        if (keys->dead) {
            /* A held lock still shows on the panel. */
        } else if (keys->lock) {
            const int32_t before = lock->actor;
            lock->actor = lk_scan(view, actors, count, 1);
            if (lock->actor >= 0 && !lk_holds(view, &actors[lock->actor], OW_LOCK_RAY_KEY))
                lock->actor = -1;
            if (lock->actor >= 0) {
                if (!lock->locked || (pass == 0 && lock->actor != before))
                    lk_heard(sounds, &n, OW_LOCK_SOUND);
                lock->locked = 1;
            }
        } else if (!lock->locked) {
            lock->actor = lk_scan(view, actors, count, 0);
            if (lock->actor >= 0 && !view->clear(view->user, view->from, actors[lock->actor].pos, OW_LOCK_RAY_FOUND))
                lock->actor = -1;
        } else if (keys->let_go) {
            lock->actor = -1;
            lock->locked = 0;
            lk_heard(sounds, &n, OW_LOCK_SOUND_LOST);
        }
        if (view->mark && lock->locked && lock->actor >= 0)
            view->mark(view->user, actors[lock->actor].pos);
    }
    return n;
}

int ow_lock_in_range(const int32_t from[3], const int32_t target[3], int32_t range)
{
    return (double)ow_proj_dist_approx(from, target) < (double)range * 0.95;
}
