/* OpenOutwars: what the drawing of a picture does to the game. See ow_picture.h. */
#include "standalone/ow_picture.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_body_core.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_dpc_walk.h"
#include "standalone/ow_looks.h"
#include "standalone/ow_peers.h"
#include "standalone/ow_proj_core.h"
#include "standalone/ow_sim.h"

#include <math.h>
#include <string.h>

static ow_anim_clock *picture_clock(ow_sim *sim)
{
    sim->picture.clock.seed = &sim->rng_state;
    return &sim->picture.clock;
}

void ow_picture_reset(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    ow_scene *scene = p->scene;
    const uint32_t missions = p->missions;
    uint32_t i;
    ow_anim_model_close(&p->level);
    for (i = 0u; i < p->model_count; i++) ow_anim_model_close(&p->models[i]);
    memset(p, 0, sizeof *p);
    memset(sim->pilot_picture, 0, sizeof sim->pilot_picture);
    ow_panel_reset(&p->panel);
    p->scene = scene;
    p->missions = missions + 1u;
}

ow_anim_model *ow_picture_model(ow_sim *sim, const ow_dpc_scene *scene)
{
    ow_picture *p = &sim->picture;
    uint32_t i;
    if (scene == NULL) return NULL;
    for (i = 0u; i < p->model_count && p->models[i].scene != scene; i++) {}
    if (i == OW_PICTURE_MODELS) return NULL;
    if (i == p->model_count) {
        p->model_count++;
        (void)ow_anim_model_open(&p->models[i], scene);
    }
    return p->models[i].raw != NULL ? &p->models[i] : NULL;
}

/* 0x420BE0, 0x420C04, 0x422131 */
static void picture_node(void *user, int32_t id, uint32_t node, const int32_t pos[3], uint32_t group)
{
    ow_picture *p = user;
    (void)pos;
    (void)group;
    if (id == 1 && p->ground == OW_PICTURE_NONE) p->ground = node;
    if (id == 2 || id == 6) p->sky = node;
}

/* All the files of the mission are there from the start: some of what is in
 * them moves before anybody comes. */
static void picture_open(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    uint32_t i;
    if (p->open) return;
    p->open = 1;
    p->ground = p->sky = OW_PICTURE_NONE;
    if (sim->has_dpc) {
        (void)ow_anim_level_open(&p->level, &sim->dpc);
        (void)ow_dpc_walk_level(&sim->dpc, picture_node, p);
    }
    for (i = 0u; i < 2u; i++) (void)ow_picture_model(sim, sim->suit_model[i]);
    for (i = 0u; i < sim->unit_count; i++) (void)ow_picture_model(sim, sim->actor_model[i]);
}

/* 0x474640: how a player's model stands, and then his shadow, which is as he
 * is but lies on the ground (0x42B670) */
static int16_t picture_bent(int32_t angle)
{
    return (int16_t)(angle > 0x300 ? 0x300 : angle < -0x300 ? -0x300 : angle);
}

/* His torso turns to where he aims, and shots throw it about. The next pose can
 * begin with what is left of that. */
static void picture_pose(ow_sim *sim, ow_body_state *body, ow_anim_model *model,
                         ow_motion_pose *pose, int local)
{
    int16_t *hips, *torso;
    int i;
    if (pose == NULL) return;
    hips = pose->turned[0];
    torso = pose->turned[1];
    torso[1] = picture_bent((int16_t)(torso[1] + body->aim_off[2]));
    torso[0] = picture_bent((int16_t)(torso[0] - body->aim_off[0]));
    for (i = 0; i < 3; i++) {
        torso[i] = (int16_t)(torso[i] + body->bent[i]);
        body->bent[i] = (int16_t)ow_body_approach_i32(body->bent[i], 0, 18, sim->clock.scale);
    }
    if (local && sim->local_player_slot >= 0 && sim->local_player_slot < (int32_t)OW_SIM_MAX_PLAYERS)
        memcpy(sim->players[sim->local_player_slot].combat.body.bent, body->bent, sizeof body->bent);
    hips[0] = (int16_t)(hips[0] + body->pitch_tilt);
    ow_anim_model_pose(model, pose->pos, (const int16_t (*)[3])pose->turned);
    hips[0] = (int16_t)(hips[0] - body->pitch_tilt);
    torso[1] = (int16_t)(torso[1] - body->aim_off[2]);
    torso[0] = (int16_t)(torso[0] + body->aim_off[0]);
}

