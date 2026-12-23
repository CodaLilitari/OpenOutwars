#ifndef OW_STRUCTURES_H
#define OW_STRUCTURES_H

/* OpenOutwars: destructible structures and knock-down props, ported from
 * outwars.exe (GOG 1.00).
 *
 *   - ow_struct_reset          <- 0x4265E8 (table reset)
 *   - ow_struct_level_setup    <- the structure arms of the level-walk
 *                                 callback 0x420B00 (src/hook/envcb.c)
 *   - ow_struct_register       <- 0x42671C (and its wrapper 0x42693C)
 *   - ow_struct_projectile_hit <- proj_collide_step's dispatch (0x4A97FB,
 *                                 0x4A9832): 0x426A04 then 0x426674
 *   - ow_struct_damage         <- 0x42649C
 *   - ow_struct_destroy        <- 0x4260E4
 *   - ow_struct_blast          <- 0x425F2C
 *   - ow_struct_splash         <- destructible_splash_loop (0x426AFC)
 *   - ow_struct_fell_hit       <- 0x426A04 (the 0xFA5 knock-down list)
 *   - ow_struct_destroy_all    <- destroy_all_structures (0x427FF8)
 *
 * The table is the original's 55 records of 0x2C bytes at 0x647920 (count at
 * 0x64791C). Registration stores the record index in the node's u16 at +4,
 * which is how a projectile hit (special id at +2, that u16 as the sub id)
 * finds its record again. 0xFA5 nodes go to a second list instead (300
 * pointers at 0x6483A0, count at 0x64839C), with their list index at +4.
 *
 * Structure state lives in the raw .dpc image: damage and destruction write
 * the switch byte at +7, which collision and projectile rays read. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_STRUCT_SLOTS        55   /* 0x37 */
#define OW_STRUCT_FELL_CAP     300  /* 0x12C */
#define OW_STRUCT_ID_FELL      0x0FA5
#define OW_STRUCT_HIT_ID_MIN   0x0FA0 /* proj_collide_step sends 0xFA0..0x1193 */
#define OW_STRUCT_HIT_ID_END   0x1194

/* One record of 0x647920. The original's +0x04/+0x08 pair is only read by
 * 0x4266D4, which nothing calls, and +0x18 is always 0; they are left out. */
typedef struct ow_struct_slot {
    uint32_t node_off; /* +0x00 node, as an offset into the raw image */
    int16_t  max_hp;   /* +0x0C */
    int16_t  hp;       /* +0x0E */
    int16_t  armor;    /* +0x10 */
    int32_t  radius;   /* +0x14 */
    int32_t  sound_id; /* +0x19 holds 0x4B6A28's emitter slot for a looping
                        * sound; this keeps the sound id asked for, -1 for none */
    int32_t  pos[3];   /* +0x1C */
    int32_t  heard_at[3]; /* where that sound comes from (0xF8BB5C) */
    uint8_t  active;   /* +0x28 */
} ow_struct_slot;

typedef struct ow_structures {
    int32_t        count;                          /* 0x64791C */
    ow_struct_slot slots[OW_STRUCT_SLOTS];         /* 0x647920 */
    int32_t        fell_count;                     /* 0x64839C */
    uint32_t       fell_nodes[OW_STRUCT_FELL_CAP]; /* 0x6483A0 */
    int32_t        slot_100d;                      /* 0x648850: record of the 0x100D node */
    /* The machine that goes round between four places (0x427CF0, 0x427D84).
     * It is there as long as the record of 0x100D stands. */
    uint32_t       mover_node;      /* 0x648890 */
    int32_t        mover_from, mover_to; /* 0x648888, 0x64888C */
    float          mover_part;      /* 0x648884: of the way between them */
    /* tower state: 0x426C40 (0xFA9 node) sets it up, destroying 0xFA2/0xFA6
     * starts the fall (0x426C94). */
    uint32_t       tower_node;      /* 0x64829C */
    uint16_t       tower_falling;   /* 0x648294 */
    uint16_t       tower_w296;      /* 0x648296 */
    uint16_t       tower_w298;      /* 0x648298 */
    uint16_t       tower_w29a;      /* 0x64829A */
    uint32_t       tower_base_node; /* 0x6482A0 */
    int32_t        tower_pos[3];    /* 0x6482A4 */
    /* The big one, which a script brings down (0x427324): the nodes of its
     * nine pieces (ids 0x1B80 to 0x1B88), how each has turned and how fast it
     * goes, and the switch 0x1B89 that shows them. 0x4260E4 has a branch for a
     * record with that id, but no arm registers one. */
    uint16_t       tower2_falling;  /* 0x6482B0 */
    int32_t        tower2_ticks;    /* 0x6482B2 */
    int32_t        tower2_chance;   /* 0x6482B4 */
    uint32_t       tower2_switch;
    int32_t        tower2_pos[3];   /* 0x648390 */
    int32_t        tower2_turn;     /* 0x6482EC */
    struct {
        uint32_t node;
        int16_t  ang[3];
        int32_t  vel[3];
    } pieces[9];
} ow_structures;

struct ow_sim;

/* 0x4265E8 */
void ow_struct_reset(ow_structures *st);

/* Walk the level (see ow_dpc_walk.h) and run the callback arms that fill the
 * two tables. Returns the number of records registered. */
int ow_struct_level_setup(struct ow_sim *sim);

/* 0x42671C: returns 1, or 0 when all 55 records are taken. sound_id < 0 for
 * none. Overwrites the node's u16 at +4 with the record index. */
int ow_struct_register(struct ow_sim *sim, uint32_t node_off, const int32_t pos[3],
                       int32_t radius, int32_t hp, int32_t armor, int32_t sound_id);

/* The record holding the nth (0-based) registration of special id, or -1. */
int32_t ow_struct_find(const struct ow_sim *sim, uint16_t special_id, int32_t nth);

/* proj_collide_step after a world hit (oid/sid from the ray): 0x426A04 for
 * 0xFA5, then 0x426674 for 0xFA0..0x1193. pos is the projectile's position. */
void ow_struct_projectile_hit(struct ow_sim *sim, int32_t oid, int32_t sid,
                              int32_t damage, const int32_t pos[3]);

void ow_struct_damage(struct ow_sim *sim, int32_t slot, int32_t damage);  /* 0x42649C */
void ow_struct_destroy(struct ow_sim *sim, int32_t slot);                 /* 0x4260E4 */
void ow_struct_blast(struct ow_sim *sim, const int32_t pos[3], int32_t radius,
                     int32_t damage);                                     /* 0x425F2C */
void ow_struct_splash(struct ow_sim *sim, const int32_t pos[3], int32_t radius,
                      int32_t damage);                                    /* 0x426AFC */
void ow_struct_fell_hit(struct ow_sim *sim, int32_t index, const int32_t pos[3]); /* 0x426A04 */
void ow_struct_destroy_all(struct ow_sim *sim);                           /* 0x427FF8 */
void ow_struct_blow_tower(struct ow_sim *sim);                            /* 0x427B88 */

/* The machine that goes round, before the players move (0x427D84), and the
 * towers that fall, after the squads have (0x426C94, 0x427324). */
void ow_struct_mover_step(struct ow_sim *sim);
void ow_struct_towers_step(struct ow_sim *sim);

#ifdef __cplusplus
}
#endif

#endif /* OW_STRUCTURES_H */
