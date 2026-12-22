#ifndef OW_RENDER_SCENE_H
#define OW_RENDER_SCENE_H

/* OpenOutwars Stage 2 Frozen Contract: DPC Skeleton, Animated 3D Scene & Audio Bridge.
 *
 * Owner of implementation: `parity-render-shell` worker
 *   - src/standalone/ow_skeleton.c
 *   - src/standalone/ow_render_scene.c
 *   - src/standalone/ow_audio_bridge.c
 *   - cmake/Stage2_RenderShell.cmake (defines OW_STAGE2_HAVE_RENDER_SHELL=1)
 *
 * Covers:
 *   - DPC op-5 transform bone extraction (+0x34 bone IDs 1..18) + sub-meshes per bone
 *   - .MC 19-vector skeleton evaluation (shortest-arc 4096-step Euler -> 4x4 bone matrices)
 *   - Animated units/marines from units.ff + motion.ff, dynamic switch visibility,
 *     projectiles, explosions, napalm, tracer ribbons, pickups, flags, skybox & lighting
 *   - 3D positional SFX + weapon/jetpack/explosion/hurt/UI + CD/OGG music bridge
 *   - WASM WebAudio JSON cue drain for web/shell_hud_audio.js
 */

#include "renderer/ow_renderer.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_audio_ctx;

#define OW_SKEL_MAX_BONES 19u /* 0 = root, 1..18 = .MC motion channels */
#define OW_SKEL_MAX_NODES 64u

typedef struct ow_camera {
    float   eye[3];
    float   target[3];
    float   up[3];
    float   fov_y_rad;
    float   znear;
    float   zfar;
    int32_t width;
    int32_t height;
    int32_t wide_fov;
    float   view_proj[16];
} ow_camera;

typedef struct ow_dpc_bone_mesh {
    int32_t      texture_slot; /* -1 = untextured, else TPC slot index */
    ow_dpc_batch batch;
} ow_dpc_bone_mesh;

typedef struct ow_dpc_bone_node {
    uint32_t          node_offset;
    uint16_t          bone_id;     /* 0 = static/Y-to-Z root, 1..18 = .MC channel */
    uint16_t          special_id;
    int32_t           parent_node; /* -1 if root */
    float             pivot[3];    /* local translation in model coordinates */
    float             rest_rot[3]; /* rest Euler angles (radians) */
    ow_dpc_bone_mesh *meshes;
    uint32_t          mesh_count;
} ow_dpc_bone_node;

typedef struct ow_dpc_skeleton {
    uint32_t         root_shift;
    uint16_t         root_special_id;
    uint32_t         node_count;
    ow_dpc_bone_node nodes[OW_SKEL_MAX_NODES];
    int32_t          bone_to_node[OW_SKEL_MAX_BONES]; /* -1 if unbound */
    ow_tpc_bank      tpc;
    int              has_tpc;
} ow_dpc_skeleton;

typedef struct ow_render_scene ow_render_scene;
typedef struct ow_audio_bridge ow_audio_bridge;

/* ---------------------------------------------------------------------------
 * Skeleton & .MC Animation API (src/standalone/ow_skeleton.c)
 * --------------------------------------------------------------------------- */

/* Parse a DPC model (including op-5 transform nodes +0x34 bone IDs) into a posed skeleton. */
int  ow_skeleton_parse_dpc(const uint8_t *dpc_data, size_t dpc_size,
                           const ow_tpc_bank *tpc_opt, ow_dpc_skeleton *out_skel);

/* Load a unit DPC (and paired TPC if present) from units.ff into ow_dpc_skeleton. */
int  ow_skeleton_load_ff(const ow_ff_vfs_archive *units_ff, const char *dpc_name,
                         ow_dpc_skeleton *out_skel);

/* A pose of a Hydran's model, which has no joints: the switch with the id
 * type + 1 picks one of its motions, type + 2 + k a frame of motion k. The
 * motions of the two with wings, 1040 and 1060, are the beat (1) and the glide
 * (2), whose frames are an animation (opcode 3) below that switch. */
