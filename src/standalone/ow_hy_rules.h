/* ow_hy_rules.h - the AI rules of the Hydrans and of all who fly
 *
 * What a Hydran does is chosen by named rules in four sub-objects of the
 * actor, ticked by hydran_actor_tick (0x448740) in the order +0x178,
 * +0x17C, +0x184, +0x180, each only while its enabled byte (+8) is set
 * (docs/reverse-engineering.md#the-laborers-rules); the flyers have three,
 * +0x178, +0x17C and +0x180 (flyer_tick, 0x433160):
 *
 *   - priority lists (0x417300): at most 19 rules, a function and a
 *     priority each; the tick (0x417398) runs them in order of priority
 *     until one returns nonzero;
 *   - order lists (0x41744C): at most 9 rules of three functions each; the
 *     tick (0x4174B8) starts the first rule whose condition holds, then
 *     runs it each tick until its end function returns nonzero.
 *
 * The laborer (type 1020) registers its rules in laborer_setup (0x444A50),
 * and the setups of the other ground classes most of the same ones. The
 * turrets and the vehicles have none (ow_hy_vehicle_rules.c), and the two
 * queens only the targeting's (ow_hy_boss_rules.c).
 * ow_ua_runs_rules says which classes are ported.
 */
#ifndef OW_HY_RULES_H
#define OW_HY_RULES_H

#include <stdint.h>

#include "ow_hydran.h"
#include "ow_unit_setup.h"
#include "ow_hy_steer.h"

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

/* What an actor asks of the sounds */
typedef enum ow_hy_voice {
    OW_HY_THERE, /* one begins at a place, and nobody owns it */
    OW_HY_HIS,   /* one of his own begins, */
    OW_HY_GOES,  /* goes along with him, */
    OW_HY_ENDS,  /* or ends */
    OW_HY_NEAR,  /* he is heard in the frame, if nobody of his sort is nearer (ow_sound_near) */
    OW_HY_LEAVES /* he has filled in what he wants, and then does not ask (ow_sound_left) */
} ow_hy_voice;

struct ow_effects;

/* What the rules read of the squad and the world. */
typedef struct ow_hy_world ow_hy_world;
/* 0x4E4B08 reserves one of four slots for eight groups of fragments. */
#define OW_HY_SHATTERS 4
typedef struct ow_hy_shatter {
    int32_t life;
    int32_t origin[3];
    int32_t velocity[8][3], offset[8][3];
} ow_hy_shatter;

/* The player as an assassin's grab handles it: fields of the player's
 * record (0x72365C) and body, and what else the grab asks and does. */
typedef struct ow_hy_captive {
    uint8_t  held;        /* +0x48: set by 0x46E46C, cleared by 0x46E4AC */
    uint8_t  jet;         /* the jetpack's action (0x2E) is on: no grab, and out of one */
    uint8_t  female;      /* +0x46: which pair of cries */
    int32_t  pos[3];      /* +0x298, the body's position */
    int16_t  ang[3];      /* +0x2A4, its angles, which only the flying berzerker sets */
    int32_t  vel[3];      /* +0xB4 to +0xBC */
    int32_t  ang_vel[3];  /* +0xC0 to +0xC8 */
    int32_t  draws;       /* rand() calls that hurt made */
    /* the damage slot (+0x08) of the player's actor, from nowhere: damage
     * and least damage; returns 1 when it kills. NULL: it does nothing. */
    int    (*hurt)(void *user, int32_t damage, int32_t least);
    void   (*sound)(void *user, int32_t id); /* sound_play (0x4AE6B4) at the body, or NULL */
    void    *user;
} ow_hy_captive;

/* What a member hands to weapon_launch: actor_fire_weapon (0x4539A0) and,
 * for the marines, 0x49F194 */
typedef struct ow_hy_shot {
    int32_t weapon;
    int32_t from[3];      /* the muzzle */
    int16_t ang[3];       /* after the spread */
    int32_t target[3];    /* where the target is */
    int32_t target_kind;  /* what a guided weapon flies at, as ow_hy_laborer.target and */
    int32_t target_actor; /* target_actor; 0 for the others */
    int32_t member;       /* which marine of the squad shoots: his shot spares only him */
} ow_hy_shot;

/* Whom a royal guard is to defend: the first member (alive or not) of the
 * order's unit, and that unit's squad record */
