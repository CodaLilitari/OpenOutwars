#include "platform/ow_platform.h"

#include <emscripten/emscripten.h>
#include <emscripten/html5.h>

#include <stdlib.h>
#include <string.h>

struct ow_window {
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE gl_ctx;
    int32_t                         width;
    int32_t                         height;
    char                            canvas_selector[64];
};

int ow_platform_video_init(void)
{
    return 0;
}

void ow_platform_video_shutdown(void)
{
}

const char *ow_platform_video_driver(void)
{
    return "emscripten-webgl2";
}

int ow_window_create(const ow_window_config *cfg, ow_window **out_win)
{
    ow_window *w;
    EmscriptenWebGLContextAttributes attrs;
    EMSCRIPTEN_WEBGL_CONTEXT_HANDLE ctx;
    int32_t width;
    int32_t height;

    if (cfg == NULL || out_win == NULL) {
        return -1;
    }
    *out_win = NULL;

    width  = (cfg->width  > 0) ? cfg->width  : 640;
    height = (cfg->height > 0) ? cfg->height : 480;

    emscripten_webgl_init_context_attributes(&attrs);
    attrs.alpha                        = EM_FALSE;
    attrs.depth                        = EM_TRUE;
    attrs.stencil                      = EM_FALSE;
    attrs.antialias                    = (cfg->msaa_samples > 1) ? EM_TRUE : EM_FALSE;
    attrs.premultipliedAlpha           = EM_FALSE;
    attrs.preserveDrawingBuffer        = EM_FALSE;
    attrs.powerPreference              = EM_WEBGL_POWER_PREFERENCE_HIGH_PERFORMANCE;
    attrs.majorVersion                 = 2;
    attrs.minorVersion                 = 0;
    attrs.enableExtensionsByDefault    = EM_TRUE;

    ctx = emscripten_webgl_create_context("#canvas", &attrs);
    if (ctx <= 0) {
        return -1;
    }
    if (emscripten_webgl_make_context_current(ctx) != EMSCRIPTEN_RESULT_SUCCESS) {
        emscripten_webgl_destroy_context(ctx);
        return -1;
    }
    (void)emscripten_set_canvas_element_size("#canvas", width, height);

    w = (ow_window *)calloc(1u, sizeof(ow_window));
    if (w == NULL) {
        emscripten_webgl_destroy_context(ctx);
        return -1;
    }
    w->gl_ctx = ctx;
    w->width  = width;
    w->height = height;
    strcpy(w->canvas_selector, "#canvas");
    *out_win = w;
    return 0;
}

void ow_window_destroy(ow_window *win)
{
    if (win == NULL) {
        return;
    }
    if (win->gl_ctx > 0) {
        emscripten_webgl_destroy_context(win->gl_ctx);
    }
    free(win);
}

int ow_window_make_current(ow_window *win)
{
    if (win == NULL || win->gl_ctx <= 0) {
        return -1;
    }
    return (emscripten_webgl_make_context_current(win->gl_ctx) == EMSCRIPTEN_RESULT_SUCCESS) ? 0 : -1;
}

void ow_window_swap(ow_window *win)
{
    /* Browser WebGL 2 swaps automatically at end of requestAnimationFrame. */
    (void)win;
}

void ow_window_get_size(const ow_window *win, int32_t *out_w, int32_t *out_h)
{
    int w = 640;
    int h = 480;
    if (win != NULL) {
        if (emscripten_get_canvas_element_size(win->canvas_selector, &w, &h) != EMSCRIPTEN_RESULT_SUCCESS ||
            w <= 0 || h <= 0) {
            w = win->width;
            h = win->height;
        }
    }
    if (out_w != NULL) *out_w = (int32_t)w;
    if (out_h != NULL) *out_h = (int32_t)h;
}

int ow_window_is_gles(const ow_window *win)
{
    (void)win;
    return 1; /* Always use ES 3.0 / WebGL 2 shader preamble */
}

void *ow_window_native_sdl(ow_window *win)
{
    (void)win;
    return NULL;
}

void *ow_window_get_gl_proc(const char *name)
{
    (void)name;
    return NULL;
}

void ow_window_compute_viewport(int32_t win_w, int32_t win_h,
                                int32_t internal_w, int32_t internal_h,
                                int integer_scale, int keep_aspect,
                                ow_viewport_rect *out_rect)
{
    if (out_rect == NULL) return;
    if (win_w <= 0 || win_h <= 0 || internal_w <= 0 || internal_h <= 0) {
        out_rect->x = 0;
        out_rect->y = 0;
        out_rect->w = (win_w > 0) ? win_w : 0;
        out_rect->h = (win_h > 0) ? win_h : 0;
        return;
    }
    if (integer_scale) {
        int32_t sx = win_w / internal_w;
        int32_t sy = win_h / internal_h;
        int32_t sc = (sx < sy) ? sx : sy;
        if (sc >= 1) {
            out_rect->w = internal_w * sc;
            out_rect->h = internal_h * sc;
            out_rect->x = (win_w - out_rect->w) / 2;
            out_rect->y = (win_h - out_rect->h) / 2;
            return;
        }
        keep_aspect = 1;
    }
    if (keep_aspect) {
        int64_t lhs = (int64_t)win_w * (int64_t)internal_h;
        int64_t rhs = (int64_t)win_h * (int64_t)internal_w;
        if (lhs > rhs) {
            out_rect->h = win_h;
            out_rect->w = (int32_t)((int64_t)win_h * (int64_t)internal_w / (int64_t)internal_h);
        } else {
            out_rect->w = win_w;
            out_rect->h = (int32_t)((int64_t)win_w * (int64_t)internal_h / (int64_t)internal_w);
        }
        if (out_rect->w < 1) out_rect->w = 1;
        if (out_rect->h < 1) out_rect->h = 1;
        out_rect->x = (win_w - out_rect->w) / 2;
        out_rect->y = (win_h - out_rect->h) / 2;
        return;
    }
    out_rect->x = 0;
    out_rect->y = 0;
    out_rect->w = win_w;
    out_rect->h = win_h;
}

uint64_t ow_time_now_ns(void)
{
    return (uint64_t)(emscripten_get_now() * 1000000.0);
}

void ow_time_sleep_ns(uint64_t ns)
{
    /* Never block the browser main thread! */
    (void)ns;
}
