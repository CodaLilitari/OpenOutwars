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
#include "standalone/ow_camera.h"
#include "standalone/ow_sim.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct ow_audio_ctx;
struct ow_classic;

#define OW_SKEL_MAX_BONES 19u /* 0 = root, 1..18 = .MC motion channels */
#define OW_SKEL_MAX_NODES 64u

typedef struct ow_dpc_bone_mesh {
    int32_t      texture_slot; /* -1 = untextured, else TPC slot index */
    ow_dpc_batch batch;        /* three vertices of its own for each triangle */
    float       *normals;      /* three numbers for each triangle: its polygon's normal */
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

/* The model in a pose (ow_collide.h), without the texture bank, which is only
 * looked at. A frame past the last is the last. */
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

/* Draw the meshes collected by the last tick, including its poses, sky,
 * shadows and FX. Use the free camera path when no such picture exists. */
int ow_render_scene_draw_picture(ow_render_scene *scene, struct ow_classic *picture, ow_sim *sim,
                                 ow_renderer *ren, const ow_camera *cam);

/* The same as the original gives it to its card (ow_classic_hard), at its own
 * lens and in a picture of 4 to 3: from the farthest polygon to the nearest,
 * without a depth buffer. fog_end: the atmosphere's. down: so many of the 480
 * rows lie above it. rows: how many the picture has in truth. */
int ow_render_scene_draw_hard(ow_render_scene *scene, struct ow_classic *picture, ow_sim *sim,
                              ow_renderer *ren, float fog_end, int down, int rows);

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

int  ow_audio_bridge_init(ow_audio_bridge **out_bridge);
void ow_audio_bridge_shutdown(ow_audio_bridge *bridge);

/* The sounds of the mission's level. Its music begins with the first frame (ow_music.h). */
int  ow_audio_bridge_on_mission_load(ow_audio_bridge *bridge, const ow_sim *sim,
                                     struct ow_audio_ctx *audio);

/* A frame: the listener is where the camera is, and what the sim has asked of
 * the sounds since the last one (ow_sounds.h) begins, goes along with its place
 * and ends, by the rules of the original's mixer (0x4AE6B4, 0x4CCDE0, 0x4CD044,
 * 0x4CD22C). Without audio the browser still gets its events.
 * Returns 1 if Stage 2 audio bridge handled sync, 0 if stub. */
int  ow_audio_bridge_sync(ow_audio_bridge *bridge, ow_sim *sim,
                          struct ow_audio_ctx *audio, uint32_t dt_ms);

/* Everything that is heard ends, but for the music. */
void ow_audio_bridge_quiet(ow_audio_bridge *bridge, struct ow_audio_ctx *audio);

/* The same for a menu, which has its music (ow_music_menu) and its clicks. What is left
 * of a mission ends. */
void ow_audio_bridge_menu(ow_audio_bridge *bridge, ow_sim *sim, struct ow_audio_ctx *audio, uint32_t dt_ms);

/* What has begun since the last time as a compact JSON array, for the browser's
 * own tones: sfx_id is the game's number of the sound, kind a word for it.
 * Returns bytes written (excluding NUL) or -1 on error. */
int  ow_audio_bridge_drain_web_events_json(ow_audio_bridge *bridge, ow_sim *sim,
                                           char *out_buf, size_t out_cap);

#ifdef __cplusplus
}
#endif

#endif /* OW_RENDER_SCENE_H */
