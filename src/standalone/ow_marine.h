/* ow_marine.h - the marines
 *
 * The eight marine types (100 to 450) share one class (vtable 0x526268,
 * setup 0x49E3D4): the player's squadmates and the campaign's own marine
 * squads. It has no rules or brain like the Hydrans'. marine_tick
 * (0x49EEC8) carries out the squad's order itself (0x49F644), finds a way
 * (0x4A05E8), and then runs the common actor tick (0x453C1C) with its own
 * sight, move and weapon slots.
 *
 * A dead marine stays with his squad: he sinks, still takes his turn on a
 * patrol and still draws for his idle motion (docs/reverse-engineering.md
 * #marines).
 */
#ifndef OW_MARINE_H
#define OW_MARINE_H

#include <stdint.h>

#include "ow_hy_rules.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ow_unit_actors;

#define OW_MARINE_GUNS 4  /* two more slots hold mines, which they never lay */
#define OW_MARINE_CLIP_DEAD 19 /* the motion of a man who falls */

typedef enum ow_marine_mode {
    OW_MARINE_WALK, OW_MARINE_JET, OW_MARINE_GLIDE
} ow_marine_mode;

/* What +0x158 points at: somebody's place, read when it is needed, or a
 * place that stays (actor -1). */
typedef struct ow_marine_mark {
    int     set;
    int32_t actor;
    int32_t pos[3];
} ow_marine_mark;

typedef struct ow_marine_gun {
    int32_t weapon;       /* +0x00 of the slot; -1: none */
    int32_t ammo, cooldown, recharge;
} ow_marine_gun;

typedef struct ow_marine {
    int32_t hp;           /* +0x20 */
    int     fallen;       /* he died on his feet: his visual stays there to be seen */
    int     female;       /* +0x360: whose motions he uses */
    int32_t number;       /* +0x361: his place in the player's roster */
    /* his order */
    int32_t goal[3];      /* +0x188: where it sends him */
    int     hold;         /* +0x1BC: he stays at hold_pos */
    int32_t hold_pos[3];  /* +0x1C0 */
    int     blind;        /* +0x35C: he looks where he goes and does not fire */
    ow_marine_mark mark;  /* +0x158: whom he sees, or what his order is about */
    int16_t look[3];      /* +0x194: the angles he turns to */
    /* his way there */
    int32_t move[3];      /* +0x1B0: the next place on it */
    int     detour;       /* +0x1AC */
    int32_t sweep, offset, divisor; /* +0x1D8..+0x1E0: the search for one */
    int32_t velocity[3];  /* +0x1E4: local displacement per update */
    int32_t glide_rate[2];/* +0x1FC, +0x200: forward and otherwise */
    ow_marine_mode mode;  /* +0x248, +0x240, +0x244 */
    int     thrust;       /* +0x24C */
    /* his weapons */
    ow_marine_gun gun[OW_MARINE_GUNS]; /* +0x58, +0x90, +0x278, +0x2B0 */
    int32_t in_use;       /* +0x358 */
    int32_t burst_wait;   /* +0x170: while positive he may still hold his fire */
    int     fired;        /* +0x254: the first weapon, this update */
    int     shots;        /* launches this update, which show on the scanners */
    ow_hy_shot shot;      /* the last one */
    /* his motion */
    uint8_t clip;         /* +0x4A4, 0xFF before the first */
    int32_t clip_time;    /* +0x49C */
    int32_t idle;         /* +0x270 */
    /* what he says, and how he takes being shot at */
    int32_t quiet;        /* +0x4AC: ticks since he last spoke */
    int32_t unhurt;       /* +0x4B0: ticks since he last spoke of a wound */
    int     told;         /* +0x4B8: he has made his remark about the quiet */
    int32_t insults;      /* +0x4BC: the player's shots that hit him */
    int32_t grudge;       /* +0x4C0: ticks during which more of them count double */
    int32_t warned;       /* +0x4C8: ticks until his next warning */
    int32_t anger;        /* +0x4C4: 0 to 3 */
} ow_marine;

/* The lines (0xF852B8), by number: a line's text is string 20000 + 1000 *
 * speaker + 10 * line + variant. */
