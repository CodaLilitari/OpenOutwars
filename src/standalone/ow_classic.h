#ifndef OW_CLASSIC_H
#define OW_CLASSIC_H

/* OpenOutwars: the picture as the original's software renderer makes it, dot
 * by dot, without a graphics card.
 *
 *   ow_picture.h   goes through the level and through all who are in it, and
 *   ow_scene.h     keeps what the original would draw of them.
 *   ow_mesh.h      makes polygons of that, in the order of their distance,
 *   ow_textures.h  has their colours, in every light and fog, and
 *   ow_tiles.h     draws them.
 *
 * This holds it all together. */

#include "standalone/ow_mesh.h"
#include "standalone/ow_scene.h"
#include "standalone/ow_textures.h"
#include "standalone/ow_tiles.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

enum { OW_PANEL_HEIGHT = 480 };

typedef struct ow_classic {
    ow_scene     scene;    /* what the simulation is asked for (ow_classic_watch) */
    ow_textures  textures;
    ow_mesh_list list;     /* the last picture's polygons */
    ow_tiles    *tiles;
    uint16_t    *picture;  /* RGB565, with room for the full-height panel */
    uint16_t    *over;     /* the same of ow_classic_over */
    const uint16_t *shown; /* the last one of both, for the text on it (ow_hud_software) */
    uint64_t     panel_tick; /* last picture with the fixed instrument panel */
    uint32_t     begun;    /* the mission whose textures these are (ow_picture.h) */
} ow_classic;

/* NULL without memory */
ow_classic *ow_classic_new(void);
void        ow_classic_free(ow_classic *c);

/* From its next update on the simulation tells what is in view, or no more */
void ow_classic_watch(ow_classic *c, struct ow_sim *sim);
void ow_classic_leave(ow_classic *c, struct ow_sim *sim);

/* The polygons of the last update, in the order in which they are drawn. time:
 * microseconds of a clock that goes on, for the water. 0 without memory. */
int ow_classic_polygons(ow_classic *c, struct ow_sim *sim, uint64_t time);

/* Also retain the clipped floating-point faces for an accelerated draw.
 * extent is the half-size of the view at depth 1 in the collected frame. */
int ow_classic_faces(ow_classic *c, struct ow_sim *sim, uint64_t time, const float extent[2]);

/* The same as the original's Direct3D path has them, for a card: list.hard. The
 * order in which they are drawn goes the other way, from the last to the first. */
int ow_classic_hard(ow_classic *c, struct ow_sim *sim, uint64_t time);

/* The same as a picture, or NULL */
const uint16_t *ow_classic_draw(ow_classic *c, struct ow_sim *sim, uint64_t time);

/* The same with an optional cockpit (640 x 480 before Windows text).
 * Successive full pictures keep the lower instrument panel between updates. */
const uint16_t *ow_classic_draw_frame(ow_classic *c, struct ow_sim *sim, uint64_t time, int cockpit);

/* The cockpit alone, over a scene that somebody else draws: 640 x 480, and 0
 * where that is to be seen. What is black in it is not quite black. NULL
 * without memory. */
const uint16_t *ow_classic_over(ow_classic *c, struct ow_sim *sim);

/* Paint the panel into the same 640 x 480 buffer each time. The scene
 * follows, drawing just the dots that the instruments left open. */
void ow_classic_cockpit(ow_classic *c, const struct ow_sim *sim, uint16_t *pixels);

#ifdef __cplusplus
}
#endif

#endif /* OW_CLASSIC_H */
