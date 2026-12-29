#ifndef OW_EFFECTS_H
#define OW_EFFECTS_H

/* OpenOutwars: what smokes, burns and glows.
 *
 *   - 0x431C78 and the like, 0x4D3914                    ow_effects_open
 *   - 0x431EC8 particle_spawn                            ow_fx_cloud_new
 *   - 0x431E0C particle_spawn_vel                        ow_fx_cloud_up
 *   - 0x431E54 explosion_particle_spawn                  ow_fx_burst
 *   - 0x431F88 particles_step                            ow_fx_clouds_step
 *   - 0x4320C0 particles_draw                            ow_fx_clouds_show
 *   - 0x4E7020 nuke_create and the five after it         ow_fx_lamp_new, _set, _move, _free
 *   - 0x4E6E88 prepare_lights                            ow_fx_lamps_look
 *   - 0x437D1C, 0x433DC0, 0x433DF4, 0x433E68             ow_effects_open, ow_fx_mark_put
 *
 * A cloud is a picture that faces the eye, or rather a row of them, one after
 * the other. A burst gives light as well. There are 100 clouds and 16 lights,
 * and who finds no free place gets none. The pictures are in the level's own
 * file: some of its models have numbers that say what they are for.
 *
 * Nobody can touch any of this, and it takes no random numbers. */

#include "standalone/ow_formats.h"
#include "standalone/ow_scene.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What the pictures are for */
typedef enum ow_fx_album_id {
    OW_FX_CLOUD, OW_FX_CHIP, OW_FX_FLARE, OW_FX_BEAM, OW_FX_BOLT, OW_FX_RIBBON, OW_FX_ITEM, OW_FX_ALBUMS
} ow_fx_album_id;

/* The clouds that somebody makes */
enum {
    OW_CLOUD_BLAST    = 2,
    OW_CLOUD_BLAST_2  = 3,
    OW_CLOUD_PLASMA   = 4,
    OW_CLOUD_PUFF     = 7,
    OW_CLOUD_SPARKS   = 8,
    OW_CLOUD_STING    = 9,
    OW_CLOUD_SEEKER   = 10,
    OW_CLOUD_BLOOD    = 12,
    OW_CLOUD_SMOKE    = 13, /* rises */
    OW_CLOUD_FLAMES   = 18, /* stand upright, and end only when the fire does */
    OW_CLOUD_TRAIL    = 20,
    OW_CLOUD_ARRIVAL  = 21,
    OW_CLOUD_BUBBLES  = 22
};

enum { OW_FX_CLOUDS = 100, OW_FX_LAMPS = OW_MESH_LAMPS, OW_FX_ROWS = 30, OW_FX_PICTURES = 240, OW_FX_MODELS = 21 };

#define OW_FX_NOWHERE 0xFFFFFFFFu

/* Models of the level that somebody puts somewhere: two for where a Hydran has
 * burst, one for a falling tower, and what flies off a dying player */
typedef enum ow_fx_mark_id { OW_MARK_BURST, OW_MARK_BURST_2, OW_MARK_TOWER, OW_MARK_LOST, OW_FX_MARKS } ow_fx_mark_id;

/* A picture: a part of a texture, which is counted from the level's first one */
typedef struct ow_fx_picture {
    uint8_t  part[4];
    uint16_t texture;
} ow_fx_picture;

typedef struct ow_fx_album {
    ow_fx_picture pictures[OW_FX_PICTURES];
    int32_t       used;
    uint8_t       first[OW_FX_ROWS], count[OW_FX_ROWS];
} ow_fx_album;

typedef struct ow_fx_cloud {
    uint8_t  on;
    uint8_t  kind;
    uint8_t  picture;
    uint8_t  waited; /* how long it has shown that */
    uint8_t  again;  /* how often the row begins anew */
    uint16_t size;
    int16_t  grows;  /* with every picture */
    int32_t  pos[3], vel[3];
    int32_t  lamp;   /* +0x2C: its light, or -1. Whoever comes to this place later without one goes on with it. */
} ow_fx_cloud;