typedef struct ow_hy_ward {
    int32_t living;       /* how many of the unit live (+0x3B) */
    int32_t actor;        /* the member's place in the list of actors */
    int32_t target;       /* his +0x158, as ow_hy_laborer.target and target_actor */
    int32_t target_actor;
    uint8_t squad_kind;   /* +0xDA */
    int16_t squad_index;  /* +0xDC */
} ow_hy_ward;

/* The vehicles on Patrol & Defend take turns to stop and shoot (0xF853C4,
 * 0x52BBDC). One count for all of them, which goes on from mission to mission
 * in the original. */
typedef struct ow_hy_convoy {
    int32_t who;                 /* by his number, 0 at first */
    int32_t wait;                /* updates until the next one's turn, 30 at first */
} ow_hy_convoy;

/* What all queens of a class (1170, 1270) share: globals (0x748520 to 0x74852C,
 * 0x657600 to 0x65760C), and in the model the part that sinks at the end */
typedef struct ow_hy_queens {
    uint8_t cried;               /* she has cried when she was first hurt */
    uint8_t burst;               /* she has burst */
    int32_t wait;                /* updates until the next cry while she is open */
    int32_t cry;                 /* which of three that will be */
    int32_t sunk;                /* how far that part is from its place, up */
    uint16_t turned;             /* the parts whose model matrices have been written */
    int16_t angles[9][3];        /* local angles by part, shared by the class */
} ow_hy_queens;