static void picture_figure(ow_sim *sim, const ow_anim_view *view, ow_anim_model *model, ow_body_state *body,
                           ow_motion_pose *pose, int hurt, int flash, int local)
{
    ow_mesh_owner who;
    ow_anim_view his;
    ow_anim_model_show(model, OW_SUIT_HURT, hurt);
    ow_anim_model_show(model, OW_SUIT_JETS, body->jet_active != 0u);
    ow_anim_model_show(model, OW_SUIT_GLIDER, body->glider_active != 0u || body->glider_anim_cnt != 0);
    ow_anim_model_show(model, OW_SUIT_WINGS, body->glider_anim_cnt);
    ow_anim_model_show(model, OW_SUIT_FLASH, flash);
    picture_pose(sim, body, model, pose, local);
    memset(&who, 0, sizeof who);
    memcpy(who.at, body->figure, sizeof who.at);
    who.behind = -2;
    who.fog = body->in_water != 0u ? OW_PICTURE_HAZE : 0;
    ow_anim_look_at(view, body->figure, body->obj_rot, &who, &his);
    ow_anim_walk(model, model->scene->root_offset, &his, picture_clock(sim));
}

static void picture_shadow(ow_sim *sim, const ow_anim_view *view, ow_anim_model *model, const ow_body_state *body)
{
    int32_t turned[9];
    ow_mesh_owner who;
    ow_anim_view his;
    ow_col_angles_to_matrix(body->angles, turned); /* his figure is turned as he was before he met anything */
    memset(&who, 0, sizeof who);
    memcpy(who.at, body->figure, sizeof who.at);
    who.at[2] = body->ground_z;
    who.shadow = 1;
    ow_anim_look_at(view, who.at, turned, &who, &his);
    his.rough = 8;
    ow_anim_walk(model, model->scene->root_offset, &his, picture_clock(sim));
}

static void picture_player(ow_sim *sim, ow_sim_player *player, const ow_dpc_scene *suit,
                           const ow_anim_view *view, ow_motion_pose *pose)
{
    ow_picture *p = &sim->picture;
    ow_body_state *body = &player->combat.body;
    const int shadow = p->figure || body->dead != 0u;
    ow_anim_model *model = ow_picture_model(sim, suit);
    p->figure = body->hidden == 0u && (body->dead != 0u || sim->camera.view != OW_VIEW_FIRST);
    if (model == NULL) return;
    if (p->figure)
        picture_figure(sim, view, model, body, pose, player->hp < player->max_hp / 2, player->combat.flash, 1);
    if (shadow) picture_shadow(sim, view, model, body);
}

/* A snapshot has the interpolated position and pilot angles. Its position
 * is already in world space. Do not run the player's controls a second time. */
static int16_t picture_angle(float degrees)
{
    return isfinite(degrees) ? (int16_t)lround(fmod((double)degrees, 360.0) * (4096.0 / 360.0)) : 0;
}

static void picture_snapshot(ow_body_state *body, const ow_sim_remote_player *rp)
{
    memset(body, 0, sizeof *body);
    memcpy(body->figure, rp->pos, sizeof body->figure);
    body->angles[0] = picture_angle(-rp->pitch_deg);
    body->angles[2] = picture_angle(rp->yaw_deg);
    ow_col_angles_to_matrix(body->angles, body->obj_rot);
    body->glider_active = (uint8_t)(rp->combat.glider_active != 0);
    body->glider_anim_cnt = body->glider_active ? 8 : 0;
    body->ground_z = rp->grounded && rp->pos[2] >= INT32_MIN + OW_COL_FEET_CLEARANCE
                   ? rp->pos[2] - OW_COL_FEET_CLEARANCE : OW_COL_NO_GROUND_Z;
    if (rp->combat.body.posture_rate > 0 && rp->combat.body.posture < 14u) {
        body->posture = rp->combat.body.posture;
        body->jet_active = rp->combat.body.jet_active;
    } else if (body->glider_active) body->posture = 13u;
    else if (!rp->grounded) body->posture = 11u;
    else if (fabsf(rp->vel[0]) > fabsf(rp->vel[1])) body->posture = rp->vel[0] < 0 ? 6u : 7u;
    else if (rp->vel[1] != 0.0f) body->posture = rp->vel[1] < 0 ? 5u : 4u;
}

