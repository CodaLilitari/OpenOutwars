#ifndef OW_LOOKS_H
#define OW_LOOKS_H

/* OpenOutwars: what the shots look like.
 *
 *   - 0x4AA084 projectile_create, 0x4AC6F4, 0x4ABDD0 and
 *     what they call: 0x448E74, 0x437C80, 0x41DB04,
 *     0x4902BC, 0x417274, 0x43852C                       ow_looks_begin
 *   - 0x416F0C trail_ribbon_tick                         ow_looks_trail
 *   - 0x4385C4 lightning_sweep                           ow_looks_sweep
 *   - 0x4A9A77 to 0x4A9CFA, a shot's light               ow_looks_dark, ow_looks_follow
 *   - 0x4A8B58 proj_free                                 ow_looks_end
 *   - 0x4A9F34 fx_draw_dispatch: 0x448C10, 0x41D750,
 *     0x490160, 0x417028, 0x438324, 0x437C10             ow_looks_show
 *
 * A shot is a streak (a picture stretched from where it was to where it is), a
 * model of the level's file, or a glow. Some have smoke or a ribbon behind
 * them, and two of the bosses' a bolt of lightning. Most give light. There is
 * so much of each and no more: a shot without a streak, model, glow or bolt is
 * not made (ow_combat.c), but one without any of the rest is.
 *
 * What smokes takes random numbers in every picture, whether anybody looks at
 * it or not. */

#include "standalone/ow_anim.h"
#include "standalone/ow_effects.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_sim;

enum {
    OW_LOOKS_SHOTS   = 90, /* OW_PROJ_POOL */
    OW_LOOKS_STREAKS = 40, /* 0xF86DA4 */
    OW_LOOKS_MODELS  = 56, /* 0xF879AC */
    OW_LOOKS_GLOWS   = 15, /* 0xF893CC */
    OW_LOOKS_SMOKES  = 8,  /* 0xF883AC */
    OW_LOOKS_RIBBONS = 24, /* 0xF8846C */
    OW_LOOKS_BOLTS   = 3,  /* 0xF8991C */
    OW_LOOKS_BENDS   = 9,  /* a ribbon has so many points, */
    OW_LOOKS_JOINTS  = 17  /* and a bolt so many */
};

/* Whatever is on has the number of its shot. */
typedef struct ow_look_streak {
    uint8_t on, picture;
    int32_t shot;
} ow_look_streak;

typedef struct ow_look_model {
    uint8_t on;
    int32_t shot;
    int32_t at[3];     /* it gets there only after the picture has been collected (0x437C10) */
    int16_t ang[3];
    int32_t turned[9];
} ow_look_model;

typedef struct ow_look_glow {
    uint8_t on, picture;
    int16_t size;
    int32_t shot;
} ow_look_glow;

typedef struct ow_look_smoke {
    uint8_t on;
    int32_t shot;
} ow_look_smoke;

typedef struct ow_look_ribbon {
    int8_t  state;   /* 1: it grows, 2 and more: its shot is gone, and it gets shorter */
    int8_t  parts, longest, head;
    int16_t waited;
    int32_t shot;
    int32_t points[OW_LOOKS_BENDS][3];
} ow_look_ribbon;

typedef struct ow_look_bolt {
    uint8_t on;
    int32_t shot;
    int32_t phase;
    int32_t points[OW_LOOKS_JOINTS][3];
} ow_look_bolt;

typedef struct ow_looks {
    ow_look_streak streaks[OW_LOOKS_STREAKS];
    ow_look_model  models[OW_LOOKS_MODELS];
    ow_look_glow   glows[OW_LOOKS_GLOWS];
    ow_look_smoke  smokes[OW_LOOKS_SMOKES];
    ow_look_ribbon ribbons[OW_LOOKS_RIBBONS];
    ow_look_bolt   bolts[OW_LOOKS_BOLTS];
    int8_t         lamps[OW_LOOKS_SHOTS]; /* 0xF87484: its light and one more, or 0 */
    uint8_t        weapons[OW_LOOKS_SHOTS]; /* who has a look: its weapon and one more, or 0 */
} ow_looks;

/* A mission begins, and there are no shots. */
void ow_looks_reset(struct ow_sim *sim);

/* One has just been made, along these angles, */
void ow_looks_begin(struct ow_sim *sim, int32_t shot, const int16_t ang[3]);
/* or it is gone. Its light goes out by itself, when it ends in the shots' own update. */
void ow_looks_end(struct ow_sim *sim, int32_t shot);
void ow_looks_dark(struct ow_sim *sim, int32_t shot);
/* The same for all whom somebody else has made or ended, which is how a player
 * of a network game hears of the others' shots. */
void ow_looks_sync(struct ow_sim *sim);

/* In an update the ribbons get longer before the shots fly, and the bolts
 * jump about when the missiles and the like have flown. Each shot's light is
 * the last thing about it. */
void ow_looks_trail(struct ow_sim *sim, int32_t ticks);
void ow_looks_sweep(struct ow_sim *sim);
void ow_looks_follow(struct ow_sim *sim, int32_t shot);

/* 0x4385C4: 17 points from one place to the other. With seed each of them but
 * the two ends is drawn anew, a sixty-fourth of the way to either side.
 * Without one they are a wave, which is so far, and lower when it is slack. */
void ow_looks_lightning(int32_t points[OW_LOOKS_JOINTS][3], const int32_t from[3], const int32_t to[3],
                        uint32_t *seed, int32_t phase, int slack);

/* A picture is made: the models in view when it is collected, in the order in
 * which the original does that, and all the rest after that. */
void ow_looks_collect(struct ow_sim *sim, const ow_anim_view *view, ow_anim_clock *clock);
void ow_looks_show(struct ow_sim *sim, ow_scene *scene);

#ifdef __cplusplus
}
#endif

#endif /* OW_LOOKS_H */