struct ow_hy_world {
    const ow_mis_bound *bottom;  /* sixth bound, measured in map units */
    int32_t hp_lost;             /* what the members lost of their own doing in this squad update, and not
                                    by a hit: over the edge of the world, or as a boss does; less than 0
                                    when one mends */
    ow_hy_order_view order;       /* the squad's current order */
    int       order_unit_is_player; /* the order's unit (byte +0xAF, mission_unit_find) is the player */
    int32_t   squad_step;          /* +0x98: which of the order's nav points is next */
    uint32_t  arrived;             /* by member, the +0x46 of those who have been there */
    int       cease_fire;          /* the player has told his squad not to fire (world +0x30C8) */
    int       regroup;             /* out: his squad's order is about nobody any more (0x486364) */
    const int32_t *order_unit_pos; /* live scripted squad's +0x48 */
    /* where a mission unit's squad is (+0x48), living or not, for a target of
     * kind 5 that the order no longer names. NULL: it is lost with the order. */
    int     (*unit_pos)(void *user, int32_t unit, int32_t out[3]);
    int     (*unit_ang)(void *user, int32_t unit, int16_t out[3]); /* and its +0x60 */
    void     *unit_user;
    int16_t   order_actor;         /* its last member of rank 0, the squad's target (+0xDC) */
    const int16_t *player_ang;
    const int32_t *player_mat;    /* his visual's rotation (+0xB4): how he faced before something turned him */
    int       unarmed;            /* may track but not fire; marines never look at it */
    int       player_gliding;     /* player record +0x49 */
    uint8_t  *target_kind;        /* squad +0xDA: 0 none, 1 a unit, 2 the player */
    int16_t  *target_index;       /* squad +0xDC */
    const int32_t *player_pos;    /* the player actor's +0x24, after its tick */
    ow_hy_captive *captive;       /* the player for the assassins' grab, or NULL */
    ow_hy_convoy *convoy;         /* the vehicles' turns; ow_ua_tick sets this. NULL: nobody's */
    ow_hy_queens *queens;         /* and this, for a queen. NULL: she keeps nothing of it */
    const int32_t *listener_pos;  /* previous camera, or player_pos in isolated rules */
    int32_t   player_side;        /* the player record's +0x18 */
    int32_t   player_actor;       /* his place in the list of actors (+0x38), after all the squads' members;
                                     0 when nobody asks */
    int       has_mate;           /* the player's squad has a live member */
    int32_t   mate_pos[3];        /* its first live member's position */
    int32_t   mate_actor;         /* and place in the actor table */
    int32_t   mate_side;
    const int32_t (*nav_pos)[3];  /* nav points, world units */
    const int32_t *nav_radius;    /* their radii, world units (radius << 5) */
    const int32_t *nav_deviation; /* their deviation radii (+0x10), world units */
    uint32_t  nav_count;
    int32_t   dt_ticks;           /* 0x4CC53C: the frame's 70 Hz ticks */
    /* an actor's position by its index in the actor table, for targets of
     * kind 1; returns 0 when there is none */
    int     (*actor_pos)(void *user, int32_t index, int32_t out[3]);
    int     (*actor_ang)(void *user, int32_t index, int16_t out[3]); /* and its angles (+0x36) */
    /* the grip of a flying berzerker on somebody in that table (his +0x14),
     * who does nothing of his own meanwhile: 1 seizes him, 0 lets him go, -1
     * only asks. Returns whether he is held. NULL: there is nobody. */
    int     (*grip)(void *user, int32_t index, int hold);
    /* and puts him in a place, turned so */
    void    (*carry)(void *user, int32_t index, const int32_t pos[3], const int16_t ang[3]);
    void     *actor_user;
    /* the first member of a mission unit; returns 0 when there is none */
    int     (*ward)(void *user, int32_t unit, ow_hy_ward *out);
    void     *ward_user;
    /* the damage slot (vtable +0x08) of somebody in the list of actors, at
     * once, with the damage and the least that it does. A death's event may
     * change the squad's order, as post_event's. NULL: nobody is hurt. */
    void    (*strike)(ow_hy_world *w, int32_t actor, int32_t damage, int32_t least);
    uint32_t  frame_count;        /* 0xF8FFF0, counted once a frame */
    /* world_raycast (0x4C8F38) from a to b, stopping at the first hit: the
     * first word of the result, 0 when nothing is hit, 1 for a solid and 5 for
     * the ground, and the hit's special id (+0x0A), 0 for none. NULL: nothing
     * is in the way. */
    int     (*ray_hit)(void *user, const int32_t a[3], const int32_t b[3], int *id);
    void     *ray_user;
    /* whether world_point_query (0x4E32A0) at pos meets a node that turns what
     * is under it: a marine's short step with the jet feels that (0x4A1124).
     * NULL: it does not. With ray_user. */
    int     (*turned)(void *user, const int32_t pos[3]);
    /* actor_tick asks the same about the place of everybody's figure
     * (0x453C6A), and the zones there give their commands (node_command).
     * NULL: the level has no such zone. With ray_user. */
    void    (*stands)(void *user, const int32_t pos[3]);
    /* the steering's probe (0x4C8F64); NULL: nothing is in the way */
    ow_hy_ray_fn probe;
    void     *probe_user;
    /* trigger_event_fire (0x485E2C), at once: the event may change the
     * squad's order, and the callback then reads it again into order */
    void    (*post_event)(ow_hy_world *w, int32_t kind, int32_t a, int32_t b,
                          int32_t c, int32_t d);
    /* Makes the shot, with the draws that takes; 0 when a pool had no room
     * for it. NULL, for isolated actor updates: every shot is made. */
    int     (*launch)(const ow_hy_world *w, const ow_hy_shot *shot);
    /* what is asked of the sounds (sound_play, 0x4AE6B4); ow_ua_tick sets
     * this. NULL: nobody hears anything. */
    void    (*sound)(void *user, ow_hy_voice voice, int32_t id, const int32_t pos[3]);
    void     *sound_user;
    /* A squad's member that has a target tells the music that it is there: how far
     * it is from the listener, and whether it sees its target (0x4B5FCC to
     * 0x4B60F0). NULL: there is none. */
    void    (*enemy)(void *user, int32_t kind, int32_t away, int32_t range, int sees);
    /* The rail car has come (0x47BBC7): that is a last fight. NULL: nobody cares. */
    void    (*last_fight)(void *user);
    void     *music_user;
    /* a little burst of that size, with a light (explosion_particle_spawn,
     * 0x431E54), such as a hurt flying assassin leaves behind. ow_ua_tick sets
     * this unless the caller has. */
    void    (*puff)(void *user, const int32_t pos[3], int32_t size, int32_t light);
    void     *puff_user;
    struct ow_effects *effects; /* what smokes and glows (ow_effects.h), or NULL. ow_ua_tick sets this too. */
    /* the actor has fallen out of the world and dies (actor_die, 0x453EA0);
     * ow_ua_tick sets this. NULL, for isolated updates: he only disappears. */
    void    (*die)(void *user);
    /* the queen's shell breaks up into fragments (0x4E4B08), for so many
     * updates; ow_ua_tick sets this */
    void    (*shatter)(void *user, int32_t life);
    /* a flyer has seen its target, and the squad goes after it: as many of the
     * first members as live are threatened (+0x16A). ow_ua_tick sets this too.
     * NULL, for isolated updates: he is. */
    void    (*alarm)(void *user);
    /* where the squad's member of that number is; 0 past as many as live.
     * ow_ua_tick sets this. NULL: he is alone. */
    int     (*fellow)(void *user, int32_t number, int32_t out[3]);
    /* 0x453D5B, before the fires: how clearly he shows now, and with that the
     * radar's marker, which he has even if this update is his last.
     * ow_ua_tick sets this. NULL: nobody looks. */
    void    (*shows)(void *user);
    void     *die_user;
    /* nobody of the squad is left after such a fall: its end is told at once
     * (event 1, the unit, 3), as post_event's events are. NULL: nobody hears. */
    void    (*last_died)(ow_hy_world *w);
    /* The fires (0x453E16): what the one in which the member stands costs him,
     * which is told already. NULL: nothing burns. */
    int32_t (*burns)(ow_hy_world *w);
    /* 0x453E0F, when this member has worked out how clearly he shows */
    void    (*radar)(ow_hy_world *w, const int32_t pos[3], int32_t signature, int32_t side);
    int32_t   member;             /* whose update it is; the squad's tick sets this */
    int32_t   burnt;              /* what burns has said since he began */
    int32_t   left;               /* what his update leaves on the stack, where a marine can find it
                                     (ow_marine_common) */
    void     *event_user;
    int32_t   unit_id;            /* the squad's .MIS unit (+0x20) */
};

