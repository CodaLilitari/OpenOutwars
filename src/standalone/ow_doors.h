#ifndef OW_DOORS_H
#define OW_DOORS_H

/* OpenOutwars: a level's doors, its lift and its key.
 *
 *   - 0x420B00 env_walk_callback, the arms 0x1B63 to 0x1B69   ow_doors_level_setup
 *   - 0x4232C4 door_open, 0x423484 door_shut                  ow_door_open, ow_door_shut
 *   - 0x4235A0 door_anim_tick                                 ow_doors_step
 *   - 0x423768 lift_ride                                      ow_lift_ride
 *   - 0x474C3C key_take                                       ow_key_take
 *   - 0x43000A the zone before the door that wants the key    ow_door_ask
 *
 * A door is a switch of the level whose children are its pictures from shut to
 * open, and solid like everything else. Whoever stands in the zone with its
 * number opens it, and it shuts two seconds after the last one has left. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

/* The ids (special id of the node) */
#define OW_DOOR_ZONE       0x1B63 /* 7011: opens the door with its number */
#define OW_DOOR_PLAIN      0x1B64 /* 7012 */
#define OW_DOOR_KEY        0x1B65 /* 7013: a switch, the key or nothing */
#define OW_DOOR_LOCKED     0x1B66 /* 7014 */
#define OW_DOOR_LIFT       0x1B67 /* 7015 */
#define OW_DOOR_LIFT_ZONE  0x1B68 /* 7016 */
#define OW_DOOR_LOCK_ZONE  0x1B69 /* 7017 */
#define OW_DOOR_SHUT_ZONE  0x1B6B /* 7019: shuts door 3 */

#define OW_DOORS       20
#define OW_DOOR_PLACES 30
#define OW_DOOR_HUM    333 /* 0x14D: the number under which one of them hums */

typedef enum ow_door_state {
    OW_DOOR_IS_SHUT = 0,
    OW_DOOR_IS_OPEN = 1,
    OW_DOOR_OPENS   = 2,
    OW_DOOR_SHUTS   = 3
} ow_door_state;

typedef struct ow_door { /* 0x647754, 20 bytes each */
    uint32_t node;
    int32_t  kind;       /* OW_DOOR_PLAIN or OW_DOOR_LOCKED */
    int32_t  wait;       /* until it shuts again */
    uint8_t  state;      /* ow_door_state */
    uint8_t  shuts;      /* by itself */
    uint8_t  there;
} ow_door;

typedef struct ow_doors {
    ow_door  doors[OW_DOORS];
    int32_t  heard[OW_DOOR_PLACES][3]; /* 0xF89C88: where, by the number of the zone */
    int32_t  lock_heard[3];            /* 0xF89DF0: and the one that wants the key */
    uint8_t  sealed;                   /* 0xF8C1CB: the door that hums opens no more */
    uint32_t key_node;                 /* 0x74851C */
    uint8_t  has_key[8];               /* +0x4628 of a player */
    uint8_t  asked[8], asked_before[8]; /* +0x1B, +0x1C of his body */
    uint8_t  area_told[2][8];          /* +0x4629, +0x462A: the zones 0x164E and 0x164F
                                          tell the script of him once */
    uint32_t lift_node;                /* 0x64774C */
    int32_t  lift_from;                /* 0x6478E4 */
    int32_t  lift_way;                 /* 0x647750 */
    int32_t  lift_stage;               /* 0x6478E8 */
} ow_doors;

/* Finds them in a level that has just been loaded or put back. */
void ow_doors_level_setup(struct ow_sim *sim);

/* The update of all doors, before the players' (0x433FB1). */
void ow_doors_step(struct ow_sim *sim);

/* Open the door with that number, or keep it open. Returns 1 when it begins to
 * open. */
int  ow_door_open(struct ow_sim *sim, int32_t number);
int  ow_door_shut(struct ow_sim *sim, int32_t number);

/* A player stands before the door that wants the key. */
void ow_door_ask(struct ow_sim *sim, int slot, int32_t number);

/* He has walked into the key. */
void ow_key_take(struct ow_sim *sim, int slot);

/* He stands on the lift. */
void ow_lift_ride(struct ow_sim *sim);

#ifdef __cplusplus
}
#endif

#endif /* OW_DOORS_H */
