/* ow_unit_setup.h - the rand() draws of a mission load
 *
 * mission_load_entities (0x483258) creates each .MIS unit's squad with
 * unit_create (0x412CC0). Those are the load's only rand() (0x4C65D9)
 * draws: unit_create draws the squad word +0xE0 (r & 0x1F); for each
 * member the actor factory (0x452CAC) calls the class's setup (vtable
 * slot +0x10), which draws a fixed number of values per class; and for a
 * non-player squad of a marine type, unit_create then draws the weapon
 * choices. Constructors, the bind slots (+0x14, +0x34) and everything else
 * the load reaches make no draws (docs/reverse-engineering.md#unit-actors).
 *
 * This module replays those draws in the original's order, so that a
 * replay started from a trace's rng_at_load ends the load on its
 * rng_after_load, and keeps the drawn values for the member actors.
 */
#ifndef OW_UNIT_SETUP_H
#define OW_UNIT_SETUP_H

#include <stdint.h>

#include "ow_formats.h"

#ifdef __cplusplus
extern "C" {
#endif

/* The values a class setup draws, named by their offset in the original
 * actor. The Hydran ground classes draw into +0x1BC..+0x1D0 (hydran_setup,
 * 0x447C24, draws +0x1D0 and +0x1CC) and the flyers into +0x1E4..+0x1F0
 * (flyer_setup, 0x432C3C); +0x1F4..+0x204 are class-specific. Only drawn
 * fields are kept, and a constant only where a setup writes it over a
 * drawn value (the walking assassins' +0x1CC). Other fields stay 0. */
typedef struct ow_unit_setup_vals {
    int32_t f1bc, f1c0, f1c4, f1c8, f1cc, f1d0;
    int32_t f1e4, f1e8, f1ec, f1f0;
    int32_t f1f4, f1f8, f1fc, f200, f204;
} ow_unit_setup_vals;

/* rand() (0x4C65D9) on a seed: seed = seed * 0x41C64E6D + 0x3039,
 * result (seed >> 16) & 0x7FFF. */
int32_t ow_unit_rand(uint32_t *seed);

/* Makes the draws of type's setup from *seed and stores the values in
 * *out (cleared first). Returns the number of draws; 0 for the classes
 * that draw nothing and for unknown types. Type 1170's setup (0x475960)
 * stores its one draw in a global (0x74852C); it lands in *global_74852c
 * when that is not NULL. */
uint32_t ow_unit_setup_draws(int32_t type, uint32_t *seed,
                             ow_unit_setup_vals *out,
                             int32_t *global_74852c);

/* unit_create's weapon choices for a member of a non-player squad: the
 * marine types 200..450 pick some weapons by rand() & 1 (0x4138E6 to
 * 0x413A68). picks[] receives the weapon id each choice made, in order
 * (unused entries -1). Returns the number of draws. */
#define OW_UNIT_WEAPON_PICKS 3
uint32_t ow_unit_weapon_draws(int32_t type, uint32_t *seed,
                              int32_t picks[OW_UNIT_WEAPON_PICKS]);

#define OW_UNIT_LOAD_MAX_MEMBERS 5   /* unit_create clamps sizes to 1..5 */
#define OW_UNIT_LOAD_MAX_SQUADS  64  /* unit_create refuses the 65th squad */
#define OW_UNIT_LOAD_MAX_ACTORS  250 /* the factory refuses past 0xFA */

typedef struct ow_unit_load_squad {
    int32_t  mis_index;  /* .MIS unit index (unit +0x20) */
    int32_t  type;       /* the type unit_create was given (100 for the player path) */
    int32_t  player;     /* created on the player path (.MIS flag 0x20) */
    int32_t  created;    /* unit_create succeeded */
    uint16_t word_e0;    /* rand() & 0x1F (unit +0xE0) */
    uint8_t  members;    /* actors made for it (0 when type <= 0) */
    int32_t  first_actor; /* the factory's index of its first member (+0x3C), -1 if none */
    ow_unit_setup_vals member[OW_UNIT_LOAD_MAX_MEMBERS];
    int32_t  weapon_picks[OW_UNIT_LOAD_MAX_MEMBERS][OW_UNIT_WEAPON_PICKS];
} ow_unit_load_squad;

typedef struct ow_unit_load {
    uint32_t squad_count;  /* unit_create calls, created or not */
    ow_unit_load_squad squads[OW_MIS_MAX_UNITS];
    uint32_t draws;
    uint32_t actors;
    int32_t  global_74852c;
} ow_unit_load;

/* Makes the load's draws for mis from *seed, as mission_load_entities
 * does, and records them in *out (cleared first). player_squad_size is
 * the low byte of the dword at 0xA0462C, the size of the squad created
 * for a .MIS unit flagged 0x20; the original skips that unit when the
 * dword is 0. In the recorded single-player missions the squad exists
 * exactly when the mission lists a squadmate
 * (ow_unit_load_player_squad_size). Returns the number of draws. */
uint32_t ow_unit_load_draws(const ow_mis_mission *mis,
                            int32_t player_squad_size, uint32_t *seed,
                            ow_unit_load *out);

/* The number of squadmates the mission lists (entries >= 0). */
int32_t ow_unit_load_player_squad_size(const ow_mis_mission *mis);

/* Steps *seed by n draws. */
void ow_unit_rand_skip(uint32_t *seed, uint32_t n);

#ifdef __cplusplus
}
#endif

#endif /* OW_UNIT_SETUP_H */
