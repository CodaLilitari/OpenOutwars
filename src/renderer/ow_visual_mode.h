#ifndef OW_VISUAL_MODE_H
#define OW_VISUAL_MODE_H

#include "phase3/ow_phase3_abi.h"

#include <math.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Helper builders for the three agreed visual modes (docs/renderer.md). */

static inline void ow_visual_preset_classic_sw(ow_visual_switches *out)
{
    ow_phase3_config cfg;
    ow_phase3_config_defaults(&cfg);
    cfg.visual_mode = OW_VMODE_CLASSIC_SW;
    ow_phase3_resolve_visual_switches(&cfg, out);
}

static inline void ow_visual_preset_classic_d3d(ow_visual_switches *out)
{
    ow_phase3_config cfg;
    ow_phase3_config_defaults(&cfg);
    cfg.visual_mode = OW_VMODE_CLASSIC_D3D;
    ow_phase3_resolve_visual_switches(&cfg, out);
}

static inline void ow_visual_preset_enhanced(ow_visual_switches *out,
                                             int32_t width, int32_t height)
{
    ow_phase3_config cfg;
    ow_phase3_config_defaults(&cfg);
    cfg.visual_mode = OW_VMODE_ENHANCED;
    if (width >= 320 && height >= 200) {
        cfg.width  = width;
        cfg.height = height;
    }
    ow_phase3_resolve_visual_switches(&cfg, out);
}

/* Compute Hor+ widescreen horizontal FOV from a 4:3 base vertical FOV.
 * When wide_fov == 0, preserves classic 4:3 horizontal FOV. */
static inline float ow_visual_compute_fov_x(float base_fov_y_rad,
                                            int32_t width, int32_t height,
                                            int32_t wide_fov)
{
    float aspect = (wide_fov != 0 && width > 0 && height > 0)
                 ? ((float)width / (float)height)
                 : (4.0f / 3.0f);
    return 2.0f * atanf(tanf(base_fov_y_rad * 0.5f) * aspect);
}

/* Original outwars.exe detail levels (docs/renderer.md#fog-clip-range-and-detail-level,
 * src/hook/world.c:731-747):
 *   0 (Low,    0x46D7A8): fog/clip x 0.5,  LOD divisor = 2248
 *   1 (Medium, 0x46D844): fog/clip x 0.75, LOD divisor = 2248
 *   2 (High,   0x46D8D8): fog/clip x 1.0,  LOD divisor = 4095 */
typedef enum ow_detail_level {
    OW_DETAIL_LOW    = 0,
    OW_DETAIL_MEDIUM = 1,
    OW_DETAIL_HIGH   = 2
} ow_detail_level;

static inline int32_t ow_detail_lod_divisor(uint32_t detail_level)
{
    return (detail_level >= (uint32_t)OW_DETAIL_HIGH) ? 4095 : 2248;
}

static inline double ow_detail_range_scale(uint32_t detail_level)
{
    if (detail_level == (uint32_t)OW_DETAIL_LOW) {
        return 0.5;
    }
    if (detail_level == (uint32_t)OW_DETAIL_MEDIUM) {
        return 0.75;
    }
    return 1.0;
}

/* Exact 0x4CDF84 nearest-ties-to-even rounding used by 0x46D7A8/0x46D844
 * (src/hook/world.c:559-571) before storing clip_range via 0x4D4DEC. */
static inline int32_t ow_detail_iround_even(float f)
{
    double d = (double)f;
    int64_t whole;
    /* The ranges come from a .MIS file: keep the casts below defined. */
    if (!isfinite(d)) {
        return 0;
    }
    if (d >= 2147483647.0) {
        return INT32_MAX;
    }
    if (d <= -2147483648.0) {
        return INT32_MIN;
    }
    whole = (int64_t)d;
    double fl = (d < 0.0 && (double)whole != d) ? (double)(whole - 1) : (double)whole;
    double frac = d - fl;
    if (frac > 0.5) {
        fl += 1.0;
    } else if (frac == 0.5 && (((int64_t)fl) & 1) != 0) {
        fl += 1.0;
    }
    return (int32_t)fl;
}

/* Populate ow_p3_atmosphere from .MIS atmosphere fields using the exact
 * outwars.exe formulas documented in docs/renderer.md:
 *  - detail_level 0/1/2 scales fog_range & clip_range by 0.5 / 0.75 / 1.0
 *  - Software per-channel fog factor: 2.0 / clamp(p_c, 0, 1) (0x48B810, 0x52D41C..24)
 *  - Direct3D scalar mean: (f0 + f1 + f2) / 6.0 (0x4E7F2C, 0x52D2B4)
 *  - Direct3D fog end: scaled_fog_range / mean (0x4E7EA8) */
