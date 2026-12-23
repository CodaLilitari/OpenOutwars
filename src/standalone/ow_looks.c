/* OpenOutwars: what the shots look like. See ow_looks.h for the original's
 * routines; src/hook/mission.c has most of them transcribed one by one. */
#include "standalone/ow_looks.h"

#include "standalone/ow_collide.h"
#include "standalone/ow_hy_rules.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"
#include "standalone/ow_unit_setup.h"

#include <string.h>

/* ---- which is which ------------------------------------------------------- */

typedef enum look_kind { NONE, STREAK, MODEL, GLOW } look_kind;

/* What its light does as it flies: it gets weaker where it is, it goes along
 * with the shot, or neither */
typedef enum look_light { FADES, GOES_ALONG, STAYS } look_light;

typedef struct look_spec {
    uint8_t kind;    /* look_kind */
    uint8_t what;    /* the row of its pictures, or the number of its model */
    uint8_t size;    /* half of how wide it is; a model that spins has 1 */
    uint8_t grows;   /* a glow gets larger with every picture, */
    uint8_t any;     /* and these come in any order */
    uint8_t puffs, puff, up; /* so many clouds of smoke in every picture, of which kind, and how fast they rise */
    uint8_t ribbon;
    uint8_t bolt;    /* 1 and more: the row of its pictures and one more */
    uint8_t thick;   /* half of how wide the bolt is */
    uint8_t reach;   /* of its light, or 0 for none */
    uint8_t light;   /* look_light */
} look_spec;

/* By weapon. 14 and 15 make no shots, 40 is a comet and 41 a bomblet. */
static const look_spec LOOKS[OW_PROJ_BOMBLET + 1] = {
    [0]  = {.kind = STREAK, .what = 0, .size = 10, .reach = 20, .light = GOES_ALONG},
    [1]  = {.kind = STREAK, .what = 1, .size = 10, .reach = 20},
    [2]  = {.kind = MODEL, .what = 0, .size = 1, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20},
    [3]  = {.kind = MODEL, .what = 6, .ribbon = 1, .reach = 20, .light = GOES_ALONG},
    [4]  = {.kind = STREAK, .what = 2, .size = 16, .reach = 20},
    [5]  = {.kind = MODEL, .what = 5, .ribbon = 1, .reach = 20, .light = GOES_ALONG},
    [6]  = {.kind = MODEL, .what = 9, .light = STAYS},
    [7]  = {.kind = MODEL, .what = 10, .light = STAYS},
    [8]  = {.kind = MODEL, .what = 11, .light = STAYS},
    [9]  = {.kind = MODEL, .what = 4, .light = STAYS},
    [10] = {.kind = MODEL, .what = 1, .size = 1, .puffs = 2, .puff = OW_CLOUD_PUFF, .reach = 20},
    [11] = {.kind = MODEL, .what = 2, .size = 1, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20},
    [12] = {.kind = MODEL, .what = 5, .ribbon = 1, .reach = 20},
    [13] = {.kind = MODEL, .what = 6, .ribbon = 1, .reach = 20},
    [16] = {.kind = GLOW, .what = 1, .size = 64, .grows = 1, .any = 1, .reach = 20},
    [17] = {.kind = STREAK, .what = 3, .size = 16, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20, .light = STAYS},
    [18] = {.kind = MODEL, .what = 1, .size = 1, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20},
    [19] = {.kind = MODEL, .what = 15, .size = 1, .reach = 20},
    [20] = {.kind = STREAK, .what = 4, .size = 10, .reach = 20},
    [21] = {.kind = STREAK, .what = 4, .size = 10, .reach = 20},
    [22] = {.kind = STREAK, .what = 3, .size = 8, .reach = 20},
    [23] = {.kind = MODEL, .what = 12, .ribbon = 1, .reach = 20},
    [24] = {.kind = GLOW, .what = 0, .size = 96, .reach = 68, .light = GOES_ALONG},
    [25] = {.kind = MODEL, .what = 13, .ribbon = 1, .reach = 20},
    [26] = {.kind = MODEL, .what = 0, .ribbon = 1, .reach = 20},
    [27] = {.kind = MODEL, .what = 17, .size = 1, .puffs = 1, .puff = OW_CLOUD_BLAST, .reach = 20, .light = GOES_ALONG},
    [28] = {.kind = MODEL, .what = 5, .ribbon = 1, .reach = 20, .light = GOES_ALONG},
    [29] = {.kind = MODEL, .what = 10, .size = 1, .puffs = 1, .puff = OW_CLOUD_BLAST, .reach = 20, .light = GOES_ALONG},
    [30] = {.kind = STREAK, .what = 4, .size = 16, .reach = 20},
    [31] = {.kind = MODEL, .what = 0, .size = 1, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20},
    [32] = {.kind = STREAK, .what = 3, .size = 16, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20},
    [33] = {.kind = MODEL, .what = 6, .ribbon = 1, .reach = 20, .light = GOES_ALONG},
    [34] = {.kind = MODEL, .what = 12, .bolt = 1, .thick = 32, .reach = 20},
    [35] = {.kind = GLOW, .what = 0, .size = 128, .bolt = 2, .thick = 48, .reach = 120, .light = GOES_ALONG},
    [36] = {.kind = GLOW, .what = 0, .size = 96, .reach = 68, .light = GOES_ALONG},
    [37] = {.kind = GLOW, .what = 2, .size = 96, .any = 1, .reach = 68, .light = GOES_ALONG},
    [38] = {.kind = MODEL, .what = 20, .size = 1, .puffs = 1, .puff = OW_CLOUD_BLAST, .reach = 20},
    [39] = {.kind = GLOW, .what = 3, .size = 64, .reach = 20},
    [40] = {.kind = MODEL, .what = 19, .puffs = 1, .puff = OW_CLOUD_TRAIL, .up = 2, .reach = 20}, /* it does not spin */
    [41] = {.kind = STREAK, .what = 5, .size = 16}
};

