#include "standalone/ow_spt_runtime.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void rt_copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static uint16_t rt_rgb565(uint8_t r, uint8_t g, uint8_t b, int preserve_nonzero)
{
    uint16_t c = (uint16_t)(((uint16_t)(r >> 3) << 11u) |
                            ((uint16_t)(g >> 2) << 5u) |
                            ((uint16_t)(b >> 3)));
    if (preserve_nonzero && c == 0u) {
        c = 1u;
    }
    return c;
}

void ow_spt_runtime_init(ow_spt_runtime *rt)
{
    if (rt == NULL) return;
    memset(rt, 0, sizeof(*rt));
    rt->anim_ctrl_idx = -1;
    rt->focus_id      = -1;
    rt->hover_id      = -1;
    rt->pressed_id    = -1;
}

void ow_spt_runtime_free(ow_spt_runtime *rt)
{
    uint32_t i;
    if (rt == NULL) return;
    ow_pcx_free(&rt->bg_img);
    for (i = 0u; i < OW_SPT_MAX_IMAGES; i++) {
        if (rt->has_image[i]) {
            ow_pcx_free(&rt->images[i]);
        }
    }
    for (i = 0u; i < OW_SPT_RT_MAX_ANIM_FRAMES; i++) {
        ow_pcx_free(&rt->anim_frames[i]);
    }
    if (rt->screen_ff != NULL) {
        ow_ff_vfs_close(rt->screen_ff);
        rt->screen_ff = NULL;
    }
    ow_spt_runtime_init(rt);
}

int ow_spt_runtime_is_focusable(const ow_spt_control *c)
{
    if (c == NULL || c->disabled || c->invisible) {
        return 0;
    }
    return (strcmp(c->kind, "BUTTON") == 0 ||
            strcmp(c->kind, "TOGGLE") == 0 ||
            strcmp(c->kind, "LISTBOX") == 0 ||
            strcmp(c->kind, "LISTVIEW") == 0 ||
            strcmp(c->kind, "TEXTBOX") == 0) ? 1 : 0;
}

const ow_spt_control *ow_spt_runtime_find_control(const ow_spt_runtime *rt, int32_t id)
{
    uint32_t i;
    if (rt == NULL || !rt->loaded || id < 0) return NULL;
    for (i = 0u; i < rt->screen.control_count; i++) {
        if (rt->screen.controls[i].id == id) {
            return &rt->screen.controls[i];
        }
    }
    return NULL;
}

