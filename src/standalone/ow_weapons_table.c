/* OpenOutwars Stage 2: 40-Weapon & 5-Marine-Suit Tables.
 *
 * Numeric rows match retail outwars.exe:
 *   - 40 x 0x28 weapon table at VA 0x00529364 (file offset 0x117164; numeric only,
 *     no string pointers in outwars.exe)
 *   - Weapon record scaling in ow_player_set_field (0x4750EC, src/hook/mission.c:3675)
 *   - Weapon .GRY fire SFX jump table at 0x4B2920 (table 0x4B2878)
 *   - 5 Marine suits (Infantry..Dreadnaut) from 0x473316, 0x47384C, 0x42EC85, 0x42EE98
 *
 * Name provenance (verified read-only against outwars.exe & owres.dll string tables):
 *   - 14 entries (name_is_retail = 1, no OW_WFLAG_PROJECT_LABEL) use verbatim retail
 *     weapon names from owres.dll loadout (IDs 100..123) and/or library (IDs 1301..1316)
 *     string tables: IDs 0, 1, 2, 3, 4, 5, 6, 7, 9, 10, 11, 13, 16, 18.
 *   - 26 entries (name_is_retail = 0, OW_WFLAG_PROJECT_LABEL) use OpenOutwars project
 *     labels that are NOT weapon strings in outwars.exe or owres.dll:
 *     player/special IDs 8, 12, 14, 15, 17, 19 and all 20 enemy/turret IDs 20..39.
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
 * 40-Weapon Table (numeric rows verbatim outwars.exe VA 0x00529364, stride 0x28)
 *
 * Per-entry retail conversion (ow_player_set_field 0x4750EC):
 *   splash_radius = f2 << 5
 *   impulse       = f3 << 5
 *   regen_ticks   = f5
 *   cooldown      = f6
 *   max_ammo      = f7
 *   range         = f8 << 5
 *   speed         = f9 << 5
 *   ttl_ticks     = (f8 * 60) / f9 + 1
 *
 * Name column provenance:
 *   - name_is_retail == 1u (14 entries): verbatim owres.dll weapon string.
 *   - name_is_retail == 0u + OW_WFLAG_PROJECT_LABEL (26 entries): project label,
 *     not a weapon string from outwars.exe or owres.dll.
 * --------------------------------------------------------------------------- */

#define OW_W_TTL(rng_f, spd_f) (((rng_f) * 60) / (spd_f) + 1)

