/* OpenOutwars Stage 2: 40-Weapon & 5-Marine-Suit Tables.
 *
 * Numeric rows match retail outwars.exe:
 *   - the weapon table at 0x529364, as player_set_field (0x4750EC) loads it
 *   - Weapon .GRY fire SFX jump table at 0x4B2920 (table 0x4B2878)
 *   - 5 Marine suits (Infantry..Dreadnaut) from 0x473316, 0x47384C, 0x42EC85, 0x42EE98
 *
 * Names: the game's own weapon names are not stored here. Each row's
 * name_res_id is the owres.dll string ID of the name the HUD and the shell show,
 * read from the player's copy at run time (0 = the game has no name for it).
 * The name column is OpenOutwars' own label, shown only when owres.dll is not
 * loaded: "Weapon N" for 14 player weapons, and project labels for the other
 * 26 (checked: none of the 26 is a string in outwars.exe or owres.dll).
 * 18 player weapons have a name_res_id; 14, 15 and the 20 enemy weapons have
 * none.
 *
 * Strictly pure C11 with zero OS/SDL/GL dependencies (shared by native & WASM).
 */

#include "standalone/ow_combat.h"

#include <stddef.h>

/* ---------------------------------------------------------------------------
 * 5 Marine Suit Classes (0x47384C, 0x42EC85, 0x42EE98, mission.c:26224)
 * --------------------------------------------------------------------------- */

static const ow_suit_spec k_suits[OW_COMBAT_SUIT_COUNT] = {
    {
        OW_SUIT_INFANTRY, "IA-4 Infantry",
        OW_COMBAT_SUIT_MAX_HP, 22, 0,
        0x410, OW_COMBAT_WALK_SPEED, OW_COMBAT_STRAFE_SPEED,
        100, 100, 150, 0, 0
    },
    {
        OW_SUIT_SCOUT, "PA-9 Scout",
        OW_COMBAT_SUIT_MAX_HP, 28, 340,
        0x410, OW_COMBAT_WALK_SPEED, OW_COMBAT_STRAFE_SPEED,
        200, 100, 150, 1, 1
    },
    {
        OW_SUIT_COMBAT, "PA-11 Combat",
        OW_COMBAT_SUIT_MAX_HP, 40, 300,
        0x360, OW_COMBAT_WALK_SPEED, OW_COMBAT_STRAFE_SPEED,
        400, 200, 250, 1, 1
    },
    {
        OW_SUIT_ASSAULT, "PAX-15 Assault",
        OW_COMBAT_SUIT_MAX_HP, 35, 280,
        0x2A0, OW_COMBAT_WALK_SPEED, OW_COMBAT_STRAFE_SPEED,
        300, 300, 350, 1, 1
    },
    {
        OW_SUIT_DREADNAUT, "PAX-21 Dreadnaut",
        OW_COMBAT_SUIT_MAX_HP, 22, 250,
        0x310, OW_COMBAT_WALK_SPEED, OW_COMBAT_STRAFE_SPEED,
        400, 400, 450, 1, 1
    }
};

/* ---------------------------------------------------------------------------
 * The 40 weapons (0x529364, 0x28 bytes each), one column for each field that
 * 0x4752E8 loads into a weapon slot, in its order. The fifth field of the
 * original's rows, 100 or 0, is not among them. GUN converts them as it does.
 * raw is a mode (OW_DMG_MODE_*) below 0. tests/phase4/test_projectiles.c
 * compares the result with the original's slots.
 *
 * Labels: weapons 14 and 15 and the enemies' (20 on) have no name in
 * owres.dll. 8 shows the name of 7, as the game's own HUD and shell do.
 * --------------------------------------------------------------------------- */

#define GUN(id, label, raw, least, reach, blast, regen, cooldown, ammo, range, speed, sound, name) \
    {id, label, raw, least, (reach) * 32, (blast) * 32, (cooldown) & 255, ammo, (range) * 32,      \
     (speed) * 32, (range) * 60 / (speed) + 1, regen, sound, name}