/* The original changes a network pilot's clip at 0x46773D and advances it
 * at 0x4713E9. On the host the body already carries its exact motion clock.
 * On a client keep a separate clock per remote slot. */
static void picture_pilots(ow_sim *sim, const ow_anim_view *view)
{
    const int32_t dt = sim->clock.dt_ticks > 0 ? sim->clock.dt_ticks : 2;
    uint32_t i;
    for (i = 0; i < OW_SIM_MAX_PLAYERS; i++) {
        ow_sim_remote_player *rp = &sim->players[i];
        ow_pilot_picture *pilot = &sim->pilot_picture[i];
        const int local = (int32_t)i == sim->local_player_slot;
        ow_player_combat_ext *combat = local ? &sim->player.combat : &rp->combat;
        const int female = combat->gender != 0;
        const ow_mc_motion *motions = sim->suit_motion[female];
        const ow_dpc_scene *suit;
        ow_body_state received, *body = &combat->body;
        const int snapshot = !local && (sim->mp_client || !body->initialized);
        int clip;
        if ((!local && (!rp->active || !rp->alive || rp->hp <= 0)) ||
            (uint32_t)combat->suit_class >= OW_SIM_SUIT_CLASSES) {
            pilot->suit = NULL;
            continue;
        }
        suit = sim->mp_suits[combat->suit_class][female];
        if (!suit) continue;
        if (snapshot) {
            picture_snapshot(&received, rp);
            body = &received;
        }
        clip = body->posture;
        if (pilot->suit != suit) {
            memset(pilot, 0, sizeof *pilot);
            pilot->suit = suit;
        } else if (pilot->clip != clip) {
            pilot->time = -ow_body_motion_delay(clip);
        }
        pilot->clip = clip;
        if (motions && clip < 30 && motions[clip].frame_count) {
            int rate = snapshot ? (clip == 6 || clip == 7 ? 11 : 8) : body->posture_rate;
            int32_t time = snapshot ? pilot->time : body->posture_time - dt;
            if (rate > 0 && rate <= 16)
                pilot->time = ow_body_motion_pose(&pilot->pose, &motions[clip], clip, time, rate) + dt;
        }
        if (local) {
            picture_player(sim, &sim->player, suit, view, &pilot->pose);
        } else if (!body->hidden) {
            ow_anim_model *model = ow_picture_model(sim, suit);
            if (model == NULL) continue;
            picture_figure(sim, view, model, body, &pilot->pose, rp->hp < rp->max_hp / 2, combat->flash, 0);
            if (body->ground_z != OW_COL_NO_GROUND_Z) picture_shadow(sim, view, model, body);
        }
    }
}

/* The players of a network game, and then the flags or the ball, the last of the mission's list first:
 * whatever has come last into the world is drawn first (0x4CC82C). */
