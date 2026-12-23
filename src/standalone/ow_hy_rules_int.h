/* ow_hy_rules_int.h - what the files with the Hydrans' rules share
 *
 * ow_hy_rules.c has the lists, the orders, the ground tick, the guns and the
 * hunts of the laborer, the defenders and the assassins; ow_hy_ground_rules.c
 * has the berzerkers, the spawn, the hopper, the shredder and the royal guard;
 * ow_hy_flyer_rules.c has all who fly, ow_hy_vehicle_rules.c the turrets and
 * the vehicles, and ow_hy_boss_rules.c the four bosses. */
#ifndef OW_HY_RULES_INT_H
#define OW_HY_RULES_INT_H

#include "ow_combat.h"
#include "ow_hy_rules.h"

/* 32-bit arithmetic that wraps as the original's does */
static inline int32_t hyr_wadd(int32_t a, int32_t b) { return (int32_t)((uint32_t)a + (uint32_t)b); }
static inline int32_t hyr_wsub(int32_t a, int32_t b) { return (int32_t)((uint32_t)a - (uint32_t)b); }
static inline int32_t hyr_wmul(int32_t a, int32_t b) { return (int32_t)((uint32_t)a * (uint32_t)b); }

uint32_t hyr_rand(ow_hy_rule_ctx *c);
/* 0x410060: 1 or -1 */
int32_t hyr_sign(ow_hy_rule_ctx *c);
/* 0x410098: 1 or -1, one way for 20 to 39 steps and then back. A return trip
 * ends one step past zero. The next trip draws its own sign and length and
 * advances the count from -1 to zero. */
int32_t hyr_hover_step(ow_hy_rule_ctx *c, ow_hy_hover_counter *h);

/* The position +0x158 points at, and the angles at +0x15C; 0 without a
 * target. pos_of: those of any target, by its kind and number. */
int hyr_target_pos_of(const ow_hy_rule_ctx *c, int32_t kind, int32_t idx, int32_t out[3]);
int hyr_target_pos(const ow_hy_rule_ctx *c, int32_t out[3]);
int hyr_target_ang(const ow_hy_rule_ctx *c, int16_t out[3]);

/* The brain's top state, -1 when it has none (0x417E74) */
int32_t hyr_top(const ow_hy_actor *a);
/* 0x47F0F8: whether the target is within 227 (20 degrees) of the heading */
int hyr_aim_check(ow_hy_rule_ctx *c);
/* The frame's ticks as the original divides by them (0x4CC53C, a short) */
int32_t hyr_dt(const ow_hy_world *w);
/* 19 * speed * ticks / 100, the speed of the ground classes' drives */
int32_t hyr_drive(const ow_hy_world *w, int32_t speed);
/* The yaw from the actor to p, and how far it is off the actor's:
 * angle_wrap_i32 (0x4C63A4) of the difference, signed. */
int32_t hyr_yaw_to(const ow_hy_actor *a, const int32_t p[3], int16_t *yaw);
/* Where the steering's +0x34 points (0x418238): the hunt's point, read as it
 * changes, a nav point, a target as it moves, or nowhere (NULL). */
const int32_t *hyr_steer_target(const ow_hy_rule_ctx *c);
/* The steering's +0x34 to the hunt's point, mode 0 (0x418238, 0x4182AC) */
void hyr_steer_at_hunt_point(ow_hy_rule_ctx *c);
/* The steering's +0x34 to the target of this moment */
void hyr_steer_at_target(ow_hy_rule_ctx *c, int32_t kind, int32_t actor, int8_t mode);
/* What most rules end with: unless a turn is on, the actor turns to the
 * steering's heading, on the spot (7) when it is more than most off and else
 * on the way (8), and drives on. The speeds are the actor's. */
void hyr_go(ow_hy_rule_ctx *c, int32_t most, int32_t turn_speed, int32_t speed);

