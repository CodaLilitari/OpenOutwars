#ifndef OW_MESH_H
#define OW_MESH_H

/* OpenOutwars: from the meshes that are in view to polygons in the picture.
 *
 *   - 0x4D4EA4 render_mesh                              ow_mesh_draw
 *   - 0x4D7E70 sprite_submit                            ow_mesh_sprite_draw
 *   - 0x4E427C, what has broken into pieces             ow_mesh_broken_draw
 *   - 0x4C5FF8 vec3_xform_f16, 0x4C623C vec3_project    mh_seen, mh_project
 *   - 0x4D6E10 sprite_point, 0x4D6F40 sprite_segment    mh_point, mh_segment
 *   - 0x4D7270 project_corner                           mh_shadow
 *   - 0x4D7504 uv_pair, 0x4D77AC uv_waves               mh_waves
 *   - 0x4D5BD4 clip_plane                               mh_clip
 *   - 0x4D6884 light_accumulate                         mh_lamps
 *   - 0x4D5E70 polygon_gradients, 0x4D638C              mh_poly
 *   - 0x4D7950 packet_d3d                               mh_hard
 *   - 0x4D5DD0 depth_quantize, 0x4F3150, 0x4F32EC       mh_depth, ow_mesh_order
 *
 * A mesh is a list of corners and one of polygons. A polygon has three to
 * seven corners, or it is a sprite: a picture that always faces the eye,
 * around one of the mesh's corners, or a beam along one. What looks away is
 * left out, the rest is cut off at the edges of the picture, and all of it is
 * sorted by how far its farthest corner is, but not by more than 4,096 steps.
 *
 * Everything is calculated as it is there (ow_tiles.c), so that ow_tiles.h
 * makes the same picture of it. */

#include "standalone/ow_tiles.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The file that a mesh is in, as it was read */
typedef struct ow_mesh_model {
    const uint8_t *raw;
    uint32_t       size;
    uint32_t       base;     /* where the file's own addresses begin */
    int32_t        textures; /* the number of its first texture, or -1 as long as it has none */
} ow_mesh_model;

/* Whose the mesh is */
typedef struct ow_mesh_owner {
    int32_t at[3];  /* +0xEC: where he stands */
    int32_t depth;  /* +0x00: all of him is as far away as that, or 0 */
    int32_t behind; /* +0x04: so much farther than he is, for the order */
    int16_t fog;    /* +0x168: the fog is so many times as thick for him, or 0 */
    uint8_t shadow; /* +0x16C is 101: he is drawn flat on the ground */
    uint8_t sky;    /* what is drawn without fog, however far it is */
} ow_mesh_owner;

/* A mesh in view (0x12BA6D8) */
typedef struct ow_mesh_seen {
    const ow_mesh_model *model;
    uint32_t node;  /* where it is in the file */
    int32_t  at[3]; /* from the eye */
    int32_t  shift; /* a unit of its numbers is one of so many halves */
    int32_t  turn;  /* which of the frame's matrices */
    int32_t  owner; /* and which of its owners */
} ow_mesh_seen;

/* 0x12888F8 */
typedef struct ow_mesh_texture {
    ow_tiles_texture picture;
    uint8_t          keyed; /* +0x10: its colour 255 is a hole */
    uint8_t          lit;   /* +0x14: a light shines on it */
    uint8_t          rough; /* +0x2C: a card does not mix its dots */
} ow_mesh_texture;

/* 0x1329050 */
typedef struct ow_mesh_lamp {
    int           on;      /* it shines, and into the view */
    int           bounded; /* +0x50: what it reaches has no other light */
    float         at[3];   /* +0x54: from the eye */
    ow_tiles_lamp shine;
} ow_mesh_lamp;

/* A picture that hangs in the air by itself (the record that 0x4D4E18 gets) */
typedef struct ow_mesh_sprite {
    int32_t  at[3];   /* where it is, */
    int32_t  to[3];   /* and the other end of a beam */
    int32_t  wide, high; /* how far it goes to each side */
    int32_t  behind;  /* so much farther than it is, for the order */
    int32_t  texture; /* its number in the frame's table, or -1 */
    uint32_t colour;  /* without one */
    uint8_t  through; /* a card lets what is behind it through, */
    uint8_t  mode;    /* in this way (OW_HARD_MIXED) */
    uint8_t  part[4]; /* which part of the texture: its place, how wide and how high */
    uint8_t  first;   /* which corner of that comes first */
    uint8_t  beam;
} ow_mesh_sprite;

/* A mesh that has broken into eight pieces (0x12D7784) */
typedef struct ow_mesh_broken {
    const ow_mesh_model *model;
    uint32_t node;
    int32_t  at[3];  /* where it was */
    int32_t  shift;
    const int32_t (*gone)[3]; /* how far each piece has gone */
    const int32_t *turned;
} ow_mesh_broken;