/* One axis of the dropship's Hold motion (0x410098). */
typedef struct ow_hy_hover_counter {
    uint8_t fresh, returning;
    int8_t direction;
    int16_t count, limit;
} ow_hy_hover_counter;

/* What a vehicle (5040, 5050 and 5060) has instead of rules */
typedef struct ow_hy_drive {
    int32_t number, living;       /* +0x150 and the squad's +0x3B; ow_ua_tick sets these two */
    uint8_t arrived;              /* +0x46, and this */
    uint8_t hold;                 /* +0x1F8: it holds its fire and looks where it goes */
    uint8_t round;                /* +0x19C: way is a way round, and not the goal */
    int16_t look[3];              /* +0x194: toward the target or the way */
    int32_t goal[3];              /* +0x188 */
    int32_t way[3];               /* +0x1A0 */
    int32_t sweep, turn;          /* +0x1AC, +0x1B0: the search for a way round, how wide and where */
    int32_t part;                 /* +0x1B4: and how far, a part of the way to the goal */
    int32_t vel[2];               /* +0x1B8, +0x1BC: to the side and ahead */
    int32_t wait;                 /* +0x170: ticks until it is sure to shoot again */
} ow_hy_drive;

/* What only the rail car (1140) has: six weapon slots instead of two, from
 * +0x224 on, and which of them its rules let shoot (+0x388) */
#define OW_HY_RAIL_GUNS 6
typedef struct ow_hy_rail_car {
    struct {
        int32_t magazine, capacity, cooldown, recharge;
    } gun[OW_HY_RAIL_GUNS];
    uint8_t fires[OW_HY_RAIL_GUNS];
    uint8_t roared;               /* 0x968E44: since the mission began */
} ow_hy_rail_car;

/* What only a queen (1170, 1270) has. Her shell opens in ten frames, and in
 * the last one her gun shows. */
typedef struct ow_hy_queen {
    int32_t mode;                 /* +0x17C: 2 it opens, 3 it closes */
    int32_t frame;                /* +0x18C: 0 to 9 */
    int8_t  open;                 /* +0x1C4: 0 shut or burning, 1 open, -1 between */
    uint8_t hurt;                 /* +0x1A4: in the last update */
    uint8_t ready;                /* +0x1C5: the gun may shoot */
    uint8_t aimed;                /* +0x1D4: the gun has once pointed at the target since it opened */
    int32_t open_frames;          /* +0x1A8 */
    int16_t gun[3];               /* +0x1BC: where it points, by her own angles */
    uint8_t joint;                /* +0x198 points to part 3, 8 or 6. Zero until selected. */
    int32_t muzzle[3];            /* +0x1C8: from her place */
    int32_t stage;                /* what the model shows: 0 whole, 1 and 2 burning, 3 burst */
} ow_hy_queen;

