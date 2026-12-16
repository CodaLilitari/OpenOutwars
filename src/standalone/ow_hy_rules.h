/* ow_hy_rules.h - the AI rules of the Hydran ground actors
 *
 * What a Hydran does is chosen by named rules in four sub-objects of the
 * actor, ticked by hydran_actor_tick (0x448740) in the order +0x178,
 * +0x17C, +0x184, +0x180, each only while its enabled byte (+8) is set
 * (docs/reverse-engineering.md#the-laborers-rules):
 *
 *   - priority lists (0x417300): at most 19 rules, a function and a
 *     priority each; the tick (0x417398) runs them in order of priority
 *     until one returns nonzero;
 *   - order lists (0x41744C): at most 9 rules of three functions each; the
 *     tick (0x4174B8) starts the first rule whose condition holds, then
 *     runs it each tick until its end function returns nonzero.
 *
 * The laborer (type 1020) registers its rules in laborer_setup (0x444A50).
 * Ported so far: the machinery, the order conditions and ends, the
 * targeting rules, the aim check (0x47F0F8) and Patrol & Defend's run
 * (0x47DDCC). The other runs are registered under their names and do
 * nothing yet.
 */
#ifndef OW_HY_RULES_H
#define OW_HY_RULES_H

#include <stdint.h>

#include "ow_hydran.h"

