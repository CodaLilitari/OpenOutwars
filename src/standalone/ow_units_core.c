/* OpenOutwars Stage 3: Pure-C11 Units & AI Core (0x411E78 / 0x452244 / 0x412760).
 *
 * Pure C11, deterministic, zero UB, 32-bit WASM safe.
 */
#include "standalone/ow_units_core.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_proj_core.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

/* abs as cdq/xor/sub computes it: INT32_MIN stays INT32_MIN */
static int32_t u_abs32w(int32_t v)
{
    return (v < 0) ? (int32_t)(0u - (uint32_t)v) : v;
}

static int64_t u_abs64(int64_t v)
{
    return (v < 0) ? -v : v;
}

static int32_t u_rand15(ow_units_rand15_fn fn, void *ud)
{
    if (fn == NULL) return 0;
    return fn(ud) & 0x7FFF;
}

/* ---------------------------------------------------------------------------
 * 0x452244 + uc_weapons: Exact 36-Class Unit Table
 *
 * HP, armor, and class_code match src/hook/mission.c:23497-23535 bit-for-bit.
 * Primary/secondary weapons match uc_weapons (mission.c:3296-3413).
 * Flat-ground walk/fly speeds calibrated against real outwars.exe Item 4 traces:
 *   - 0x03FC laborer: 270 u/s (Jug01 LabGroup1 exact flat pace 9.0 u/frame)
 *   - 0x04A6 spawn:   120 u/s (ANUB05 spawn1/l1 measured 90-122 u/s)
 *   - 0x0406 defender:280 u/s (Anub01 Defender 1 measured 281 u/s)
 *   - 0x042E assassin:640 u/s (Jug01 Assassin1 measured 652-761 u/s)
 *   - 0x0424 flyer:   820 u/s (rag02 Flier1 measured 694-971 u/s)
 * --------------------------------------------------------------------------- */