static const ow_weapon_spec k_weapons[OW_COMBAT_WEAPON_COUNT] = {
    /* 0: Pulse Rifle [retail owres.dll: 1301] (3, 1, 0, 0, 100, 30, 15, 12, 350, 250) */
    {
        0, "Pulse Rifle", OW_WKIND_BULLET, OW_WFLAG_REGEN,
        3, 1, 0, 0, 15, 12, 350 * 32, 250 * 32, OW_W_TTL(350, 250),
        0, 30, 1, 0x41, 0x50, 0, 1u
    },
    /* 1: Auto-Rifle [retail owres.dll: 120; 1302 "Autorifle"] (2, 1, 0, 0, 100, 0, 7, 180, 250, 200) */
    {
        1, "Auto-Rifle", OW_WKIND_BULLET, 0u,
        2, 1, 0, 0, 7, 180, 250 * 32, 200 * 32, OW_W_TTL(250, 200),
        0, 0, 1, 0x35, 0x50, 1, 1u
    },
    /* 2: Frag Grenade [retail owres.dll: 101, 1306] (12, 6, 3, 7, 0, 0, 45, 16, 700, 100) */
    {
        2, "Frag Grenade", OW_WKIND_GRENADE,
        OW_WFLAG_BOUNCE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH,
        12, 6, 3 * 32, 7 * 32, 45, 16, 700 * 32, 100 * 32, OW_W_TTL(700, 100),
        0, 0, 1, 0x3A, 0x4F, 2, 1u
    },
    /* 3: Guided Missile [retail owres.dll: 102, 1311] (16, 8, 2, 4, 0, 0, 120, 8, 700, 250) */
    {
        3, "Guided Missile", OW_WKIND_HOMING,
        OW_WFLAG_HOMING | OW_WFLAG_SPLASH,
        16, 8, 2 * 32, 4 * 32, 120, 8, 700 * 32, 250 * 32, OW_W_TTL(700, 250),
        0, 0, 1, 0x3D, 0x4F, 3, 1u
    },
    /* 4: Flechette Cannon [retail owres.dll: 122, 1304] (2, 1, 0, 0, 0, 0, 30, 16, 180, 300) */
    {
        4, "Flechette Cannon", OW_WKIND_BULLET, 0u,
        2, 1, 0, 0, 30, 16, 180 * 32, 300 * 32, OW_W_TTL(180, 300),
        0, 0, 1, 0x39, 0x50, 4, 1u
    },
    /* 5: Rocket Pod [retail owres.dll: 100, 1310] (8, 4, 3, 4, 0, 0, 30, 20, 500, 200) */
    {
        5, "Rocket Pod", OW_WKIND_ROCKET, OW_WFLAG_SPLASH,
        8, 4, 3 * 32, 4 * 32, 30, 20, 500 * 32, 200 * 32, OW_W_TTL(500, 200),
        0, 0, 1, 0x43, 0x4F, 5, 1u
    },
    /* 6: Timed Mine [retail owres.dll: 110; 1316 "Timed Charge Mine"] (50, 40, 20, 50, 0, 0, 120, 6, 10, 1) -> ttl=601t */
    {
        6, "Timed Mine", OW_WKIND_MINE_TIMED,
        OW_WFLAG_MINE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH,
        50, 40, 20 * 32, 50 * 32, 120, 6, 10 * 32, 1 * 32, OW_W_TTL(10, 1),
        0, 0, 1, 0x46, 0x4F, 6, 1u
    },
    /* 7: Proximity Mine [retail owres.dll: 111, 1314] (25, 12, 6, 10, 0, 0, 120, 12, 60, 1) -> ttl=3601t, arms < 0xD98 */
    {
        7, "Proximity Mine", OW_WKIND_MINE_PROX,
        OW_WFLAG_MINE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH,
        25, 12, 6 * 32, 10 * 32, 120, 12, 60 * 32, 1 * 32, OW_W_TTL(60, 1),
        0xD98, 0, 1, 0x40, 0x4F, 7, 1u
    },
    /* 8: Mine B [project label — not a string in outwars.exe/owres.dll] (20, 10, 6, 10, 0, 0, 120, 12, 60, 1) -> ttl=3601t, arms < 0xD98 */
    {
        8, "Mine B", OW_WKIND_MINE_PROX,
        OW_WFLAG_MINE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_PROJECT_LABEL,
        20, 10, 6 * 32, 10 * 32, 120, 12, 60 * 32, 1 * 32, OW_W_TTL(60, 1),
        0xD98, 0, 1, 0x40, 0x4F, 8, 0u
    },
    /* 9: Remote Mine [retail owres.dll: 112, 1315] (40, 25, 10, 25, 0, 0, 60, 6, 40, 1) -> ttl=2401t */
    {
        9, "Remote Mine", OW_WKIND_MINE_REMOTE,
        OW_WFLAG_MINE | OW_WFLAG_REMOTE_DET | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH,
        40, 25, 10 * 32, 25 * 32, 60, 6, 40 * 32, 1 * 32, OW_W_TTL(40, 1),
        0, 0, 1, 0x42, 0x4F, 9, 1u
    },
    /* 10: ECM Grenade [retail owres.dll: 104, 1309] (-2, 0, 0, 0, 0, 0, 45, 12, 700, 100) */
    {
        10, "ECM Grenade", OW_WKIND_ECM,
        OW_WFLAG_BOUNCE | OW_WFLAG_GRAVITY | OW_WFLAG_ECM,
        OW_DMG_MODE_ECM, 0, 0, 0, 45, 12, 700 * 32, 100 * 32, OW_W_TTL(700, 100),
        0, 0, 1, 0x34, 0x62, 10, 1u
    },
    /* 11: Cluster Grenade [retail owres.dll: 106, 1307] (1, 1, 1, 2, 0, 0, 45, 6, 200, 100) */
    {
        11, "Cluster Grenade", OW_WKIND_CLUSTER,
        OW_WFLAG_BOUNCE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_CLUSTER,
        1, 1, 1 * 32, 2 * 32, 45, 6, 200 * 32, 100 * 32, OW_W_TTL(200, 100),
        0, 0, 1, 0x37, 0x4F, 11, 1u
    },
    /* 12: Anti-Jump Missile [project label — not a string in outwars.exe/owres.dll; owres.dll 107/1313 names this slot "Fuel-Bonding Missile"] (-4, 0, 3, 0, 0, 0, 180, 8, 700, 250) */
    {
        12, "Anti-Jump Missile", OW_WKIND_ANTI_JUMP,
        OW_WFLAG_HOMING | OW_WFLAG_SPLASH | OW_WFLAG_ANTI_JUMP | OW_WFLAG_PROJECT_LABEL,
        OW_DMG_MODE_ANTI_JUMP, 0, 3 * 32, 0, 180, 8, 700 * 32, 250 * 32, OW_W_TTL(700, 250),
        0, 0, 1, 0x3B, 0x4F, 12, 0u
    },
    /* 13: Swarm Missile [retail owres.dll: 105, 1312] (5, 3, 2, 3, 0, 0, 160, 25, 650, 200) -> 5 per salvo */
    {
        13, "Swarm Missile", OW_WKIND_SWARM,
        OW_WFLAG_HOMING | OW_WFLAG_SPLASH | OW_WFLAG_SWARM,
        5, 3, 2 * 32, 3 * 32, 160, 25, 650 * 32, 200 * 32, OW_W_TTL(650, 200),
        0, 0, 5, 0x44, 0x4F, 13, 1u
    },
    /* 14: Target Designator [project label — not a string in outwars.exe/owres.dll] (0, 0, 0, 0, 0, 1, 1, 6, 2000, 2000) */
    {
        14, "Target Designator", OW_WKIND_DESIGNATOR,
        OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        0, 0, 0, 0, 1, 6, 2000 * 32, 2000 * 32, OW_W_TTL(2000, 2000),
        0, 1, 1, -1, -1, 14, 0u
    },
    /* 15: Flare [project label — not a weapon string in outwars.exe/owres.dll; owres.dll 30013 mentions "flare targets" in dialogue only] (-1, 0, 2, 4, 0, 0, 45, 8, 700, 100) */
    {
        15, "Flare", OW_WKIND_FLARE,
        OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_PROJECT_LABEL,
        OW_DMG_MODE_FLARE, 0, 2 * 32, 4 * 32, 45, 8, 700 * 32, 100 * 32, OW_W_TTL(700, 100),
        0, 0, 1, 0x3A, 0x4F, 15, 0u
    },
    /* 16: Flame Thrower [retail owres.dll: 121, 1303] (1, 1, 2, 0, 1, 0, 2, 120, 100, 100) */
    {
        16, "Flame Thrower", OW_WKIND_FLAME, OW_WFLAG_SPLASH,
        1, 1, 2 * 32, 0, 2, 120, 100 * 32, 100 * 32, OW_W_TTL(100, 100),
        0, 0, 1, 0x38, -1, 16, 1u
    },
    /* 17: Plasma Cannon [project label — not a string in outwars.exe/owres.dll; owres.dll 123/1305 names this slot "Gauss Cannon"] (12, 12, 0, 0, 0, 0, 60, 12, 600, 400) -> full AP */
    {
        17, "Plasma Cannon", OW_WKIND_PLASMA,
        OW_WFLAG_FULL_AP | OW_WFLAG_PROJECT_LABEL,
        12, 12, 0, 0, 60, 12, 600 * 32, 400 * 32, OW_W_TTL(600, 400),
        0, 0, 1, 0x3C, 0x4F, 17, 0u
    },
    /* 18: Napalm Grenade [retail owres.dll: 103, 1308] (4, 1, 3, 6, 1, 0, 45, 6, 700, 100) -> burn pool r=0x1E0, ttl=1200t */
    {
        18, "Napalm Grenade", OW_WKIND_NAPALM,
        OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_NAPALM,
        4, 1, 3 * 32, 6 * 32, 45, 6, 700 * 32, 100 * 32, OW_W_TTL(700, 100),
        0, 0, 1, 0x3F, 0x4F, 18, 1u
    },
    /* 19: Outball [project label — not a string in outwars.exe/owres.dll; owres.dll 25/1870 calls it "Combat Basketball"/"Basketball"] (-3, 0, 2, 0, 0, 0, 10, 1, 1920, 60) */
    {
        19, "Outball", OW_WKIND_OUTBALL,
        OW_WFLAG_BOUNCE | OW_WFLAG_GRAVITY | OW_WFLAG_OUTBALL | OW_WFLAG_PROJECT_LABEL,
        OW_DMG_MODE_OUTBALL, 0, 2 * 32, 0, 10, 1, 1920 * 32, 60 * 32, OW_W_TTL(1920, 60),
        0, 0, 1, 0x36, 0x62, 19, 0u
    },

    /* ---- Enemy & Turret Weapons (20..39, numeric rows verbatim 0x529364 + uc_weapons) ----
     * All 20 names below are OpenOutwars project labels (name_is_retail = 0,
     * OW_WFLAG_PROJECT_LABEL) — none appear as strings in outwars.exe or owres.dll. */

    /* 20: Enemy Light Laser [project label — not a string in outwars.exe/owres.dll] (2, 1, 0, 0, 100, 2, 90, 12, 400, 150) */
    {
        20, "Enemy Light Laser", OW_WKIND_BULLET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        2, 1, 0, 0, 90, 12, 400 * 32, 150 * 32, OW_W_TTL(400, 150),
        0, 2, 1, 0x24, 0x50, 20, 0u
    },
    /* 21: Assassin Pulse Bolt [project label — not a string in outwars.exe/owres.dll] (2, 1, 0, 0, 100, 45, 30, 12, 400, 150) */
    {
        21, "Assassin Pulse Bolt", OW_WKIND_BULLET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        2, 1, 0, 0, 30, 12, 400 * 32, 150 * 32, OW_W_TTL(400, 150),
        0, 45, 1, 0x23, 0x50, 21, 0u
    },
    /* 22: Defender Energy Beam [project label — not a string in outwars.exe/owres.dll] (1, 1, 0, 0, 100, 240, 240, 2, 300, 30) */
    {
        22, "Defender Energy Beam", OW_WKIND_BULLET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        1, 1, 0, 0, 240, 2, 300 * 32, 30 * 32, OW_W_TTL(300, 30),
        0, 240, 1, 0x2D, 0x4D, 22, 0u
    },
    /* 23: Berzerker Missile A [project label — not a string in outwars.exe/owres.dll] (7, 3, 1, 3, 0, 320, 240, 2, 700, 100) */
    {
        23, "Berzerker Missile A", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        7, 3, 1 * 32, 3 * 32, 240, 2, 700 * 32, 100 * 32, OW_W_TTL(700, 100),
        0, 320, 1, 0x26, 0x4F, 23, 0u
    },
    /* 24: Berzerker Plasma Glob [project label — not a string in outwars.exe/owres.dll] (6, 3, 3, 0, 100, 60, 60, 1, 600, 100) */
    {
        24, "Berzerker Plasma Glob", OW_WKIND_PLASMA,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        6, 3, 3 * 32, 0, 60, 1, 600 * 32, 100 * 32, OW_W_TTL(600, 100),
        0, 60, 1, 0x22, 0x4C, 24, 0u
    },
    /* 25: Berzerker Heavy Shell [project label — not a string in outwars.exe/owres.dll] (12, 5, 1, 2, 0, 480, 480, 1, 1000, 90) */
    {
        25, "Berzerker Heavy Shell", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        12, 5, 1 * 32, 2 * 32, 480, 1, 1000 * 32, 90 * 32, OW_W_TTL(1000, 90),
        0, 480, 1, 0x27, 0x4C, 25, 0u
    },
    /* 26: Berzerker Homing Missile [project label — not a string in outwars.exe/owres.dll] (8, 3, 3, 4, 0, 320, 180, 4, 1000, 110) */
    {
        26, "Berzerker Homing Missile", OW_WKIND_HOMING,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_HOMING | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        8, 3, 3 * 32, 4 * 32, 180, 4, 1000 * 32, 110 * 32, OW_W_TTL(1000, 110),
        0, 320, 1, 0x2A, 0x4F, 26, 0u
    },
    /* 27: Defender Mortar [project label — not a string in outwars.exe/owres.dll] (10, 5, 3, 6, 0, 320, 90, 3, 1000, 200) */
    {
        27, "Defender Mortar", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        10, 5, 3 * 32, 6 * 32, 90, 3, 1000 * 32, 200 * 32, OW_W_TTL(1000, 200),
        0, 320, 1, 0x29, 0x4F, 27, 0u
    },
    /* 28: Strikecraft Heavy Bomb [project label — not a string in outwars.exe/owres.dll] (60, 45, 15, 30, 0, 900, 60, 12, 1500, 200) */
    {
        28, "Strikecraft Heavy Bomb", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        60, 45, 15 * 32, 30 * 32, 60, 12, 1500 * 32, 200 * 32, OW_W_TTL(1500, 200),
        0, 900, 1, 0x2C, 0x4E, 28, 0u
    },
    /* 29: Enemy Cluster Warhead [project label — not a string in outwars.exe/owres.dll] (2, 2, 3, 0, 0, 300, 90, 3, 1000, 190) -> splits via 0x4AD57C */
    {
        29, "Enemy Cluster Warhead", OW_WKIND_CLUSTER,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_CLUSTER | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        2, 2, 3 * 32, 0, 90, 3, 1000 * 32, 190 * 32, OW_W_TTL(1000, 190),
        0, 300, 1, 0x29, 0x4F, 29, 0u
    },
    /* 30: Hopper Rapid Bolt [project label — not a string in outwars.exe/owres.dll] (2, 2, 0, 0, 0, 60, 60, 2, 220, 300) */
    {
        30, "Hopper Rapid Bolt", OW_WKIND_BULLET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_FULL_AP | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        2, 2, 0, 0, 60, 2, 220 * 32, 300 * 32, OW_W_TTL(220, 300),
        0, 60, 1, 0x2B, 0x50, 30, 0u
    },
    /* 31: Assassin Frag Grenade [project label — not a string in outwars.exe/owres.dll] (10, 5, 3, 5, 0, 200, 120, 2, 800, 100) -> bounces (0x1F) */
    {
        31, "Assassin Frag Grenade", OW_WKIND_GRENADE,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_BOUNCE | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        10, 5, 3 * 32, 5 * 32, 120, 2, 800 * 32, 100 * 32, OW_W_TTL(800, 100),
        0, 200, 1, 0x28, 0x4F, 31, 0u
    },
    /* 32: Tank Main Cannon [project label — not a string in outwars.exe/owres.dll] (24, 16, 3, 5, 0, 240, 240, 2, 500, 400) */
    {
        32, "Tank Main Cannon", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        24, 16, 3 * 32, 5 * 32, 240, 2, 500 * 32, 400 * 32, OW_W_TTL(500, 400),
        0, 240, 1, 0x45, 0x4F, 32, 0u
    },
    /* 33: Mobile Launcher Missile [project label — not a string in outwars.exe/owres.dll] (20, 9, 3, 5, 0, 360, 120, 4, 800, 250) */
    {
        33, "Mobile Launcher Missile", OW_WKIND_HOMING,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_HOMING | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        20, 9, 3 * 32, 5 * 32, 120, 4, 800 * 32, 250 * 32, OW_W_TTL(800, 250),
        0, 360, 1, 0x2C, 0x4F, 33, 0u
    },
    /* 34: Heavy Alien Bolt [project label — not a string in outwars.exe/owres.dll] (2, 2, 0, 0, 0, 360, 120, 2, 900, 100) */
    {
        34, "Heavy Alien Bolt", OW_WKIND_BULLET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_FULL_AP | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        2, 2, 0, 0, 120, 2, 900 * 32, 100 * 32, OW_W_TTL(900, 100),
        0, 360, 1, 0x4A, 0x4F, 34, 0u
    },
    /* 35: Heavy Striker Cannon [project label — not a string in outwars.exe/owres.dll] (30, 20, 4, 10, 0, 360, 120, 1, 1600, 300) */
    {
        35, "Heavy Striker Cannon", OW_WKIND_PLASMA,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        30, 20, 4 * 32, 10 * 32, 120, 1, 1600 * 32, 300 * 32, OW_W_TTL(1600, 300),
        0, 360, 1, 0x97, 0x4C, 35, 0u
    },
    /* 36: Turret Plasma Burst [project label — not a string in outwars.exe/owres.dll] (6, 3, 3, 0, 100, 45, 15, 5, 800, 200) */
    {
        36, "Turret Plasma Burst", OW_WKIND_PLASMA,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        6, 3, 3 * 32, 0, 15, 5, 800 * 32, 200 * 32, OW_W_TTL(800, 200),
        0, 45, 1, 0x22, 0x4C, 36, 0u
    },
    /* 37: Heavy Turret Plasma [project label — not a string in outwars.exe/owres.dll] (15, 6, 3, 0, 100, 60, 20, 3, 800, 150) */
    {
        37, "Heavy Turret Plasma", OW_WKIND_PLASMA,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        15, 6, 3 * 32, 0, 20, 3, 800 * 32, 150 * 32, OW_W_TTL(800, 150),
        0, 60, 1, 0x22, 0x4C, 37, 0u
    },
    /* 38: Heavy Mortar Shell [project label — not a string in outwars.exe/owres.dll] (12, 6, 5, 8, 0, 200, 120, 2, 800, 100) */
    {
        38, "Heavy Mortar Shell", OW_WKIND_GRENADE,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_GRAVITY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        12, 6, 5 * 32, 8 * 32, 120, 2, 800 * 32, 100 * 32, OW_W_TTL(800, 100),
        0, 200, 1, 0x28, 0x4F, 38, 0u
    },
    /* 39: HStrike Pulse Barrage [project label — not a string in outwars.exe/owres.dll] (4, 2, 2, 0, 0, 30, 15, 3, 600, 200) */
    {
        39, "HStrike Pulse Barrage", OW_WKIND_ROCKET,
        OW_WFLAG_ENEMY_ONLY | OW_WFLAG_SPLASH | OW_WFLAG_REGEN | OW_WFLAG_PROJECT_LABEL,
        4, 2, 2 * 32, 0, 15, 3, 600 * 32, 200 * 32, OW_W_TTL(600, 200),
        0, 30, 1, 0x2B, 0x4F, 39, 0u
    }
};

#undef OW_W_TTL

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
