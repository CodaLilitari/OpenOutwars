/* OpenOutwars: the original's own picture. See ow_classic.h. */
#include "standalone/ow_classic.h"

#include "standalone/ow_sim.h"
#include "renderer/ow_visual_mode.h"

#include <stdlib.h>
#include <string.h>

ow_classic *ow_classic_new(void)
{
    /* Every game can collect a scene. Only software draws need raster storage. */
    return calloc(1u, sizeof(ow_classic));
}

void ow_classic_free(ow_classic *c)
{
    if (c == NULL) return;
    ow_mesh_list_free(&c->list);
    ow_textures_free(&c->textures);
    ow_tiles_free(c->tiles);
    free(c->picture);
    free(c->over);
    free(c);
}

void ow_classic_watch(ow_classic *c, ow_sim *sim)
{
    sim->picture.scene = &c->scene;
}

void ow_classic_leave(ow_classic *c, ow_sim *sim)
{
    if (sim->picture.scene == &c->scene) sim->picture.scene = NULL;
}

static uint32_t cl_rgb(const uint8_t rgb[3])
{
    return (uint32_t)rgb[0] << 16 | (uint32_t)rgb[1] << 8 | (uint32_t)rgb[2];
}

/* The textures of a model come into the table when it is drawn for the first time. */
static void cl_model(ow_classic *c, ow_anim_model *m)
{
    if (m->raw == NULL || m->mesh.textures >= 0) return;
    m->mesh.textures = m->scene->tpc != NULL ? ow_textures_add(&c->textures, m->scene->tpc, m->scene->tpc_size) : 0;
    if (m->mesh.textures < 0) m->mesh.textures = 0;
}

static void cl_files(ow_classic *c, ow_sim *sim)
{
    const ow_p3_atmosphere *air = &sim->mission.atmosphere;
    uint32_t i;
    if (c->begun != sim->picture.missions) {
        ow_textures_free(&c->textures);
        ow_textures_begin(&c->textures, cl_rgb(air->fog_rgb), air->sw_fog_factor);
        c->begun = sim->picture.missions;
        c->panel_tick = 0u;
    }
    cl_model(c, &sim->picture.level);
    for (i = 0u; i < sim->picture.model_count; i++) cl_model(c, &sim->picture.models[i]);
}

/* 0x4E7EA8, 0x4E7F2C: a card has one fog for all three colours, which ends by
 * so much nearer as the three of the software renderer take away on average. */
static float cl_fog(const ow_sim *sim, float range, int hard)
{
    const float *thick = sim->mission.atmosphere.sw_fog_factor;
    const float mean = (float)(((double)thick[0] + thick[1] + thick[2]) * (1.0f / 6.0f));
    if (hard && mean > 0.0f) range = (float)((double)range / mean);
    return (float)ow_detail_truncate(range);
}

/* The mission's air, and the time */
static void cl_frame(ow_classic *c, const ow_sim *sim, uint64_t time, int hard)
{
    const ow_mis_atmosphere_raw *raw = &sim->mission.atmo_raw;
    const uint32_t beat = (uint32_t)time / 2441u * 100u;
    ow_mesh_frame *f = &c->scene.frame;
    const double scale = ow_detail_range_scale((uint32_t)OW_DETAIL_HIGH - f->reduction);
    /* A scripted camera supplies its own distances after the detail keys.
     * Clip is converted at 0x46D82C/0x46D8C2. Software fog goes through
     * a float first, then the same conversion at 0x4E7EC6. */
    f->end = (float)(sim->camera.reach > 0 ? sim->camera.reach
                    : ow_detail_truncate((int32_t)raw->clip_range * scale));
    f->fog = cl_fog(sim, sim->camera.fog > 0 ? (float)sim->camera.fog : (float)((int32_t)raw->fog_range * scale), hard);
    f->foggy = raw->fog_on != 0u && !f->fog_disabled;
    f->fog_colour = c->textures.fog_colour;
    f->waves[0] = (int32_t)(beat / 20u % 4095u); /* 0x4D4F2B */
    f->waves[1] = (int32_t)(beat / 29u % 4095u);
    f->textures = c->textures.all;
    f->texture_count = c->textures.count;
}

static int cl_polygons(ow_classic *c, ow_sim *sim, uint64_t time, const float extent[2], int hard);

int ow_classic_polygons(ow_classic *c, ow_sim *sim, uint64_t time)
{
    return ow_classic_faces(c, sim, time, NULL);
}

int ow_classic_faces(ow_classic *c, ow_sim *sim, uint64_t time, const float extent[2])
{
    return cl_polygons(c, sim, time, extent, 0);
}

int ow_classic_hard(ow_classic *c, ow_sim *sim, uint64_t time)
{
    return cl_polygons(c, sim, time, NULL, 1);
}