int ow_spt_runtime_load(ow_spt_runtime *rt, const ow_vfs *vfs,
                        const char *spt_path, const char *ff_path)
{
    uint32_t i;

    if (rt == NULL || vfs == NULL || spt_path == NULL || spt_path[0] == '\0') {
        return -1;
    }
    ow_spt_runtime_free(rt);

    if (ow_spt_load_vfs(vfs, spt_path, &rt->screen) != 0) {
        return -1;
    }
    rt_copy_str(rt->script_path, sizeof(rt->script_path), spt_path);

    if (ff_path != NULL && ff_path[0] != '\0') {
        rt_copy_str(rt->ff_path, sizeof(rt->ff_path), ff_path);
        (void)ow_ff_vfs_open(vfs, ff_path, &rt->screen_ff);
    }

    if (rt->screen.background[0] != '\0') {
        if (ow_pcx_load_shell(vfs, rt->screen_ff, rt->screen.background, &rt->bg_img) == 0) {
            rt->has_bg = 1;
        }
    }

    for (i = 0u; i < rt->screen.image_count && i < OW_SPT_MAX_IMAGES; i++) {
        if (rt->screen.image_files[i][0] != '\0') {
            if (ow_pcx_load_shell(vfs, rt->screen_ff, rt->screen.image_files[i],
                                  &rt->images[i]) == 0) {
                rt->has_image[i] = 1u;
            }
        }
    }

    /* Decode primary ANIMATION control frames (e.g. "shelldb\\pre_ship\\burn" -> burn00.pcx..burn12.pcx) */
    for (i = 0u; i < rt->screen.control_count; i++) {
        const ow_spt_control *c = &rt->screen.controls[i];
        if (strcmp(c->kind, "ANIMATION") == 0 && !c->invisible &&
            c->anim_prefix[0] != '\0' && c->anim_prefix[0] != '#' &&
            c->anim_frames > 0) {
            int32_t f;
            int32_t limit = c->anim_frames;
            if (limit > (int32_t)OW_SPT_RT_MAX_ANIM_FRAMES) {
                limit = (int32_t)OW_SPT_RT_MAX_ANIM_FRAMES;
            }
            rt->anim_ctrl_idx = (int32_t)i;
            for (f = 0; f < limit; f++) {
                char fpath[192];
                snprintf(fpath, sizeof(fpath), "%s%02d.pcx", c->anim_prefix, (int)f);
                if (ow_pcx_load_shell(vfs, rt->screen_ff, fpath,
                                      &rt->anim_frames[rt->anim_frame_count]) == 0) {
                    rt->anim_frame_count++;
                }
            }
            break;
        }
    }

    /* Set initial focus: prefer primary BUTTON 100 (Continue/Start), then first
     * focusable BUTTON, then TOGGLE, then any focusable control. */
    rt->focus_id = -1;
    for (i = 0u; i < rt->screen.control_count; i++) {
        const ow_spt_control *c = &rt->screen.controls[i];
        if (ow_spt_runtime_is_focusable(c) &&
            strcmp(c->kind, "BUTTON") == 0 && c->id == 100) {
            rt->focus_id = c->id;
            break;
        }
    }
    if (rt->focus_id < 0) {
        for (i = 0u; i < rt->screen.control_count; i++) {
            const ow_spt_control *c = &rt->screen.controls[i];
            if (ow_spt_runtime_is_focusable(c) && strcmp(c->kind, "BUTTON") == 0) {
                rt->focus_id = c->id;
                break;
            }
        }
    }
    if (rt->focus_id < 0) {
        for (i = 0u; i < rt->screen.control_count; i++) {
            const ow_spt_control *c = &rt->screen.controls[i];
            if (ow_spt_runtime_is_focusable(c) && strcmp(c->kind, "TOGGLE") == 0) {
                rt->focus_id = c->id;
                break;
            }
        }
    }
    if (rt->focus_id < 0) {
        for (i = 0u; i < rt->screen.control_count; i++) {
            const ow_spt_control *c = &rt->screen.controls[i];
            if (ow_spt_runtime_is_focusable(c)) {
                rt->focus_id = c->id;
                break;
            }
        }
    }

    rt->loaded = 1;
    return 0;
}

void ow_spt_runtime_step(ow_spt_runtime *rt, uint32_t dt_ms)
{
    if (rt == NULL || !rt->loaded) return;
    rt->clock_ms += (uint64_t)dt_ms;
}

static int32_t rt_nav_target(const ow_spt_control *c, ow_spt_nav_dir dir)
{
    switch (dir) {
    case OW_SPT_NAV_ABOVE: return (c->nav_above >= 0) ? c->nav_above : c->nav_prev;
    case OW_SPT_NAV_BELOW: return (c->nav_below >= 0) ? c->nav_below : c->nav_next;
    case OW_SPT_NAV_LEFT:  return (c->nav_left  >= 0) ? c->nav_left  : -1;
    case OW_SPT_NAV_RIGHT: return (c->nav_right >= 0) ? c->nav_right : -1;
    case OW_SPT_NAV_NEXT:  return (c->nav_next  >= 0) ? c->nav_next  : c->nav_below;
    case OW_SPT_NAV_PREV:  return (c->nav_prev  >= 0) ? c->nav_prev  : c->nav_above;
    default:               return -1;
    }
}