static void picture_peers(ow_sim *sim, const ow_anim_view *view)
{
    const ow_peers *ps = sim->peers;
    int i, k;
    for (k = 0; k < (int)OW_SIM_MAX_PLAYERS; k++) {
        const int slot = ow_ai_pilot_turn(sim, k);
        ow_sim_remote_player *rp = &sim->players[slot];
        ow_pilot_picture *pilot = &sim->pilot_picture[slot];
        const int own = slot == sim->local_player_slot, shown = ow_ai_pilot_shown(sim, slot);
        const int shadow = pilot->figure || (own && rp->combat.body.dead != 0u);
        ow_anim_model *model;
        pilot->figure = shown;
        if ((uint32_t)rp->combat.suit_class >= OW_SIM_SUIT_CLASSES) continue;
        model = ow_picture_model(sim, sim->mp_suits[rp->combat.suit_class][rp->combat.gender != 0]);
        if (model == NULL) continue;
        if (shown)
            picture_figure(sim, view, model, &rp->combat.body, ow_ai_pilot_pose(sim, slot), rp->hp < rp->max_hp / 2,
                           rp->combat.flash, 0);
        if (shadow) picture_shadow(sim, view, model, &rp->combat.body);
        if (own) memcpy(sim->player.combat.body.bent, rp->combat.body.bent, sizeof rp->combat.body.bent);
    }
    for (i = ps->thing_count - 1; i >= 0; i--) {
        const ow_peer_thing *t = &ps->thing[ps->things[i]];
        ow_anim_model *model = t->shown ? ow_picture_model(sim, sim->thing_model[ps->things[i]]) : NULL;
        int32_t turned[9];
        ow_mesh_owner who;
        ow_anim_view his;
        if (model == NULL) continue;
        ow_col_angles_to_matrix(t->ang, turned);
        memset(&who, 0, sizeof who);
        memcpy(who.at, t->at, sizeof who.at);
        ow_anim_look_at(view, t->at, turned, &who, &his);
        ow_anim_walk(model, model->scene->root_offset, &his, picture_clock(sim));
    }
}

/* 0x52CED0: what nobody has ever turned */
static const int32_t EVEN[9] = {0xFFF, 0, 0, 0, 0xFFF, 0, 0, 0, 0xFFF};

/* 0x43542B: it goes along with the camera, but not up or down */
static void picture_sky(ow_sim *sim, const ow_anim_view *view)
{
    const int32_t *pos = sim->picture.above;
    ow_mesh_owner who;
    ow_anim_view his;
    memset(&who, 0, sizeof who);
    who.at[0] = pos[0];
    who.at[1] = pos[1];
    who.depth = 0xFFE;
    who.sky = 1;
    ow_anim_look_at(view, who.at, EVEN, &who, &his);
    ow_anim_walk(&sim->picture.level, sim->picture.sky, &his, picture_clock(sim));
}

/* The level's own models that somebody has put somewhere (0x433DC0). The one
 * that was made last comes first. */
static void picture_marks(ow_sim *sim, const ow_anim_view *view)
{
    ow_effects *fx = &sim->effects;
    int32_t i;
    for (i = fx->found_count; i-- > 0;) {
        ow_fx_mark *m = &fx->marks[fx->found[i]];
        int32_t turned[9];
        ow_mesh_owner who;
        ow_anim_view his;
        if (!m->shown) continue;
        memcpy(turned, EVEN, sizeof turned);
        if (fx->found[i] == OW_MARK_LOST) ow_col_angles_to_matrix(m->ang, turned); /* only this one turns */
        memset(&who, 0, sizeof who);
        memcpy(who.at, m->at, sizeof who.at);
        ow_anim_look_at(view, m->at, turned, &who, &his);
        ow_anim_walk(&sim->picture.level, m->node, &his, picture_clock(sim));
    }
}

/* 0x46DDA8. Keep the unscaled mission values in ow_sim_pickup for
 * collision and respawn. The drawing record uses |metres| * 32. */
static int32_t picture_range(int32_t metres)
{
    const uint32_t magnitude = metres < 0 ? 0u - (uint32_t)metres : (uint32_t)metres;
    return (int32_t)(magnitude << 5);
}

/* 0x46E184: what lies about, up to where it is still to be seen. All of it is
 * as large as the first one. */
static void picture_items(ow_sim *sim, const ow_anim_view *view)
{
    static const uint16_t ROWS[] = {2500, 2510, 2520, 2530, 2600, 2610};
    uint32_t i;
    int k;
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_sim_pickup *item = &sim->pickups[i];
        const int32_t edge = (int32_t)(0u - (uint32_t)picture_range(item->collision_range));
        int32_t from[3], away[3], d[3];
        ow_mesh_sprite s;
        int row = 0;
        for (k = 0; k < 3; k++) {
            from[k] = (int32_t)(0u - (uint32_t)view->at[k]);
            away[k] = (int32_t)((uint32_t)view->at[k] + (uint32_t)item->pos[k]);
        }
        if (!item->active || item->hidden || ow_proj_dist_approx(from, item->pos) > picture_range(item->visible_range)) continue;
        ow_col_mat3_mul_vec_t(view->side, away, d);
        if (d[0] < edge || d[1] < edge || d[2] < edge) continue;
        ow_col_mat3_mul_vec_t(view->height, away, d);
        if (d[0] < edge || d[1] < edge) continue;
        while (row < 6 && ROWS[row] != item->item_id) row++;
        memset(&s, 0, sizeof s);
        memcpy(s.at, item->pos, sizeof s.at);
        memcpy(s.to, item->pos, sizeof s.to);
        s.wide = s.high = picture_range(sim->pickups[0].collision_range);
        s.behind = 4;
        ow_fx_show(&sim->effects, view->scene, OW_FX_ITEM, row, 0, &s);
    }
}