static const ow_units_class_info k_units_table[OW_AI_UNIT_CLASS_COUNT] = {
    /* Marines (0x0064..0x01C2) */
    { 0x0064u, 0x14u, "infantry_m",            50,  2,  700, 150, 12000,  0,  1, OW_UCLASS_MARINE },
    { 0x0096u, 0x15u, "infantry_f",            50,  2,  700, 150, 12000,  0,  1, OW_UCLASS_MARINE },
    { 0x00C8u, 0x16u, "combat_m",              50,  3,  660, 220, 13000,  0,  4, OW_UCLASS_MARINE },
    { 0x00FAu, 0x17u, "combat_f",              50,  3,  660, 220, 13000,  0,  4, OW_UCLASS_MARINE },
    { 0x012Cu, 0x18u, "assault_m",             50,  3,  600, 260, 14000,  0,  3, OW_UCLASS_MARINE },
    { 0x015Eu, 0x19u, "assault_f",             50,  3,  600, 260, 14000,  0,  3, OW_UCLASS_MARINE },
    { 0x0190u, 0x1Au, "dreadnaut_m",           50,  4,  620, 300, 15000,  0, 17, OW_UCLASS_MARINE },
    { 0x01C2u, 0x1Bu, "dreadnaut_f",           50,  4,  620, 300, 15000,  0, 17, OW_UCLASS_MARINE },

    /* Hydran / Alien & Static Units (0x03E8..0x0514) */
    { 0x03E8u, 0x00u, "master",                20,  2,  260, 150, 10000, -1, -1, 0u },
    { 0x03FCu, 0x01u, "laborer",                8,  0,  270, 140, 10000, 20, -1, 0u },
    { 0x0406u, 0x02u, "defender_mortar",       18,  1,  280, 180, 14000, 27, -1, 0u },
    { 0x0410u, 0x0Cu, "flying_berzerker",      50,  4,  860, 260, 16000, 26, -1, OW_UCLASS_FLYING },
    { 0x0424u, 0x05u, "flying_assassin",       22,  1,  820, 220, 16000, 21, -1, OW_UCLASS_FLYING },
    { 0x042Eu, 0x03u, "walking_assassin",      35,  3,  640, 200, 13000, 31, 21, 0u },
    { 0x0438u, 0x07u, "walking_baby_assassin", 30,  2,  360, 180, 12000, 21, -1, 0u },
    { 0x0442u, 0x0Eu, "defender_missile",      18,  1,  280, 200, 15000, 26, -1, 0u },
    { 0x044Cu, 0x0Au, "turret",                20,  3,    0, 240, 16000, 24, -1, OW_UCLASS_TURRET },
    { 0x0456u, 0x0Fu, "defender_small",        15,  0,  280, 160, 11000, 22, -1, OW_UCLASS_MELEE },
    { 0x0474u, 0x21u, "rail_car",             240, 10,  480, 400, 12000, -1, -1, OW_UCLASS_VEHICLE },
    { 0x047Eu, 0x0Du, "walking_berzerker",     80,  5,  340, 280, 14000, 26, 30, 0u },
    { 0x0488u, 0x04u, "walking_sml_berzerker", 60,  4,  340, 240, 13000, 24, 20, 0u },
    { 0x0492u, 0x06u, "queen",                120,  4,  240, 450, 18000, 36, 22, OW_UCLASS_BOSS },
    { 0x04A6u, 0x08u, "spawn",                  2,  0,  120,  80,  8000, -1, -1, OW_UCLASS_MELEE },
    { 0x04B0u, 0x12u, "hydran_dropship",       70,  8,  900, 380, 18000, 24, -1, OW_UCLASS_FLYING | OW_UCLASS_VEHICLE },
    { 0x04BAu, 0x07u, "walking_micro_assassin",25,  2,  360, 150, 11000, 22, 20, OW_UCLASS_MELEE },
    { 0x04CEu, 0x09u, "hopper_fire_support",   18,  1,  420, 180, 13000, 30, -1, 0u },
    { 0x04D8u, 0x13u, "hopper_infighting",     18,  1,  440, 160, 10000, 22, -1, OW_UCLASS_MELEE },
    { 0x04E2u, 0x20u, "shredder",              18,  1,  460, 160, 10000, 22, -1, OW_UCLASS_MELEE },
    { 0x04ECu, 0x1Cu, "royal_guard",          160,  5,  340, 350, 16000, 26, 24, OW_UCLASS_BOSS },
    { 0x04F6u, 0x22u, "queen_jug",            180,  6,  220, 500, 18000, 36, 34, OW_UCLASS_BOSS },
    { 0x0514u, 0x23u, "hydran_strikecraft",    40,  6, 1150, 320, 18000, 39, 39, OW_UCLASS_FLYING | OW_UCLASS_VEHICLE },

    /* CDF Vehicles & Heavy Support (0x1394..0x13C4) */
    { 0x1394u, 0x10u, "dropship",              60,  9,  950, 380, 18000, 27, -1, OW_UCLASS_FLYING | OW_UCLASS_VEHICLE },
    { 0x13A4u, 0x11u, "strikecraft",           50,  8, 1200, 340, 18000, 28,  0, OW_UCLASS_FLYING | OW_UCLASS_VEHICLE },
    { 0x13B0u, 0x1Eu, "truck",                 25,  2,  360, 260, 10000, -1, -1, OW_UCLASS_VEHICLE },
    { 0x13BAu, 0x1Fu, "launcher",              35,  3,    0, 280, 18000, 33, -1, OW_UCLASS_TURRET | OW_UCLASS_VEHICLE },
    { 0x13C4u, 0x1Du, "big_tank",             105,  8,  320, 360, 16000, 32,  1, OW_UCLASS_VEHICLE }
};

uint8_t ow_units_core_missile_weapon(int32_t ammo)
{
    return ammo == 1 ? 23 : ammo == 2 ? 25 : 26;
}

