/* OpenOutwars Stage 2: Deterministic World & Simulation Raycaster.
 *
 * Pure C11, zero OS dependencies, 32-bit WASM safe.
 * Intersects rays against:
 *   1. DPC shift-aware heightfields (2D Amanatides-Woo DDA + exact plane math)
 *   2. .GPC/.RPC terrain ramp quads and triangles
 *   3. DPC static triangle meshes (untextured + textured batches)
 *   4. Live simulation units, players, and active destructibles (ow_raycast_sim)
 */

#include "standalone/ow_ai.h"

#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* Internal hook provided by ow_ai.c (compiled in the same Stage 2 module). */
extern uint32_t ow_ai_internal_get_destructibles(const ow_sim *sim,
                                                 const ow_destructible_state **out_arr);

/* ---------------------------------------------------------------------------
 * Little-Endian & Vector Math Helpers
 * --------------------------------------------------------------------------- */

static int16_t rc_le16s(const uint8_t *p)
{
    uint16_t u = (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
    return (int16_t)u;
}

static int32_t rc_le32s(const uint8_t *p)
{
    uint32_t u = (uint32_t)p[0] |
                 ((uint32_t)p[1] << 8u) |
                 ((uint32_t)p[2] << 16u) |
                 ((uint32_t)p[3] << 24u);
    return (int32_t)u;
}

static int rc_finite3(float x, float y, float z)
{
    return isfinite(x) && isfinite(y) && isfinite(z);
}

static int rc_normalize_dir(float dx, float dy, float dz, float out_d[3])
{
    float ax = fabsf(dx);
    float ay = fabsf(dy);
    float az = fabsf(dz);
    float m = ax;
    float sx, sy, sz, len;

    if (ay > m) m = ay;
    if (az > m) m = az;
    if (!isfinite(m) || !(m > 0.0f)) {
        return 0;
    }
    sx = dx / m;
    sy = dy / m;
    sz = dz / m;
    len = sqrtf(sx * sx + sy * sy + sz * sz);
    if (!isfinite(len) || !(len > 1e-6f)) {
        return 0;
    }
    out_d[0] = sx / len;
    out_d[1] = sy / len;
    out_d[2] = sz / len;
    return 1;
}

static void rc_normalize3(float v[3])
{
    float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (len > 1e-6f) {
        v[0] /= len;
        v[1] /= len;
        v[2] /= len;
    } else {
        v[0] = 0.0f;
        v[1] = 0.0f;
        v[2] = 1.0f;
    }
}

static int rc_ray_aabb(const float o[3], const float d[3], float max_t,
                       const float bmin[3], const float bmax[3],
                       float *out_tmin, float *out_tmax)
{
    float tmin = 0.0f;
    float tmax = max_t;
    int axis;

    for (axis = 0; axis < 3; axis++) {
        if (fabsf(d[axis]) < 1e-8f) {
            if (o[axis] < bmin[axis] || o[axis] > bmax[axis]) {
                return 0;
            }
        } else {
            float inv = 1.0f / d[axis];
            float t0 = (bmin[axis] - o[axis]) * inv;
            float t1 = (bmax[axis] - o[axis]) * inv;
            if (t0 > t1) {
                float tmp = t0;
                t0 = t1;
                t1 = tmp;
            }
            if (t0 > tmin) tmin = t0;
            if (t1 < tmax) tmax = t1;
            if (tmax < tmin) {
                return 0;
            }
        }
    }
    if (out_tmin != NULL) *out_tmin = tmin;
    if (out_tmax != NULL) *out_tmax = tmax;
    return 1;
}

static int rc_ray_slab2d(float ox, float oy, float dx, float dy, float max_t,
                         float minx, float maxx, float miny, float maxy,
                         float *out_tmin, float *out_tmax)
{
    float tmin = 0.0f;
    float tmax = max_t;

    if (fabsf(dx) < 1e-8f) {
        if (ox < minx || ox > maxx) return 0;
    } else {
        float inv = 1.0f / dx;
        float t0 = (minx - ox) * inv;
        float t1 = (maxx - ox) * inv;
        if (t0 > t1) { float tmp = t0; t0 = t1; t1 = tmp; }
        if (t0 > tmin) tmin = t0;
        if (t1 < tmax) tmax = t1;
        if (tmax < tmin) return 0;
    }

    if (fabsf(dy) < 1e-8f) {
        if (oy < miny || oy > maxy) return 0;
    } else {
        float inv = 1.0f / dy;
        float t0 = (miny - oy) * inv;
        float t1 = (maxy - oy) * inv;
        if (t0 > t1) { float tmp = t0; t0 = t1; t1 = tmp; }
        if (t0 > tmin) tmin = t0;
        if (t1 < tmax) tmax = t1;
        if (tmax < tmin) return 0;
    }

    *out_tmin = tmin;
    *out_tmax = tmax;
    return 1;
}

/* Two-sided Moller-Trumbore ray-triangle intersection. */
static int rc_ray_triangle(const float o[3], const float d[3], float max_t,
                           const float v0[3], const float v1[3], const float v2[3],
                           float *out_t, float out_n[3])
{
    float e1[3], e2[3], pvec[3], tvec[3], qvec[3];
    float det, inv_det, u, v, t;

    e1[0] = v1[0] - v0[0]; e1[1] = v1[1] - v0[1]; e1[2] = v1[2] - v0[2];
    e2[0] = v2[0] - v0[0]; e2[1] = v2[1] - v0[1]; e2[2] = v2[2] - v0[2];

    pvec[0] = d[1] * e2[2] - d[2] * e2[1];
    pvec[1] = d[2] * e2[0] - d[0] * e2[2];
    pvec[2] = d[0] * e2[1] - d[1] * e2[0];

    det = e1[0] * pvec[0] + e1[1] * pvec[1] + e1[2] * pvec[2];
    if (fabsf(det) < 1e-7f) {
        return 0;
    }
    inv_det = 1.0f / det;

    tvec[0] = o[0] - v0[0];
    tvec[1] = o[1] - v0[1];
    tvec[2] = o[2] - v0[2];

    u = (tvec[0] * pvec[0] + tvec[1] * pvec[1] + tvec[2] * pvec[2]) * inv_det;
    if (u < -1e-5f || u > 1.0f + 1e-5f) {
        return 0;
    }

    qvec[0] = tvec[1] * e1[2] - tvec[2] * e1[1];
    qvec[1] = tvec[2] * e1[0] - tvec[0] * e1[2];
    qvec[2] = tvec[0] * e1[1] - tvec[1] * e1[0];

    v = (d[0] * qvec[0] + d[1] * qvec[1] + d[2] * qvec[2]) * inv_det;
    if (v < -1e-5f || u + v > 1.0f + 1e-5f) {
        return 0;
    }

    t = (e2[0] * qvec[0] + e2[1] * qvec[1] + e2[2] * qvec[2]) * inv_det;
    if (t < 0.0f || t >= max_t) {
        return 0;
    }

    *out_t = t;
    out_n[0] = e1[1] * e2[2] - e1[2] * e2[1];
    out_n[1] = e1[2] * e2[0] - e1[0] * e2[2];
    out_n[2] = e1[0] * e2[1] - e1[1] * e2[0];
    rc_normalize3(out_n);
    if (out_n[0] * d[0] + out_n[1] * d[1] + out_n[2] * d[2] > 0.0f) {
        out_n[0] = -out_n[0];
        out_n[1] = -out_n[1];
        out_n[2] = -out_n[2];
    }
    return 1;
}

/* Ray-sphere intersection returning earliest non-negative t < max_t. */
static int rc_ray_sphere(const float o[3], const float d[3], float max_t,
                         const float center[3], float radius,
                         float *out_t, float out_n[3])
{
    float oc[3];
    float b, c, disc, sq, t;

    if (radius <= 0.0f) return 0;
    oc[0] = o[0] - center[0];
    oc[1] = o[1] - center[1];
    oc[2] = o[2] - center[2];

    b = oc[0] * d[0] + oc[1] * d[1] + oc[2] * d[2];
    c = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - radius * radius;
    disc = b * b - c;
    if (disc < 0.0f) return 0;

    sq = sqrtf(disc);
    t = -b - sq;
    if (t < 0.0f) {
        t = -b + sq;
        if (t < 0.0f) return 0;
        /* Origin starts inside sphere -> hit at t = 0 */
        t = 0.0f;
    }
    if (t >= max_t) return 0;

    *out_t = t;
    out_n[0] = (o[0] + d[0] * t) - center[0];
    out_n[1] = (o[1] + d[1] * t) - center[1];
    out_n[2] = (o[2] + d[2] * t) - center[2];
    rc_normalize3(out_n);
    return 1;
}

/* ---------------------------------------------------------------------------
 * 1. DPC Heightfield Raycaster (shift-delta aware, exact cell planes)
 * --------------------------------------------------------------------------- */

static void rc_test_hf_layer(const uint8_t *layer,
                             float cell_x0, float cell_y0,
                             float inv_cw, float inv_ch,
                             const float lo[3], const float ld[3],
                             float t_cell_min, float t_cell_max,
                             float *best_t, float best_n[3], int *got_hit)
{
    int flip = ((layer[6] & 2u) != 0u) ? 1 : 0;
    int tri;

    for (tri = 0; tri < 2; tri++) {
        int16_t a, b, c, d_val;
        float nx, ny, nz, f0, fdot, t;
        float hx, hy, u, v, uf;

        if (tri == 0) {
            if ((layer[6] & 1u) == 0u) continue;
            a     = rc_le16s(layer + 0u);
            b     = rc_le16s(layer + 2u);
            c     = rc_le16s(layer + 4u);
            d_val = rc_le16s(layer + 0x10u);
        } else {
            if ((layer[0x0Eu] & 1u) == 0u) continue;
            a     = rc_le16s(layer + 8u);
            b     = rc_le16s(layer + 0x0Au);
            c     = rc_le16s(layer + 0x0Cu);
            d_val = rc_le16s(layer + 0x12u);
        }

        if (a == 0 && b == 0 && c == 0) continue;

        nx = (float)a / 4096.0f;
        ny = (float)b / 4096.0f;
        nz = (float)c / 4096.0f;

        f0   = nx * lo[0] + ny * lo[1] + nz * lo[2] + (float)d_val;
        fdot = nx * ld[0] + ny * ld[1] + nz * ld[2];
        if (fabsf(fdot) < 1e-8f) continue;

        t = -f0 / fdot;
        if (t < 0.0f || t >= *best_t) continue;
        if (t < t_cell_min - 1e-2f || t > t_cell_max + 1e-2f) continue;

        hx = lo[0] + ld[0] * t;
        hy = lo[1] + ld[1] * t;
        u = (hx - cell_x0) * inv_cw;
        v = (hy - cell_y0) * inv_ch;
        if (u < -1e-3f || u > 1.0f + 1e-3f || v < -1e-3f || v > 1.0f + 1e-3f) {
            continue;
        }
        uf = flip ? (1.0f - u) : u;
        if (tri == 0) {
            if (uf < v - 1e-3f) continue;
        } else {
            if (uf > v + 1e-3f) continue;
        }

        *best_t = t;
        best_n[0] = nx;
        best_n[1] = ny;
        best_n[2] = nz;
        rc_normalize3(best_n);
        *got_hit = 1;
    }
}

static float rc_eval_hf_layer_depth_at(const uint8_t *layer,
                                       float cell_x0, float cell_y0,
                                       float inv_cw, float inv_ch,
                                       const float pt[3], int *valid)
{
    int flip = ((layer[6] & 2u) != 0u) ? 1 : 0;
    float u = (pt[0] - cell_x0) * inv_cw;
    float v = (pt[1] - cell_y0) * inv_ch;
    float uf = flip ? (1.0f - u) : u;
    int16_t a, b, c, d_val;

    if (uf > v) {
        if ((layer[6] & 1u) == 0u) { *valid = 0; return 0.0f; }
        a     = rc_le16s(layer + 0u);
        b     = rc_le16s(layer + 2u);
        c     = rc_le16s(layer + 4u);
        d_val = rc_le16s(layer + 0x10u);
    } else {
        if ((layer[0x0Eu] & 1u) == 0u) { *valid = 0; return 0.0f; }
        a     = rc_le16s(layer + 8u);
        b     = rc_le16s(layer + 0x0Au);
        c     = rc_le16s(layer + 0x0Cu);
        d_val = rc_le16s(layer + 0x12u);
    }
    if (a == 0 && b == 0 && c == 0) {
        *valid = 0;
        return 0.0f;
    }
    *valid = 1;
    return ((float)a * pt[0] + (float)b * pt[1] + (float)c * pt[2]) / 4096.0f + (float)d_val;
}

static void rc_raycast_heightfield(const ow_dpc_heightfield *hf,
                                   const float o[3], const float d[3],
                                   ow_ray_hit *best)
{
    int32_t shift_delta;
    float scale;
    float lo[3], ld[3];
    float minx, maxx, miny, maxy;
    float t_enter, t_exit;
    uint32_t total_x, total_y;
    float cell_w, cell_h, inv_cw, inv_ch;
    int32_t cx, cy, step_x, step_y;
    float t_max_x, t_max_y, t_delta_x, t_delta_y;
    float t_cur;
    uint32_t max_steps, step;
    int prev_above = 0;
    int have_prev = 0;
    int last_axis = -1;

    if (hf == NULL || hf->cells == NULL || hf->cols == 0u || hf->rows == 0u ||
        hf->stride < 20u || hf->cells_bytes < 20u) {
        return;
    }

    shift_delta = hf->node_shift - hf->root_shift;
    if (shift_delta < -24 || shift_delta > 24) {
        return;
    }
    scale = ldexpf(1.0f, shift_delta);

    lo[0] = o[0] * scale + (float)hf->world_offset[0];
    lo[1] = o[1] * scale + (float)hf->world_offset[1];
    lo[2] = o[2] * scale + (float)hf->world_offset[2];
    ld[0] = d[0] * scale;
    ld[1] = d[1] * scale;
    ld[2] = d[2] * scale;
    if (!rc_finite3(lo[0], lo[1], lo[2]) || !rc_finite3(ld[0], ld[1], ld[2])) {
        return;
    }

    minx = (float)hf->origin[0];
    miny = (float)hf->origin[1];
    maxx = minx + (float)hf->extent[0];
    maxy = miny + (float)hf->extent[1];
    if (maxx <= minx || maxy <= miny) {
        return;
    }

    if (!rc_ray_slab2d(lo[0], lo[1], ld[0], ld[1], best->dist,
                       minx, maxx, miny, maxy, &t_enter, &t_exit)) {
        return;
    }

    total_x = ((uint32_t)hf->cell_shift_x + (uint32_t)(uint8_t)hf->node_shift) & 31u;
    total_y = ((uint32_t)hf->cell_shift_y + (uint32_t)(uint8_t)hf->node_shift) & 31u;
    if (total_x > 24u || total_y > 24u) {
        return;
    }
    cell_w = (float)(1u << total_x);
    cell_h = (float)(1u << total_y);
    inv_cw = 1.0f / cell_w;
    inv_ch = 1.0f / cell_h;

    {
        float sx = lo[0] + ld[0] * t_enter;
        float sy = lo[1] + ld[1] * t_enter;
        float fx_f = floorf((sx - minx) * inv_cw);
        float fy_f = floorf((sy - miny) * inv_ch);
        float max_cx = (float)(hf->cols - 1u);
        float max_cy = (float)(hf->rows - 1u);
        if (!isfinite(fx_f) || !isfinite(fy_f)) {
            return;
        }
        if (fx_f < 0.0f) fx_f = 0.0f;
        if (fx_f > max_cx) fx_f = max_cx;
        if (fy_f < 0.0f) fy_f = 0.0f;
        if (fy_f > max_cy) fy_f = max_cy;
        cx = (int32_t)fx_f;
        cy = (int32_t)fy_f;
    }

    if (ld[0] > 1e-8f) {
        step_x = 1;
        t_max_x = ((minx + (float)(cx + 1) * cell_w) - lo[0]) / ld[0];
        t_delta_x = cell_w / ld[0];
    } else if (ld[0] < -1e-8f) {
        step_x = -1;
        t_max_x = ((minx + (float)cx * cell_w) - lo[0]) / ld[0];
        t_delta_x = -cell_w / ld[0];
    } else {
        step_x = 0;
        t_max_x = FLT_MAX;
        t_delta_x = FLT_MAX;
    }

    if (ld[1] > 1e-8f) {
        step_y = 1;
        t_max_y = ((miny + (float)(cy + 1) * cell_h) - lo[1]) / ld[1];
        t_delta_y = cell_h / ld[1];
    } else if (ld[1] < -1e-8f) {
        step_y = -1;
        t_max_y = ((miny + (float)cy * cell_h) - lo[1]) / ld[1];
        t_delta_y = -cell_h / ld[1];
    } else {
        step_y = 0;
        t_max_y = FLT_MAX;
        t_delta_y = FLT_MAX;
    }

    t_cur = t_enter;
    max_steps = hf->cols + hf->rows + 8u;
    if (max_steps > 8192u) max_steps = 8192u;

    for (step = 0u; step < max_steps; step++) {
        float t_next = (t_max_x < t_max_y) ? t_max_x : t_max_y;
        float t_seg_end = (t_next < t_exit) ? t_next : t_exit;
        uint64_t cell_off64;
        const uint8_t *cell;
        float cx0, cy0;
        float hit_t = best->dist;
        float hit_n[3] = { 0.0f, 0.0f, 1.0f };
        int got_hit = 0;

        if (t_cur > best->dist || t_cur > t_exit) {
            break;
        }
        if (t_seg_end > best->dist) {
            t_seg_end = best->dist;
        }
        if (cx < 0 || (uint32_t)cx >= hf->cols || cy < 0 || (uint32_t)cy >= hf->rows) {
            break;
        }

        cell_off64 = (uint64_t)hf->stride *
                     ((uint64_t)(uint32_t)cy * (uint64_t)hf->cols + (uint64_t)(uint32_t)cx);
        if (cell_off64 > (uint64_t)hf->cells_bytes ||
            (uint64_t)hf->stride > (uint64_t)hf->cells_bytes - cell_off64) {
            break;
        }
        cell = hf->cells + (size_t)cell_off64;
        cx0 = minx + (float)cx * cell_w;
        cy0 = miny + (float)cy * cell_h;

        /* Detect side entry into a vertical cliff step between adjacent cells. */
        if (have_prev && prev_above && t_cur > 0.0f && t_cur < best->dist) {
            float pe[3];
            int valid0 = 0;
            float d0;
            pe[0] = lo[0] + ld[0] * t_cur;
            pe[1] = lo[1] + ld[1] * t_cur;
            pe[2] = lo[2] + ld[2] * t_cur;
            d0 = rc_eval_hf_layer_depth_at(cell, cx0, cy0, inv_cw, inv_ch, pe, &valid0);
            if (valid0 && d0 < -0.5f) {
                hit_t = t_cur;
                hit_n[0] = (last_axis == 0) ? (float)(-step_x) : 0.0f;
                hit_n[1] = (last_axis == 1) ? (float)(-step_y) : 0.0f;
                hit_n[2] = 0.0f;
                rc_normalize3(hit_n);
                got_hit = 1;
            }
        }

        if (!got_hit) {
            rc_test_hf_layer(cell, cx0, cy0, inv_cw, inv_ch, lo, ld,
                             t_cur, t_seg_end, &hit_t, hit_n, &got_hit);
            if ((hf->flags & 1u) != 0u && hf->stride >= 40u) {
                rc_test_hf_layer(cell + 0x14u, cx0, cy0, inv_cw, inv_ch, lo, ld,
                                 t_cur, t_seg_end, &hit_t, hit_n, &got_hit);
            }
        }

        if (got_hit && hit_t < best->dist) {
            best->hit          = 1;
            best->kind         = OW_RAY_HIT_HEIGHTFIELD;
            best->dist         = hit_t;
            best->pos[0]       = o[0] + d[0] * hit_t;
            best->pos[1]       = o[1] + d[1] * hit_t;
            best->pos[2]       = o[2] + d[2] * hit_t;
            best->normal[0]    = hit_n[0];
            best->normal[1]    = hit_n[1];
            best->normal[2]    = hit_n[2];
            best->entity_index = -1;
            best->special_id   = hf->special_id;
            /* DDA visits cells monotonically in t -> earliest hit in this cell wins. */
            break;
        }

        /* Track whether ray exits this cell above the primary terrain layer. */
        {
            float px[3];
            int valid0 = 0;
            float d0;
            px[0] = lo[0] + ld[0] * t_seg_end;
            px[1] = lo[1] + ld[1] * t_seg_end;
            px[2] = lo[2] + ld[2] * t_seg_end;
            d0 = rc_eval_hf_layer_depth_at(cell, cx0, cy0, inv_cw, inv_ch, px, &valid0);
            have_prev  = valid0;
            prev_above = (valid0 && d0 >= 0.0f) ? 1 : 0;
        }

        if (step_x == 0 && step_y == 0) {
            break;
        }
        if (t_max_x < t_max_y) {
            t_cur = t_max_x;
            t_max_x += t_delta_x;
            cx += step_x;
            last_axis = 0;
        } else {
            t_cur = t_max_y;
            t_max_y += t_delta_y;
            cy += step_y;
            last_axis = 1;
        }
    }
}

/* ---------------------------------------------------------------------------
 * 2. .GPC/.RPC Terrain Ramps Raycaster
 * --------------------------------------------------------------------------- */

static void rc_ramp_corner_world(float rx, float ry, float dir0, float dir1,
                                 float u, float v, float z, float out_w[3])
{
    out_w[0] = rx + (u * dir1 + v * dir0) / 4096.0f;
    out_w[1] = ry + (-u * dir0 + v * dir1) / 4096.0f;
    out_w[2] = z;
}

static void rc_raycast_ramps(const ow_ramps_world *ramps,
                             const float o[3], const float d[3],
                             ow_ray_hit *best)
{
    uint32_t ri;

    if (ramps == NULL || !ramps->loaded ||
        (ramps->ramp_count == 0u && ramps->group_count == 0u)) {
        return;
    }

    for (ri = 0u; ri < ramps->ramp_count && ri < OW_RAMPS_MAX_RAMPS; ri++) {
        const uint8_t *rmp = ramps->ramps + (size_t)ri * 40u;
        int32_t span0 = rc_le16s(rmp + 2u);
        int32_t span1 = rc_le16s(rmp + 4u);
        float dir0, dir1, rx, ry;
        float h0, h1, h2, h3;
        float p00[3], p10[3], p01[3], p11[3];
        float bmin[3], bmax[3];
        float hit_t, hit_n[3];
        int axis;

        if (rmp[0] > 1u || span0 <= 0 || span1 <= 0) {
            continue;
        }

        dir0 = (float)rc_le16s(rmp + 6u);
        dir1 = (float)rc_le16s(rmp + 8u);
        rx   = (float)rc_le32s(rmp + 0x20u);
        ry   = (float)rc_le32s(rmp + 0x24u);
        h0   = (float)rc_le32s(rmp + 0x10u);
        h1   = (float)rc_le32s(rmp + 0x14u);
        h2   = (float)rc_le32s(rmp + 0x18u);
        h3   = (float)rc_le32s(rmp + 0x1Cu);

        rc_ramp_corner_world(rx, ry, dir0, dir1, 0.0f, 0.0f, h0, p00);
        rc_ramp_corner_world(rx, ry, dir0, dir1, (float)span0, 0.0f, h1, p10);
        rc_ramp_corner_world(rx, ry, dir0, dir1, 0.0f, (float)span1, h2, p01);
        rc_ramp_corner_world(rx, ry, dir0, dir1, (float)span0, (float)span1, h3, p11);

        for (axis = 0; axis < 3; axis++) {
            float mn = p00[axis];
            float mx = p00[axis];
            if (p10[axis] < mn) mn = p10[axis];
            if (p10[axis] > mx) mx = p10[axis];
            if (p11[axis] < mn) mn = p11[axis];
            if (p11[axis] > mx) mx = p11[axis];
            if (rmp[0] == 0u) {
                if (p01[axis] < mn) mn = p01[axis];
                if (p01[axis] > mx) mx = p01[axis];
            }
            bmin[axis] = mn - 1.0f;
            bmax[axis] = mx + 1.0f;
        }

        if (!rc_ray_aabb(o, d, best->dist, bmin, bmax, NULL, NULL)) {
            continue;
        }

        /* Triangle 0: (0,0)-(span0,0)-(span0,span1) covers both quad half 0 and rmp[0]==1 */
        if (rc_ray_triangle(o, d, best->dist, p00, p10, p11, &hit_t, hit_n)) {
            best->hit          = 1;
            best->kind         = OW_RAY_HIT_RAMP;
            best->dist         = hit_t;
            best->pos[0]       = o[0] + d[0] * hit_t;
            best->pos[1]       = o[1] + d[1] * hit_t;
            best->pos[2]       = o[2] + d[2] * hit_t;
            best->normal[0]    = hit_n[0];
            best->normal[1]    = hit_n[1];
            best->normal[2]    = hit_n[2];
            best->entity_index = (int32_t)ri;
            best->special_id   = 0u;
        }

        /* Triangle 1: (0,0)-(span0,span1)-(0,span1) for full quad ramps (rmp[0] == 0) */
        if (rmp[0] == 0u &&
            rc_ray_triangle(o, d, best->dist, p00, p11, p01, &hit_t, hit_n)) {
            best->hit          = 1;
            best->kind         = OW_RAY_HIT_RAMP;
            best->dist         = hit_t;
            best->pos[0]       = o[0] + d[0] * hit_t;
            best->pos[1]       = o[1] + d[1] * hit_t;
            best->pos[2]       = o[2] + d[2] * hit_t;
            best->normal[0]    = hit_n[0];
            best->normal[1]    = hit_n[1];
            best->normal[2]    = hit_n[2];
            best->entity_index = (int32_t)ri;
            best->special_id   = 0u;
        }
    }

    /* Also test flat group floors where ramps don't cover */
    for (ri = 0u; ri < ramps->group_count && ri < OW_RAMPS_MAX_GROUPS; ri++) {
        const uint8_t *cg = ramps->groups + (size_t)ri * 32u;
        int32_t gx = rc_le32s(cg + 0u);
        int32_t gy = rc_le32s(cg + 4u);
        int32_t gz = rc_le32s(cg + 8u);
        int32_t sx = rc_le32s(cg + 0x0Cu);
        int32_t sy = rc_le32s(cg + 0x10u);
        float t, hx, hy, lx, ly;

        if (cg[0x1Du] == 0u || sx <= 0 || sy <= 0) {
            continue;
        }
        if (fabsf(d[2]) < 1e-7f) {
            continue;
        }
        t = ((float)gz - o[2]) / d[2];
        if (t < 0.0f || t >= best->dist) {
            continue;
        }
        hx = o[0] + d[0] * t;
        hy = o[1] + d[1] * t;
        lx = hx - (float)gx;
        ly = hy - (float)gy;
        if (cg[0x1Cu] != 0u) {
            float sinv = (float)rc_le16s(cg + 0x14u) / 4096.0f;
            float cosv = (float)rc_le16s(cg + 0x16u) / 4096.0f;
            float nx = lx * cosv - ly * sinv;
            float ny = ly * cosv + lx * sinv;
            lx = nx;
            ly = ny;
        }
        if (lx >= 0.0f && ly >= 0.0f && lx <= (float)sx && ly <= (float)sy) {
            best->hit          = 1;
            best->kind         = OW_RAY_HIT_RAMP;
            best->dist         = t;
            best->pos[0]       = hx;
            best->pos[1]       = hy;
            best->pos[2]       = (float)gz;
            best->normal[0]    = 0.0f;
            best->normal[1]    = 0.0f;
            best->normal[2]    = (d[2] < 0.0f) ? 1.0f : -1.0f;
            best->entity_index = -1;
            best->special_id   = 0u;
        }
    }
}

/* ---------------------------------------------------------------------------
 * 3. DPC Static Triangle Mesh Batch Raycaster
 * --------------------------------------------------------------------------- */

static void rc_raycast_batch(const ow_dpc_batch *b,
                             const float o[3], const float d[3],
                             const float seg_min[3], const float seg_max[3],
                             ow_ray_hit *best)
{
    uint32_t i;

    if (b == NULL || b->verts == NULL || b->indices == NULL || b->icount < 3u) {
        return;
    }

    for (i = 0u; i + 2u < b->icount; i += 3u) {
        uint32_t i0 = b->indices[i + 0u];
        uint32_t i1 = b->indices[i + 1u];
        uint32_t i2 = b->indices[i + 2u];
        const ow_gpu_vertex *gv0, *gv1, *gv2;
        float v0[3], v1[3], v2[3];
        float mn, mx;
        float hit_t, hit_n[3];

        if (i0 >= b->vcount || i1 >= b->vcount || i2 >= b->vcount) {
            continue;
        }
        gv0 = &b->verts[i0];
        gv1 = &b->verts[i1];
        gv2 = &b->verts[i2];

        /* Fast per-triangle segment AABB reject */
        mn = gv0->x; mx = gv0->x;
        if (gv1->x < mn) mn = gv1->x;
        if (gv1->x > mx) mx = gv1->x;
        if (gv2->x < mn) mn = gv2->x;
        if (gv2->x > mx) mx = gv2->x;
        if (mx < seg_min[0] || mn > seg_max[0]) continue;

        mn = gv0->y; mx = gv0->y;
        if (gv1->y < mn) mn = gv1->y;
        if (gv1->y > mx) mx = gv1->y;
        if (gv2->y < mn) mn = gv2->y;
        if (gv2->y > mx) mx = gv2->y;
        if (mx < seg_min[1] || mn > seg_max[1]) continue;

        mn = gv0->z; mx = gv0->z;
        if (gv1->z < mn) mn = gv1->z;
        if (gv1->z > mx) mx = gv1->z;
        if (gv2->z < mn) mn = gv2->z;
        if (gv2->z > mx) mx = gv2->z;
        if (mx < seg_min[2] || mn > seg_max[2]) continue;

        v0[0] = gv0->x; v0[1] = gv0->y; v0[2] = gv0->z;
        v1[0] = gv1->x; v1[1] = gv1->y; v1[2] = gv1->z;
        v2[0] = gv2->x; v2[1] = gv2->y; v2[2] = gv2->z;

        if (rc_ray_triangle(o, d, best->dist, v0, v1, v2, &hit_t, hit_n)) {
            best->hit          = 1;
            best->kind         = OW_RAY_HIT_MESH;
            best->dist         = hit_t;
            best->pos[0]       = o[0] + d[0] * hit_t;
            best->pos[1]       = o[1] + d[1] * hit_t;
            best->pos[2]       = o[2] + d[2] * hit_t;
            best->normal[0]    = hit_n[0];
            best->normal[1]    = hit_n[1];
            best->normal[2]    = hit_n[2];
            best->entity_index = -1;
            best->special_id   = 0u;
        }
    }
}

static void rc_raycast_sg_mesh(const ow_dpc_mesh_geom *mg,
                               const ow_dpc_draw_instance *di,
                               const float o[3], const float d[3],
                               const float seg_min[3], const float seg_max[3],
                               ow_ray_hit *best)
{
    uint32_t pi, i;
    float cx, cy, cz, wx, wy, wz, wr;

    if (mg == NULL || di == NULL) return;

    /* Fast bounding-sphere AABB reject before transforming individual triangles */
    if (mg->sphere_radius > 0) {
        cx = (float)mg->sphere_center[0];
        cy = (float)mg->sphere_center[1];
        cz = (float)mg->sphere_center[2];
        wx = (di->rot[0][0] * cx + di->rot[0][1] * cy + di->rot[0][2] * cz) * di->scale + di->move[0];
        wy = (di->rot[1][0] * cx + di->rot[1][1] * cy + di->rot[1][2] * cz) * di->scale + di->move[1];
        wz = (di->rot[2][0] * cx + di->rot[2][1] * cy + di->rot[2][2] * cz) * di->scale + di->move[2];
        wr = (float)mg->sphere_radius * di->scale + 1.0f;
        {
            float bmin[3] = { wx - wr, wy - wr, wz - wr };
            float bmax[3] = { wx + wr, wy + wr, wz + wr };
            if (!rc_ray_aabb(o, d, best->dist, bmin, bmax, NULL, NULL)) {
                return;
            }
        }
    }

    for (pi = 0u; pi < mg->part_count; pi++) {
        const ow_dpc_mesh_part *p = &mg->parts[pi];
        if (p->verts == NULL || p->indices == NULL || p->icount < 3u) continue;
        for (i = 0u; i + 2u < p->icount; i += 3u) {
            uint32_t i0 = p->indices[i + 0u];
            uint32_t i1 = p->indices[i + 1u];
            uint32_t i2 = p->indices[i + 2u];
            const ow_gpu_vertex *gv[3];
            float v[3][3];
            float mn, mx;
            float hit_t, hit_n[3];
            int k;

            if (i0 >= p->vcount || i1 >= p->vcount || i2 >= p->vcount) continue;
            gv[0] = &p->verts[i0];
            gv[1] = &p->verts[i1];
            gv[2] = &p->verts[i2];
            for (k = 0; k < 3; k++) {
                float lx = gv[k]->x, ly = gv[k]->y, lz = gv[k]->z;
                v[k][0] = (di->rot[0][0] * lx + di->rot[0][1] * ly + di->rot[0][2] * lz) * di->scale + di->move[0];
                v[k][1] = (di->rot[1][0] * lx + di->rot[1][1] * ly + di->rot[1][2] * lz) * di->scale + di->move[1];
                v[k][2] = (di->rot[2][0] * lx + di->rot[2][1] * ly + di->rot[2][2] * lz) * di->scale + di->move[2];
            }

            mn = v[0][0]; mx = v[0][0];
            if (v[1][0] < mn) mn = v[1][0];
            if (v[1][0] > mx) mx = v[1][0];
            if (v[2][0] < mn) mn = v[2][0];
            if (v[2][0] > mx) mx = v[2][0];
            if (mx < seg_min[0] || mn > seg_max[0]) continue;

            mn = v[0][1]; mx = v[0][1];
            if (v[1][1] < mn) mn = v[1][1];
            if (v[1][1] > mx) mx = v[1][1];
            if (v[2][1] < mn) mn = v[2][1];
            if (v[2][1] > mx) mx = v[2][1];
            if (mx < seg_min[1] || mn > seg_max[1]) continue;

            mn = v[0][2]; mx = v[0][2];
            if (v[1][2] < mn) mn = v[1][2];
            if (v[1][2] > mx) mx = v[1][2];
            if (v[2][2] < mn) mn = v[2][2];
            if (v[2][2] > mx) mx = v[2][2];
            if (mx < seg_min[2] || mn > seg_max[2]) continue;

            if (rc_ray_triangle(o, d, best->dist, v[0], v[1], v[2], &hit_t, hit_n)) {
                best->hit          = 1;
                best->kind         = OW_RAY_HIT_MESH;
                best->dist         = hit_t;
                best->pos[0]       = o[0] + d[0] * hit_t;
                best->pos[1]       = o[1] + d[1] * hit_t;
                best->pos[2]       = o[2] + d[2] * hit_t;
                best->normal[0]    = hit_n[0];
                best->normal[1]    = hit_n[1];
                best->normal[2]    = hit_n[2];
                best->entity_index = -1;
                best->special_id   = mg->special_id;
            }
        }
    }
}

static void rc_raycast_scene_graph(const ow_dpc_scene *dpc,
                                   const float o[3], const float d[3],
                                   const float seg_min[3], const float seg_max[3],
                                   ow_ray_hit *best)
{
    ow_dpc_eval_options opts;
    ow_dpc_draw_instance stack_inst[512];
    ow_dpc_draw_instance *inst = stack_inst;
    uint32_t cap = 512u;
    int32_t count, i;

    memset(&opts, 0, sizeof(opts));
    opts.cam_pos[0]   = (int32_t)lroundf(o[0]);
    opts.cam_pos[1]   = (int32_t)lroundf(o[1]);
    opts.cam_pos[2]   = (int32_t)lroundf(o[2]);
    opts.detail_level = (uint32_t)OW_DETAIL_HIGH;
    opts.use_switches = 1;
    opts.clip_range   = best->dist;

    count = ow_dpc_eval_frame(dpc, &opts, inst, cap, NULL);
    if (count > (int32_t)cap) {
        inst = (ow_dpc_draw_instance *)malloc((size_t)count * sizeof(ow_dpc_draw_instance));
        if (inst != NULL) {
            cap = (uint32_t)count;
            count = ow_dpc_eval_frame(dpc, &opts, inst, cap, NULL);
        } else {
            inst = stack_inst;
            count = (int32_t)cap;
        }
    }
    for (i = 0; i < count; i++) {
        int32_t midx = inst[i].mesh_index;
        if (midx >= 0 && (uint32_t)midx < dpc->sg_mesh_count) {
            rc_raycast_sg_mesh(&dpc->sg_meshes[midx], &inst[i], o, d, seg_min, seg_max, best);
        }
    }
    if (inst != stack_inst) {
        free(inst);
    }
}

/* ---------------------------------------------------------------------------
 * Public API: ow_raycast_world, ow_raycast_sim, ow_ai_has_los
 * --------------------------------------------------------------------------- */

ow_ray_hit ow_raycast_world(const ow_dpc_scene *dpc, const ow_ramps_world *ramps,
                            float ox, float oy, float oz,
                            float dx, float dy, float dz, float max_dist)
{
    ow_ray_hit best;
    float o[3], d[3];
    uint32_t i;

    memset(&best, 0, sizeof(best));
    best.entity_index = -1;

    if (!rc_finite3(ox, oy, oz) || !rc_finite3(dx, dy, dz) ||
        !isfinite(max_dist) || max_dist <= 0.0f) {
        return best;
    }

    if (!rc_normalize_dir(dx, dy, dz, d)) {
        return best;
    }

    o[0] = ox; o[1] = oy; o[2] = oz;
    best.dist = max_dist;

    /* 1. DPC heightfields (tightens best.dist quickly via 2D DDA) */
    if (dpc != NULL) {
        for (i = 0u; i < dpc->heightfield_count && i < OW_DPC_MAX_HEIGHTFIELDS; i++) {
            rc_raycast_heightfield(&dpc->heightfields[i], o, d, &best);
        }
    }

    /* 2. .GPC/.RPC ramps */
    if (ramps != NULL && ramps->loaded) {
        rc_raycast_ramps(ramps, o, d, &best);
    }

    /* 3. DPC triangle meshes (preserved scene graph or synthetic flat batches) */
    if (dpc != NULL) {
        int test_meshes = 1;
        if (dpc->has_bounds) {
            if (!rc_ray_aabb(o, d, best.dist, dpc->bounds_min, dpc->bounds_max, NULL, NULL)) {
                test_meshes = 0;
            }
        }
        if (test_meshes) {
            float seg_min[3], seg_max[3];
            int axis;
            for (axis = 0; axis < 3; axis++) {
                float e = o[axis] + d[axis] * best.dist;
                seg_min[axis] = (o[axis] < e ? o[axis] : e) - 1.0f;
                seg_max[axis] = (o[axis] > e ? o[axis] : e) + 1.0f;
            }
            if (dpc->sg_node_count > 0u) {
                rc_raycast_scene_graph(dpc, o, d, seg_min, seg_max, &best);
            } else {
                rc_raycast_batch(&dpc->untextured, o, d, seg_min, seg_max, &best);
                for (i = 0u; i < OW_RENDERER_MAX_TEXTURES; i++) {
                    if (dpc->textured[i].icount >= 3u) {
                        rc_raycast_batch(&dpc->textured[i], o, d, seg_min, seg_max, &best);
                    }
                }
            }
        }
    }

    if (!best.hit) {
        best.dist = 0.0f;
    }
    return best;
}

ow_ray_hit ow_raycast_sim(const ow_sim *sim,
                          float ox, float oy, float oz,
                          float dx, float dy, float dz, float max_dist,
                          int ignore_unit, int ignore_player)
{
    ow_ray_hit best;
    float o[3], d[3];
    uint32_t i;

    memset(&best, 0, sizeof(best));
    best.entity_index = -1;

    if (sim == NULL || !sim->loaded) {
        return best;
    }
    if (!rc_finite3(ox, oy, oz) || !rc_finite3(dx, dy, dz) ||
        !isfinite(max_dist) || max_dist <= 0.0f) {
        return best;
    }
    if (!rc_normalize_dir(dx, dy, dz, d)) {
        return best;
    }

    o[0] = ox; o[1] = oy; o[2] = oz;

    /* 1. Static world geometry */
    best = ow_raycast_world(sim->has_dpc ? &sim->dpc : NULL,
                            sim->ramps.loaded ? &sim->ramps : NULL,
                            ox, oy, oz, d[0], d[1], d[2], max_dist);
    if (!best.hit) {
        best.dist = max_dist;
    }

    /* 2. Active destructibles (OIDs 0xFA0..0x1193) */
    {
        const ow_destructible_state *destrs = NULL;
        uint32_t dcnt = ow_ai_internal_get_destructibles(sim, &destrs);
        for (i = 0u; i < dcnt; i++) {
            float center[3], rad, hit_t, hit_n[3];
            if (destrs[i].destroyed || destrs[i].hp <= 0) continue;
            center[0] = (float)destrs[i].pos[0];
            center[1] = (float)destrs[i].pos[1];
            center[2] = (float)destrs[i].pos[2];
            rad = (destrs[i].radius > 0) ? (float)destrs[i].radius : 256.0f;
            if (rc_ray_sphere(o, d, best.dist, center, rad, &hit_t, hit_n)) {
                best.hit          = 1;
                best.kind         = OW_RAY_HIT_DESTRUCTIBLE;
                best.dist         = hit_t;
                best.pos[0]       = o[0] + d[0] * hit_t;
                best.pos[1]       = o[1] + d[1] * hit_t;
                best.pos[2]       = o[2] + d[2] * hit_t;
                best.normal[0]    = hit_n[0];
                best.normal[1]    = hit_n[1];
                best.normal[2]    = hit_n[2];
                best.entity_index = (int32_t)i;
                best.special_id   = destrs[i].special_id;
            }
        }
    }

    /* 3. Live non-player units */
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        const ow_sim_unit *u = &sim->units[i];
        ow_unit_class_spec spec;
        float center[3], rad, hit_t, hit_n[3];

        if ((int32_t)i == ignore_unit) continue;
        if (!u->active || !u->alive) continue;
        if (u->is_player || (int32_t)i == sim->player.unit_index) continue;

        spec = ow_unit_stats_get((uint16_t)u->type_id);
        rad = ((spec.flags & (OW_UCLASS_VEHICLE | OW_UCLASS_BOSS)) != 0u) ? 180.0f : 96.0f;
        center[0] = (float)u->pos[0];
        center[1] = (float)u->pos[1];
        center[2] = (float)u->pos[2] + rad * 0.6f;

        if (rc_ray_sphere(o, d, best.dist, center, rad, &hit_t, hit_n)) {
            best.hit          = 1;
            best.kind         = OW_RAY_HIT_UNIT;
            best.dist         = hit_t;
            best.pos[0]       = o[0] + d[0] * hit_t;
            best.pos[1]       = o[1] + d[1] * hit_t;
            best.pos[2]       = o[2] + d[2] * hit_t;
            best.normal[0]    = hit_n[0];
            best.normal[1]    = hit_n[1];
            best.normal[2]    = hit_n[2];
            best.entity_index = (int32_t)i;
            best.special_id   = (uint16_t)u->type_id;
        }
    }

    /* 4. Live players (slots 0..OW_SIM_MAX_PLAYERS-1) */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        float center[3], hit_t, hit_n[3];
        int alive = 0;
        int32_t px = 0, py = 0, pz = 0;

        if ((int32_t)i == ignore_player) continue;
        if ((int32_t)i == sim->local_player_slot) {
            if (sim->player.hp > 0) {
                alive = 1;
                px = sim->player.pos[0];
                py = sim->player.pos[1];
                pz = sim->player.pos[2];
            }
        } else if (sim->players[i].active && sim->players[i].alive && sim->players[i].hp > 0) {
            alive = 1;
            px = sim->players[i].pos[0];
            py = sim->players[i].pos[1];
            pz = sim->players[i].pos[2];
        }
        if (!alive) continue;

        center[0] = (float)px;
        center[1] = (float)py;
        center[2] = (float)pz + 64.0f;

        if (rc_ray_sphere(o, d, best.dist, center, 72.0f, &hit_t, hit_n)) {
            best.hit          = 1;
            best.kind         = OW_RAY_HIT_PLAYER;
            best.dist         = hit_t;
            best.pos[0]       = o[0] + d[0] * hit_t;
            best.pos[1]       = o[1] + d[1] * hit_t;
            best.pos[2]       = o[2] + d[2] * hit_t;
            best.normal[0]    = hit_n[0];
            best.normal[1]    = hit_n[1];
            best.normal[2]    = hit_n[2];
            best.entity_index = (int32_t)i;
            best.special_id   = 0u;
        }
    }

    if (!best.hit) {
        best.dist = 0.0f;
    }
    return best;
}

int ow_ai_has_los(const ow_sim *sim, const int32_t from_pos[3], const int32_t to_pos[3])
{
    float dx, dy, dz, dist;
    float d[3];
    ow_ray_hit hit;

    if (sim == NULL || from_pos == NULL || to_pos == NULL) {
        return 0;
    }

    dx = (float)((int64_t)to_pos[0] - (int64_t)from_pos[0]);
    dy = (float)((int64_t)to_pos[1] - (int64_t)from_pos[1]);
    dz = (float)((int64_t)to_pos[2] - (int64_t)from_pos[2]);
    dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (!isfinite(dist) || !(dist > 16.0f)) {
        return 1;
    }
    if (!rc_normalize_dir(dx, dy, dz, d)) {
        return 1;
    }

    hit = ow_raycast_world(sim->has_dpc ? &sim->dpc : NULL,
                           sim->ramps.loaded ? &sim->ramps : NULL,
                           (float)from_pos[0], (float)from_pos[1], (float)from_pos[2],
                           d[0], d[1], d[2], dist - 16.0f);
    return hit.hit ? 0 : 1;
}
