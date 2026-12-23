/* OpenOutwars: the effects of a mission's script. See ow_script_fx.h for the
 * original routines, after the checked C in src/hook/mission.c. */
#include "standalone/ow_script_fx.h"

#include "standalone/ow_combat.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"

#include <string.h>

static int32_t fx_rand(ow_sim *sim)
{
    return (int32_t)(ow_sim_next_rand(sim) & 0x7FFFu);
}

static int32_t fx_ticks(const ow_sim *sim)
{
    return sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : 2;
}

static void fx_sound(ow_sim *sim, int32_t sound, const int32_t *pos)
{
    ow_sound(sim, sound, OW_SOUND_NOBODY, OW_SOUND_AS_IT_IS, pos);
}

/* particle_spawn (0x431EC8): kinds 2 and 3 are fire, 7 is smoke */
static void fx_burst(ow_sim *sim, const int32_t pos[3], int32_t size, int32_t kind)
{
    ow_sim_fx_event fx;
    memset(&fx, 0, sizeof fx);
    fx.kind = kind == 7 ? OW_FX_EVT_SPARK_HIT : OW_FX_EVT_EXPLOSION;
    memcpy(fx.pos, pos, sizeof fx.pos);
    memcpy(fx.end_pos, pos, sizeof fx.end_pos);
    fx.radius    = (float)size;
    fx.ttl_ms    = 600u;
    fx.weapon_id = -1;
    fx.rgba[0] = 255u;
    fx.rgba[1] = 160u;
    fx.rgba[2] = 64u;
    fx.rgba[3] = 255u;
    ow_sim_push_fx_event(sim, &fx);
}

void ow_script_effect(ow_sim *sim, int32_t effect)
{
    static const int32_t up[3] = {230, -125, 37056}, over[3] = {7011, 23546, 15168}; /* 0x5299E4, 0x5299F0 */
    static const uint8_t events[17] = {0, 0, 4, 6, 1, 0, 0, 0, 0, 2, 0, 0, 0, 7, 0, 3, 5}; /* 0x484FCA to 0x48523D */
    ow_script_fx *fx = &sim->script_fx;
    ow_sim_remote_player *rp = &sim->players[0]; /* always the first player */
    int32_t i;
    switch (effect) {
    case 0:
        sim->active_effects |= OW_EFF_NUKE;
        if (fx->nuke < 1) fx->nuke = 1;
        break;
    case 1:
        ow_struct_destroy_all(sim);
        break;
    case 5:
        ow_struct_blow_tower(sim);
        break;
    case 6:
        sim->active_effects |= OW_EFF_BOMBS;
        if (fx->bombs < 1) fx->bombs = 1;
        break;
    case 7: /* the lightning and the force fields share their bolts */
    case 8:
        sim->active_effects &= ~(uint32_t)(OW_EFF_LIGHTNING | OW_EFF_FORCE_FIELDS);
        sim->active_effects |= effect == 7 ? OW_EFF_LIGHTNING : OW_EFF_FORCE_FIELDS;
        fx->lightning = effect == 7;
        fx->fields    = effect == 8;
        fx->wait = fx->next = 0;
        for (i = 0; i < OW_SCRIPT_BOLTS; i++) fx->bolts[i].active = 0;
        break;
    case 10: /* his mines are gone: sort 6 without a single one, and nothing beside it */
        rp->combat.weapon_ids[4]  = 6;
        rp->combat.weapon_ammo[4] = 0;
        rp->combat.weapon_ids[5]  = -1;
        rp->combat.weapon_ammo[5] = 0;
        sim->player.combat = rp->combat;
        sim->player.ammo[2] = 0;
        break;
    case 11:
        sim->active_effects |= OW_EFF_COMETS;
        fx->comets = 3600;
        break;
    case 2: case 3: case 4: case 9: case 13: case 15: case 16:
        ow_sound_event(sim, events[effect]);
        break;
    case 12:
        sim->active_effects |= OW_EFF_JETS_DISABLED;
        sim->player.jets_enabled = rp->jets_enabled = 0;
        sim->player.jet_fuel = rp->jet_fuel = 0;
        break;
    case 14:
        fx_sound(sim, 0x9E, up);
        sim->sounds.comets = 1;
        break;
    case 17: /* he has got what he came for. Its door stays shut from now on (0xF8C1CB). */
        sim->doors.sealed = 1u;
        fx_sound(sim, 0x68, NULL);
        ow_sound_end(sim, 0x5C, OW_DOOR_HUM);
        break;
    case 18:
        fx_sound(sim, 0x8C, over);
        break;
    default:
        break;
    }
}