#ifdef __cplusplus
extern "C" {
#endif

#define OW_HY_PRIO_MAX  19
#define OW_HY_ORDER_MAX 9

typedef struct ow_hy_rule_ctx ow_hy_rule_ctx;
typedef int (*ow_hy_rule_fn)(ow_hy_rule_ctx *c);

typedef struct ow_hy_prio_list {
    int32_t       count;                    /* +0x00 */
    ow_hy_rule_fn fn[OW_HY_PRIO_MAX];       /* +0x04 */
    int32_t       prio[OW_HY_PRIO_MAX];     /* +0x54 */
    const char   *name[OW_HY_PRIO_MAX];     /* +0xA4 */
} ow_hy_prio_list;

typedef struct ow_hy_order_list {
    const char   *name[OW_HY_ORDER_MAX];    /* +0x00 */
    ow_hy_rule_fn cond[OW_HY_ORDER_MAX];    /* +0x28 */
    ow_hy_rule_fn run[OW_HY_ORDER_MAX];     /* +0x50 */
    ow_hy_rule_fn end[OW_HY_ORDER_MAX];     /* +0x78 */
    int32_t       count;                    /* +0xA0 */
    int32_t       active;                   /* +0xA4 */
    int32_t       current;                  /* +0xA8 */
    int32_t       frames;                   /* +0xAC */
} ow_hy_order_list;

/* 0x41730C: after the rules of equal priority; refused past 19 */
int  ow_hy_prio_add(ow_hy_prio_list *l, const char *name, ow_hy_rule_fn fn, int32_t prio);
/* 0x417398: returns 1 when no rule returned nonzero */
int  ow_hy_prio_tick(ow_hy_prio_list *l, ow_hy_rule_ctx *c);
/* 0x417470: refused past 9 */
int  ow_hy_order_add(ow_hy_order_list *l, const char *name, ow_hy_rule_fn cond,
                     ow_hy_rule_fn run, ow_hy_rule_fn end);
/* 0x4174B8: returns 1 while a rule is running */
int  ow_hy_order_tick(ow_hy_order_list *l, ow_hy_rule_ctx *c);

/* The current order of the squad as its record keeps it (16 bytes from
 * +0xAC): command, target type, then the parameters as bytes. For a list
 * of points, len is the number of points and nav[] their nav points. */
typedef struct ow_hy_order_view {
    uint8_t command;   /* +0xAC */
    uint8_t target;    /* +0xAD */
    uint8_t len;       /* +0xAE */
    uint8_t nav[13];   /* +0xAF */
} ow_hy_order_view;

/* What the rules read of the squad and the world. */
typedef struct ow_hy_world {
    ow_hy_order_view order;       /* the squad's current order */
    int       order_unit_is_player; /* the order's unit (byte +0xAF, mission_unit_find) is the player */
    uint8_t  *target_kind;        /* squad +0xDA: 0 none, 1 a unit, 2 the player */
    int16_t  *target_index;       /* squad +0xDC */
    const int32_t *player_pos;    /* the player actor's +0x24, after its tick */
    int32_t   player_side;        /* the player record's +0x18 */
    int16_t   player_index;       /* the player record's +0x38 */
    int       has_mate;           /* the player's squad has a live member */
    int32_t   mate_pos[3];        /* its first live member's position */
    int32_t   mate_side;
    const int32_t (*nav_pos)[3];  /* nav points, world units */
    const int32_t *nav_radius;    /* their radii, world units (radius << 5) */
    uint32_t  nav_count;
    int32_t   dt_ticks;           /* 0x4CC53C: the frame's 70 Hz ticks */
    /* an actor's position by its index in the actor table, for targets of
     * kind 1; returns 0 when there is none */
    int     (*actor_pos)(void *user, int32_t index, int32_t out[3]);
    void     *actor_user;
} ow_hy_world;

/* A laborer's rule state: the sub-objects and the actor fields they use. */
typedef struct ow_hy_laborer {
    ow_hy_order_list orders;      /* +0x178 */
    ow_hy_prio_list  targeting;   /* +0x17C */
    ow_hy_prio_list  p180;        /* +0x180: "avoid the cliff edge" */
    ow_hy_order_list o180;
    ow_hy_prio_list  p184;
    ow_hy_order_list o184;        /* +0x184: "hunt" */
    uint8_t  en178, en17c, en180, en184;
    int32_t  target;              /* +0x158: 0 none, 1 the player, 2 the player's squadmate, 3 an actor */
    int32_t  target_actor;        /* that actor's index */
    int32_t  side;                /* +0x18 */
    int32_t  range;               /* +0x164 */
    int32_t  speed;               /* +0x1C0 (drawn) */
    int32_t  turn_rate;           /* +0x1CC (drawn) */
    int32_t  nav_pos[3];          /* +0x190 */
    int8_t   route_step;          /* +0x16B */
    uint8_t  f168;                /* +0x168 */
    int32_t  facing_target;       /* +0x19C */
    int32_t  draws;               /* rand() calls made, for the tests */
} ow_hy_laborer;

struct ow_hy_rule_ctx {
    ow_hy_laborer     *l;
    ow_hy_actor       *a;
    const ow_hy_world *w;
    uint32_t          *seed;      /* the game's rand() state */
};

/* laborer_setup's rules and the fields it sets (0x444A50), with the drawn
 * +0x1C0 and +0x1CC from the load (ow_unit_setup.c); side is the squad's. */
void ow_hy_laborer_init(ow_hy_laborer *l, int32_t speed, int32_t turn_rate, int32_t side);

/* A laborer's tick (hydran_actor_tick 0x448740 through laborer_tick
 * 0x444FC4), as far as it is ported: the sub-objects, the brain and body,
 * then hydran_move. Not yet: the +0x18C object, the act slot (firing), the
 * damage roll and the sounds. */
void ow_hy_laborer_tick(ow_hy_laborer *l, ow_hy_actor *a, const ow_hy_world *w,
                        uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                        int32_t scale);

/* vec3_normalize (0x4C67F4): v * 4095 / isqrt(|v|^2) in 32-bit arithmetic,
 * zero when the root is 0 (also when the square sum overflows) */
void ow_hy_vec3_normalize(const int32_t v[3], int32_t out[3]);
/* vec3_to_angles (0x410010): heading atan2(x, y), pitch -atan2(z, dist),
 * roll 0, wrapped (y and dist of 0 count as 1) */
void ow_hy_vec3_to_angles(const int32_t v[3], int32_t dist, int16_t out[3]);

#ifdef __cplusplus
}
#endif

#endif /* OW_HY_RULES_H */
