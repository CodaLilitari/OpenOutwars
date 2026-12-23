/* OpenOutwars: what the drawing of a picture does to the game. See ow_picture.h. */
#include "standalone/ow_picture.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_sim.h"

#include <string.h>

static ow_anim_clock *picture_clock(ow_sim *sim)
{
    sim->picture.clock.seed = &sim->rng_state;
    return &sim->picture.clock;
}

void ow_picture_reset(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    uint32_t i;
    ow_anim_model_close(&p->level);
    for (i = 0u; i < p->model_count; i++) ow_anim_model_close(&p->models[i]);
    memset(p, 0, sizeof *p);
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

/* All the files of the mission are there from the start: some of what is in
 * them moves before anybody comes. */
static void picture_open(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    uint32_t i;
    if (p->open) return;
    p->open = 1;
    if (sim->has_dpc) (void)ow_anim_level_open(&p->level, &sim->dpc);
    for (i = 0u; i < 2u; i++) (void)ow_picture_model(sim, sim->suit_model[i]);
    for (i = 0u; i < sim->unit_count; i++) (void)ow_picture_model(sim, sim->actor_model[i]);
}

/* 0x474640: how a player's model stands, and then his shadow, which is as he
 * is but lies on the ground (0x42B670) */
static void picture_player(ow_sim *sim, const ow_sim_player *player, const ow_dpc_scene *suit, const ow_anim_view *view)
{
    ow_picture *p = &sim->picture;
    const ow_body_state *body = &player->combat.body;
    const int shadow = p->figure || body->dead != 0u;
    ow_anim_model *model = ow_picture_model(sim, suit);
    ow_anim_view his;
    p->figure = body->hidden == 0u && (body->dead != 0u || sim->camera.view != OW_VIEW_FIRST);
    if (model == NULL) return;
    if (p->figure) {
        ow_anim_model_show(model, OW_SUIT_HURT, player->hp < player->max_hp / 2);
        ow_anim_model_show(model, OW_SUIT_JETS, body->jet_active != 0u);
        ow_anim_model_show(model, OW_SUIT_GLIDER, body->glider_active != 0u || body->glider_anim_cnt != 0);
        ow_anim_model_show(model, OW_SUIT_WINGS, body->glider_anim_cnt);
        ow_anim_look_at(view, body->figure, body->obj_rot, &his);
        ow_anim_walk(model, suit->root_offset, &his, picture_clock(sim));
    }
    if (shadow) {
        int32_t ground[3];
        memcpy(ground, body->figure, sizeof ground);
        ground[2] = body->ground_z;
        ow_anim_look_at(view, ground, body->obj_rot, &his);
        ow_anim_walk(model, suit->root_offset, &his, picture_clock(sim));
    }
}

void ow_picture_step(ow_sim *sim)
{
    ow_picture *p = &sim->picture;
    const int32_t range = (int32_t)sim->mission.atmo_raw.clip_range;
    int32_t from[3], turned[9];
    ow_anim_view view;
    uint32_t i;
    picture_open(sim);
    ow_anim_next_frame(&p->clock, sim->clock.dt_ticks);
    ow_sim_camera(sim, from, turned);
    ow_anim_look(&view, from, turned, sim->camera.reach > 0 ? sim->camera.reach : range);
    if (sim->has_dpc) ow_anim_walk(&p->level, sim->dpc.root_offset, &view, picture_clock(sim));
    view.range = range;
    ow_ai_picture(sim, &view, picture_clock(sim));
    picture_player(sim, &sim->player, sim->suit_model[sim->player.combat.gender != 0], &view);
    ow_anim_walk_restless(&p->level, picture_clock(sim));
    for (i = 0u; i < p->model_count; i++) ow_anim_walk_restless(&p->models[i], picture_clock(sim));
    ow_ai_wings(sim);
}

void ow_picture_zone(ow_sim *sim, uint32_t zone)
{
    picture_open(sim);
    ow_anim_zone(&sim->picture.level, zone, picture_clock(sim));
}

void ow_picture_pieces(ow_sim *sim, const ow_dpc_scene *scene, int part, const int32_t pos[3])
{
    ow_anim_model *model;
    picture_open(sim);
    model = ow_picture_model(sim, scene);
    if (model != NULL)
        ow_anim_walk_through(model, part > 0 ? model->parts[part] : scene->root_offset, pos, picture_clock(sim));
}

void ow_picture_level_pieces(ow_sim *sim, uint32_t node, const int32_t pos[3])
{
    picture_open(sim);
    ow_anim_walk_through(&sim->picture.level, node, pos, picture_clock(sim));
}