enum {
    LAMP_BRIGHT  = 25,
    PUFF_SIZE    = 32,
    RIBBON_WIDTH = 24,
    RIBBON_RISES = 10, /* its points, with every update */
    RIBBON_TICKS = 7,  /* and after so many it gets one more */
    RIBBON_PARTS = 8
};

static const look_spec *look_of(int32_t weapon)
{
    static const look_spec NOTHING = {.kind = NONE};
    return weapon >= 0 && weapon <= OW_PROJ_BOMBLET ? &LOOKS[weapon] : &NOTHING;
}

static const look_spec *look_at(const ow_sim *sim, int32_t shot) { return look_of(sim->projectiles[shot].weapon_id); }

/* ---- a shot begins and ends ----------------------------------------------- */

void ow_looks_reset(ow_sim *sim) { memset(&sim->looks, 0, sizeof sim->looks); }

/* The first free place of so many, or NULL. Each begins with whether it is on. */
static void *look_free(void *pool, size_t size, int32_t count)
{
    uint8_t *p = pool;
    while (count > 0 && *p != 0u) p += size, count--;
    return count > 0 ? p : NULL;
}

#define FREE_PLACE(pool) look_free(pool, sizeof (pool)[0], (int32_t)(sizeof (pool) / sizeof (pool)[0]))

static void look_ribbon(ow_sim *sim, int32_t shot)
{
    const int32_t longest = ow_fx_pictures(&sim->effects, OW_FX_RIBBON, 0);
    ow_look_ribbon *r = sim->looks.ribbons;
    int32_t i;
    for (i = 0; i < OW_LOOKS_RIBBONS && r[i].state == 1; i++) {} /* one that gets shorter makes room */
    if (i == OW_LOOKS_RIBBONS || longest < 1) return;
    r += i;
    r->state   = 1;
    r->parts   = 0;
    r->head    = 1;
    r->longest = (int8_t)(longest < RIBBON_PARTS ? longest : RIBBON_PARTS);
    r->waited  = RIBBON_TICKS;
    r->shot    = shot;
    memcpy(r->points[0], sim->projectiles[shot].pos, sizeof r->points[0]);
    memcpy(r->points[1], sim->projectiles[shot].pos, sizeof r->points[1]);
}