enum {
    OW_MARINE_LINE_READY = 0,     /* while the squad holds its fire */
    OW_MARINE_LINE_HURT = 1,      /* and 2, 3 by what is left; 4 when he dies */
    OW_MARINE_LINE_LAST = 5,
    OW_MARINE_LINE_ATTACK = 7,    /* the player's commands, and the answers */
    OW_MARINE_LINE_HUNT = 8,
    OW_MARINE_LINE_REJOIN = 9,
    OW_MARINE_LINE_HOLD = 10,
    OW_MARINE_LINE_WITHDRAW = 11,
    OW_MARINE_LINE_CEASE = 12,
    OW_MARINE_LINE_FIRE = 13,
    OW_MARINE_LINE_NO_TARGET = 0xF,
    OW_MARINE_LINE_QUIET = 0x10,
    OW_MARINE_LINE_WARNING = 0x11,
    OW_MARINE_LINE_SHOOK = 0x12,
    OW_MARINE_LINE_NONE = 0x13
};

/* Who is speaking: one line at a time in the whole mission. */
typedef struct ow_marine_voice {
    int32_t  line;        /* 0xF852B8 */
    int32_t  elapsed;     /* 0xF852BC: ticks, up to 700 */
    int32_t  speaker;     /* 0x52BBCC: a squadmate's id, or OW_MARINE_PLAYER */
    int32_t  source;      /* 0x52BBD0 */
    int32_t  variant;     /* 0xF852C0 */
} ow_marine_voice;

/* Something to hear, and see, of the actors, of all squads: one of the
 * game's sounds at a place, a burst there, or both; or a line that a
 * squadmate has begun, by the number of its string. */
typedef struct ow_actor_noise {
    int32_t id;           /* -1: only the burst */
    int32_t pos[3];
    int32_t burst;        /* the size that 0x431E54 gives the burst; 0: none */
    ow_hy_voice voice;    /* whether the sound begins, goes along or ends */
    int32_t who;          /* whose it is (+0x15C of his visual), or -1 */
} ow_actor_noise;

#define OW_MARINE_PLAYER 10 /* the player as a speaker, and 11 when it is a woman */

#define OW_ACTOR_NOISES 256
enum {
    OW_MARINE_SOUND_HURT = 0x30,  /* a woman's cry, and one more a man's */
    OW_MARINE_SOUND_DEATH = 0x32, /* and theirs when they die */
    OW_MARINE_SOUND_BLAST = 0x4E,
    OW_MARINE_SOUND_BURST = 0x4F,
    OW_MARINE_LINES = 20000       /* the first of the lines' strings */
};

/* What all marines share. */
typedef struct ow_marine_common {
    int32_t turn;         /* 0xF852AC: who stops to fire on Patrol & Defend */
    int32_t turn_ticks;   /* 0x52BBC8 */
    int32_t mates[5];     /* the roster's ids by number (0xA04650, 28 bytes apart) */
    int32_t left;         /* what the actor updated before has left on the stack, where a
                             marine's jet finds it (0x4A1124); what the script has when a frame
                             begins */
    ow_marine_voice voice;
    ow_actor_noise noise[OW_ACTOR_NOISES]; /* the latest, at their count modulo that */
    uint32_t noises;      /* how many there have been */
} ow_marine_common;

void ow_actor_noise_add(ow_marine_common *c, int32_t id, const int32_t pos[3], int32_t burst);
void ow_actor_voice(ow_marine_common *c, ow_hy_voice voice, int32_t id, int32_t who, const int32_t pos[3]);

#define OW_MARINE_LEFT_ADDRESS 0x400000 /* an address or the like: longer than any step */

/* Whether a unit type is one of them. */
int  ow_marine_type(int32_t type);

/* The type of a squadmate (0x4122A8): the mission's suit, and numbers 2 and
 * 4 are women (0x48B67E). In the heaviest suit all count as men. */
int32_t ow_marine_mate_type(int32_t suit, int32_t id);

/* The weapons that unit_create gives a member of a campaign squad, from
 * the picks it drew (ow_unit_weapon_draws). */