typedef struct ow_fx_lamp {
    uint8_t on;
    uint8_t bounded; /* what it reaches has no other light */
    int32_t pos[3];
    int32_t level;
    int32_t reach;
    int     seen;    /* 0x4E6E88, by the last look: it shines into the view, */
    float   at[3];   /* and is there from the eye */
} ow_fx_lamp;

typedef struct ow_fx_mark {
    uint32_t node;    /* in the level's file, or OW_FX_NOWHERE */
    uint8_t  shown;
    uint8_t  begins;  /* it has just been put there: from its next picture on it goes through what there is to see */
    int32_t  at[3];
    int16_t  ang[3];
} ow_fx_mark;

typedef struct ow_effects {
    ow_fx_album albums[OW_FX_ALBUMS];
    ow_fx_cloud clouds[OW_FX_CLOUDS];
    ow_fx_lamp  lamps[OW_FX_LAMPS];
    int         lit;     /* 0x52D2A0: one of them was in view */
    int32_t     lantern; /* the player's own light, or -1 */
    uint8_t     lantern_off;
    uint32_t    models[OW_FX_MODELS]; /* 0x6571F0: what shots look like, nodes of the level's file or OW_FX_NOWHERE */
    ow_fx_mark  marks[OW_FX_MARKS];
    uint8_t     found[OW_FX_MARKS]; /* 0xF90014: those that this level has, in the order of its walk */
    int32_t     found_count;
} ow_effects;

/* A mission begins: nothing is there but the pictures of its level (or NULL). */
void ow_effects_open(ow_effects *fx, const ow_dpc_scene *level);

/* Which picture of a row, or NULL */
const ow_fx_picture *ow_fx_picture_of(const ow_effects *fx, ow_fx_album_id album, int32_t row, int32_t number);
int32_t              ow_fx_pictures(const ow_effects *fx, ow_fx_album_id album, int32_t row);

/* A mark is there from now on, and begins anew. */
void ow_fx_mark_put(ow_effects *fx, ow_fx_mark_id mark, const int32_t pos[3]);

/* A cloud there, so wide to each side; the same that goes up by up; and one
 * with a light. NULL without a free place or its pictures, and without fx. */
ow_fx_cloud *ow_fx_cloud_new(ow_effects *fx, const int32_t pos[3], int32_t size, int32_t kind);
void         ow_fx_cloud_up(ow_effects *fx, const int32_t pos[3], int32_t up, int32_t size, int32_t kind);
ow_fx_cloud *ow_fx_burst(ow_effects *fx, const int32_t pos[3], int32_t size, int32_t kind, int32_t bright);

/* A light there, that reaches so far. Returns its number, or -1. */
int32_t ow_fx_lamp_new(ow_effects *fx, const int32_t pos[3], int32_t reach, int32_t bright);
void    ow_fx_lamp_set(ow_effects *fx, int32_t lamp, int32_t bright);
void    ow_fx_lamp_move(ow_effects *fx, int32_t lamp, const int32_t pos[3]);
void    ow_fx_lamp_free(ow_effects *fx, int32_t lamp);

/* They go on by a frame. */
void ow_fx_clouds_step(ow_effects *fx, int32_t ticks);

/* What there is to see of it goes into the scene. The lights shine on it as
 * they were seen a frame ago (ow_fx_lamps_shine), and are looked at anew when
 * everything has been collected (ow_fx_lamps_look). */
void ow_fx_show(const ow_effects *fx, ow_scene *scene, ow_fx_album_id album, int32_t row, int32_t number,
                ow_mesh_sprite *sprite);
void ow_fx_clouds_show(const ow_effects *fx, ow_scene *scene);
void ow_fx_lamps_shine(const ow_effects *fx, ow_scene *scene);
void ow_fx_lamps_look(ow_effects *fx, ow_scene *scene);

#ifdef __cplusplus
}
#endif

#endif /* OW_EFFECTS_H */