/* 0x43852C: all its points begin where the shot is */
static void look_bolt(ow_sim *sim, const look_spec *look, int32_t shot)
{
    ow_look_bolt *b = FREE_PLACE(sim->looks.bolts);
    int32_t k;
    if (b == NULL || ow_fx_pictures(&sim->effects, OW_FX_BOLT, look->bolt - 1) < 1) return;
    b->on    = 1u;
    b->shot  = shot;
    b->phase = 0;
    for (k = 0; k < OW_LOOKS_JOINTS; k++) memcpy(b->points[k], sim->projectiles[shot].pos, sizeof b->points[k]);
}

void ow_looks_begin(ow_sim *sim, int32_t shot, const int16_t ang[3])
{
    const ow_sim_projectile *pr = &sim->projectiles[shot];
    const look_spec *look = look_of(pr->weapon_id);
    ow_looks *l = &sim->looks;
    ow_look_streak *streak = look->kind == STREAK ? FREE_PLACE(l->streaks) : NULL;
    ow_look_model *model = look->kind == MODEL ? FREE_PLACE(l->models) : NULL;
    ow_look_glow *glow = look->kind == GLOW ? FREE_PLACE(l->glows) : NULL;
    ow_look_smoke *smoke = look->puffs > 0u ? FREE_PLACE(l->smokes) : NULL;
    l->weapons[shot] = (uint8_t)(pr->weapon_id + 1);
    if (look->reach > 0u)
        l->lamps[shot] = (int8_t)(ow_fx_lamp_new(&sim->effects, pr->pos, look->reach, LAMP_BRIGHT) + 1);
    if (streak != NULL) *streak = (ow_look_streak){1u, 0u, shot};
    if (model != NULL) { /* it is still where the last one was that had this place */
        model->on   = 1u;
        model->shot = shot;
        memcpy(model->ang, ang, sizeof model->ang);
        ow_col_angles_to_matrix(model->ang, model->turned);
    }
    if (glow != NULL) *glow = (ow_look_glow){1u, 0u, look->size, shot};
    if (smoke != NULL) *smoke = (ow_look_smoke){1u, shot};
    if (look->ribbon) look_ribbon(sim, shot);
    if (look->bolt > 0u) look_bolt(sim, look, shot);
}

void ow_looks_end(ow_sim *sim, int32_t shot)
{
    ow_looks *l = &sim->looks;
    int32_t i;
    l->weapons[shot] = 0u;
    for (i = 0; i < OW_LOOKS_STREAKS; i++)
        if (l->streaks[i].on && l->streaks[i].shot == shot) l->streaks[i].on = 0u;
    for (i = 0; i < OW_LOOKS_MODELS; i++)
        if (l->models[i].on && l->models[i].shot == shot) l->models[i].on = 0u;
    for (i = 0; i < OW_LOOKS_GLOWS; i++)
        if (l->glows[i].on && l->glows[i].shot == shot) l->glows[i].on = 0u;
    for (i = 0; i < OW_LOOKS_SMOKES; i++)
        if (l->smokes[i].on && l->smokes[i].shot == shot) l->smokes[i].on = 0u;
    for (i = 0; i < OW_LOOKS_RIBBONS; i++)
        if (l->ribbons[i].state == 1 && l->ribbons[i].shot == shot) l->ribbons[i].state = 2;
    for (i = 0; i < OW_LOOKS_BOLTS; i++)
        if (l->bolts[i].on && l->bolts[i].shot == shot) l->bolts[i].on = 0u;
}

void ow_looks_dark(ow_sim *sim, int32_t shot)
{
    ow_fx_lamp_free(&sim->effects, sim->looks.lamps[shot] - 1);
    sim->looks.lamps[shot] = 0;
}

