#ifndef OW_PLATFORM_H
#define OW_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ow_window ow_window;

enum {
    OW_WIN_FLAG_OPENGL     = (1u << 0),
    OW_WIN_FLAG_HIDDEN     = (1u << 1),
    OW_WIN_FLAG_RESIZABLE  = (1u << 2),
    OW_WIN_FLAG_FULLSCREEN = (1u << 3),
    OW_WIN_FLAG_GLES3      = (1u << 4)  /* OpenGL ES 3.0 profile (for WebGL 2 shader validation) */
};

typedef struct ow_window_config {
    const char *title;
    int32_t     width;
    int32_t     height;
    uint32_t    flags;
    int32_t     gl_major;     /* default 3 */
    int32_t     gl_minor;     /* default 3 (or 0 for GLES3) */
    int32_t     msaa_samples; /* 0 = none */
} ow_window_config;

typedef struct ow_viewport_rect {
    int32_t x;
    int32_t y;
    int32_t w;
    int32_t h;
} ow_viewport_rect;

/* Ref-counted SDL3 video initialization (works with desktop & SDL_VIDEODRIVER=offscreen). */
int  ow_platform_video_init(void);
void ow_platform_video_shutdown(void);
const char *ow_platform_video_driver(void);

int  ow_window_create(const ow_window_config *cfg, ow_window **out_win);
void ow_window_destroy(ow_window *win);

int  ow_window_make_current(ow_window *win);
void ow_window_swap(ow_window *win);
void ow_window_get_size(const ow_window *win, int32_t *out_w, int32_t *out_h);
int  ow_window_is_gles(const ow_window *win);
void *ow_window_native_sdl(ow_window *win);
void *ow_window_get_gl_proc(const char *name);

/* Compute presentation viewport rectangle:
 * - integer_scale != 0: largest whole-multiple scale of internal_w x internal_h
 *   centered in win_w x win_h (fallback to aspect-fit if window is smaller).
 * - keep_aspect != 0: pillarbox/letterbox to internal_w:internal_h aspect.
 * - both 0: fill entire win_w x win_h (Enhanced mode). */
void ow_window_compute_viewport(int32_t win_w, int32_t win_h,
                                int32_t internal_w, int32_t internal_h,
                                int integer_scale, int keep_aspect,
                                ow_viewport_rect *out_rect);

/* Monotonic high-resolution timing (nanoseconds). */
uint64_t ow_time_now_ns(void);
void     ow_time_sleep_ns(uint64_t ns);

#ifdef __cplusplus
}
#endif

#endif /* OW_PLATFORM_H */