/* A laborer's rule state: the sub-objects and the actor fields they use. */
typedef struct ow_hy_laborer {
    int32_t type;                 /* +0x14A */
    ow_hy_order_list orders;      /* +0x178 */
    ow_hy_prio_list  targeting;   /* +0x17C */
    ow_hy_prio_list  p180;        /* +0x180: "avoid the cliff edge" */
    ow_hy_order_list o180;
    ow_hy_prio_list  p184;
    ow_hy_order_list o184;        /* +0x184: "hunt" */
    uint8_t  en178, en17c, en180, en184;
    int32_t  target;              /* +0x158: 0 none, 1 the player, 3 an actor, 4 a nav point (Fire On's),
                                     5 the scripted squad */
    int32_t  target_actor;        /* that actor's index, or the nav point's */
    int32_t  ang_target;          /* +0x15C, whose angles the target's are: a nav point has none, and */
    int32_t  ang_actor;           /* leaves those of the target before it */
    int32_t  side;                /* +0x18 */
    int32_t  range;               /* +0x164 */
    int32_t  speed;               /* +0x1C0 (drawn) */
    int32_t  turn_rate;           /* +0x1CC (drawn) */
    int32_t  nav_pos[3];          /* +0x190 */
    int8_t   route_step;          /* +0x16B */
    uint8_t  f168;                /* +0x168 */
    int32_t  facing_target;       /* +0x19C */
    int32_t  turn_speed;          /* +0x1BC (drawn): the forward speed while turning */
    int32_t  leap_speed;          /* +0x1C4 (drawn) */
    int32_t  phase;               /* +0x1D0 (drawn, rand() % 5): its frame for the look */
    int32_t  hp;                  /* +0x20 */
    int32_t  last_hp;             /* +0x1A0 */
    uint8_t  damaged;             /* +0x1A4 */
    uint8_t  threatened;          /* +0x16A */
    uint8_t  sees_target;         /* +0x120 */
    int32_t  sight;               /* +0x1D4 */
    uint8_t  target_in_cover;     /* +0x1EA: what last hid the target can be destroyed */
    int32_t  threat_frames;       /* +0x1DC */
    ow_hy_steer steer;            /* +0x18C */
    uint8_t  steer_target;        /* where the steering's +0x34 points: 0 nowhere,
                                     1 hunt_point (+0x1AC), read as it changes,
                                     2 the nav point steer_nav, 3 the target that
                                     +0x158 held then (steer_tkind, steer_tidx) */
    uint8_t  steer_nav;
    int32_t  steer_tkind;         /* as target */
    int32_t  steer_tidx;          /* as target_actor */
    int32_t  steer_tpos[3];       /* that target's position, read as it moves */
    int32_t  close_range;         /* +0x1A8: 0x1900 */
    int32_t  drive_speed;         /* +0x1C8 (drawn): the speed toward the steering's point */
    uint8_t  hunt_kind;           /* +0x1E8: 0 out of range, 1 the player far or unseen,
                                     2 the player close and seen, 3 a unit for the laborer.
                                     Assassin: 2 chase, 3 flank, 4 retreat, 5 a unit.
                                     Mortar: 3 aim, 4 retreat, 5 a unit, 6 reload */
    int32_t  hunt_point[3];       /* +0x1AC */
    int32_t  hunt_frames;         /* +0x1E0 */
    int32_t  hunt_wait;           /* +0x1E4 */
    int32_t  hunt_seen_at[3];     /* +0x200, the rail car's +0x378: the target when hunt_point was drawn */
    uint8_t  new_post;            /* +0x1FC: Hold at a point draws its next post at hunt_point;
                                     hunt_kind is 1 while it stands on one, 0 on the way */
    /* Class-specific hunt choices */
    uint8_t  assassin;            /* 1070: walking assassin */
    /* The flyers, whose fields are elsewhere: the hunt's lists at +0x180, the
     * brain at +0x184 and the steering at +0x188 */
    uint8_t  flyer;
    ow_hy_hover_counter hover[3]; /* +0x1BC, +0x1C4, +0x1CC in Z, X, Y order; the rail car's from +0x1FC,
                                     and a queen's from +0x1AC, for the yaw and the pitch of her gun */
    uint8_t  started;             /* +0x214 of 1300: it has come out of its bay */
    uint8_t  engine_on;           /* +0x208 of 5012, +0x204 of 5028: heard to pull */
    int32_t  engine_was;          /* +0x200 and +0x1FC: its last speed ahead */
    uint8_t  air_hunt;            /* +0x1F4: glider-specific pursuit */
    uint8_t  circling;            /* +0x1F5: near the offset target */
    uint8_t  low_hp;              /* flyer +0x1A1 */
    uint8_t  fire_request;        /* primary weapon request, before cooldown/ammo */
    uint8_t  is_laborer;          /* type 1020 */
    uint8_t  mortar;              /* the defenders 1030, 1090 and 1110 share 0x423EA8 */
    int32_t  magazine, capacity;  /* +0x66, +0x64 on the primary */
    int32_t  cooldown, recharge;  /* 0x475808 */
    uint8_t  primary, shot_signal; /* how many shots: +300 for each, even when the projectile pool is full */
    struct {
        uint8_t weapon;
        int32_t magazine, capacity, cooldown, recharge;
    } second;                     /* +0x90, the assassins' second weapon slot; capacity 0: none */
    uint8_t  second_in_use;       /* +0x1E9: the slot that fires */
    ow_hy_shot shot;              /* the last one, from either slot */
    int32_t  max_hp;              /* +0x22: retreat threshold */
    uint8_t  holding;             /* +0x210: the assassin has the player; the flying berzerker's +0x208 */
    int32_t  captive;             /* +0x214: -1, the player; nothing sets another. The flying berzerker's
                                     +0x20C: the last one that it seized who was not the player */
    uint8_t  has_player;          /* and whether it was the player whom it seized last, which only the
                                     port asks */
    int32_t  hold_frames;         /* +0x218 */
    int32_t  hold_limit;          /* +0x21C */
    int32_t  hold_point[3];       /* +0x220: where it carries the player */
    int32_t  growl_timer;         /* +0x1F4 (drawn at load); the hopper's last leap sound,
                                     the royal guard's +0x200 */
    int32_t  growl_sound;         /* +0x1F8: the last growl, for the assassins (drawn at load) its number;
                                     the royal guard's +0x204 */
    int32_t  growl_other;         /* +0x1FC of the berzerkers (drawn at load): 2 or 3 */
    int32_t  beat_frame;          /* +0x200 of the flyers with wings: the frame of the beat when they were */
    int32_t  wing_motion;         /* +0x204: drawn last, and whether they beat them (1) or glided (2) */
    int32_t  beats;               /* a beat begins in the next picture, and is heard */
    /* The berzerkers' rage (+0x200): how many quarters of their hit points
     * are lost, the last one (+0x201) and whether they differ (+0x202) */
    uint8_t  rage, rage_was, rage_changed;
    uint8_t  dashed;              /* +0x1F4 of the shredder: it has dashed at its target */
    uint8_t  cried;               /* +0x1F4 of the master: it has been hurt before */
    int8_t   motion_was;          /* +0x1F5 of the shredder: its last motion */
    /* The royal guard on Defend */
    int32_t  ward;                /* +0x1F4: whom he guards, as target: 0 nobody, 1 the player, 3 an actor */
    int32_t  ward_actor;          /* as target_actor */
    uint8_t  first_guard;         /* +0x16C: the one who stays with the ward */
    uint8_t  promoted;            /* +0x1FC: he has become that one in this update */
    ow_hy_drive drive;            /* the vehicles' */
    ow_hy_rail_car rail;
    ow_hy_queen queen;
    int32_t  draws;               /* rand() calls made, for the tests */
} ow_hy_laborer;

