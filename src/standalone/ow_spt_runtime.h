#ifndef OW_SPT_RUNTIME_H
#define OW_SPT_RUNTIME_H

/* OpenOutwars: Platform-Independent Retail .SPT Menu Runtime.
 *
 * Loads a retail shelldb/<screen>.spt script + paired shelldb/<screen>.ff archive through
 * ow_vfs, decodes its .PCX background, button/toggle state sprites, focus
 * indicators, and animation frames, executes the .SPT directional focus graph
 * (ABOVE/BELOW/LEFT/RIGHT/NEXT/PREV) & HOTSPOTRECT/HOTSPOT hit-testing, and
 * composites the authentic 640x480 screen into an RGB565 2D framebuffer.
 */

#include "standalone/ow_formats.h"
#include "vfs/ow_vfs.h"

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_SPT_RT_MAX_ANIM_FRAMES 24u

typedef enum ow_spt_nav_dir {
    OW_SPT_NAV_ABOVE = 0,
    OW_SPT_NAV_BELOW = 1,
    OW_SPT_NAV_LEFT  = 2,
    OW_SPT_NAV_RIGHT = 3,
    OW_SPT_NAV_NEXT  = 4,
    OW_SPT_NAV_PREV  = 5
} ow_spt_nav_dir;

typedef struct ow_spt_runtime {
    int                loaded;
    char               script_path[128];
    char               ff_path[128];
    ow_spt_screen      screen;
    ow_ff_vfs_archive *screen_ff;

    ow_pcx_image       bg_img;
    int                has_bg;
    ow_pcx_image       images[OW_SPT_MAX_IMAGES];
    uint8_t            has_image[OW_SPT_MAX_IMAGES];

    /* Primary ANIMATION control frames (e.g. burn00..12.pcx, eyeanim00..16.pcx) */
    int32_t            anim_ctrl_idx;
    uint32_t           anim_frame_count;
    ow_pcx_image       anim_frames[OW_SPT_RT_MAX_ANIM_FRAMES];

    int32_t            focus_id;
    int32_t            hover_id;
    int32_t            pressed_id;
    uint64_t           clock_ms;
} ow_spt_runtime;

void ow_spt_runtime_init(ow_spt_runtime *rt);
void ow_spt_runtime_free(ow_spt_runtime *rt);

/* Load a retail .SPT script and optional paired .FF archive through ow_vfs.
 * Returns 0 on success (parsed script and at least background or controls), -1 on failure. */
int  ow_spt_runtime_load(ow_spt_runtime *rt, const ow_vfs *vfs,
                         const char *spt_path, const char *ff_path);

/* Advance animation timer. */
void ow_spt_runtime_step(ow_spt_runtime *rt, uint32_t dt_ms);

/* Query controls and execute .SPT directional focus navigation. */
const ow_spt_control *ow_spt_runtime_find_control(const ow_spt_runtime *rt, int32_t id);
int  ow_spt_runtime_is_focusable(const ow_spt_control *c);
int32_t ow_spt_runtime_move_focus(ow_spt_runtime *rt, ow_spt_nav_dir dir);

/* Hit-test interactive controls in 640x480 .SPT coordinates. Returns control ID or -1. */
int32_t ow_spt_runtime_hit_test(const ow_spt_runtime *rt, int32_t x640, int32_t y480);

/* Blit a decoded .PCX image into an RGB565 framebuffer (scaled from 640x480 space). */
void ow_spt_blit_pcx_scaled(uint16_t *fb, int32_t fb_w, int32_t fb_h,
                            const ow_pcx_image *img,
                            int32_t x640, int32_t y480,
                            int32_t w640, int32_t h480,
                            int preserve_nonzero);

/* Render background, active animation, and all visible BUTTON/TOGGLE sprites + focus indicator.
 * toggle_selected_mask: optional callback returning 1 if a TOGGLE control is selected. */
typedef int (*ow_spt_toggle_query_fn)(int32_t ctrl_id, void *user_ctx);

void ow_spt_runtime_render(const ow_spt_runtime *rt, uint16_t *fb, int32_t fb_w, int32_t fb_h,
                           ow_spt_toggle_query_fn toggle_fn, void *user_ctx);

#ifdef __cplusplus
}
#endif

#endif /* OW_SPT_RUNTIME_H */