ow_units_class_info ow_units_core_stats_get(uint16_t type_id)
{
    uint32_t i;
    ow_units_class_info fb;

    for (i = 0u; i < OW_AI_UNIT_CLASS_COUNT; i++) {
        if (k_units_table[i].type_id == type_id) {
            return k_units_table[i];
        }
    }

    memset(&fb, 0, sizeof(fb));
    fb.type_id          = type_id;
    fb.class_code       = 0u;
    fb.name             = "unknown_unit";
    fb.max_hp           = 30;
    fb.armor            = 1;
    fb.move_speed       = 280;
    fb.radar_sig        = 150;
    fb.sight_range      = 12000;
    fb.primary_weapon   = 24;
    fb.secondary_weapon = -1;
    fb.flags            = 0u;
    return fb;
}

int ow_units_core_is_fast_flyer(uint16_t type_id)
{
    return (type_id == 0x1394u || type_id == 0x0410u || type_id == 0x0424u ||
            type_id == 0x13A4u || type_id == 0x04B0u || type_id == 0x0514u);
}

/* ---------------------------------------------------------------------------
 * 0x4334B0: Local Formation Offset Evaluator (mission.c:18270-18330)
 * --------------------------------------------------------------------------- */

void ow_units_core_formation_local(uint8_t formation,
                                   uint32_t rank,
                                   int32_t spacing,
                                   int32_t out_local[3])
{
    static const int32_t k_tab6_527b80[9][2] = {
        {  0,  0 }, { -2, -1 }, {  2, -1 },
        {  0, -2 }, { -2, -3 }, {  2, -3 },
        {  0, -4 }, { -2, -5 }, {  2, -5 }
    };
    static const int32_t k_tab7_527bc8[9][2] = {
        {  0,  0 }, {  0, -1 }, { -1, -1 },
        {  1, -1 }, {  0, -2 }, { -2, -1 },
        {  2, -1 }, {  0, -3 }, { -3, -1 }
    };
    int64_t sp = (spacing > 0) ? (int64_t)spacing : 256;
    int64_t lx = 0, ly = 0;
    uint32_t rk = (rank > 1024u) ? 1024u : rank;

    if (out_local == NULL) return;
    if (rank == 0u) {
        out_local[0] = 0;
        out_local[1] = 0;
        out_local[2] = 0;
        return;
    }

    switch (formation) {
    case OW_FORM_LINE_LEFT:
        lx = -sp * (int64_t)rk;
        ly = 0;
        break;
    case OW_FORM_LINE_RIGHT:
        lx = sp * (int64_t)rk;
        ly = 0;
        break;
    case OW_FORM_LINE_ASTERN:
        lx = 0;
        ly = -sp * (int64_t)rk;
        break;
    case OW_FORM_WEDGE_LEFT:
        lx = -sp * (int64_t)rk;
        ly = -sp * (int64_t)rk;
        break;
    case OW_FORM_WEDGE_RIGHT:
        lx = sp * (int64_t)rk;
        ly = -sp * (int64_t)rk;
        break;
    case OW_FORM_VEE: {
        int64_t tier = (int64_t)((rk + 1u) / 2u);
        int64_t side = ((rk & 1u) != 0u) ? 1 : -1;
        lx = side * sp * tier;
        ly = -sp * tier;
        break;
    }
    case OW_FORM_STAR: {
        uint32_t idx = (rk < 9u) ? rk : (rk % 9u);
        lx = sp * (int64_t)k_tab6_527b80[idx][0];
        ly = sp * (int64_t)k_tab6_527b80[idx][1];
        break;
    }
    case OW_FORM_CROSS: {
        uint32_t idx = (rk < 9u) ? rk : (rk % 9u);
        lx = sp * (int64_t)k_tab7_527bc8[idx][0];
        ly = sp * (int64_t)k_tab7_527bc8[idx][1];
        break;
    }
    default:
        lx = 0;
        ly = -sp * (int64_t)rk;
        break;
    }

    if (lx > 2147483647) lx = 2147483647;
    if (lx < -2147483647) lx = -2147483647;
    if (ly > 2147483647) ly = 2147483647;
    if (ly < -2147483647) ly = -2147483647;
    out_local[0] = (int32_t)lx;
    out_local[1] = (int32_t)ly;
    out_local[2] = 0;
}

