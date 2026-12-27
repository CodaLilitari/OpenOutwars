/* OpenOutwars: what is in view in a frame. See ow_scene.h. */
#include "standalone/ow_scene.h"

#include "standalone/ow_collide.h"

#include <string.h>

/* 0x4C5AA0: a times b, or times b with its rows as columns */
static void sc_product(const int32_t a[9], const int32_t b[9], int turned_over, int32_t out[9])
{
    int row, column, k;
    for (row = 0; row < 9; row += 3)
        for (column = 0; column < 3; column++) {
            uint32_t sum = 0u, sign;
            for (k = 0; k < 3; k++)
                sum += (uint32_t)a[row + k] * (uint32_t)b[turned_over ? column * 3 + k : k * 3 + column];
            sign = (sum & 0x80000000u) != 0u ? 0xFFF00000u : 0u;
            out[row + column] = (int32_t)(sum >> 12 | sign);
        }
}

void ow_scene_projection(const int32_t turned[9], int32_t out[9])
{
    /* 70 degrees across, and so much up and down that the dots are square: the
     * cotangents of half of each. What is up in the level is up in the picture,
     * whose lines go down. */
    static const int32_t PICTURE[9] = {5849, 0, 0, 0, 0, -9420, 0, 0xFFF, 0};
    sc_product(PICTURE, turned, 0, out);
}

void ow_scene_begin(ow_scene *scene, const int32_t from[3], const int32_t turned[9])
{
    static const int16_t EVEN[3] = {0, 0, 0};
    ow_mesh_frame *f = &scene->frame;
    int32_t even[9];
    int i;
    scene->mesh_count = scene->sprite_count = scene->broken_count = 0u;
    scene->turn = 0;
    scene->owner = -1;
    for (i = 0; i < 3; i++) f->at[i] = (int32_t)(0u - (uint32_t)from[i]);
    ow_scene_projection(turned, f->turned);
    ow_col_angles_to_matrix(EVEN, even);
    sc_product(f->turned, even, 1, scene->even);
    f->longer[0] = 5849.0f / 4096.0f;
    f->longer[1] = 9420.0f / 4096.0f;
    f->centre[0] = (float)(OW_SCENE_WIDTH / 2 * 32 + 512);
    f->centre[1] = (float)(OW_SCENE_HEIGHT / 2 * 32 + 512);
    f->scale[0] = (float)(OW_SCENE_WIDTH / 2 * 32) - 0.5f;
    f->scale[1] = (float)(OW_SCENE_HEIGHT / 2 * 32) - 0.5f;
    f->clip_extents = NULL;
    f->turns = (const int32_t (*)[9])scene->turns;
    f->owners = scene->owners;
}

int32_t ow_scene_owner(ow_scene *scene, const ow_mesh_owner *owner, const int32_t turned[9])
{
    if (scene->owner >= 0 && scene->turn < OW_SCENE_TURNS) scene->turn++;
    if (scene->owner + 1 < OW_SCENE_OWNERS) scene->owner++;
    scene->owners[scene->owner] = *owner;
    if (turned == NULL)
        memcpy(scene->turns[scene->turn], scene->frame.turned, sizeof scene->turns[0]);
    else
        sc_product(scene->frame.turned, turned, 1, scene->turns[scene->turn]);
    return scene->turn;
}

int32_t ow_scene_turn(ow_scene *scene, int32_t from, const int32_t turned[9])
{
    if (scene->turn < OW_SCENE_TURNS) {
        scene->turn++;
        sc_product(scene->turns[from], turned, 1, scene->turns[scene->turn]);
    }
    return scene->turn;
}

void ow_scene_mesh(ow_scene *scene, const ow_mesh_model *model, uint32_t node, const int32_t at[3], int32_t shift,
                   int32_t turn)
{
    ow_mesh_seen *m;
    if (scene->mesh_count >= OW_SCENE_MESHES) return;
    m = &scene->meshes[scene->mesh_count++];
    m->model = model;
    m->node = node;
    memcpy(m->at, at, sizeof m->at);
    m->shift = shift;
    m->turn = turn;
    m->owner = scene->owner;
}

void ow_scene_sprite(ow_scene *scene, const ow_mesh_sprite *sprite)
{
    if (scene->sprite_count < OW_SCENE_SPRITES) scene->sprites[scene->sprite_count++] = *sprite;
}

void ow_scene_broken(ow_scene *scene, const ow_mesh_broken *broken)
{
    if (scene->broken_count == OW_SCENE_BROKEN) return;
    scene->broken[scene->broken_count] = *broken;
    scene->broken[scene->broken_count++].turned = scene->even;
}
