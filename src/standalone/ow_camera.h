/* ow_camera.h - what the player's camera shows: where it is, how it is turned,
 * and how it projects.
 *
 * The original sets its view up with view_setup_4e1498 (0x4E1498), as the
 * display (0x442030) asks for it: 70 degrees from the left edge of the picture to
 * the right (0x46) and square pixels. While the display's panel is there the
 * picture takes only the upper 101/120 of the screen (0x3F577778), so its middle,
 * where the camera looks, is above the middle of the screen. */
#ifndef OPENOUTWARS_STANDALONE_OW_CAMERA_H
#define OPENOUTWARS_STANDALONE_OW_CAMERA_H

#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define OW_CAMERA_HALF_TAN 0.70020754f    /* of 35 degrees */
#define OW_CAMERA_ABOVE_PANEL (101.0f / 120.0f)

typedef struct ow_camera {
    float   eye[3];
    float   right[3], front[3], top[3];
    float   scale[2];  /* what a tangent of 1 to the side and upwards is, in halves of the screen */
    float   middle;    /* how far the camera looks above the middle of the screen, in halves of it */
    int32_t width, height;
    float   znear, zfar;
    float   view_proj[16];
} ow_camera;

/* Its place, and its axes to the right, ahead and up, each 4096 long, as
 * ow_sim_camera has them */
static inline void ow_camera_take(ow_camera *cam, const int32_t pos[3], const int32_t axes[9])
{
    int k;
    for (k = 0; k < 3; k++) {
        cam->eye[k] = (float)pos[k];
        cam->right[k] = (float)axes[k] / 4096.0f;
        cam->front[k] = (float)axes[3 + k] / 4096.0f;
        cam->top[k] = (float)axes[6 + k] / 4096.0f;
    }
}

/* The same from a place and a point to look at. Without an up, or with one
 * straight ahead, it is level. */
static inline void ow_camera_aim(ow_camera *cam, const float eye[3], const float target[3], const float up[3])
{
    static const float level[3] = {0.0f, 0.0f, 1.0f};
    float f[3], r[3], len;
    int k;
    for (k = 0; k < 3; k++) f[k] = target[k] - eye[k];
    len = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (len < 0.001f) {
        f[0] = 0.0f; f[1] = 1.0f; f[2] = 0.0f;
        len = 1.0f;
    }
    for (k = 0; k < 3; k++) f[k] /= len;
    if (up == NULL) up = level;
    r[0] = f[1] * up[2] - f[2] * up[1];
    r[1] = f[2] * up[0] - f[0] * up[2];
    r[2] = f[0] * up[1] - f[1] * up[0];
    len = sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (len < 0.001f) {
        r[0] = 1.0f; r[1] = 0.0f; r[2] = 0.0f;
        len = 1.0f;
    }
    for (k = 0; k < 3; k++) r[k] /= len;
    memcpy(cam->eye, eye, sizeof cam->eye);
    memcpy(cam->front, f, sizeof cam->front);
    memcpy(cam->right, r, sizeof cam->right);
    cam->top[0] = r[1] * f[2] - r[2] * f[1];
    cam->top[1] = r[2] * f[0] - r[0] * f[2];
    cam->top[2] = r[0] * f[1] - r[1] * f[0];
}

/* How it projects on a screen of so many pixels. wide: a screen wider than 4 to
 * 3 shows more to the sides, and is not stretched. share: how much of the
 * height is the picture's, from the top. */
static inline void ow_camera_lens(ow_camera *cam, int32_t width, int32_t height, int wide, float share)
{
    const float aspect = wide && width > 0 && height > 0 ? (float)width / (float)height : 4.0f / 3.0f;
    cam->scale[1] = (4.0f / 3.0f) / OW_CAMERA_HALF_TAN;
    cam->scale[0] = cam->scale[1] / aspect;
    cam->middle = 1.0f - share;
    cam->width = width;
    cam->height = height;
}

/* Preserve 800 by 480 logical pixels when growing the instruments.
 * Use 1.5x at 720p and integer multiples once 2x fits. */
static inline float ow_camera_hud_scale(int32_t width, int32_t height)
{
    const int by_width = width / 800, by_height = height / 480;
    const int scale = by_width < by_height ? by_width : by_height;
    if (scale >= 2) return (float)scale;
    return width >= 1200 && height >= 720 ? 1.5f : 1.0f;
}

/* Where a point is on the screen, in pixels. Returns how far ahead of the
 * camera it is. One behind it, with less than 0, is where it would be as far
 * ahead (hud_reticle, 0x4ADB58). */
static inline float ow_camera_project(const ow_camera *cam, const float pt[3], float *x, float *y)
{
    float d[3], side, up, ahead, depth;
    int k;
    for (k = 0; k < 3; k++) d[k] = pt[k] - cam->eye[k];
    side = d[0] * cam->right[0] + d[1] * cam->right[1] + d[2] * cam->right[2];
    up = d[0] * cam->top[0] + d[1] * cam->top[1] + d[2] * cam->top[2];
    ahead = d[0] * cam->front[0] + d[1] * cam->front[1] + d[2] * cam->front[2];
    depth = fabsf(ahead) < 1.0f ? 50.0f : fabsf(ahead);
    *x = (side / depth * cam->scale[0] * 0.5f + 0.5f) * (float)cam->width;
    *y = (0.5f - 0.5f * (up / depth * cam->scale[1] + cam->middle)) * (float)cam->height;
    return ahead;
}

/* The same for the renderer, by columns */
static inline void ow_camera_matrix(ow_camera *cam, float znear, float zfar)
{
    float *m = cam->view_proj, view[3][4];
    const float depth[2] = {(zfar + znear) / (zfar - znear), -2.0f * zfar * znear / (zfar - znear)};
    int k;
    cam->znear = znear;
    cam->zfar = zfar;
    memcpy(view[0], cam->right, sizeof cam->right);
    memcpy(view[1], cam->top, sizeof cam->top);
    memcpy(view[2], cam->front, sizeof cam->front);
    for (k = 0; k < 3; k++)
        view[k][3] = -(view[k][0] * cam->eye[0] + view[k][1] * cam->eye[1] + view[k][2] * cam->eye[2]);
    for (k = 0; k < 4; k++) {
        m[4 * k] = view[0][k] * cam->scale[0];
        m[4 * k + 1] = view[1][k] * cam->scale[1] + view[2][k] * cam->middle;
        m[4 * k + 2] = view[2][k] * depth[0] + (k == 3 ? depth[1] : 0.0f);
        m[4 * k + 3] = view[2][k];
    }
}

#ifdef __cplusplus
}
#endif

#endif /* OPENOUTWARS_STANDALONE_OW_CAMERA_H */