/* ---------------------------------------------------------------------------
 * Distance Helpers (0x413FE0, 0x412760, 0x4119C4)
 * --------------------------------------------------------------------------- */

int32_t ow_units_core_oct_dist32(const int32_t a[3], const int32_t b[3])
{
    int64_t ax = u_abs64((int64_t)a[0] - (int64_t)b[0]);
    int64_t ay = u_abs64((int64_t)a[1] - (int64_t)b[1]);
    int64_t az = u_abs64((int64_t)a[2] - (int64_t)b[2]);
    int64_t mn = (ax < ay) ? ax : ay;
    int64_t mx = (ax < ay) ? ay : ax;
    int64_t d  = (mx + (mn >> 1) + (az >> 2)) / 32;
    if (d < 1) d = 1;
    if (d > 0x3FFFFFFF) d = 0x3FFFFFFF;
    return (int32_t)d;
}

int32_t ow_units_core_lod_dist(const int32_t a[3], const int32_t b[3])
{
    int64_t ax = u_abs64((int64_t)a[0] - (int64_t)b[0]);
    int64_t ay = u_abs64((int64_t)a[1] - (int64_t)b[1]);
    int64_t az = u_abs64((int64_t)a[2] - (int64_t)b[2]);
    int64_t s  = ax + ay + (az >> 2);
    if (s > 0x1FFFFFF) s = 0x1FFFFFF;
    return (int32_t)s;
}

int32_t ow_units_core_manhattan3(const int32_t a[3], const int32_t b[3])
{
    int64_t s = u_abs64((int64_t)a[0] - (int64_t)b[0]) +
                u_abs64((int64_t)a[1] - (int64_t)b[1]) +
                u_abs64((int64_t)a[2] - (int64_t)b[2]);
    if (s > 0x7FFFFFFF) s = 0x7FFFFFFF;
    return (int32_t)s;
}

/* ---------------------------------------------------------------------------
 * 0x412760: LOD-9 Materialization Selector (mission.c:18681-18763)
 * --------------------------------------------------------------------------- */

/* |a - b| as the original computes it: cdq; xor; sub (32-bit, wrapping) */
static uint32_t u_abs32_wrap(int32_t a, int32_t b)
{
    uint32_t d = (uint32_t)a - (uint32_t)b;
    return ((int32_t)d < 0) ? (0u - d) : d;
}

/* 0x412760's score: |dx| + |dy| + (|dz| sar 2), 32-bit */
static int32_t u_lod_score(const int32_t p[3], const int32_t f[3])
{
    uint32_t dz = u_abs32_wrap(p[2], f[2]);
    uint32_t sum = u_abs32_wrap(p[0], f[0]) + u_abs32_wrap(p[1], f[1]) +
                   (uint32_t)((int32_t)dz >> 2);
    return (int32_t)sum;
}

