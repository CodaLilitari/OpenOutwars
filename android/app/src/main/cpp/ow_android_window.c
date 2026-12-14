/* OpenOutwars Android Platform Windowing (SDL3 + OpenGL ES 3.0).
 *
 * Implements src/platform/ow_platform.h for Android so ow_gl3_backend.c
 * seamlessly creates an OpenGL ES 3.0 context and compiles its shared
 * OW_GLSL_PREAMBLE_ES30 (`#version 300 es`) shaders with zero desktop-GL edits.
 */

#include "platform/ow_platform.h"

#include <EGL/egl.h>
#include <SDL3/SDL.h>

#include <stdlib.h>
#include <string.h>

struct ow_window {
    SDL_Window   *sdl_win;
    SDL_GLContext gl_ctx;
    int32_t       width;
    int32_t       height;
};

static int g_android_video_refcount = 0;

int ow_platform_video_init(void)
{
    if (g_android_video_refcount == 0) {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            return -1;
        }
    }
    g_android_video_refcount++;
    return 0;
}

void ow_platform_video_shutdown(void)
{
    if (g_android_video_refcount <= 0) {
        return;
    }
    g_android_video_refcount--;
    if (g_android_video_refcount == 0) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
}

const char *ow_platform_video_driver(void)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    return (drv != NULL) ? drv : "android";
}

int ow_window_create(const ow_window_config *cfg, ow_window **out_win)
{
    ow_window *w;
    SDL_WindowFlags sdl_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_FULLSCREEN;
    int32_t width;
    int32_t height;
    const char *title;

    if (cfg == NULL || out_win == NULL) {
        return -1;
    }
    *out_win = NULL;

    if (ow_platform_video_init() != 0) {
        return -1;
    }

    width  = (cfg->width  > 0) ? cfg->width  : 1280;
    height = (cfg->height > 0) ? cfg->height : 720;
    title  = (cfg->title != NULL) ? cfg->title : "OpenOutwars";

    w = (ow_window *)calloc(1u, sizeof(ow_window));
    if (w == NULL) {
        ow_platform_video_shutdown();
        return -1;
    }
    w->width  = width;
    w->height = height;

    /* Always request OpenGL ES 3.0 on Android. */
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    w->sdl_win = SDL_CreateWindow(title, width, height, sdl_flags);
    if (w->sdl_win == NULL) {
        free(w);
        ow_platform_video_shutdown();
        return -1;
    }

    w->gl_ctx = SDL_GL_CreateContext(w->sdl_win);
    if (w->gl_ctx == NULL) {
        SDL_DestroyWindow(w->sdl_win);
        free(w);
        ow_platform_video_shutdown();
        return -1;
    }
    (void)SDL_GL_MakeCurrent(w->sdl_win, w->gl_ctx);

    *out_win = w;
    return 0;
}

void ow_window_destroy(ow_window *win)
{
    if (win == NULL) {
        return;
    }
    if (win->gl_ctx != NULL) {
        SDL_GL_DestroyContext(win->gl_ctx);
    }
    if (win->sdl_win != NULL) {
        SDL_DestroyWindow(win->sdl_win);
    }
    free(win);
    ow_platform_video_shutdown();
}

int ow_window_make_current(ow_window *win)
{
    if (win == NULL || win->sdl_win == NULL || win->gl_ctx == NULL) {
        return -1;
    }
    return SDL_GL_MakeCurrent(win->sdl_win, win->gl_ctx) ? 0 : -1;
}

void ow_window_swap(ow_window *win)
{
    if (win != NULL && win->sdl_win != NULL && win->gl_ctx != NULL) {
        SDL_GL_SwapWindow(win->sdl_win);
    }
}

void ow_window_get_size(const ow_window *win, int32_t *out_w, int32_t *out_h)
{
    int w = 0;
    int h = 0;
    if (win != NULL && win->sdl_win != NULL) {
        if (!SDL_GetWindowSizeInPixels(win->sdl_win, &w, &h) || w <= 0 || h <= 0) {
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
    return 1; /* Always use OpenGL ES 3.0 (#version 300 es) on Android */
}

void *ow_window_native_sdl(ow_window *win)
{
    return (win != NULL) ? (void *)win->sdl_win : NULL;
}

void *ow_window_get_gl_proc(const char *name)
{
    void *ptr = NULL;
    SDL_FunctionPointer fp = SDL_GL_GetProcAddress(name);
    if (fp != NULL) {
        memcpy(&ptr, &fp, sizeof(ptr));
        return ptr;
    }
    {
        __eglMustCastToProperFunctionPointerType efp = eglGetProcAddress(name);
        if (efp != NULL) {
            memcpy(&ptr, &efp, sizeof(ptr));
        }
    }
    return ptr;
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
    return (uint64_t)SDL_GetTicksNS();
}

void ow_time_sleep_ns(uint64_t ns)
{
    SDL_DelayPrecise(ns);
}