void ow_marine_loadout(int32_t type, const int32_t picks[3], int32_t weapons[OW_MARINE_GUNS]);

/* marine_setup (0x49E3D4) and the weapon slots. glider: a squadmate in a
 * mission that begins in the air. */
void ow_marine_init(ow_marine *m, int32_t type, const int32_t pos[3], int glider,
                    const int32_t weapons[OW_MARINE_GUNS]);

void ow_marine_common_init(ow_marine_common *c, const int32_t mates[3]);

/* The marines' part of units_update_tick (0x411F2E to 0x411FF7) for squad
 * s: the tick of every attached member, dead ones too, then the ranks of
 * the living. pos and ang receive the first living member's. Returns how
 * many live. A member who falls below the world's floor dies there; his
 * hit points are added to w->hp_lost. */
int  ow_marine_squad_tick(struct ow_unit_actors *ua, uint32_t s, ow_hy_world *w,
                          ow_hy_ground_fn ground, void *user, uint32_t *seed,
                          int32_t pos[3], int16_t ang[3]);

/* marine_notice_hit (0x4A1B54): a shot has met member m of squad s. by_player:
 * the player fired it. Returns 1 when that was one too many and the
 * player's squad turns on him (player_squad_turns, 0x414804). */
int  ow_marine_notice(struct ow_unit_actors *ua, uint32_t s, int32_t m, int32_t weapon,
                      int by_player, int32_t shooter_side, uint32_t *seed);

/* What a damage slot tells the squad's unit as it runs, or NULL: that
 * somebody has lost hit points, perhaps none (0x4547A1), and that he is dead
 * (0x453F4B). A script may answer with anything, even with the whole squad
 * back in its place. */
typedef struct ow_ua_witness {
    void (*hit)(void *user, int32_t lost);
    void (*died)(void *user);
    void *user;
    void (*target)(void *user, int32_t index); /* 0x454931, before checking invulnerability */
} ow_ua_witness;

/* marine_damage (0x4A1A0C) after the armour: takes damage off his hit
 * points and lets him comment on it. Returns what he lost. */
int32_t ow_marine_damage(struct ow_unit_actors *ua, uint32_t s, int32_t m, int32_t damage,
                         int invulnerable, uint32_t *seed, const ow_ua_witness *told);

/* actor_die (0x453EA0) for a marine, whatever killed him. */
void ow_marine_die(struct ow_unit_actors *ua, uint32_t s, int32_t m);

/* player_squad_command (0x486394): the player tells his squad to attack a unit
 * (OW_ORD_ATTACK), to hunt, hold or flee, or to come along with him again
 * (OW_ORD_ESCORT). That is written to order, which the squad takes over at the
 * end of its next update. OW_SQUAD_FIRE has it cease fire and, the next time,
 * fire at will, which an attack and a hunt mean too. He says it, and the first
 * of them who lives answers. Returns 0, and nothing happens, when nobody does,
 * and for an attack on nobody (unit below 0). */
int  ow_marine_command(struct ow_unit_actors *ua, int32_t command, int32_t unit, int32_t player_unit, int woman,
                       ow_hy_order_view *order, int *cease_fire, uint32_t *seed);

/* 0x4A2B8C: begins a line unless the one being spoken goes before it. */
int  ow_marine_say(ow_marine_common *c, int32_t source, int32_t speaker, int32_t line, int32_t variant);

/* 0x4A2518: the file of a line's sound, and the three strings that are shown
 * one after another: who speaks, a colon, the line. Returns 0 for a line that
 * is only heard, as all of the player's are. */
#define OW_MARINE_LINE_FILE 40
int  ow_marine_line_show(int32_t id, char file[OW_MARINE_LINE_FILE], int32_t strings[3]);

/* mission_voice_timer_tick (0x4A2AEC), at the end of a frame */
void ow_marine_voice_tick(ow_marine_voice *v, int32_t dt);

/* The frames of a motion, for a man and a woman (motion.ff) */
int  ow_marine_clip_frames(int female, int clip);

#ifdef __cplusplus
}
#endif

#endif /* OW_MARINE_H */
