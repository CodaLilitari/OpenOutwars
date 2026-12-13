#ifndef OW_SDL3GPU_BACKEND_H
#define OW_SDL3GPU_BACKEND_H

#include "renderer/ow_renderer.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Returns 1 if SDL3 GPU backend was compiled with shader blobs (SPIR-V/DXIL/MSL). */
int ow_renderer_sdl3gpu_is_available(void);

/* Query the active SDL3 GPU driver string (e.g. "vulkan", "direct3d12", "metal")
 * on a renderer created via ow_renderer_create_sdl3gpu(). */
const char *ow_renderer_sdl3gpu_driver_name(const ow_renderer *r);

#ifdef __cplusplus
}
#endif

#endif /* OW_SDL3GPU_BACKEND_H */
