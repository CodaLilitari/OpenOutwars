#ifndef OW_VISUAL_MODE_H
#define OW_VISUAL_MODE_H

#include "phase3/ow_phase3_abi.h"

#include <math.h>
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
    static const float detail_scales[3] = { 0.5f, 0.75f, 1.0f };
    float scale;
    float mean;
    int i;

    if (out == NULL) {
        return;
    }
    memset(out, 0, sizeof(*out));
    if (detail_level > 2u) {
        detail_level = 2u;
    }
    scale = detail_scales[detail_level];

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
    out->fog_range  = raw_fog_range * scale;
    out->clip_range = floorf(raw_clip_range * scale);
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

#ifdef __cplusplus
}
#endif

#endif /* OW_VISUAL_MODE_H */