/* sound_play (0x4AE6B4) where the actor is */
/* One of his sounds begins where he is, or the ones that have begun go along with him. */
void hyr_sound(const ow_hy_rule_ctx *c, int32_t id);
void hyr_sounds_go(const ow_hy_rule_ctx *c, const uint8_t *ids, int count);
/* Whatever else is asked of the sounds */
void hyr_voice(const ow_hy_rule_ctx *c, ow_hy_voice voice, int32_t id, const int32_t pos[3]);
/* Below the world's floor: he dies there or stands on it, as the mission has
 * it. 1 when he is dead. */
int hyr_floor_death(ow_hy_rule_ctx *c);
void hyr_burns(ow_hy_rule_ctx *c);
/* How far the listener is, which is only asked for somebody alive who has a
 * target: 0 for the others */
int32_t hyr_listener_dist(const ow_hy_rule_ctx *c);

/* One of an actor's two weapon slots (+0x58 and +0x90) */
typedef struct hyr_gun {
    const ow_weapon_spec *spec; /* NULL: none */
    int32_t *magazine, *cooldown, *recharge;
    int32_t capacity;
} hyr_gun;
/* Both, after weapon_cooldown_tick (0x475808) */
void hyr_guns_tick(ow_hy_rule_ctx *c, hyr_gun g[2]);
int  hyr_gun_ready(const hyr_gun *g); /* 0x4753BC */
/* The pitch and the yaw of a shot from one place to another, as the classes'
 * +0x24 have them (0x447FA7) */
void hyr_aim_angles(const int32_t from[3], const int32_t to[3], int32_t *pitch, int32_t *yaw);
/* A shot from the muzzle turned as the visual is, if the slot is ready. to:
 * where the target is */
void hyr_launch(ow_hy_rule_ctx *c, const hyr_gun *g, const int32_t muzzle[3],
                int32_t pitch, int32_t yaw, const int32_t to[3]);
/* The same with a spread (actor_fire_weapon, 0x4539A0) */
void hyr_shoot(ow_hy_rule_ctx *c, const hyr_gun *g, const int32_t muzzle[3],
               int32_t pitch, int32_t yaw, const int32_t to[3]);

/* The targeting's three rules; first is the one before "target the closest
 * player", script_target for all but a guard. */
int  hyr_script_target(ow_hy_rule_ctx *c);
void hyr_take_player(ow_hy_rule_ctx *c);
void hyr_targeting(ow_hy_laborer *l, const char *name, ow_hy_rule_fn first);
/* hydran_setup's fields (0x447C24) with what the classes' setups draw, the
 * targeting and the cliff rule */
void hyr_common_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp, int32_t type);
/* That, and the orders that all but the bosses have: patrol and evade, patrol
 * and defend, search and destroy, hold, flee, attack, hunt and, for who has a
 * gun for it, fire. */
void hyr_ground_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp,
                     int32_t type, ow_hy_rule_fn hold, int fires);

/* An order's rule begins when the squad has that order (_cond), and ends when
 * it has another (_end). */
#define HYR_ORDER_RULE(name) \
    int hyr_##name##_cond(ow_hy_rule_ctx *c); int hyr_##name##_end(ow_hy_rule_ctx *c)
HYR_ORDER_RULE(evade);
HYR_ORDER_RULE(defend);
HYR_ORDER_RULE(search);
HYR_ORDER_RULE(attack);
HYR_ORDER_RULE(hold);
HYR_ORDER_RULE(freeze);
HYR_ORDER_RULE(fire);
HYR_ORDER_RULE(hunt);
HYR_ORDER_RULE(flee);
/* The runs that a boss shares: 0x47DB20, 0x47E8DC and 0x47EAD0 */
int hyr_evade_run(ow_hy_rule_ctx *c);
int hyr_flee_run(ow_hy_rule_ctx *c);
int hyr_attack_run(ow_hy_rule_ctx *c);

/* ow_hy_ground_rules.c: what the classes' ticks do after hydran_actor_tick */
void hyg_tail(ow_hy_rule_ctx *c);
/* ow_hy_boss_rules.c: the same for the rail car, and its slot +0x24 */
void hyb_rail_car_tail(ow_hy_rule_ctx *c);
void hyb_rail_car_fire(ow_hy_rule_ctx *c);

#endif /* OW_HY_RULES_INT_H */