void ow_units_core_lod9_select_ops(ow_units_lod_entry *entries,
                                   uint32_t count,
                                   const int32_t *focus_pts,
                                   uint32_t focus_count,
                                   int32_t dt_ticks,
                                   const ow_units_lod_ops *ops)
{
    /* The squads are the eligible entries, in order: the original has no
     * squad for the others (a lone player's unit). */
    uint32_t sq[OW_MIS_MAX_UNITS];
    int32_t scores[OW_MIS_MAX_UNITS];
    uint8_t selected[OW_MIS_MAX_UNITS];
    uint32_t top9[OW_UNITS_CORE_MAX_LOD];
    uint32_t n = (count > OW_MIS_MAX_UNITS) ? OW_MIS_MAX_UNITS : count;
    uint32_t ns = 0u, i, j, k, worst;

    if (entries == NULL || n == 0u || focus_pts == NULL || focus_count == 0u) {
        return;
    }
    for (i = 0u; i < n; i++) {
        if (entries[i].eligible) {
            sq[ns++] = i;
        }
    }

    for (k = 0u; k < ns; k++) {
        ow_units_lod_entry *e = &entries[sq[k]];
        int32_t cd = (int32_t)(int16_t)e->lod_cd_ticks - (int32_t)(int16_t)dt_ticks;
        int32_t best;

        if (cd < 0) cd = 0;
        e->lod_cd_ticks = (int32_t)(int16_t)cd;

        best = u_lod_score(e->pos, &focus_pts[0]);
        for (j = 1u; j < focus_count; j++) {
            int32_t d = u_lod_score(e->pos, &focus_pts[j * 3u]);
            if (d < best) best = d;
        }
        if (e->lod_cd_ticks > 0) {
            if (e->materialized) {
                best >>= 2;
            } else {
                best = (int32_t)((uint32_t)best << 2);
            }
        }
        /* a squad that is not the player's and is inactive or has no one
         * alive scores at least 0x2000000: it stays a candidate */
        if (!e->is_player_squad && (!e->active || !e->alive)) {
            if (best < OW_UNITS_CORE_LOD_PENALTY) {
                best = OW_UNITS_CORE_LOD_PENALTY;
            }
        }
        scores[k] = best;
    }

    /* The first nine squads, then each later one that scores below the
     * worst replaces it; the worst is the first highest. */
    memset(selected, 0, sizeof(selected));
    if (ns >= 1u) {
        uint32_t nt = (ns < OW_UNITS_CORE_MAX_LOD) ? ns : OW_UNITS_CORE_MAX_LOD;
        worst = 0u;
        for (k = 0u; k < nt; k++) {
            top9[k] = k;
            if (scores[top9[worst]] < scores[k]) worst = k;
        }
        for (k = OW_UNITS_CORE_MAX_LOD; k < ns; k++) {
            if (scores[k] < scores[top9[worst]]) {
                top9[worst] = k;
                worst = 0u;
                for (j = 1u; j < OW_UNITS_CORE_MAX_LOD; j++) {
                    if (scores[top9[worst]] < scores[top9[j]]) worst = j;
                }
            }
        }
        for (k = 0u; k < nt; k++) {
            selected[top9[k]] = 1u;
        }
    }

    /* Every unselected materialized squad gives its members' visuals back,
     * then every selected active one without them takes them, in squad order */
    for (k = 0u; k < ns; k++) {
        ow_units_lod_entry *e = &entries[sq[k]];
        if (e->materialized && !selected[k]) {
            if (ops != NULL && ops->dematerialize != NULL) {
                ops->dematerialize(ops->user, sq[k]);
            }
            e->materialized = 0;
            e->lod_cd_ticks = OW_UNITS_CORE_LOD_HYST;
        }
    }
    for (k = 0u; k < ns; k++) {
        ow_units_lod_entry *e = &entries[sq[k]];
        if (!e->materialized && selected[k] && e->active) {
            /* squad_materialize (0x41230C) sets +0x3F and the cooldown only
             * when every member found a visual */
            if (ops != NULL && ops->materialize != NULL &&
                !ops->materialize(ops->user, sq[k])) {
                continue;
            }
            e->materialized = 1;
            e->lod_cd_ticks = OW_UNITS_CORE_LOD_HYST;
        }
    }
}

void ow_units_core_lod9_select(ow_units_lod_entry *entries,
                               uint32_t count,
                               const int32_t *focus_pts,
                               uint32_t focus_count,
                               int32_t dt_ticks)
{
    ow_units_core_lod9_select_ops(entries, count, focus_pts, focus_count,
                                  dt_ticks, NULL);
}

/* ---------------------------------------------------------------------------
 * 0x413FE0: Target Scoring & Scan Cadence (mission.c:18765-18831)
 * --------------------------------------------------------------------------- */