struct ow_hy_rule_ctx {
    ow_hy_laborer     *l;
    ow_hy_actor       *a;
    ow_hy_world       *w;
    uint32_t          *seed;      /* the game's rand() state */
    int32_t            scale;     /* 0x52CEC4 for approach_i32 */
};

/* shatter_spawn (0x4E4B08): what stands there breaks into eight pieces, which
 * fly up and apart for so many updates. That takes one of the four places and
 * twelve random numbers. Returns the number of the place and one more, or 0
 * without a free one, and then it does nothing. */
int  ow_hy_break(ow_hy_shatter pool[OW_HY_SHATTERS], const int32_t pos[3], int32_t up, int32_t life, uint32_t *seed);

/* The flyers (ow_hy_flyer_rules.c): 1040, 1060, 1200, 1300, 5012 and 5028.
 * Every order they register is ported. */
void ow_hy_flyer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                      int32_t side, int32_t hp, int32_t type);
void ow_hy_flyer_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                      uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                      int32_t scale);

/* The turret 1100, the infighting hopper 1240, the truck 5040, the launcher
 * 5050 and the tank 5060 (ow_hy_vehicle_rules.c), which have no rules. */
int  ow_hy_vehicle_type(int32_t type);
void ow_hy_vehicle_init(ow_hy_laborer *l, const int32_t pos[3], int32_t side, int32_t hp, int32_t type);
void ow_hy_vehicle_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
                        uint32_t *seed, ow_hy_ground_fn ground, void *ground_user,
                        int32_t scale);