void ow_looks_sync(ow_sim *sim)
{
    int32_t i, k;
    for (i = 0; i < OW_LOOKS_SHOTS; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i];
        const int32_t has = sim->looks.weapons[i] - 1;
        int32_t way[3];
        int16_t ang[3];
        if (has >= 0 && (!pr->active || has != pr->weapon_id)) {
            ow_looks_end(sim, i);
            ow_looks_dark(sim, i);
        }
        if (!pr->active || sim->looks.weapons[i] != 0u) continue;
        for (k = 0; k < 3; k++) way[k] = (int32_t)((float)pr->pos[k] + pr->move.vel[k]);
        ow_hy_look_angles(pr->pos, way, ang);
        ow_looks_begin(sim, i, ang);
    }
}

/* ---- in an update --------------------------------------------------------- */

void ow_looks_follow(ow_sim *sim, int32_t shot)
{
    const ow_sim_projectile *pr = &sim->projectiles[shot];
    const uint8_t light = look_of(pr->weapon_id)->light;
    const int32_t lamp = sim->looks.lamps[shot] - 1;
    int32_t level;
    if (lamp < 0) return;
    level = sim->effects.lamps[lamp].level;
    if (light == GOES_ALONG) {
        ow_fx_lamp_move(&sim->effects, lamp, pr->pos);
    } else if (light == FADES && level <= 3) {
        ow_looks_dark(sim, shot);
    } else if (light == FADES) {
        ow_fx_lamp_set(&sim->effects, lamp, level - (pr->weapon_id == 1 ? 12 : 3));
    }
}

void ow_looks_trail(ow_sim *sim, int32_t ticks)
{
    int32_t i, k;
    for (i = 0; i < OW_LOOKS_RIBBONS; i++) {
        ow_look_ribbon *r = &sim->looks.ribbons[i];
        if (r->state == 0) continue;
        r->waited = (int16_t)(r->waited + ticks);
        if (r->waited >= RIBBON_TICKS) {
            r->waited = (int16_t)(r->waited - RIBBON_TICKS);
            if (r->waited >= RIBBON_TICKS) r->waited = 0;
            if (r->state == 1) {
                if (r->parts < r->longest) r->parts++;
                r->head = (int8_t)(r->head + 1 < OW_LOOKS_BENDS ? r->head + 1 : 0);
            } else {
                r->parts--;
                r->state++;
                if (r->parts == 0) r->state = r->head = 0;
            }
        }
        for (k = 0; k < OW_LOOKS_BENDS; k++) r->points[k][2] += RIBBON_RISES;
        if (r->state == 1) memcpy(r->points[r->head], sim->projectiles[r->shot].pos, sizeof r->points[0]);
    }
}

void ow_looks_lightning(int32_t points[OW_LOOKS_JOINTS][3], const int32_t from[3], const int32_t to[3],
                        uint32_t *seed, int32_t phase, int slack)
{
    const int32_t reach = ow_proj_dist_approx(to, from) / 16 >> 1, half = reach < 4 ? 4 : reach;
    int32_t i, k, high;
    for (i = 0; i < OW_LOOKS_JOINTS; i++) {
        const int inside = i > 0 && i < OW_LOOKS_JOINTS - 1;
        for (k = 0; k < 3; k++) {
            /* sixteenths of the way, chopped like the original's conversion */
            const int32_t way = (int32_t)(((uint32_t)to[k] - (uint32_t)from[k]) * (uint32_t)i);
            points[i][k] = (int32_t)((double)way * 0.0625 + (double)from[k]);
            if (inside && seed != NULL) points[i][k] += ow_unit_rand(seed) % half - half / 2;
        }
        if (seed != NULL || !inside) continue;
        high = ow_col_sin_4c51c4(phase + i * 0x100) >> 4;
        if (i == 1 || i == OW_LOOKS_JOINTS - 2) high >>= 2;
        if (i == 2 || i == OW_LOOKS_JOINTS - 3) high >>= 1;
        if (slack) high >>= 3;
        if (phase > 0x800) high >>= 1;
        points[i][2] += high;
    }
}

void ow_looks_sweep(ow_sim *sim)
{
    int32_t i;
    for (i = 0; i < OW_LOOKS_BOLTS; i++) {
        ow_look_bolt *b = &sim->looks.bolts[i];
        const ow_sim_projectile *pr = &sim->projectiles[b->shot];
        if (!b->on) continue;
        b->phase += 0x100;
        if (b->phase > 0xFFF) b->phase -= 0x1000;
        ow_looks_lightning(b->points, pr->left_at, pr->pos,
                           look_of(pr->weapon_id)->bolt == 2u ? &sim->rng_state : NULL, b->phase, pr->back);
    }
}