int32_t ow_spt_runtime_move_focus(ow_spt_runtime *rt, ow_spt_nav_dir dir)
{
    const ow_spt_control *cur;
    int32_t next_id;
    uint32_t guard;

    if (rt == NULL || !rt->loaded || rt->screen.control_count == 0u) {
        return -1;
    }
    cur = ow_spt_runtime_find_control(rt, rt->focus_id);
    if (cur != NULL) {
        next_id = rt_nav_target(cur, dir);
        for (guard = 0u; guard < rt->screen.control_count && next_id >= 0; guard++) {
            const ow_spt_control *cand = ow_spt_runtime_find_control(rt, next_id);
            if (cand == NULL) break;
            if (ow_spt_runtime_is_focusable(cand)) {
                rt->focus_id = cand->id;
                return rt->focus_id;
            }
            next_id = rt_nav_target(cand, dir);
        }
    }

    /* Fallback cyclic scan across focusable controls when no explicit link exists */
    if (dir == OW_SPT_NAV_ABOVE || dir == OW_SPT_NAV_BELOW ||
        dir == OW_SPT_NAV_NEXT  || dir == OW_SPT_NAV_PREV) {
        int step = (dir == OW_SPT_NAV_ABOVE || dir == OW_SPT_NAV_PREV) ? -1 : 1;
        int32_t cur_idx = -1;
        uint32_t i;
        for (i = 0u; i < rt->screen.control_count; i++) {
            if (rt->screen.controls[i].id == rt->focus_id) {
                cur_idx = (int32_t)i;
                break;
            }
        }
        for (i = 1u; i <= rt->screen.control_count; i++) {
            int32_t idx = (cur_idx + step * (int32_t)i) % (int32_t)rt->screen.control_count;
            if (idx < 0) idx += (int32_t)rt->screen.control_count;
            if (ow_spt_runtime_is_focusable(&rt->screen.controls[idx])) {
                rt->focus_id = rt->screen.controls[idx].id;
                return rt->focus_id;
            }
        }
    }
    return rt->focus_id;
}

int32_t ow_spt_runtime_hit_test(const ow_spt_runtime *rt, int32_t x640, int32_t y480)
{
    uint32_t i;
    if (rt == NULL || !rt->loaded) return -1;
    for (i = 0u; i < rt->screen.control_count; i++) {
        const ow_spt_control *c = &rt->screen.controls[i];
        if (!ow_spt_runtime_is_focusable(c)) continue;
        if (ow_spt_control_hit_test(c, x640, y480)) {
            return c->id;
        }
    }
    return -1;
}

void ow_spt_blit_pcx_scaled(uint16_t *fb, int32_t fb_w, int32_t fb_h,
                            const ow_pcx_image *img,
                            int32_t x640, int32_t y480,
                            int32_t w640, int32_t h480,
                            int preserve_nonzero)
{
    int32_t dx0, dy0, dx1, dy1, dw, dh;
    int32_t y, x;

    if (fb == NULL || img == NULL || img->rgb24 == NULL ||
        img->width <= 0 || img->height <= 0 || fb_w <= 0 || fb_h <= 0) {
        return;
    }
    if (w640 <= 0) w640 = img->width;
    if (h480 <= 0) h480 = img->height;

    dx0 = (x640 * fb_w) / 640;
    dy0 = (y480 * fb_h) / 480;
    dx1 = ((x640 + w640) * fb_w) / 640;
    dy1 = ((y480 + h480) * fb_h) / 480;
    dw  = dx1 - dx0;
    dh  = dy1 - dy0;
    if (dw <= 0 || dh <= 0) return;

    for (y = dy0; y < dy1; y++) {
        int32_t sy;
        const uint8_t *src_row;
        uint16_t *dst_row;
        if (y < 0 || y >= fb_h) continue;
        sy = ((y - dy0) * img->height) / dh;
        if (sy < 0) sy = 0;
        if (sy >= img->height) sy = img->height - 1;
        src_row = img->rgb24 + (size_t)sy * (size_t)img->width * 3u;
        dst_row = fb + (size_t)y * (size_t)fb_w;
        for (x = dx0; x < dx1; x++) {
            int32_t sx;
            const uint8_t *p;
            if (x < 0 || x >= fb_w) continue;
            sx = ((x - dx0) * img->width) / dw;
            if (sx < 0) sx = 0;
            if (sx >= img->width) sx = img->width - 1;
            p = src_row + (size_t)sx * 3u;
            dst_row[x] = rt_rgb565(p[0], p[1], p[2], preserve_nonzero);
        }
    }
}

