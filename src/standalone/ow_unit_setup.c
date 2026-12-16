/* ow_unit_setup.c - the rand() draws of a mission load (see the header).
 *
 * Every setup below is straight-line code in the original: each draw is
 * unconditional, and the values come from r % m + a, an angle
 * ((r % m + a) << 12) / 360, or the low bits. Checked against the original
 * code run under emulation (tools/emulate_unit_load.py). */
#include "ow_unit_setup.h"

#include <string.h>

int32_t ow_unit_rand(uint32_t *seed)
{
    *seed = *seed * 0x41C64E6Du + 0x3039u;
    return (int32_t)((*seed >> 16) & 0x7FFFu);
}

void ow_unit_rand_skip(uint32_t *seed, uint32_t n)
{
    while (n-- > 0u) {
        (void)ow_unit_rand(seed);
    }
}

typedef struct us_ctx {
    uint32_t *seed;
    uint32_t  n;
} us_ctx;

static int32_t us_r(us_ctx *c)
{
    c->n++;
    return ow_unit_rand(c->seed);
}

/* r % m + a */
static int32_t us_mod(us_ctx *c, int32_t m, int32_t a)
{
    return us_r(c) % m + a;
}

/* ((r % m + a) << 12) / 360: a heading step in the 4096-step circle */
static int32_t us_angle(us_ctx *c, int32_t m, int32_t a)
{
    return ((us_r(c) % m + a) << 12) / 360;
}

/* hydran_setup (0x447C24): the Hydran ground classes' base */
static void us_hydran(us_ctx *c, ow_unit_setup_vals *v)
{
    v->f1d0 = us_r(c) % 5;          /* 0x447CB3: the phase of the fifth-frame ray */
    v->f1cc = us_angle(c, 10, 20);  /* 0x447D07 */
}

/* flyer_setup (0x432C3C): the flyers' base */
static void us_flyer(us_ctx *c, ow_unit_setup_vals *v)
{
    v->f1e4 = us_mod(c, 10, 45);    /* 0x432CD1 */
    v->f1e8 = us_mod(c, 20, 70);    /* 0x432CEB */
    v->f1f0 = us_r(c) % 5;          /* 0x432D05 */
    v->f1ec = us_angle(c, 10, 10);  /* 0x432D1C */
}

/* Four range draws into +0x1BC..+0x1C8 */
static void us_ranges(us_ctx *c, ow_unit_setup_vals *v,
                      int32_t m0, int32_t a0, int32_t m1, int32_t a1,
                      int32_t m2, int32_t a2, int32_t m3, int32_t a3)
{
    v->f1bc = us_mod(c, m0, a0);
    v->f1c0 = us_mod(c, m1, a1);
    v->f1c4 = us_mod(c, m2, a2);
    v->f1c8 = us_mod(c, m3, a3);
}

/* mortar_setup (0x423910), also the base of the missile and small Hydrans */
static void us_mortar(us_ctx *c, ow_unit_setup_vals *v)
{
    us_hydran(c, v);
    us_ranges(c, v, 13, 7, 13, 13, 13, 13, 13, 26);     /* 0x42394A..0x42398C */
    v->f1f8 = (us_r(c) & 1) ? 0x18 : 0x1A;               /* 0x423E77 */
}

/* walking_assassin_setup (0x419A70), also the base of the baby assassin
 * (0x41C8E0) and the micro (0x4A4920) */
static void us_assassin(us_ctx *c, ow_unit_setup_vals *v)
{
    us_hydran(c, v);
    us_ranges(c, v, 20, 0x4D, 20, 0x9A, 20, 0x4D, 20, 0x9A); /* 0x419ADB..0x419B22 */
    v->f1cc = 0x238;                                     /* 0x419B2E: over the drawn one */
    v->f1f4 = us_r(c) & 0x1F;                            /* 0x41A073 */
    v->f1f8 = (us_r(c) & 1) == 1;                        /* 0x41A081 */
}

/* berzerker_setup (0x44F3B0), also the base of type 1160 (0x451E00) */
static void us_berzerker(us_ctx *c, ow_unit_setup_vals *v)
{
    us_hydran(c, v);
    us_ranges(c, v, 20, 50, 20, 70, 20, 50, 20, 70);     /* 0x44F41F..0x44F463 */
    v->f1cc = 0x155;                                     /* 0x44F490: over the drawn one */
    v->f1f8 = us_r(c) & 1;                               /* 0x44F90C */
    v->f1fc = (us_r(c) & 1) + 2;                         /* 0x44F91A */
    v->f1f4 = us_r(c) & 0x1F;                            /* 0x44F92B */
}

/* The flyer classes on 0x432C3C: an angle, two ranges */
static void us_flyer3(us_ctx *c, ow_unit_setup_vals *v,
                      int32_t am, int32_t aa, int32_t a4, int32_t a8)
{
    us_flyer(c, v);
    v->f1ec = us_angle(c, am, aa);
    v->f1e4 = us_mod(c, 50, a4);
    v->f1e8 = us_mod(c, 50, a8);
}