/* ---- the picture ---------------------------------------------------------- */

/* The last places come first (0x4DF338). A missile looks where it flies. */
void ow_looks_collect(ow_sim *sim, const ow_anim_view *view, ow_anim_clock *clock)
{
    int32_t i;
    for (i = OW_LOOKS_MODELS - 1; i >= 0; i--) {
        ow_look_model *m = &sim->looks.models[i];
        const ow_sim_projectile *pr = &sim->projectiles[m->shot];
        ow_mesh_owner who;
        ow_anim_view his;
        uint32_t node;
        if (!m->on) continue;
        node = sim->effects.models[look_of(pr->weapon_id)->what];
        if (node == OW_FX_NOWHERE) continue;
        if (pr->move.mover == OW_PROJ_MOVER_MISSILE) ow_col_angles_to_matrix(pr->move.ang, m->turned);
        memset(&who, 0, sizeof who);
        memcpy(who.at, m->at, sizeof who.at);
        ow_anim_look_at(view, m->at, m->turned, &who, &his);
        ow_anim_walk(&sim->picture.level, node, &his, clock);
    }
}

static void look_picture(ow_sim *sim, ow_scene *scene, ow_fx_album_id album, int32_t row, int32_t number,
                         ow_mesh_sprite *s)
{
    if (scene != NULL) ow_fx_show(&sim->effects, scene, album, row, number, s);
}

/* A picture that goes from one place to the other */
static ow_mesh_sprite look_beam(const int32_t from[3], const int32_t to[3], int32_t wide, uint8_t first)
{
    ow_mesh_sprite s;
    memset(&s, 0, sizeof s);
    memcpy(s.at, from, sizeof s.at);
    memcpy(s.to, to, sizeof s.to);
    s.wide = s.high = wide;
    s.beam  = 1u;
    s.first = first;
    return s;
}

static void show_streaks(ow_sim *sim, ow_scene *scene)
{
    int32_t i;
    for (i = 0; i < OW_LOOKS_STREAKS; i++) {
        ow_look_streak *b = &sim->looks.streaks[i];
        const ow_sim_projectile *pr = &sim->projectiles[b->shot];
        const look_spec *look = look_at(sim, b->shot);
        ow_mesh_sprite s;
        if (!b->on) continue;
        s = look_beam(pr->pos, pr->prev_pos, look->size, 3u);
        look_picture(sim, scene, OW_FX_BEAM, look->what, b->picture, &s);
        b->picture = (uint8_t)(b->picture + 1 < ow_fx_pictures(&sim->effects, OW_FX_BEAM, look->what) ? b->picture + 1 : 0);
    }
}

static void show_glows(ow_sim *sim, ow_scene *scene)
{
    int32_t i;
    for (i = 0; i < OW_LOOKS_GLOWS; i++) {
        ow_look_glow *g = &sim->looks.glows[i];
        const ow_sim_projectile *pr = &sim->projectiles[g->shot];
        const look_spec *look = look_at(sim, g->shot);
        const int32_t count = ow_fx_pictures(&sim->effects, OW_FX_FLARE, look->what);
        const uint8_t picture = g->picture;
        ow_mesh_sprite s;
        if (!g->on) continue;
        memset(&s, 0, sizeof s);
        memcpy(s.at, pr->prev_pos, sizeof s.at);
        s.wide = s.high = g->size;
        if (look->grows > 0u) g->size = (int16_t)((look->grows + 8) * g->size >> 3);
        if (look->any)
            g->picture = (uint8_t)(count > 1 ? ow_unit_rand(&sim->rng_state) % count : 0);
        else
            g->picture = (uint8_t)(picture + 1 < count ? picture + 1 : 0);
        look_picture(sim, scene, OW_FX_FLARE, look->what, picture, &s);
    }
}