int32_t ow_units_core_target_score(int32_t target_sig,
                                   const int32_t shooter_pos[3],
                                   const int32_t target_pos[3],
                                   int is_sticky,
                                   int is_order3_target)
{
    int32_t dist32 = ow_units_core_oct_dist32(shooter_pos, target_pos);
    int32_t score  = target_sig - dist32;
    if (is_sticky) {
        score += OW_UNITS_CORE_STICKY_BONUS;
    }
    if (is_order3_target) {
        score += OW_UNITS_CORE_ORDER3_BONUS;
    }
    return score;
}

int32_t ow_units_core_next_scan_cd(ow_units_rand15_fn rand15_fn, void *ud)
{
    return (u_rand15(rand15_fn, ud) & (int32_t)OW_UNITS_CORE_SCAN_MASK) +
           OW_UNITS_CORE_SCAN_MIN;
}

/* ---------------------------------------------------------------------------
 * 0x4124DC: Unmaterialized Abstract Movement (mission.c:18508-18532)
 * --------------------------------------------------------------------------- */

void ow_units_core_abstract_move(int32_t pos[3],
                                 const int32_t dst[3],
                                 uint16_t type_id,
                                 int32_t dt_ticks)
{
    int32_t d[3], ax, ay, az, mn, mx, dist, step;
    int k;

    if (pos == NULL || dst == NULL) return;

    /* 32-bit throughout, as the original computes it */
    for (k = 0; k < 3; k++)
        d[k] = (int32_t)((uint32_t)dst[k] - (uint32_t)pos[k]);
    ax = u_abs32w(d[0]);
    ay = u_abs32w(d[1]);
    az = u_abs32w(d[2]);
    mn = (ax < ay) ? ax : ay;
    mx = (ax < ay) ? ay : ax;
    /* min/2 + max + |dz|/4, each division toward zero, at least 1 */
    dist = (int32_t)((uint32_t)(mn / 2) + (uint32_t)mx + (uint32_t)(az / 4));
    if (dist < 1) dist = 1;

    if (ow_units_core_is_fast_flyer(type_id)) {
        step = (int32_t)((uint32_t)dt_ticks << 7);
    } else {
        step = (int32_t)((uint32_t)dt_ticks << 5) / 2;
    }
    /* No clamp: a squad closer than a step overshoots, as in the original */
    for (k = 0; k < 3; k++) {
        int32_t prod = (int32_t)((uint32_t)d[k] * (uint32_t)step);
        pos[k] = (int32_t)((uint32_t)pos[k] + (uint32_t)(prod / dist));
    }
}

/* ---------------------------------------------------------------------------
 * 0x4119C4: Abstract Combat Burst Roll (mission.c:18466-18506)
 * --------------------------------------------------------------------------- */

int ow_units_core_abstract_combat(int32_t alive_members,
                                  const int32_t shooter_pos[3],
                                  const int32_t target_pos[3],
                                  ow_units_rand15_fn rand15_fn,
                                  void *ud,
                                  int32_t *out_total_dmg,
                                  int32_t *out_hits,
                                  int32_t *out_next_cd)
{
    return ow_units_core_abstract_exchange(alive_members, shooter_pos, target_pos,
                                           rand15_fn, ud, NULL, NULL, out_total_dmg,
                                           out_hits, out_next_cd);
}