static const ow_weapon_spec k_weapons[OW_COMBAT_WEAPON_COUNT] = {
    /*  id  label                      raw lst rch bla  reg  cool ammo range speed sound name */
    GUN( 0, "Weapon 0",                   3,  1,  0,  0,  30,  15,  12,  350,  250, 0x41, 1301),
    GUN( 1, "Weapon 1",                   2,  1,  0,  0,   0,   7, 180,  250,  200, 0x35,  120),
    GUN( 2, "Weapon 2",                  12,  6,  3,  7,   0,  45,  16,  700,  100, 0x3A,  101),
    GUN( 3, "Weapon 3",                  16,  8,  2,  4,   0, 120,   8,  700,  250, 0x3D,  102),
    GUN( 4, "Weapon 4",                   2,  1,  0,  0,   0,  30,  16,  180,  300, 0x39,  122),
    GUN( 5, "Weapon 5",                   8,  4,  3,  4,   0,  30,  20,  500,  200, 0x43,  100),
    GUN( 6, "Weapon 6",                  50, 40, 20, 50,   0, 120,   6,   10,    1, 0x46,  110),
    GUN( 7, "Weapon 7",                  25, 12,  6, 10,   0, 120,  12,   60,    1, 0x40,  111),
    GUN( 8, "Mine B",                    20, 10,  6, 10,   0, 120,  12,   60,    1, 0x40,  111),
    GUN( 9, "Weapon 9",                  40, 25, 10, 25,   0,  60,   6,   40,    1, 0x42,  112),
    GUN(10, "Weapon 10",                 -2,  0,  0,  0,   0,  45,  12,  700,  100, 0x34,  104),
    GUN(11, "Weapon 11",                  1,  1,  1,  2,   0,  45,   6,  200,  100, 0x37,  106),
    GUN(12, "Anti-Jump Missile",         -4,  0,  3,  0,   0, 180,   8,  700,  250, 0x3B,  107),
    GUN(13, "Weapon 13",                  5,  3,  2,  3,   0, 160,  25,  650,  200, 0x44,  105),
    GUN(14, "Target Designator",          0,  0,  0,  0,   1,   1,   6, 2000, 2000,   -1,    0),
    GUN(15, "Flare",                     -1,  0,  2,  4,   0,  45,   8,  700,  100, 0x3A,    0),
    GUN(16, "Weapon 16",                  1,  1,  2,  0,   0,   2, 120,  100,  100, 0x38,  121),
    GUN(17, "Plasma Cannon",             12, 12,  0,  0,   0,  60,  12,  600,  400, 0x3C,  123),
    GUN(18, "Weapon 18",                  4,  1,  3,  6,   0,  45,   6,  700,  100, 0x3F,  103),
    GUN(19, "Outball",                   -3,  0,  2,  0,   0,  10,   1, 1920,   60, 0x36,   25),
    GUN(20, "Enemy Light Laser",          2,  1,  0,  0,   2,  90,  12,  400,  150, 0x24,    0),
    GUN(21, "Assassin Pulse Bolt",        2,  1,  0,  0,  45,  30,  12,  400,  150, 0x23,    0),
    GUN(22, "Defender Energy Beam",       1,  1,  0,  0, 240, 240,   2,  300,   30, 0x2D,    0),
    GUN(23, "Berzerker Missile A",        7,  3,  1,  3, 320, 240,   2,  700,  100, 0x26,    0),
    GUN(24, "Berzerker Plasma Glob",      6,  3,  3,  0,  60,  60,   1,  600,  100, 0x22,    0),
    GUN(25, "Berzerker Heavy Shell",     12,  5,  1,  2, 480, 480,   1, 1000,   90, 0x27,    0),
    GUN(26, "Berzerker Homing Missile",   8,  3,  3,  4, 320, 180,   4, 1000,  110, 0x2A,    0),
    GUN(27, "Defender Mortar",           10,  5,  3,  6, 320,  90,   3, 1000,  200, 0x29,    0),
    GUN(28, "Strikecraft Heavy Bomb",    60, 45, 15, 30, 900,  60,  12, 1500,  200, 0x2C,    0),
    GUN(29, "Enemy Cluster Warhead",      2,  2,  3,  0, 300,  90,   3, 1000,  190, 0x29,    0),
    GUN(30, "Hopper Rapid Bolt",          2,  2,  0,  0,  60,  60,   2,  220,  300, 0x2B,    0),
    GUN(31, "Assassin Frag Grenade",     10,  5,  3,  5, 200, 120,   2,  800,  100, 0x28,    0),
    GUN(32, "Tank Main Cannon",          24, 16,  3,  5, 240, 240,   2,  500,  400, 0x45,    0),
    GUN(33, "Mobile Launcher Missile",   20,  9,  3,  5, 360, 120,   4,  800,  250, 0x2C,    0),
    GUN(34, "Heavy Alien Bolt",           2,  2,  0,  0, 360, 120,   2,  900,  100, 0x4A,    0),
    GUN(35, "Heavy Striker Cannon",      30, 20,  4, 10, 360, 120,   1, 1600,  300, 0x97,    0),
    GUN(36, "Turret Plasma Burst",        6,  3,  3,  0,  45,  15,   5,  800,  200, 0x22,    0),
    GUN(37, "Heavy Turret Plasma",       15,  6,  3,  0,  60,  20,   3,  800,  150, 0x22,    0),
    GUN(38, "Heavy Mortar Shell",        12,  6,  5,  8, 200, 120,   2,  800,  100, 0x28,    0),
    GUN(39, "HStrike Pulse Barrage",      4,  2,  2,  0,  30,  15,   3,  600,  200, 0x2B,    0)
};

#undef GUN

/* ---------------------------------------------------------------------------
 * Public Lookup & Suit Model ID API
 * --------------------------------------------------------------------------- */

const ow_weapon_spec *ow_weapon_get(int id)
{
    if (id < 0 || (uint32_t)id >= OW_COMBAT_WEAPON_COUNT) {
        return NULL;
    }
    return &k_weapons[id];
}

const ow_suit_spec *ow_suit_get(int cls)
{
    if (cls < 0 || (uint32_t)cls >= OW_COMBAT_SUIT_COUNT) {
        return NULL;
    }
    return &k_suits[cls];
}

int32_t ow_suit_model_id(int suit_cls, int gender)
{
    int32_t g = gender ? 50 : 0;
    if (suit_cls < 0) suit_cls = 0;
    if (suit_cls >= (int)OW_COMBAT_SUIT_COUNT) suit_cls = (int)OW_COMBAT_SUIT_COUNT - 1;
    if (suit_cls == 0) {
        return 100 + g;
    }
    return 100 * (suit_cls - 1) + 100 + g;
}
