#ifndef OW_SCENE_H
#define OW_SCENE_H

/* OpenOutwars: what of the level and of all who are in it is in view in a
 * frame, as the original collects it before it draws.
 *
 *   - 0x4E1498, 0x4E1750 view_transform                ow_scene_begin
 *   - 0x4DF338 render_collect, 0x4CC630                ow_scene_owner
 *   - 0x4DDB1C render_hierarchy                        ow_scene_turn, ow_scene_mesh
 *   - 0x4C576C, 0x4C56B0                               ow_scene_begin
 *
 * It takes no more than 1,000 meshes and 400 matrices. Whoever comes later is
 * not to be seen, or stands as the last one did. */

#include "standalone/ow_mesh.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { OW_SCENE_MESHES = 1000, OW_SCENE_TURNS = 400, OW_SCENE_OWNERS = 196 };
/* What hangs in the air by itself, and what has broken: as many as there can be */
enum { OW_SCENE_SPRITES = 640, OW_SCENE_BROKEN = 64 };

/* The part of the screen that shows the scene, in dots */
enum { OW_SCENE_WIDTH = 640, OW_SCENE_HEIGHT = 404 };

typedef struct ow_scene {
    ow_mesh_frame frame; /* without the textures, the lamps and the air, which are not its business */
    ow_mesh_seen  meshes[OW_SCENE_MESHES];
    uint32_t      mesh_count;
    int32_t       turns[OW_SCENE_TURNS + 1][9];
    int32_t       turn;
    ow_mesh_owner owners[OW_SCENE_OWNERS];
    int32_t       owner; /* whose turn it is, or -1 */
    ow_mesh_sprite sprites[OW_SCENE_SPRITES]; /* their textures are the level's */
    uint32_t      sprite_count;
    ow_mesh_broken broken[OW_SCENE_BROKEN];
    uint32_t      broken_count;
    int32_t       even[9]; /* the matrix of what is not turned */
} ow_scene;

/* The view's projection, also used by the panel in a headless game. */
void ow_scene_projection(const int32_t turned[9], int32_t out[9]);

/* Nothing yet, looked at from there, with an angles' matrix */
void ow_scene_begin(ow_scene *scene, const int32_t from[3], const int32_t turned[9]);

/* The next one whose model is gone through, and how he is turned, or NULL for
 * the level itself. Returns the number of his matrix. */
int32_t ow_scene_owner(ow_scene *scene, const ow_mesh_owner *owner, const int32_t turned[9]);

/* A part of him that is turned by itself: the number of its matrix */
int32_t ow_scene_turn(ow_scene *scene, int32_t from, const int32_t turned[9]);

/* A mesh of his in view */
void ow_scene_mesh(ow_scene *scene, const ow_mesh_model *model, uint32_t node, const int32_t at[3], int32_t shift,
                   int32_t turn);

/* What is drawn after them all, in this order */
void ow_scene_sprite(ow_scene *scene, const ow_mesh_sprite *sprite);
void ow_scene_broken(ow_scene *scene, const ow_mesh_broken *broken);

#ifdef __cplusplus
}
#endif

#endif /* OW_SCENE_H */