static inline void ow_atmosphere_build(ow_p3_atmosphere *out,
                                       uint32_t fog_enabled,
                                       uint32_t detail_level,
                                       const uint8_t fog_rgb[3],
                                       const uint8_t bg_rgb[3],
                                       float raw_fog_range,
                                       float raw_clip_range,
                                       const float raw_fog_power[3])
{
    double scale;
    float mean;
    int i;

    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (detail_level > (uint32_t)OW_DETAIL_HIGH) {
        detail_level = (uint32_t)OW_DETAIL_HIGH;
    }
    scale = ow_detail_range_scale(detail_level);

    out->fog_enabled  = fog_enabled ? 1u : 0u;
    out->detail_level = detail_level;
    for (i = 0; i < 3; i++) {
        float p = (raw_fog_power != NULL) ? raw_fog_power[i] : 1.0f;
        if (!isfinite(p)) {
            p = 1.0f;
        }
        if (p > 1.0f) {
            p = 1.0f;
        }
        if (p < 0.0001f) {
            p = 0.0001f;
        }
        out->fog_rgb[i]       = (fog_rgb != NULL) ? fog_rgb[i] : 0u;
        out->bg_rgb[i]        = (bg_rgb != NULL) ? bg_rgb[i] : 0u;
        out->fog_power[i]     = p;
        out->sw_fog_factor[i] = 2.0f / p;
    }

    if (!isfinite(raw_fog_range) || raw_fog_range < 0.0f) {
        raw_fog_range = 0.0f;
    }
    if (!isfinite(raw_clip_range) || raw_clip_range < 0.0f) {
        raw_clip_range = 0.0f;
    }
    out->fog_range  = (detail_level < (uint32_t)OW_DETAIL_HIGH)
                    ? (float)((double)raw_fog_range * scale)
                    : raw_fog_range;
    out->clip_range = (detail_level < (uint32_t)OW_DETAIL_HIGH)
                    ? (float)ow_detail_iround_even((float)((double)raw_clip_range * scale))
                    : raw_clip_range;
    if (out->clip_range < 1.0f) {
        out->clip_range = 1.0f;
    }

    /* Direct3D scalar fog end (0x4E7F2C + 0x4E7EA8):
     * sum(2/p_c) / 6 == mean(1/p_c). For p=(1,1,1), mean=1.0 -> d3d_fog_end = fog_range.
     * For p=(0.5,0.5,0.5), mean=2.0 -> d3d_fog_end = fog_range / 2. */
    mean = (out->sw_fog_factor[0] + out->sw_fog_factor[1] + out->sw_fog_factor[2]) / 6.0f;
    if (mean < 0.0001f) {
        mean = 1.0f;
    }
    out->d3d_fog_end = out->fog_range / mean;
}

/* Build ow_p3_atmosphere directly from .MIS integer file units (matching
 * 0x46D7A8/0x46D844/0x46D8D8 in src/hook/world.c:714-728):
 *   1. Scale integer fog_range and clip_range in file units by 0.5 / 0.75 / 1.0
 *   2. Round scaled clip_range to integer via 0x4CDF84 ties-to-even (0x4D4DEC)
 *   3. Shift into root world units (* 2^root_shift, i.e. * 32 for shift-5 worlds) */
static inline void ow_atmosphere_build_mis(ow_p3_atmosphere *out,
                                           uint32_t mis_fog_on,
                                           uint32_t user_fog_enabled,
                                           uint32_t detail_level,
                                           const uint8_t fog_rgb[3],
                                           const uint8_t bg_rgb[3],
                                           uint32_t raw_fog_range_file,
                                           uint32_t raw_clip_range_file,
                                           const float raw_fog_power[3],
                                           uint32_t root_shift)
{
    double scale;
    float unit_scale;
    float fog_file, clip_file;
    float mean;
    int i;

    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (detail_level > (uint32_t)OW_DETAIL_HIGH) {
        detail_level = (uint32_t)OW_DETAIL_HIGH;
    }
    scale = ow_detail_range_scale(detail_level);
    unit_scale = (float)(1u << (root_shift & 31u));

    out->fog_enabled  = ((mis_fog_on & 0xFFu) != 0u && user_fog_enabled != 0u) ? 1u : 0u;
    out->detail_level = detail_level;
    for (i = 0; i < 3; i++) {
        float p = (raw_fog_power != NULL) ? raw_fog_power[i] : 1.0f;
        if (p > 1.0f) {
            p = 1.0f;
        }
        if (p < 0.0001f) {
            p = 0.0001f;
        }
        out->fog_rgb[i]       = (fog_rgb != NULL) ? fog_rgb[i] : 0u;
        out->bg_rgb[i]        = (bg_rgb != NULL) ? bg_rgb[i] : 0u;
        out->fog_power[i]     = p;
        out->sw_fog_factor[i] = 2.0f / p;
    }

    if (detail_level < (uint32_t)OW_DETAIL_HIGH) {
        fog_file  = (float)((double)raw_fog_range_file * scale);
        clip_file = (float)ow_detail_iround_even((float)((double)raw_clip_range_file * scale));
    } else {
        fog_file  = (float)raw_fog_range_file;
        clip_file = (float)raw_clip_range_file;
    }
    out->fog_range  = fog_file * unit_scale;
    out->clip_range = clip_file * unit_scale;
    if (out->clip_range < 1.0f) {
        out->clip_range = 1.0f;
    }

    mean = (out->sw_fog_factor[0] + out->sw_fog_factor[1] + out->sw_fog_factor[2]) / 6.0f;
    if (mean < 0.0001f) {
        mean = 1.0f;
    }
    out->d3d_fog_end = out->fog_range / mean;
}

#ifdef __cplusplus
}
#endif

#endif /* OW_VISUAL_MODE_H */
