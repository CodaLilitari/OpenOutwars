#ifndef OW_ANIM_H
#define OW_ANIM_H

/* OpenOutwars: the parts of a model that move by themselves (opcode 3), and
 * the look at the scene that keeps them going.
 *
 *   - 0x4DEF30 node_cycle, 0x4DEFB0 node_bounce,
 *     0x4DF040 node_random, 0x4DF0B4 node_weighted,
 *     0x4DF154 node_delay                             ow_anim_advance
 *   - 0x4DF204 node_command                           ow_anim_command
 *   - 0x4DF30C render_latch_frame                     ow_anim_next_frame
 *   - 0x4E1498, 0x4E1750 view_transform               ow_anim_look
 *   - 0x4CC630 render_part_transform                  ow_anim_look_at
 *   - 0x4DDB1C render_hierarchy, 0x4DE950             ow_anim_walk
 *   - 0x4E4B08 shatter_spawn, 0x4DF6CC                ow_anim_walk_through
 *   - 0x4DF338 render_collect, its end                ow_anim_walk_restless
 *
 * Such a part shows one of several frames and goes on to another when its time
 * has come. The original does that while it draws, once in a frame, and only
 * if the drawing comes by: what is out of view stands still. On a certain frame
 * a part can have a command for another one, which is how some doors open, and
 * some parts draw how long they rest from the generator that everything else
 * uses. So the simulation goes the way of the drawing too, but only along the
 * branches where there is such a part, and it draws nothing. */

#include "standalone/ow_formats.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_ANIM_PARTS    10
#define OW_ANIM_RESTLESS 100 /* the original has room for as many of all models together */

/* A model's file in memory. What moves is kept in it, as in the original, so
 * all who are drawn with a model share the state of its parts. */
typedef struct ow_anim_model {
    const ow_dpc_scene *scene;
    uint8_t            *raw;   /* an image of its own, or the level's */
    ow_dpc_scene       *level; /* the scene when the image is the level's, or NULL */
    uint8_t            *ways;  /* a bit for each four bytes: from the node there is a way to such a part */
    uint32_t            parts[OW_ANIM_PARTS]; /* 0xFA1CFC: the nodes with the ids after the root's, by how far after, or 0 */
    uint32_t            restless[OW_ANIM_RESTLESS]; /* 0x12D6AAC: those that move whether anybody sees them or not */
    uint32_t            restless_count;
} ow_anim_model;

/* The frame that is drawn. A part has two marks (+0x10, +0x11), and gets one
 * or the other in turn when it has moved. */
typedef struct ow_anim_clock {
    uint32_t  frames;  /* how many there have been */
    int32_t   ticks;   /* 0x12D6A58 */
    int       mark;    /* 0x12D6A48 */
    int       other;   /* 0x52D220 */
    uint32_t *seed;    /* what is drawn from */
} ow_anim_clock;

/* Where the scene is from the eye, and what that takes in: the planes through
 * it by their normals, two at its sides and one in front, then two above and
 * below (+0x18, +0x54 and +0x84 of a part). */
typedef struct ow_anim_view {
    int32_t at[3];
    int32_t side[9];
    int32_t height[9];
    int32_t range;     /* 0x52D210: how far it sees */
    int     all;       /* 0x12D6A4C, 0x12D6A50: everything, and as from near by */
} ow_anim_view;

/* The next frame, that long */
void ow_anim_next_frame(ow_anim_clock *clock, int32_t ticks);

/* The view of a camera, with its angles' matrix */
void ow_anim_look(ow_anim_view *view, const int32_t from[3], const int32_t turned[9], int32_t range);

/* The same through the model of somebody who stands there, turned like that */
void ow_anim_look_at(const ow_anim_view *view, const int32_t pos[3], const int32_t mat[9], ow_anim_view *his);

/* A copy of a unit's or a suit's file. 0 when nothing in it moves, or without
 * memory for it. */
int  ow_anim_model_open(ow_anim_model *model, const ow_dpc_scene *scene);
/* The level itself */
int  ow_anim_level_open(ow_anim_model *model, ow_dpc_scene *level);
void ow_anim_model_close(ow_anim_model *model);

/* selector_set (0x4CCBC4): the switch with the id that many after the root's
 * shows that picture, if it has as many. */
void ow_anim_model_show(ow_anim_model *model, int part, int32_t picture);

/* Which frame the part shows that moves below a switch, as its picture so many */
int  ow_anim_model_frame(const ow_anim_model *model, int part, int32_t picture);

/* The way of the drawing from a node down */
void ow_anim_walk(ow_anim_model *model, uint32_t root, const ow_anim_view *view, ow_anim_clock *clock);

/* The same for what stands there and breaks into pieces: all of it, wherever
 * the camera looks */
void ow_anim_walk_through(ow_anim_model *model, uint32_t root, const int32_t pos[3], ow_anim_clock *clock);

/* The parts that move whether anybody sees them or not */
void ow_anim_walk_restless(ow_anim_model *model, ow_anim_clock *clock);

/* A command for a switch or for a part that moves: it shows its first picture
 * (0), the next one (1) or the last (2). On a certain one it has a command for
 * another node. */
void ow_anim_command(ow_anim_model *model, uint32_t node, uint32_t command, ow_anim_clock *clock);
/* The command that a zone (opcode 13) has for another node */
void ow_anim_zone(ow_anim_model *model, uint32_t zone, ow_anim_clock *clock);

#ifdef __cplusplus
}
#endif

#endif /* OW_ANIM_H */