/* What flies, burns and glows: first it goes on, and then it is to be seen. */
static void picture_effects(ow_sim *sim, const ow_anim_view *view)
{
    ow_effects *fx = &sim->effects;
    ow_ai_debris_step(sim);
    ow_fx_clouds_step(fx, sim->clock.dt_ticks);
    ow_looks_show(sim, view->scene);
    if (view->scene == NULL) return;
    ow_fx_clouds_show(fx, view->scene);
    ow_ai_impacts_show(sim, view->scene);
    picture_items(sim, view);
    ow_fx_lamps_look(fx, view->scene);
    ow_ai_pieces_show(sim, view->scene);
}

void ow_picture_step(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    const int32_t range = (int32_t)sim->mission.atmo_raw.clip_range;
    int32_t from[3], turned[9];
    ow_anim_view view;
    uint32_t i;
    picture_open(sim);
    for (i = 0u; i < OW_FX_MARKS; i++) {
        ow_fx_mark *m = &sim->effects.marks[i];
        if (m->begins && m->node != OW_FX_NOWHERE) ow_anim_show(&p->level, m->node, 1, picture_clock(sim));
        m->begins = 0u;
    }
    ow_anim_next_frame(&p->clock, sim->clock.dt_ticks);
    ow_sim_camera(sim, from, turned);
    ow_anim_look(&view, from, turned, sim->camera.reach > 0 ? sim->camera.reach : range, p->scene);
    if (p->scene != NULL) ow_fx_lamps_shine(&sim->effects, p->scene);
    if (p->ground != OW_PICTURE_NONE) ow_anim_walk(&p->level, p->ground, &view, picture_clock(sim));
    if (p->sky != OW_PICTURE_NONE) picture_sky(sim, &view);
    view.range = range;
    ow_ai_picture(sim, &view, picture_clock(sim));
    ow_looks_collect(sim, &view, picture_clock(sim));
    if (sim->peers != NULL) picture_peers(sim, &view);
    else if (sim->mission.multiplayer) picture_pilots(sim, &view);
    else picture_player(sim, &sim->player, sim->suit_model[sim->player.combat.gender != 0], &view,
                        ow_ai_player_pose(sim));
    picture_marks(sim, &view);
    ow_anim_walk_restless(&p->level, picture_clock(sim));
    for (i = 0u; i < p->model_count; i++) ow_anim_walk_restless(&p->models[i], picture_clock(sim));
    ow_ai_wings(sim);
    sim->rng_pictured = sim->rng_state;
    picture_effects(sim, &view);
    ow_panel_finish(sim, turned);
}

void ow_picture_zone(ow_sim *sim, uint32_t zone)
{
    picture_open(sim);
    ow_anim_zone(&sim->picture.level, zone, picture_clock(sim));
}

void ow_picture_pieces(ow_sim *sim, const ow_dpc_scene *scene, int part, const int32_t pos[3], ow_anim_pieces *pieces)
{
    ow_anim_model *model;
    picture_open(sim);
    model = ow_picture_model(sim, scene);
    if (model != NULL)
        ow_anim_walk_through(model, part > 0 ? model->parts[part] : scene->root_offset, pos, picture_clock(sim), pieces);
}

void ow_picture_level_pieces(ow_sim *sim, uint32_t node, const int32_t pos[3], ow_anim_pieces *pieces)
{
    picture_open(sim);
    ow_anim_walk_through(&sim->picture.level, node, pos, picture_clock(sim), pieces);
}