uint32_t ow_unit_setup_draws(int32_t type, uint32_t *seed,
                             ow_unit_setup_vals *out,
                             int32_t *global_74852c)
{
    us_ctx c;
    ow_unit_setup_vals v;
    memset(&v, 0, sizeof v);
    c.seed = seed;
    c.n = 0u;

    switch (type) {
    case 1000: /* master (0x41DB60) */
        us_hydran(&c, &v);
        us_ranges(&c, &v, 5, 4, 5, 8, 5, 4, 5, 8);
        break;
    case 1020: /* laborer (0x444A50) */
        us_hydran(&c, &v);
        v.f1cc = us_angle(&c, 10, 25);                   /* 0x444A8A */
        us_ranges(&c, &v, 10, 14, 10, 28, 20, 30, 20, 40);
        v.f1f4 = us_r(&c) & 7;                           /* 0x444F96 */
        (void)us_r(&c);                                  /* 0x444FA4: tested, not used */
        break;
    case 1030: /* mortar */
    case 1090: /* missile (0x451CD0) */
        us_mortar(&c, &v);
        break;
    case 1110: /* small (0x451D30) */
        us_mortar(&c, &v);
        us_ranges(&c, &v, 5, 5, 5, 10, 5, 10, 10, 15);  /* 0x451D8E..0x451DD1 */
        break;
    case 1040: /* 0x41C940 */
        us_flyer(&c, &v);
        v.f1ec = us_angle(&c, 10, 25);                   /* 0x41C955 */
        v.f1e4 = us_mod(&c, 50, 150);
        v.f1e8 = us_mod(&c, 50, 200);
        v.f1f8 = us_r(&c) & 0x3F;                        /* 0x41CBE7 */
        break;
    case 1060: /* 0x4323F0 */
        us_flyer(&c, &v);
        v.f1ec = us_angle(&c, 10, 25);                   /* 0x432405 */
        v.f1e4 = us_mod(&c, 50, 150);
        v.f1e8 = us_mod(&c, 50, 200);
        v.f1f8 = us_r(&c) & 0x3F;                        /* 0x4326C3 */
        v.f1fc = ((us_r(&c) & 1) == 0) + 0x12;           /* 0x4326D1 */
        break;
    case 1070: /* walking assassin */
    case 1080: /* baby assassin (0x41C8E0) */
    case 1210: /* micro (0x4A4920) */
        us_assassin(&c, &v);
        break;
    case 1140: /* 0x47AEA0 */
        us_hydran(&c, &v);
        v.f1cc = 0x71;                                   /* 0x47AED7: over the drawn one */
        us_ranges(&c, &v, 5, 40, 5, 60, 20, 60, 30, 120);
        v.f1f8 = (us_r(&c) & 1) == 1;                    /* 0x47B534 */
        break;
    case 1150: /* berzerker */
    case 1160: /* 0x451E00 */
        us_berzerker(&c, &v);
        break;
    case 1170: /* 0x475960: no base setup draws */
        {
            int32_t g = us_r(&c) & 3;                    /* 0x475AA7 */
            if (global_74852c != NULL) {
                *global_74852c = g;
            }
        }
        break;
    case 1190: /* spawn (0x48F310) */
        us_hydran(&c, &v);
        us_ranges(&c, &v, 5, 6, 5, 12, 5, 6, 5, 12);
        v.f1f4 = us_r(&c) & 0x3F;                        /* 0x48F7B1 */
        break;
    case 1200: /* 0x49D240 */
    case 1300: /* 0x43A5A0 */
        us_flyer3(&c, &v, 10, 15, 150, 200);
        break;
    case 1230: /* hopper (0x439540) */
        us_hydran(&c, &v);
        us_ranges(&c, &v, 5, 30, 5, 40, 10, 50, 10, 60);
        v.f1f4 = us_r(&c) & 1;                           /* 0x439A82 */
        v.f1f8 = us_r(&c) & 1;                           /* 0x439A90 */
        break;
    case 1250: /* shredder (0x48E370) */
        us_hydran(&c, &v);
        us_ranges(&c, &v, 10, 50, 10, 50, 10, 50, 10, 50);
        break;
    case 1260: /* royal guard (0x477DD0) */
        us_hydran(&c, &v);
        us_ranges(&c, &v, 30, 75, 30, 100, 30, 75, 30, 100);
        v.f200 = us_r(&c) & 0x3F;                        /* 0x478305 */
        /* 0x478313: one of two words at 0x5299B0 / 0x5299B4 */
        v.f204 = ((us_r(&c) & 1) == 1) ? 16 : 17;
        break;
    case 5012: /* dropship (0x428110) */
        us_flyer3(&c, &v, 10, 10, 120, 150);
        break;
    case 5028: /* 0x49D8F0 */
        us_flyer3(&c, &v, 20, 10, 200, 200);
        break;
    default:
        /* the marines (100..450, 0x49E3D4), 1100 and 1240 (0x453584),
         * 1270 (0x446920) and 5040..5060 (0x4A4A24) draw nothing */
        break;
    }
    if (out != NULL) {
        *out = v;
    }
    return c.n;
}