/* 0x4843FC plays it itself */
static void fx_blast_sound(ow_sim *sim, int32_t sound, const int32_t *pos)
{
    fx_sound(sim, sound, pos);
    sim->script_fx.left = -1; /* its volume */
}

/* 0x4843FC, first of all: for two seconds nothing hurts him yet, two seconds
 * later the mission is lost, and then he burns whatever he wears. */
static void fx_nuke(ow_sim *sim, ow_script_fx *fx)
{
    ow_sim_remote_player *rp = &sim->players[sim->local_player_slot];
    const int32_t t = fx->nuke;
    int32_t at[3], level, k;
    for (k = 0; k < 3; k++) fx->nuke_pos[k] = rp->pos[k];
    if (t > 300) {
        level = (301 - t) / 2 + 28;
        if (level < -2) level = -2;
    } else {
        level = t / 4 + 1;
        if (level > 28) level = 28;
    }
    fx->nuke_level = level;
    if (t > 120) {
        (void)ow_combat_apply_player_hit(sim, sim->local_player_slot, 4, 4, -1, 0.0f, 0.0f, 0.0f);
        if (t > 240)
            (void)ow_combat_apply_player_hit(sim, sim->local_player_slot, 20, 20, -1, 0.0f, 0.0f, 0.0f);
        else if (sim->mission_result == OW_MISSION_RUNNING)
            sim->mission_result = OW_MISSION_FAILED;
    }
    at[0] = rp->pos[0] + ((fx_rand(sim) & 0x3FF) << 3) - 0x1000;
    at[1] = rp->pos[1] + ((fx_rand(sim) & 0x3FF) << 3) - 0x1000;
    at[2] = rp->pos[2] + ((fx_rand(sim) & 0xFF) << 3) - 0x200;
    if ((fx_rand(sim) & 3) != 0) {
        fx_burst(sim, at, ((fx_rand(sim) & 0x3F) << 5) + 0x100, 2);
        if ((fx_rand(sim) & 3) <= 1) {
            if ((fx_rand(sim) & 7) <= 1)
                fx_blast_sound(sim, 0x4E, NULL);
            else
                fx_blast_sound(sim, 0x4F, (fx_rand(sim) & 1) != 0 ? at : NULL);
        }
    } else {
        fx_burst(sim, at, ((fx_rand(sim) & 0xF) << 5) + 0x40, 7);
    }
    if (t == 1 || (fx_rand(sim) & 7) == 1) fx_blast_sound(sim, 0x54, NULL);
    fx->nuke += fx_ticks(sim);
}

/* Three seconds of bombs, up to three in an update. The clock stands still in
 * an update without one. */
static void fx_bombs(ow_sim *sim, ow_script_fx *fx)
{
    const int32_t count = fx_rand(sim) & 3;
    int32_t i;
    if (count < 1) return;
    fx->bombs += fx_ticks(sim);
    for (i = 0; i < count; i++) {
        int32_t at[3];
        at[0] = (fx_rand(sim) % 0x15F) * 32;
        at[1] = ((fx->bombs >> 1) - 0x3C - fx_rand(sim) % 0x96) * 32;
        at[2] = (fx_rand(sim) % 0x3F + (fx->bombs >> 2) + 0x8C) * 32;
        fx_burst(sim, at, ((fx_rand(sim) & 0x1F) << 5) + 0x180, 2);
        if ((fx_rand(sim) & 3) == 1)
            fx_blast_sound(sim, (fx_rand(sim) & 7) > 2 ? 0x4F : 0x4E, NULL);
        else if ((fx_rand(sim) & 3) == 1)
            fx_blast_sound(sim, 0x54, NULL);
    }
    if (fx->bombs > 180) fx->bombs = 0;
}