void ow_spt_runtime_render(const ow_spt_runtime *rt, uint16_t *fb, int32_t fb_w, int32_t fb_h,
                           ow_spt_toggle_query_fn toggle_fn, void *user_ctx)
{
    uint32_t i;

    if (rt == NULL || !rt->loaded || fb == NULL || fb_w <= 0 || fb_h <= 0) {
        return;
    }

    /* 1. Background .PCX */
    if (rt->has_bg) {
        ow_spt_blit_pcx_scaled(fb, fb_w, fb_h, &rt->bg_img, 0, 0, 640, 480, 1);
    }

    /* 2. Primary ANIMATION loop (e.g. burn00..12.pcx @ 18 fps on MAIN.SPT / OPTIONS.SPT) */
    if (rt->anim_ctrl_idx >= 0 &&
        (uint32_t)rt->anim_ctrl_idx < rt->screen.control_count &&
        rt->anim_frame_count > 0u) {
        const ow_spt_control *ac = &rt->screen.controls[rt->anim_ctrl_idx];
        uint32_t fps = (ac->anim_fps > 0) ? (uint32_t)ac->anim_fps : 15u;
        uint32_t frame = (uint32_t)((rt->clock_ms * (uint64_t)fps) / 1000u) % rt->anim_frame_count;
        ow_spt_blit_pcx_scaled(fb, fb_w, fb_h, &rt->anim_frames[frame],
                               ac->x, ac->y, 0, 0, 1);
    }

    /* 3. Interactive BUTTON / TOGGLE sprite layers + FOCUS_PICTURE indicator */
    for (i = 0u; i < rt->screen.control_count; i++) {
        const ow_spt_control *c = &rt->screen.controls[i];
        int is_btn = (strcmp(c->kind, "BUTTON") == 0);
        int is_tog = (strcmp(c->kind, "TOGGLE") == 0);
        int is_sel = 0;
        int state_slot = 0;
        int32_t img_idx = -1;

        if (c->invisible || (!is_btn && !is_tog)) {
            continue;
        }
        if (is_tog && toggle_fn != NULL) {
            is_sel = toggle_fn(c->id, user_ctx);
        }

        if (c->disabled) {
            state_slot = 1;
        } else if (c->id == rt->pressed_id) {
            state_slot = 2;
        } else if (c->id == rt->hover_id || c->id == rt->focus_id) {
            state_slot = 3;
        } else {
            state_slot = 0;
        }

        if (is_sel && c->sel_pic_idx[state_slot] >= 0) {
            img_idx = c->sel_pic_idx[state_slot];
        } else if (is_sel && c->sel_pic_idx[0] >= 0) {
            img_idx = c->sel_pic_idx[0];
        } else if (c->pic_idx[state_slot] >= 0) {
            img_idx = c->pic_idx[state_slot];
        } else {
            img_idx = c->pic_idx[0];
        }

        if (img_idx >= 0 && (uint32_t)img_idx < OW_SPT_MAX_IMAGES && rt->has_image[img_idx]) {
            ow_spt_blit_pcx_scaled(fb, fb_w, fb_h, &rt->images[img_idx],
                                   c->x, c->y, 0, 0, 1);
        }

        if (c->id == rt->focus_id && !c->disabled &&
            c->focus_pic_idx >= 0 && (uint32_t)c->focus_pic_idx < OW_SPT_MAX_IMAGES &&
            rt->has_image[c->focus_pic_idx]) {
            ow_spt_blit_pcx_scaled(fb, fb_w, fb_h, &rt->images[c->focus_pic_idx],
                                   c->focus_x, c->focus_y, 0, 0, 1);
        }
    }
}