/* Each cloud begins at any thirty-second of the shot's way. */
static void show_smokes(ow_sim *sim)
{
    int32_t i, n, k, at[3];
    for (i = 0; i < OW_LOOKS_SMOKES; i++) {
        const ow_look_smoke *m = &sim->looks.smokes[i];
        const ow_sim_projectile *pr = &sim->projectiles[m->shot];
        const look_spec *look = look_at(sim, m->shot);
        for (n = 0; m->on && n < look->puffs; n++) {
            const int32_t part = ow_unit_rand(&sim->rng_state) & 31;
            for (k = 0; k < 3; k++)
                at[k] = (int32_t)((uint32_t)pr->pos[k] * (uint32_t)part +
                                  (uint32_t)pr->prev_pos[k] * (uint32_t)(32 - part)) / 32;
            ow_fx_cloud_up(&sim->effects, at, look->up, PUFF_SIZE, look->puff);
        }
    }
}

static void show_ribbons(ow_sim *sim, ow_scene *scene)
{
    const int32_t count = ow_fx_pictures(&sim->effects, OW_FX_RIBBON, 0);
    int32_t i, n;
    for (i = 0; i < OW_LOOKS_RIBBONS && scene != NULL; i++) {
        const ow_look_ribbon *r = &sim->looks.ribbons[i];
        int32_t at = r->head;
        for (n = 0; r->state != 0 && n < r->parts; n++) {
            const int32_t before = at > 0 ? at - 1 : OW_LOOKS_BENDS - 1;
            ow_mesh_sprite s = look_beam(r->points[at], r->points[before], RIBBON_WIDTH, 3u);
            ow_fx_show(&sim->effects, scene, OW_FX_RIBBON, 0, n < count ? n + (r->state > 1 ? r->state - 2 : 0) : 0, &s);
            at = before;
        }
    }
}

static void show_bolt(ow_sim *sim, ow_scene *scene, const int32_t points[OW_LOOKS_JOINTS][3], int32_t row, int32_t wide)
{
    const int32_t count = ow_fx_pictures(&sim->effects, OW_FX_BOLT, row);
    int32_t n;
    for (n = 0; n < OW_LOOKS_JOINTS - 1; n++) {
        ow_mesh_sprite s = look_beam(points[n + 1], points[n], wide, 0u);
        look_picture(sim, scene, OW_FX_BOLT, row, count > 1 ? ow_unit_rand(&sim->rng_state) % count : 0, &s);
    }
}

/* 0x437C10: only now the models get to where their shots are. */
static void show_models(ow_sim *sim)
{
    static const int16_t SPIN[3] = {0x80, 0x11, 0x33};
    int32_t i, k;
    for (i = 0; i < OW_LOOKS_MODELS; i++) {
        ow_look_model *m = &sim->looks.models[i];
        if (!m->on) continue;
        memcpy(m->at, sim->projectiles[m->shot].pos, sizeof m->at);
        if (look_at(sim, m->shot)->size == 0u) continue;
        for (k = 0; k < 3; k++) m->ang[k] = (int16_t)(m->ang[k] + SPIN[k]);
        ow_col_angles_to_matrix(m->ang, m->turned);
    }
}

void ow_looks_show(ow_sim *sim, ow_scene *scene)
{
    const ow_script_fx *script = &sim->script_fx;
    int32_t i;
    show_streaks(sim, scene);
    show_glows(sim, scene);
    show_smokes(sim);
    show_ribbons(sim, scene);
    for (i = 0; i < OW_LOOKS_BOLTS; i++) {
        const ow_look_bolt *b = &sim->looks.bolts[i];
        const look_spec *look = look_at(sim, b->shot);
        if (b->on) show_bolt(sim, scene, (const int32_t (*)[3])b->points, look->bolt - 1, look->thick);
    }
    show_models(sim);
    for (i = 0; i < OW_SCRIPT_BOLTS && (script->lightning != 0 || script->fields != 0); i++)
        if (script->bolts[i].active)
            show_bolt(sim, scene, (const int32_t (*)[3])script->bolts[i].points, 1, script->bolts[i].width);
}