static int cl_polygons(ow_classic *c, ow_sim *sim, uint64_t time, const float extent[2], int hard)
{
    const ow_scene *scene = &c->scene;
    ow_mesh_frame frame;
    uint32_t i;
    cl_files(c, sim);
    cl_frame(c, sim, time, hard);
    frame = scene->frame;
    frame.clip_extents = extent;
    frame.hard = (uint8_t)hard;
    c->list.count = 0u;
    for (i = 0u; i < scene->mesh_count; i++)
        if (!ow_mesh_draw(&frame, &scene->meshes[i], &c->list)) return 0;
    for (i = 0u; i < scene->sprite_count; i++) {
        ow_mesh_sprite s = scene->sprites[i];
        if (s.texture >= 0) s.texture += sim->picture.level.mesh.textures;
        if (!ow_mesh_sprite_draw(&frame, &s, &c->list)) return 0;
    }
    for (i = 0u; i < scene->broken_count; i++)
        if (!ow_mesh_broken_draw(&frame, &scene->broken[i], &c->list)) return 0;
    ow_mesh_order(&c->list);
    return 1;
}

static int cl_picture(ow_classic *c)
{
    if (c->tiles == NULL) c->tiles = ow_tiles_new();
    if (c->picture == NULL) c->picture = calloc((size_t)OW_SCENE_WIDTH * OW_PANEL_HEIGHT, sizeof *c->picture);
    return c->tiles != NULL && c->picture != NULL;
}

/* The dots under the panel stay from one picture to the next */
static void cl_cockpit(ow_classic *c, const ow_sim *sim)
{
    if (c->panel_tick == 0u)
        memset(c->picture + OW_SCENE_WIDTH * OW_SCENE_HEIGHT, 0,
               (size_t)OW_SCENE_WIDTH * (OW_PANEL_HEIGHT - OW_SCENE_HEIGHT) * sizeof *c->picture);
    ow_classic_cockpit(c, sim, c->picture);
}

const uint16_t *ow_classic_over(ow_classic *c, ow_sim *sim)
{
    const uint16_t NEARLY = 0x0020u;
    int32_t x, y;
    if (!cl_picture(c)) return NULL;
    if (c->over == NULL) c->over = calloc((size_t)OW_SCENE_WIDTH * OW_PANEL_HEIGHT, sizeof *c->over);
    if (c->over == NULL) return NULL;
    cl_files(c, sim);
    ow_tiles_reduction(c->tiles, c->scene.frame.reduction);
    cl_cockpit(c, sim);
    for (y = 0; y < OW_PANEL_HEIGHT; y++)
        for (x = 0; x < OW_SCENE_WIDTH; x++) {
            const int32_t i = y * OW_SCENE_WIDTH + x;
            c->over[i] = y < OW_SCENE_HEIGHT && ow_tiles_is_open(c->tiles, x, y) ? 0u
                       : c->picture[i] == 0u ? NEARLY : c->picture[i];
        }
    c->shown = c->over;
    return c->over;
}

const uint16_t *ow_classic_draw(ow_classic *c, ow_sim *sim, uint64_t time)
{
    return ow_classic_draw_frame(c, sim, time, 0);
}

const uint16_t *ow_classic_draw_frame(ow_classic *c, ow_sim *sim, uint64_t time, int cockpit)
{
    ow_tiles_lamp lamps[OW_MESH_LAMPS];
    const uint32_t under = cl_rgb(sim->mission.atmosphere.bg_rgb);
    const uint16_t empty = (uint16_t)((under >> 8 & 0xF800u) | (under >> 5 & 0x7E0u) | (under >> 3 & 31u));
    uint32_t i;
    if (!cl_picture(c) || !ow_classic_polygons(c, sim, time)) return NULL;
    for (i = 0u; i < OW_MESH_LAMPS; i++) lamps[i] = c->scene.frame.lamps[i].shine;
    for (i = 0u; i < (uint32_t)OW_SCENE_WIDTH * OW_SCENE_HEIGHT; i++) c->picture[i] = empty;
    ow_tiles_reduction(c->tiles, c->scene.frame.reduction);
    if (cockpit) {
        cl_cockpit(c, sim);
    } else {
        ow_tiles_begin(c->tiles, c->picture, OW_SCENE_WIDTH, OW_SCENE_WIDTH, OW_SCENE_HEIGHT, 0, OW_SCENE_WIDTH - 1,
                       0, OW_SCENE_HEIGHT - 1);
    }
    ow_tiles_use(c->tiles, c->textures.pictures, c->textures.count, lamps, OW_MESH_LAMPS);
    for (i = 0u; i < c->list.count; i++) ow_tiles_draw(c->tiles, &c->list.polys[c->list.order[i]]);
    c->shown = c->picture;
    return c->picture;
}