/* The master 1000 (0x41DB60) and the rail car 1140 (0x47AEA0), whose tick is
 * the ground Hydrans' */
void ow_hy_boss_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals, int32_t side, int32_t hp, int32_t type);
/* The queens 1170 (0x475960) and 1270 (0x446920), whose tick is their own */
int  ow_hy_queen_type(int32_t type);
void ow_hy_queen_init(ow_hy_laborer *l, int32_t side, int32_t hp, int32_t type);
void ow_hy_queen_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w, uint32_t *seed, int32_t scale);
/* 0x475B80, once for each frame that shows her: the stage and the frame of the
 * shell go to the motion and the frame that her model shows, and the shell
 * goes on */
void ow_hy_queen_show(ow_hy_laborer *l, ow_hy_actor *a);
/* She has cried: when she does again, by a number from the generator, and how */
void ow_hy_queen_cried(ow_hy_queens *all, uint32_t r);
/* 0x475B28, 0x446E38: unless she is open her shell takes three quarters of a
 * hit, but 1 gets through */
void ow_hy_queen_shell(const ow_hy_laborer *l, int32_t *damage, int32_t *least);

/* The defenders: mortar 1030 (0x423910), missile 1090 (0x451CD0) and small
 * 1110 (0x451D30). Every order they register is ported. */
void ow_hy_defender_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp, int32_t type);

/* laborer_setup's rules and the fields it sets (0x444A50, after
 * hydran_setup 0x447C24), with the drawn values from the load
 * (ow_unit_setup.c: +0x1BC, +0x1C0, +0x1CC and +0x1D0); side is the
 * squad's, hp the class's (unit_stats_init_by_type 0x452244). */
void ow_hy_laborer_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                        int32_t side, int32_t hp);
/* The classes of ow_hy_ground_rules.c: the berzerkers 1150 (0x44F3B0) and
 * 1160 (0x451E00), the spawn 1190 (0x48F310), the hopper 1230 (0x439540), the
 * shredder 1250 (0x48E370) and the royal guard 1260 (0x477DD0). They share
 * the laborer's runs but for a Hold of their own (0x47E3D8). */
void ow_hy_ground_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                       int32_t side, int32_t hp, int32_t type);
/* walking_assassin_setup's (0x419A70, type 1070): range 0x7D00, close
 * range 0x5780, turn rate 0x238, the steering 0xA0 wide with a probe 0x780
 * long; its own targeting rule (0x41C86C) before the laborer's, the cliff
 * rule, its own +0x184 rule (0x41B2A4, 0x41B59C, 0x41C58C) with the grab,
 * and the orders patrol and evade, patrol and defend, search and destroy,
 * hold (0x41A680), flee, attack, hunt and fire, which but for hold are the
 * laborer's runs. Its tick adds the growl's timer (0x41A2A4). */
void ow_hy_assassin_init(ow_hy_laborer *l, const ow_unit_setup_vals *vals,
                         int32_t side, int32_t hp);
/* Lets the player go if this assassin has it, as its hunt's end and its
 * death (vtable +0x30, 0x41A624) do. */
void ow_hy_assassin_release(ow_hy_laborer *l, ow_hy_captive *p);

/* Loads the two weapon slots, as unit_create does with 0x453608; an id
 * below 0 leaves its slot alone. */
void ow_hy_arm(ow_hy_laborer *l, int primary, int secondary);
/* The classes' vtable +0x24, which the ticks below call after the move. */
void ow_hy_fire_tick(ow_hy_rule_ctx *c);

/* A ground actor's tick (hydran_actor_tick 0x448740, and for the laborer
 * laborer_tick 0x444FC4): the sub-objects, the brain and body, the class's
 * move and firing slots, the damage roll, every fifth frame the look at
 * the target that posts "unit is threatened" (event 1, unit, 1), and the
 * sounds' timers. */
void ow_hy_laborer_tick(ow_hy_laborer *l, ow_hy_actor *a, ow_hy_world *w,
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
