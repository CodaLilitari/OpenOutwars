#include "platform/ow_platform.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

struct ow_window {
    SDL_Window   *sdl_win;
    SDL_GLContext gl_ctx;
    int32_t       width;
    int32_t       height;
    int           is_gles;
};

static int ow_video_refcount = 0;

int ow_platform_video_init(void)
{
    if (ow_video_refcount == 0) {
        if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
            return -1;
        }
    }
    ow_video_refcount++;
    return 0;
}

void ow_platform_video_shutdown(void)
{
    if (ow_video_refcount <= 0) {
        return;
    }
    ow_video_refcount--;
    if (ow_video_refcount == 0) {
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
    }
}

const char *ow_platform_video_driver(void)
{
    const char *drv = SDL_GetCurrentVideoDriver();
    return (drv != NULL) ? drv : "";
}

int ow_window_create(const ow_window_config *cfg, ow_window **out_win)
{
    ow_window *w;
    SDL_WindowFlags sdl_flags = 0;
    int32_t width;
    int32_t height;
    int32_t gl_major;
    int32_t gl_minor;
    const char *title;

    if (cfg == NULL || out_win == NULL) {
        return -1;
    }
    *out_win = NULL;

    if (ow_platform_video_init() != 0) {
        return -1;
    }

    width    = (cfg->width  > 0) ? cfg->width  : 640;
    height   = (cfg->height > 0) ? cfg->height : 480;
    title    = (cfg->title != NULL) ? cfg->title : "OpenOutwars";
    gl_major = (cfg->gl_major > 0) ? cfg->gl_major : 3;
    gl_minor = (cfg->gl_major > 0) ? cfg->gl_minor : ((cfg->flags & OW_WIN_FLAG_GLES3) ? 0 : 3);

    w = (ow_window *)calloc(1u, sizeof(ow_window));
    if (w == NULL) {
        ow_platform_video_shutdown();
        return -1;
    }
    w->width   = width;
    w->height  = height;
    w->is_gles = ((cfg->flags & OW_WIN_FLAG_GLES3) != 0u) ? 1 : 0;

    if ((cfg->flags & OW_WIN_FLAG_OPENGL) != 0u || w->is_gles) {
        sdl_flags |= SDL_WINDOW_OPENGL;
        SDL_GL_ResetAttributes();
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, gl_major);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gl_minor);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,
                            w->is_gles ? SDL_GL_CONTEXT_PROFILE_ES
                                       : SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_RED_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 8);
        SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
        if (cfg->msaa_samples > 1) {
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
            SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, cfg->msaa_samples);
        }
    }
    if ((cfg->flags & OW_WIN_FLAG_HIDDEN) != 0u) {
        sdl_flags |= SDL_WINDOW_HIDDEN;
    }
    if ((cfg->flags & OW_WIN_FLAG_RESIZABLE) != 0u) {
        sdl_flags |= SDL_WINDOW_RESIZABLE;
    }
    if ((cfg->flags & OW_WIN_FLAG_FULLSCREEN) != 0u) {
        sdl_flags |= SDL_WINDOW_FULLSCREEN;
    }

    w->sdl_win = SDL_CreateWindow(title, width, height, sdl_flags);
    if (w->sdl_win == NULL) {
        free(w);
        ow_platform_video_shutdown();
        return -1;
    }

    if ((sdl_flags & SDL_WINDOW_OPENGL) != 0u) {
        w->gl_ctx = SDL_GL_CreateContext(w->sdl_win);
        if (w->gl_ctx == NULL) {
            SDL_DestroyWindow(w->sdl_win);
            free(w);
            ow_platform_video_shutdown();
            return -1;
        }
        (void)SDL_GL_MakeCurrent(w->sdl_win, w->gl_ctx);
    }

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
    if (out_w != NULL) {
        *out_w = w;
    }
    if (out_h != NULL) {
        *out_h = h;
    }
}

int ow_window_is_gles(const ow_window *win)
{
    return (win != NULL) ? win->is_gles : 0;
}

void *ow_window_native_sdl(ow_window *win)
{
    return (win != NULL) ? (void *)win->sdl_win : NULL;
}

void *ow_window_get_gl_proc(const char *name)
{
    /* SDL_FunctionPointer -> void* conversion for C11 -Wpedantic */
    SDL_FunctionPointer fp = SDL_GL_GetProcAddress(name);
    void *ptr = NULL;
    memcpy(&ptr, &fp, sizeof(ptr));
    return ptr;
}

void ow_window_compute_viewport(int32_t win_w, int32_t win_h,
                                int32_t internal_w, int32_t internal_h,
                                int integer_scale, int keep_aspect,
                                ow_viewport_rect *out_rect)
{
    if (out_rect == NULL) {
        return;
    }
    if (win_w <= 0 || win_h <= 0 || internal_w <= 0 || internal_h <= 0) {
        out_rect->x = 0;
        out_rect->y = 0;
        out_rect->w = win_w > 0 ? win_w : 0;
        out_rect->h = win_h > 0 ? win_h : 0;
        return;
    }

    if (integer_scale) {
        int32_t sx = win_w / internal_w;
        int32_t sy = win_h / internal_h;
        int32_t scale = (sx < sy) ? sx : sy;
        if (scale >= 1) {
            out_rect->w = internal_w * scale;
            out_rect->h = internal_h * scale;
            out_rect->x = (win_w - out_rect->w) / 2;
            out_rect->y = (win_h - out_rect->h) / 2;
            return;
        }
        /* Window smaller than 1x: fall through to aspect-preserving fit. */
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