typedef struct ow_model_pose {
    int32_t type, motion, frame;
} ow_model_pose;
/* The model in a pose, without the texture bank, which is only looked at.
 * A frame past the last is the last. */
int  ow_skeleton_load_pose(const ow_ff_vfs_archive *units_ff, const char *dpc_name,
                           const ow_tpc_bank *tpc, const ow_model_pose *pose, ow_dpc_skeleton *out_skel);

void ow_skeleton_free(ow_dpc_skeleton *skel);

/* Evaluate .MC motion clip at `time_s` (30 Hz motion frames) into column-major 4x4
 * model-space matrices for bones 0..18 (matching src/hook/motion.c:358-617). */
void ow_skeleton_eval_mc(const ow_dpc_skeleton *skel, const ow_mc_motion *clip,
                         float time_s, int loop,
                         float out_bone_mats[OW_SKEL_MAX_BONES][16]);

/* The one of these matrices that a node's meshes go by, or NULL if they are not
 * drawn. Those outside every joint, node 0, stay as the file has them: only the
 * first joint without a bone goes by bone 0. */
const float *ow_skeleton_node_matrix(const ow_dpc_skeleton *skel, uint32_t node,
                                     float bone_mats[OW_SKEL_MAX_BONES][16]);

/* ---------------------------------------------------------------------------
 * Animated 3D World & Entity Renderer (src/standalone/ow_render_scene.c)
 * --------------------------------------------------------------------------- */

int  ow_render_scene_init(ow_render_scene **out_scene, const ow_vfs *vfs,
                          const ow_asset_archives *archives);
void ow_render_scene_shutdown(ow_render_scene *scene);

int  ow_render_scene_load_mission(ow_render_scene *scene, const ow_sim *sim,
                                  const ow_vfs *vfs, const ow_asset_archives *archives,
                                  ow_renderer *ren);

/* Render full Stage 2 3D frame (world with per-frame LOD/zone/switch evaluation,
 * animated skeletons, projectiles, explosions, napalm, pickups, flags, skybox, lighting).
 * Returns 1 if Stage 2 rendered the 3D scene, 0 if stub (triggers Phase 4 fallback). */
int  ow_render_scene_draw_frame(ow_render_scene *scene, const ow_sim *sim,
                                ow_renderer *ren, const ow_camera *cam,
                                uint32_t dt_ms);

/* Runtime detail level (0=Low, 1=Medium, 2=High), visual mode, active atmosphere,
 * and last-frame DPC LOD/zone evaluation telemetry. */
void ow_render_scene_set_detail_level(ow_render_scene *scene, uint32_t detail_level);
void ow_render_scene_set_visual_mode(ow_render_scene *scene, int32_t visual_mode);
void ow_render_scene_set_atmosphere(ow_render_scene *scene, const ow_p3_atmosphere *atmo);
int  ow_render_scene_get_last_stats(const ow_render_scene *scene, ow_dpc_eval_stats *out_stats);

/* ---------------------------------------------------------------------------
 * 3D Audio & CD/OGG Music Bridge (src/standalone/ow_audio_bridge.c)
 * --------------------------------------------------------------------------- */

int  ow_audio_bridge_init(ow_audio_bridge **out_bridge, const ow_vfs *vfs);
void ow_audio_bridge_shutdown(ow_audio_bridge *bridge);

/* Load mission-specific .GRY bank and start mission CD/OGG track. */
int  ow_audio_bridge_on_mission_load(ow_audio_bridge *bridge, const ow_sim *sim,
                                     struct ow_audio_ctx *audio);

/* Refresh listener, drain sim audio cues + typed SFX events, drive looping jetpack/glider.
 * Returns 1 if Stage 2 audio bridge handled sync, 0 if stub. */
int  ow_audio_bridge_sync(ow_audio_bridge *bridge, ow_sim *sim,
                          struct ow_audio_ctx *audio, uint32_t dt_ms);

/* Drain pending audio events as a compact JSON array for browser WebAudio playback.
 * Returns bytes written (excluding NUL) or -1 on error. */
int  ow_audio_bridge_drain_web_events_json(ow_audio_bridge *bridge, ow_sim *sim,
                                           char *out_buf, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_RENDER_SCENE_H */