enum {
    OW_MESH_LAMPS = 16,
    OW_MESH_SHIFT = 5 /* 0x52D1E8: a unit of the picture is 32 of the level's, for lamps and for what hangs in the air */
};

/* The GPU uses the positions and UVs before rounding to software scanlines.
 * The coordinates are in the view used by ow_scene_projection, U and V in
 * 4096ths of a texel. Only a draw with clip_extents requests this storage. */
typedef struct ow_mesh_vertex {
    float p[3], uv[2];
} ow_mesh_vertex;

typedef struct ow_mesh_face {
    ow_mesh_vertex vertices[OW_POLY_CORNERS];
} ow_mesh_face;

/* What the original's Direct3D path hands to the card (0x4D7950): corners that
 * are in the picture already, so that only the filling is left to do. A
 * picture of these is drawn from the farthest to the nearest, without a depth
 * buffer (0x4F1564). */
typedef struct ow_hard_corner {
    float    x, y;    /* in dots */
    float    z, rhw;  /* how far away, and one by that */
    uint32_t colour;  /* alpha, red, green and blue, by which the texture is multiplied */
    uint32_t clear;   /* the highest byte: how much the fog leaves of it */
    float    uv[2];   /* 1 for a whole texture */
} ow_hard_corner;

/* How it goes over what is there (0x4F0DEC) */
enum {
    OW_HARD_MIXED  = 0, /* by its alpha. 1 is the same */
    OW_HARD_DARKER = 2, /* the alpha says how much of what is there goes, and nothing comes */
    OW_HARD_SOLID  = 3,
    OW_HARD_HOLES  = 4  /* by its alpha, which is the texture's: colour 255 is a hole */
};

typedef struct ow_hard_poly {
    ow_hard_corner corners[OW_POLY_CORNERS];
    int32_t        count;
    int32_t        texture; /* or -1 */
    uint8_t        mode;
    uint8_t        foggy;
} ow_hard_poly;

/* What a frame is looked at with */
typedef struct ow_mesh_frame {
    int32_t  at[3];      /* the scene from the eye */
    int32_t  turned[9];  /* the eye's matrix; its first two rows are too long */
    float    longer[2];  /* by so much */
    float    centre[2], scale[2]; /* 0xF8D350: from there into the picture, in 32nds of a dot */
    float    end;        /* 0x52D1D8: nothing is drawn beyond */
    float    fog;        /* 0x52D414: and where the fog takes everything, */
    uint32_t fog_colour; /* 0x52D2AC */
    uint8_t  foggy;      /* 0x52D410: if there is any */
    uint8_t  lit;        /* 0x52D2A0: whether lamps count */
    uint8_t  reduction;  /* Detail Level in the registry: 0 high, 1 medium, 2 low */
    uint8_t  fog_disabled; /* the player's setting, separate from the mission */
    int32_t  waves[2];   /* 0x1291D5C, 0x1291D60: how far the water is, in 4096ths of a turn */
    const int32_t (*turns)[9];
    const ow_mesh_owner   *owners;
    const ow_mesh_texture *textures;
    int32_t                texture_count;
    ow_mesh_lamp           lamps[OW_MESH_LAMPS];
    const float           *clip_extents; /* optional half-width and height at depth 1 */
    uint8_t                hard;         /* the list keeps what a card gets as well */
} ow_mesh_frame;

/* The polygons of a frame */
typedef struct ow_mesh_list {
    ow_poly  *polys;
    uint16_t *depths; /* the nearest ones have the lowest */
    uint32_t *order;  /* and how they are drawn */
    uint32_t  count, room;
    int32_t   behind; /* 0x1291DAC, 0x1291D8C: what the last one has left for one that says nothing of it */
    int       clear;
    ow_mesh_face *faces; /* indexed like polys when clip_extents was set */
    uint32_t      face_room;
    ow_hard_poly *hard;  /* the same when the frame was hard */
    uint32_t      hard_room;
} ow_mesh_list;

void ow_mesh_list_free(ow_mesh_list *list);

/* 0x4C6084, 0x4E6EE9: where a place is from the eye, in the picture's units */
void ow_mesh_place(const ow_mesh_frame *frame, const int32_t at[3], float out[3]);

/* The polygons of a mesh go to the end of the list. 0 without memory. */
int  ow_mesh_draw(const ow_mesh_frame *frame, const ow_mesh_seen *mesh, ow_mesh_list *list);
int  ow_mesh_sprite_draw(const ow_mesh_frame *frame, const ow_mesh_sprite *sprite, ow_mesh_list *list);
int  ow_mesh_broken_draw(const ow_mesh_frame *frame, const ow_mesh_broken *broken, ow_mesh_list *list);

/* The nearest first, and of two as near as each other the one that came first */
void ow_mesh_order(ow_mesh_list *list);

#ifdef __cplusplus
}
#endif

#endif /* OW_MESH_H */
