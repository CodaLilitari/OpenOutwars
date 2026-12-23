#ifndef OW_PICTURE_H
#define OW_PICTURE_H

/* OpenOutwars: what the drawing of a picture does to the game.
 *
 * After each update the original goes through the level and through the models
 * of all who are to be seen (render_collect, 0x4DF338). Whatever moves by
 * itself in them (ow_anim.h) goes on when it comes by: doors, eyes, the jets'
 * flames. The next update meets the level as it is then, and the random
 * numbers that it takes on its way are gone. So the port does the same after
 * each of its updates, with the original's view, whether it draws anything or
 * not. What somebody really sees on his screen makes no difference to the game.
 *
 * In an update a place can have a command for such a part, and whoever breaks
 * into pieces is gone through as well (0x4DF6CC). */

#include "standalone/ow_anim.h"

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

#define OW_PICTURE_MODELS 32

/* The switches of a suit's model, by how far their ids are after its own:
 * the wings, the jets' flame, the flash of the gun, how far the wings are
 * open, and the torso, whole or damaged */
enum { OW_SUIT_GLIDER = 2, OW_SUIT_JETS = 3, OW_SUIT_FLASH = 4, OW_SUIT_WINGS = 5, OW_SUIT_HURT = 8 };

typedef struct ow_picture {
    ow_anim_clock clock;
    ow_anim_model level;
    ow_anim_model models[OW_PICTURE_MODELS]; /* of the units and the suits, those without any such part as well */
    uint32_t      model_count;
    int           open;
    int           figure; /* the player's own was to be seen in the last one */
} ow_picture;

/* A mission begins, and nothing has moved yet. */
void ow_picture_reset(struct ow_sim *sim);

/* The next one, after an update */
void ow_picture_step(struct ow_sim *sim);

/* The file of a unit or a suit as the last one has left it, or NULL */
ow_anim_model *ow_picture_model(struct ow_sim *sim, const ow_dpc_scene *scene);

/* Somebody is in a volume of the level that has a command for a node. */
void ow_picture_zone(struct ow_sim *sim, uint32_t zone);

/* What stands there breaks into pieces: the model of a unit or a suit, or only
 * the part of it with the id that many after the root's; */
void ow_picture_pieces(struct ow_sim *sim, const ow_dpc_scene *scene, int part, const int32_t pos[3]);
/* or a node of the level, with all that hangs from it. */
void ow_picture_level_pieces(struct ow_sim *sim, uint32_t node, const int32_t pos[3]);

#ifdef __cplusplus
}
#endif

#endif /* OW_PICTURE_H */