int ow_units_core_abstract_exchange(int32_t alive_members,
                                    const int32_t shooter_pos[3],
                                    const int32_t target_pos[3],
                                    ow_units_rand15_fn rand15_fn, void *ud,
                                    ow_units_hit_fn hit, void *target,
                                    int32_t *out_total_dmg,
                                    int32_t *out_hits,
                                    int32_t *out_next_cd)
{
    int32_t mdist, m, next_cd, total = 0, hits = 0;

    if (out_total_dmg != NULL) *out_total_dmg = 0;
    if (out_hits != NULL)      *out_hits      = 0;
    if (out_next_cd != NULL)   *out_next_cd   = 0;

    if (alive_members < 1 || shooter_pos == NULL || target_pos == NULL) {
        return 0;
    }

    mdist = ow_units_core_manhattan3(shooter_pos, target_pos);
    if (mdist > OW_UNITS_CORE_ABSTRACT_DIST) {
        return 0;
    }

    for (m = 0; m < alive_members; m++) {
        if ((u_rand15(rand15_fn, ud) & 7) == 0) {
            int32_t minimum = u_rand15(rand15_fn, ud) & 3;
            int32_t raw = (u_rand15(rand15_fn, ud) % 5) + 1;
            total += hit ? hit(target, raw, minimum) : raw;
            hits++;
        }
    }

    next_cd = (u_rand15(rand15_fn, ud) & 0xFF) + OW_UNITS_CORE_ABSTRACT_CD;
    if (out_total_dmg != NULL) *out_total_dmg = total;
    if (out_hits != NULL)      *out_hits      = hits;
    if (out_next_cd != NULL)   *out_next_cd   = next_cd;
    return 1;
}

/* ---------------------------------------------------------------------------
 * 0x411808 / 0x4C68B8: Waypoint Acceptance Check
 * --------------------------------------------------------------------------- */

int ow_units_core_waypoint_arrived(const int32_t pos[3],
                                   const int32_t nav_pos[3],
                                   int32_t acceptance_radius)
{
    int32_t acc = (acceptance_radius > 0) ? acceptance_radius : 320;
    if (pos == NULL || nav_pos == NULL) return 0;
    return (ow_proj_dist_approx(pos, nav_pos) <= acc) ? 1 : 0;
}

/* ---------------------------------------------------------------------------
 * Deterministic AI Aim Vector with Realistic Angular Dispersion
 * --------------------------------------------------------------------------- */

void ow_units_core_aim_velocity(const int32_t from_pos[3],
                                const int32_t to_pos[3],
                                float proj_speed,
                                float max_spread_rad,
                                ow_units_rand15_fn rand15_fn,
                                void *ud,
                                float out_vel[3])
{
    double dx, dy, dz, horiz, dist;
    double yaw, pitch;

    if (out_vel == NULL) return;
    out_vel[0] = 0.0f;
    out_vel[1] = 0.0f;
    out_vel[2] = 0.0f;
    if (from_pos == NULL || to_pos == NULL || !(proj_speed > 0.0f)) return;

    dx = (double)((int64_t)to_pos[0] - (int64_t)from_pos[0]);
    dy = (double)((int64_t)to_pos[1] - (int64_t)from_pos[1]);
    dz = (double)((int64_t)to_pos[2] - (int64_t)from_pos[2]);
    horiz = sqrt(dx * dx + dy * dy);
    dist  = sqrt(dx * dx + dy * dy + dz * dz);
    if (!(dist > 1.0)) return;

    yaw   = atan2(dx, dy);
    pitch = atan2(dz, (horiz > 1.0) ? horiz : 1.0);

    if (max_spread_rad > 0.0f && rand15_fn != NULL) {
        /* Scale spread gently with distance (tighter under 1500u, full spread >= 3500u) */
        double dist_scale = (dist < 1500.0) ? 0.35
                          : ((dist >= 3500.0) ? 1.0
                             : (0.35 + 0.65 * ((dist - 1500.0) / 2000.0)));
        double ry = ((double)u_rand15(rand15_fn, ud) / 16383.5) - 1.0; /* [-1, +1] */
        double rp = ((double)u_rand15(rand15_fn, ud) / 16383.5) - 1.0;
        yaw   += ry * (double)max_spread_rad * dist_scale;
        pitch += rp * (double)max_spread_rad * 0.75 * dist_scale;
    }

    {
        double cp = cos(pitch);
        out_vel[0] = (float)(sin(yaw) * cp * (double)proj_speed);
        out_vel[1] = (float)(cos(yaw) * cp * (double)proj_speed);
        out_vel[2] = (float)(sin(pitch) * (double)proj_speed);
    }
}
