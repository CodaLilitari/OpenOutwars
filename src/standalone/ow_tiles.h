#ifndef OW_TILES_H
#define OW_TILES_H

/* OpenOutwars: the original's software renderer.
 *
 *   - 0x4F9B24 sw_view_setup, 0x4F97D4 sw_tiles_begin     ow_tiles_begin
 *   - 0x4F9FC4 packet_submit_software                      ow_tiles_draw
 *   - 0x4FB8B4 edge_prepare, 0x510790 edge_scan            tl_edges
 *   - 0x4FBDE4 solid_queue, 0x4FC048 solid_fill            tl_flat
 *   - 0x4FA657, 0x4FBF38 textured_queue                    tl_affine
 *   - 0x4FC22C sw_perspective_lit, 0x4FCF3C _mask          tl_deep
 *   - 0x511980 sw_draw_mmx, 0x4FD83C sw_draw_overlap,
 *     0x4FDCA4 sw_draw_mask                                tl_texture, tl_behind, tl_shade
 *   - 0x4FDF0C sw_line                                     tl_line
 *   - 0x4FE2E0                                             tl_make_masks
 *
 * The picture is cut into tiles of eight by eight dots. Each remembers which
 * of its dots nobody has covered yet, one bit for each, and what is nearest
 * is drawn first. So no dot gets a colour twice. A polygon's edges take from
 * a tile's bits what lies outside of them; what is left of it and still free
 * is drawn, tile by tile. A texture lies the right way at the corners of the
 * tiles, and evenly between them.
 *
 * It needs no graphics card and gives the same dots everywhere. */

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What a polygon is made of (0x13FAE24) */
#define OW_POLY_TEXTURED 0x0001u
#define OW_POLY_SHADOW   0x0002u /* it has no colour of its own, and what is behind it is half as bright */
#define OW_POLY_KEYED    0x0008u /* the texture's colour 255 is a hole */
#define OW_POLY_DEEP     0x0010u /* the texture gets smaller with the distance */
#define OW_POLY_SPRITE   0x0020u
#define OW_POLY_CLEAR    0x0040u /* no fog lies over it */
#define OW_POLY_LAMP     0x4000u /* a light shines on it */

enum { OW_POLY_CORNERS = 16 };

/* What goes on evenly over a polygon when it is divided by the distance */
enum { OW_PLANE_U, OW_PLANE_V, OW_PLANE_X, OW_PLANE_Y, OW_PLANE_Z, OW_PLANE_NEAR, OW_PLANES };

/* A place in the picture is counted in 32nds of a dot, and begins at 512. */
typedef struct ow_poly {
    uint32_t flags;
    int32_t  count;                       /* of its corners; 2 are a line */
    int32_t  corners[OW_POLY_CORNERS][2];
    uint16_t colour;                      /* without a texture */
    int32_t  texture;
    int32_t  lamp;                        /* which light */
    float    range;                       /* where the fog is so thick that nothing is to be seen */
    float    nearest, farthest;
    float    from[2];                     /* where the planes begin, less half a dot, */
    float    plane[OW_PLANES][3];         /* what each has there, and more for a 32nd to the right and down */
    int32_t  level;                       /* without the depth: how much fog, 256 for a step, */
    int32_t  uv[3][2], at[3][2];          /* and three corners, in the texture and in the picture */
} ow_poly;

/* A texture (0x12888F8): the numbers of its colours, and 32 lists of 256
 * colours. The first 16 get brighter towards the beginning; from the 17th on,
 * which is the plain one, there is more and more fog. */
typedef struct ow_tiles_texture {
    const uint8_t  *dots;
    const uint16_t *plain; /* the 17th list */
    uint32_t        width, height;
} ow_tiles_texture;

/* A light near by (0x1329050) */
typedef struct ow_tiles_lamp {
    float reach, bright, weaker; /* +0x6C, +0x70, +0x78 */
} ow_tiles_lamp;

typedef struct ow_tiles ow_tiles;

ow_tiles *ow_tiles_new(void);
void      ow_tiles_free(ow_tiles *t);

/* Where to draw: the picture, how many dots there are from a line to the next
 * one, and the part of it that may change. Every dot of it is free again. */
void ow_tiles_begin(ow_tiles *t, uint16_t *picture, int32_t pitch, int32_t width, int32_t height,
                    int32_t left, int32_t right, int32_t top, int32_t bottom);

/* Full-width panel views, first the background and then the overlay. */
void ow_tiles_begin_panel(ow_tiles *t, uint16_t *picture, int32_t width, int32_t height, int overlay);

/* After the overlay, switch to the shorter scene without reopening any
 * covered dots. bottom is the last row (inclusive), as in ow_tiles_begin. */
void ow_tiles_scene(ow_tiles *t, int32_t bottom);

/* As in ow_mesh_frame, 0 high, 1 medium, 2 low. The two lower settings
 * share full opaque rows. Only low disables the shadow pass. */
void ow_tiles_reduction(ow_tiles *t, int reduction);

/* What the numbers of textures and lights stand for */
void ow_tiles_use(ow_tiles *t, const ow_tiles_texture *textures, int32_t texture_count,
                  const ow_tiles_lamp *lamps, int32_t lamp_count);

/* The next one, which is behind all others so far */
void ow_tiles_draw(ow_tiles *t, const ow_poly *p);

/* Whether nobody has drawn that dot yet */
int ow_tiles_is_open(const ow_tiles *t, int32_t x, int32_t y);

#ifdef __cplusplus
}
#endif

#endif /* OW_TILES_H */
