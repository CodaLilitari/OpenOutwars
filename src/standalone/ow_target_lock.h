/* ow_target_lock.h - whom a player has as his target (GOG 1.0)
 *
 * A part of player_local_actions_tick (0x46F6AD to 0x46FBB0) keeps the target
 * or finds another, twice in each update. By itself it takes whoever is in
 * sight and within an eighth of the distance from the middle of the view
 * (auto_target_scan, 0x436554). With the key for it, whoever is nearest to the
 * middle, however far to the side, as long as he is ahead (0x436390), and then
 * it stays with him until he is lost or the other key lets him go.
 *
 * How far off somebody can be depends on how clearly he shows, his signature. */
#ifndef OW_TARGET_LOCK_H
#define OW_TARGET_LOCK_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_LOCK_RANGE 2000          /* +0x45F2, in units of 32: farther than that he has nobody */
#define OW_LOCK_SOUND 0x47
#define OW_LOCK_SOUND_LOST 0x66

/* One of the actors, as the lock looks at him */
typedef struct ow_lock_actor {
    int     there;                  /* he lives, and is somewhere (+0x10) */
    int     friendly;               /* he is on the player's side (+0x18) */
    int     by_key;                 /* the key takes him all the same: another player where each is for himself
                                       and all count as one side (net_mode 1 and 2) */
    int     turret;                 /* type 1100: to stay with it one looks 480 higher */
    int32_t signature;              /* +0x12 */
    int32_t pos[3];
} ow_lock_actor;

/* Whom a ray is for */
typedef enum ow_lock_ray {
    OW_LOCK_RAY_KEPT,               /* the one whom he has (0x44F37D), */
    OW_LOCK_RAY_KEY,                /* the same test for whoever the key has found (0x436541), */
    OW_LOCK_RAY_FOUND               /* and the one whom he finds by himself (0x4366F3) */
} ow_lock_ray;

typedef struct ow_lock_view {
    const int32_t *mat;             /* how the player's body is turned */
    const int32_t *from;            /* and where it is (+0x298) */
    int32_t percent;                /* what the mission leaves of signatures (0x748508) */
    int     sensors;                /* he has the pickup for the sensors: he sees 50 times as far */
    /* whether nothing of the world is in between (0x4C8F38) */
    int   (*clear)(void *user, const int32_t from[3], const int32_t to[3], ow_lock_ray whose);
    void   *user;
    /* 0x46F8E6 and 0x46FB20 place a locked target on the panel after each pass. */
    void  (*mark)(void *user, const int32_t pos[3]);
} ow_lock_view;

typedef struct ow_lock {
    int32_t actor;                  /* +0x45F4 and +0x45F6: his place in the list of actors, or -1 */
    int32_t locked;                 /* +0x460B: chosen with the key */
} ow_lock;

typedef struct ow_lock_keys {
    int dead;                       /* +0x4610: the player finds nobody new then */
    int lock, let_go;               /* 0x40 and 0x41 */
} ow_lock_keys;

/* One update. Returns how many sounds there are to be heard, in sounds. */
#define OW_LOCK_SOUNDS 4
int ow_lock_step(ow_lock *lock, const ow_lock_view *view, const ow_lock_actor *actors, int32_t count,
                 const ow_lock_keys *keys, int32_t sounds[OW_LOCK_SOUNDS]);

/* Whether a weapon of that range reaches to the target, for the reticle's
 * colour (0x46FB51) */
int ow_lock_in_range(const int32_t from[3], const int32_t target[3], int32_t range);

#ifdef __cplusplus
}
#endif

#endif /* OW_TARGET_LOCK_H */