/* 0x4385C4: every point is drawn anew, a sixty-fourth of the way to either side */
static void fx_sweep(ow_sim *sim, ow_script_bolt *b)
{
    const int32_t reach = ow_proj_dist_approx(b->to, b->from) / 16;
    const int32_t half = reach >> 1 < 4 ? 4 : reach >> 1;
    int32_t i, k;
    for (i = 0; i < OW_SCRIPT_BOLT_POINTS; i++)
        for (k = 0; k < 3; k++) {
            /* sixteenths of the way, chopped like the original's conversion */
            const double at = (double)((b->to[k] - b->from[k]) * i) * 0.0625 + (double)b->from[k];
            b->points[i][k] = (int32_t)at;
            if (i > 0 && i < OW_SCRIPT_BOLT_POINTS - 1) b->points[i][k] += fx_rand(sim) % half - half / 2;
        }
}

/* heard: lightning thunders at the point that is nearest to the listener, for as
 * long as its time runs, even if the script has put it out before (0x48486D). */
static int fx_bolts_age(ow_sim *sim, ow_script_fx *fx, int heard)
{
    int32_t i, k;
    int any = 0;
    for (i = 0; i < OW_SCRIPT_BOLTS; i++) {
        ow_script_bolt *b = &fx->bolts[i];
        b->ticks -= fx_ticks(sim);
        if (b->ticks < 1) {
            b->ticks  = 0;
            b->active = 0;
        }
        if (b->active) any = 1;
        for (k = 0; k < OW_SCRIPT_BOLT_POINTS && heard && b->ticks > 0; k++) ow_sound_near(sim, 0x9C, b->points[k]);
    }
    for (i = 0; i < OW_SCRIPT_BOLTS; i++)
        if (fx->bolts[i].active) fx_sweep(sim, &fx->bolts[i]);
    return any;
}

/* 0x43852C: a new one begins with all its points at its end */
static void fx_bolt(ow_script_fx *fx, const int32_t from[3], const int32_t to[3], int32_t width)
{
    ow_script_bolt *b = &fx->bolts[fx->next];
    int32_t i;
    b->active = 1;
    b->ticks  = 120;
    b->width  = width;
    memcpy(b->from, from, sizeof b->from);
    memcpy(b->to, to, sizeof b->to);
    for (i = 0; i < OW_SCRIPT_BOLT_POINTS; i++) memcpy(b->points[i], to, sizeof b->points[i]);
    if (++fx->next >= OW_SCRIPT_BOLTS) fx->next = 0;
}

/* 0x5299FC: five pylons, the foot and the tip of each, in meters */
static const int32_t PYLONS[5][2][3] = {
    {{-1285, -1769, 1494}, {-386, -528, 2187}}, {{1285, -1769, 1494}, {383, -530, 2187}},
    {{2080, 676, 1494}, {623, 201, 2187}},      {{0, 2187, 1494}, {2, 654, 2187}},
    {{-2080, 675, 1494}, {-622, 204, 2187}}
};

/* From one pylon to one beside it at the same height, or, every other time,
 * up or down the same one. The first counter of the mission says how often. */
static void fx_lightning(ow_sim *sim, ow_script_fx *fx)
{
    (void)fx_bolts_age(sim, fx, 1);
    fx->wait -= fx_ticks(sim);
    if (fx->wait <= 0) {
        int32_t from[3], to[3], end, a, way, b, other, k;
        fx->wait = sim->counters[0] * 8 + (fx_rand(sim) & 0xF);
        end = fx_rand(sim) & 1;
        a   = fx_rand(sim) % 5;
        way = fx_rand(sim) & 3;
        b     = way == 0 ? (a + 1) % 5 : way == 1 ? (a + 4) % 5 : a;
        other = way < 2 ? end : !end;
        for (k = 0; k < 3; k++) {
            from[k] = PYLONS[a][end][k] * 32;
            to[k]   = PYLONS[b][other][k] * 32;
        }
        fx_bolt(fx, from, to, 0x200);
    }
}