uint32_t ow_unit_weapon_draws(int32_t type, uint32_t *seed,
                              int32_t picks[OW_UNIT_WEAPON_PICKS])
{
    us_ctx c;
    int32_t p[OW_UNIT_WEAPON_PICKS] = { -1, -1, -1 };
    c.seed = seed;
    c.n = 0u;
    switch (type) {
    case 200:
    case 250:
        p[0] = (us_r(&c) & 1) ? 4 : 1;
        p[1] = (us_r(&c) & 1) ? 3 : 2;
        break;
    case 300:
    case 350:
        if (us_r(&c) & 1) {
            p[0] = 1;
        } else {
            p[0] = (us_r(&c) & 1) ? 4 : 0x10;
        }
        p[1] = (us_r(&c) & 1) ? 3 : 0xD;
        p[2] = (us_r(&c) & 1) ? 2 : 0xB;
        break;
    case 400:
    case 450:
        if (us_r(&c) & 1) {
            p[0] = 4;
        } else {
            p[0] = (us_r(&c) & 1) ? 0x10 : 0x11;
        }
        p[1] = (us_r(&c) & 1) ? 3 : 0xD;
        p[2] = (us_r(&c) & 1) ? 2 : 0xB;
        break;
    default:
        break;
    }
    if (picks != NULL) {
        memcpy(picks, p, sizeof p);
    }
    return c.n;
}

int32_t ow_unit_load_player_squad_size(const ow_mis_mission *mis)
{
    int32_t n = 0, i;
    if (mis == NULL) {
        return 0;
    }
    for (i = 0; i < 3; i++) {
        if (mis->squadmates[i] >= 0) {
            n++;
        }
    }
    return n;
}

uint32_t ow_unit_load_draws(const ow_mis_mission *mis,
                            int32_t player_squad_size, uint32_t *seed,
                            ow_unit_load *out)
{
    static ow_unit_load scratch;
    ow_unit_load *L = (out != NULL) ? out : &scratch;
    uint32_t ui, live_squads = 0u;

    memset(L, 0, sizeof *L);
    if (mis == NULL || seed == NULL) {
        return 0u;
    }
    for (ui = 0u; ui < mis->unit_count && ui < OW_MIS_MAX_UNITS; ui++) {
        const ow_mis_unit *mu = &mis->units[ui];
        int player = (mu->flags & 0x20u) != 0u;
        int32_t type, size, m;
        ow_unit_load_squad *sq;

        if (player && player_squad_size <= 0) {
            continue; /* mission_load_entities skips it */
        }
        if (live_squads >= OW_UNIT_LOAD_MAX_SQUADS) {
            continue; /* unit_create returns before drawing */
        }
        type = player ? 100 : (int32_t)mu->type_id;
        size = player ? (int32_t)(int8_t)(uint8_t)player_squad_size
                      : (int32_t)(int8_t)mu->squad_size;
        if (size >= 5) size = 5;
        if (size < 1) size = 1;

        sq = &L->squads[L->squad_count++];
        sq->mis_index = (int32_t)ui;
        sq->type = type;
        sq->player = player;
        sq->word_e0 = (uint16_t)(ow_unit_rand(seed) & 0x1F); /* 0x413401 */
        sq->first_actor = -1;
        L->draws++;
        if (type <= 0) {
            continue;
        }
        sq->created = 1;
        for (m = 0; m < size; m++) {
            if (L->actors >= OW_UNIT_LOAD_MAX_ACTORS) {
                sq->created = 0; /* the factory refuses before the setup */
                break;
            }
            if (m == 0) {
                /* the factory (0x452CAC) returns the count 0x71BC60 before
                 * adding; unit_create keeps member 0's at +0x3C */
                sq->first_actor = (int32_t)L->actors;
            }
            L->actors++;
            sq->members++;
            /* the player path's members are marines (types 100..400 from
             * the squadmate table): no setup draws, and 0x412B84 arms them
             * without drawing */
            if (player) {
                memset(&sq->member[m], 0, sizeof sq->member[m]);
                sq->weapon_picks[m][0] = sq->weapon_picks[m][1] = sq->weapon_picks[m][2] = -1;
                continue;
            }
            L->draws += ow_unit_setup_draws(type, seed, &sq->member[m],
                                            &L->global_74852c);
            L->draws += ow_unit_weapon_draws(type, seed, sq->weapon_picks[m]);
        }
        if (sq->created) {
            live_squads++;
        }
    }
    return L->draws;
}