/* The shaft's six force fields: arcs across the first one that is not yet more
 * than a hundred meters above him and whose counter says that it holds. It
 * crackles as long as there is an arc, straight above or below the listener. */
static void fx_fields(ow_sim *sim, ow_script_fx *fx)
{
    static const int32_t RING[5][2] = {{0, 653}, {621, 202}, {384, -528}, {-384, -528}, {-621, 202}}; /* 0x529A74 */
    static const int32_t HEIGHTS[6] = {5605, 4583, 3560, 2537, 1515, 492}; /* 0x529A9C */
    const int32_t z = sim->players[sim->local_player_slot].pos[2] / 32;
    const int arc = fx_bolts_age(sim, fx, 0);
    int32_t field = -1, i;
    for (i = 0; i < 6 && field < 0; i++)
        if (HEIGHTS[i] - z < 100 && sim->counters[i] < 2) field = i;
    if (arc) {
        /* Once none is left the original takes the height from a register that holds
         * how many frames there have been, up to 301 (0x484B27, 0x47A9D5). */
        const int32_t frames = (int32_t)((sim->tick + 299u) % 301u) + 1;
        const int32_t at[3]  = {sim->ear[0], sim->ear[1], (field < 0 ? frames : HEIGHTS[field]) * 32};
        ow_sound(sim, 0x99, 1, OW_SOUND_AS_IT_IS, at);
    } else {
        ow_sound_end(sim, 0x99, OW_SOUND_NOBODY);
    }
    fx->wait -= fx_ticks(sim);
    if (fx->wait <= 0) {
        int32_t from[3], to[3], a, b;
        if (field < 0) {
            fx->wait = 200;
            return;
        }
        fx->wait = (fx_rand(sim) & 0xF) + 8;
        a = fx_rand(sim) % 5;
        b = a + ((fx_rand(sim) & 1) != 0 ? 2 : 3);
        if (b > 4) b -= 5;
        from[0] = RING[a][0] * 32;
        from[1] = RING[a][1] * 32;
        to[0]   = RING[b][0] * 32;
        to[1]   = RING[b][1] * 32;
        from[2] = to[2] = HEIGHTS[field] * 32;
        fx_bolt(fx, from, to, 0x40);
    }
}

/* 0x486F60: one in sixteen updates, from high above the middle, anywhere */
static void fx_comet(ow_sim *sim)
{
    ow_combat_shot shot;
    memset(&shot, 0, sizeof shot);
    shot.weapon            = OW_PROJ_COMET;
    shot.owner_unit        = -1;
    shot.owner_member      = -1;
    shot.owner_player_slot = -1;
    shot.from[2]           = 0x9880;
    shot.ang[0]            = (int16_t)(-(fx_rand(sim) & 0x1FF) - 0x80);
    shot.ang[2]            = (int16_t)(fx_rand(sim) & 0xFFF);
    (void)ow_combat_launch(sim, &shot);
}

void ow_script_fx_step(ow_sim *sim)
{
    ow_script_fx *fx = &sim->script_fx;
    fx->left = 0;
    if (fx->nuke > 0) fx_nuke(sim, fx);
    if (fx->bombs > 0) fx_bombs(sim, fx);
    if (fx->lightning > 0) fx_lightning(sim, fx);
    if (fx->fields > 0) fx_fields(sim, fx);
    if (fx->comets > 0) {
        fx->comets -= fx_ticks(sim);
        if (fx->comets < 1) fx->comets = 1;
        if ((fx_rand(sim) & 0xF) == 0) fx_comet(sim);
    }
}
