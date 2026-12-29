/* OpenOutwars Stage 2: Full 3D World, Dynamic Switch, Animated Unit & FX Renderer.
 *
 * Uses the unified ow_renderer interface (works identically on OpenGL 3.3 Core,
 * SDL3 GPU Vulkan/D3D12/Metal, and Emscripten WebGL 2 across Classic: Software,
 * Classic: Direct3D, and Enhanced visual modes).
 *
 * Features:
 *   - Skybox dome / atmospheric horizon gradient + directional sun disc
 *   - Textured world geometry with live dynamic switch visibility (state & destroyed)
 *   - Animated marine/unit meshes from units.ff + motion.ff via ow_skeleton
 *   - Stylized articulated fallback meshes when units.ff is absent (synthetic tests)
 *   - Jetpack exhaust cones, deployed glider wings, cloak translucency
 *   - Projectiles, tracer ribbons, dynamic explosion spheres/sparks, napalm fire pools
 *   - Rotating glowing pickups, CTF flags (0x0AFA blue / 0x0AFB red), mines, nav beacons
 */

#include "standalone/ow_render_scene.h"

#include "standalone/ow_ai.h"
#include "standalone/ow_classic.h"
#include "standalone/ow_collide.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_hy_rules.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef OW_PI_F
#define OW_PI_F 3.14159265358979323846f
#endif

#define OW_RS_MAX_SKEL_CACHE   40u
#define OW_RS_UNIT_TEX_BASE    256u
#define OW_RS_MAX_SWITCH_STATES 4u
#define OW_RS_MAX_FX_POOL      96u
#define OW_RS_MAX_WORLD_TEX    256u

/* ---------------------------------------------------------------------------
 * Internal Types
 * --------------------------------------------------------------------------- */

typedef enum ow_rs_clip_kind {
    OW_CLIP_STAND = 0,
    OW_CLIP_WALK  = 1,
    OW_CLIP_RUN   = 2,
    OW_CLIP_GLIDE = 3,
    OW_CLIP_FIRE  = 4,
    OW_CLIP_DEATH = 5,
    OW_CLIP_COUNT = 6
} ow_rs_clip_kind;

typedef struct ow_rs_skel_entry {
    char            name[64];
    ow_dpc_skeleton skel;
    uint32_t        tex_slot_base;
    int             has_mc_bones;
    float           z_bias;
    int             loaded;
    /* a ground Hydran's model in the poses that have been asked for, by motion
     * and frame (rs_pose), and the last one with a part that moves of its own */
    ow_dpc_skeleton **poses;
    ow_dpc_skeleton  *moved;
    ow_model_pose     moved_pose;
} ow_rs_skel_entry;

typedef struct ow_rs_mesh_bucket {
    int32_t      tex_slot;    /* -1 untextured, else 0..511 */
    int32_t      lamp;        /* -1 unlit */
    uint32_t     fog_enabled; /* 1 = obey atmosphere fog, 0 = bypass fog */
    ow_dpc_batch batch;
} ow_rs_mesh_bucket;

typedef struct ow_rs_fx_item {
    int      active;
    uint32_t kind;
    float    pos[3];
    float    end_pos[3];
    float    radius;
    float    age_s;
    float    max_age_s;
    uint8_t  rgba[4];
} ow_rs_fx_item;

typedef struct ow_rs_entity_anim {
    int32_t last_pos[3];
    float   anim_time_s;
    float   death_time_s;
    int     was_alive;
    int     initialized;
} ow_rs_entity_anim;

struct ow_render_scene {
    const ow_vfs            *vfs;
    const ow_asset_archives *archives;

    /* Per-frame DPC evaluation state (detail level, visual mode, atmosphere, telemetry) */
    uint32_t              detail_level;
    int32_t               visual_mode;
    ow_p3_atmosphere      active_atmo;
    int                   has_active_atmo;
    ow_dpc_eval_stats     last_stats;
    int                   has_last_stats;

    /* Reusable dynamic per-frame world evaluation & batching pools */
    ow_dpc_draw_instance *eval_instances;
    uint32_t              eval_inst_cap;
    ow_rs_mesh_bucket    *frame_buckets;
    uint32_t              frame_bucket_count;
    uint32_t              frame_bucket_allocated;
    uint32_t              frame_bucket_cap;

    /* Cached unit skeletons from units.ff */
    uint32_t          skel_count;
    ow_rs_skel_entry  skels[OW_RS_MAX_SKEL_CACHE];
    uint32_t          next_unit_tex_slot;
    const ow_renderer *uploaded_ren;
    int               unit_textures_uploaded;
    int32_t           picture_textures;
    uint32_t          picture_card;     /* OW_TEX_CARD if they are for it */

    /* Cached .MC motion clips (gender 0=male, 1=female) */
    ow_mc_motion      clips[2][OW_CLIP_COUNT];
    int               clip_loaded[2][OW_CLIP_COUNT];

    /* Per-entity animation clocks & FX pool */
    float             time_s;
    uint64_t          last_fx_tick;
    ow_rs_entity_anim player_anim[OW_SIM_MAX_PLAYERS];
    ow_rs_entity_anim unit_anim[OW_MIS_MAX_UNITS];
    ow_rs_fx_item     fx_pool[OW_RS_MAX_FX_POOL];

    /* Reusable scratch vertex/index staging buffer for skinned & world meshes */
    ow_gpu_vertex    *scratch_verts;
    uint32_t          scratch_vcap;
    uint32_t         *scratch_idx;
    uint32_t          scratch_icap;
};

/* ---------------------------------------------------------------------------
 * Small Utilities
 * --------------------------------------------------------------------------- */

static int rs_ci_eq(const char *a, const char *b)
{
    if (a == NULL || b == NULL) return 0;
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++;
        b++;
    }
    return *a == '\0' && *b == '\0';
}

static void rs_copy_str(char *dst, size_t cap, const char *src)
{
    size_t n;
    if (dst == NULL || cap == 0u) return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    n = strlen(src);
    if (n >= cap) n = cap - 1u;
    if (n > 0u) memcpy(dst, src, n);
    dst[n] = '\0';
}

static const char *rs_basename(const char *p)
{
    const char *base = p;
    if (p == NULL) return "";
    while (*p != '\0') {
        if (*p == '/' || *p == '\\') {
            base = p + 1;
        }
        p++;
    }
    return base;
}

static uint8_t rs_clamp_u8(float v)
{
    if (v <= 0.0f) return 0u;
    if (v >= 255.0f) return 255u;
    return (uint8_t)v;
}

static float rs_dist3(const float a[3], const float b[3])
{
    float dx = a[0] - b[0];
    float dy = a[1] - b[1];
    float dz = a[2] - b[2];
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static int rs_ensure_scratch(ow_render_scene *s, uint32_t vc, uint32_t ic)
{
    if (vc > 0x10000000u || ic > 0x10000000u) {
        return -1;
    }
    if (vc > s->scratch_vcap) {
        uint32_t ncap = (s->scratch_vcap == 0u) ? 512u : s->scratch_vcap;
        ow_gpu_vertex *nv;
        while (ncap < vc) {
            if (ncap >= 0x40000000u) { ncap = vc; break; }
            ncap *= 2u;
        }
        nv = (ow_gpu_vertex *)realloc(s->scratch_verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        s->scratch_verts = nv;
        s->scratch_vcap  = ncap;
    }
    if (ic > s->scratch_icap) {
        uint32_t ncap = (s->scratch_icap == 0u) ? 1024u : s->scratch_icap;
        uint32_t *ni;
        while (ncap < ic) {
            if (ncap >= 0x40000000u) { ncap = ic; break; }
            ncap *= 2u;
        }
        ni = (uint32_t *)realloc(s->scratch_idx, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        s->scratch_idx  = ni;
        s->scratch_icap = ncap;
    }
    return 0;
}

/* ---------------------------------------------------------------------------
 * Dynamic Per-Frame World DPC Batching (Preserved Scene Graph: LOD/Zones/Switches)
 * --------------------------------------------------------------------------- */

static void rs_frame_buckets_free(ow_render_scene *s)
{
    uint32_t i;
    if (s == NULL) return;
    for (i = 0u; i < s->frame_bucket_allocated; i++) {
        free(s->frame_buckets[i].batch.verts);
        free(s->frame_buckets[i].batch.indices);
    }
    free(s->frame_buckets);
    s->frame_buckets      = NULL;
    s->frame_bucket_count = s->frame_bucket_allocated = 0u;
    s->frame_bucket_cap   = 0u;
    free(s->eval_instances);
    s->eval_instances     = NULL;
    s->eval_inst_cap      = 0u;
}

static void rs_frame_buckets_reset(ow_render_scene *s)
{
    /* Retain peak per-frame storage across changing lights and missions. */
    s->frame_bucket_count = 0u;
}

static ow_dpc_batch *rs_frame_get_bucket(ow_render_scene *s, int32_t tex_slot,
                                         uint32_t blend_mode, uint32_t wrap_uv,
                                         uint32_t fog_enabled, int32_t lamp)
{
    uint32_t i;
    for (i = 0u; i < s->frame_bucket_count; i++) {
        ow_rs_mesh_bucket *bk = &s->frame_buckets[i];
        if (bk->tex_slot == tex_slot && bk->lamp == lamp &&
            bk->fog_enabled == fog_enabled &&
            bk->batch.blend_mode == blend_mode &&
            bk->batch.wrap_uv == wrap_uv) {
            return &bk->batch;
        }
    }
    if (s->frame_bucket_count >= s->frame_bucket_cap) {
        uint32_t ncap = (s->frame_bucket_cap == 0u) ? 32u : (s->frame_bucket_cap * 2u);
        ow_rs_mesh_bucket *nb = (ow_rs_mesh_bucket *)realloc(
            s->frame_buckets, (size_t)ncap * sizeof(ow_rs_mesh_bucket));
        if (nb == NULL) return NULL;
        s->frame_buckets    = nb;
        s->frame_bucket_cap = ncap;
    }
    if (s->frame_bucket_count == s->frame_bucket_allocated)
        memset(&s->frame_buckets[s->frame_bucket_allocated++], 0, sizeof(ow_rs_mesh_bucket));
    s->frame_buckets[s->frame_bucket_count].batch.vcount     = 0u;
    s->frame_buckets[s->frame_bucket_count].batch.icount     = 0u;
    s->frame_buckets[s->frame_bucket_count].lamp             = lamp;
    s->frame_buckets[s->frame_bucket_count].tex_slot         = tex_slot;
    s->frame_buckets[s->frame_bucket_count].fog_enabled      = fog_enabled;
    s->frame_buckets[s->frame_bucket_count].batch.blend_mode = blend_mode;
    s->frame_buckets[s->frame_bucket_count].batch.wrap_uv    = wrap_uv;
    return &s->frame_buckets[s->frame_bucket_count++].batch;
}

static int rs_batch_append_mesh(ow_dpc_batch *b,
                                const ow_gpu_vertex *verts, uint32_t vc,
                                const uint32_t *indices, uint32_t ic)
{
    uint32_t base = b->vcount;
    uint32_t i;
    if (vc == 0u || ic == 0u) return 0;
    if (vc > 0x20000000u || ic > 0x20000000u ||
        b->vcount > 0x3FFFFFFFu - vc || b->icount > 0x3FFFFFFFu - ic) {
        return -1;
    }
    if (b->vcount + vc > b->vcap) {
        uint32_t ncap = (b->vcap == 0u) ? 256u : b->vcap;
        ow_gpu_vertex *nv;
        while (ncap < b->vcount + vc) ncap *= 2u;
        nv = (ow_gpu_vertex *)realloc(b->verts, (size_t)ncap * sizeof(ow_gpu_vertex));
        if (nv == NULL) return -1;
        b->verts = nv;
        b->vcap  = ncap;
    }
    if (b->icount + ic > b->icap) {
        uint32_t ncap = (b->icap == 0u) ? 256u : b->icap;
        uint32_t *ni;
        while (ncap < b->icount + ic) ncap *= 2u;
        ni = (uint32_t *)realloc(b->indices, (size_t)ncap * sizeof(uint32_t));
        if (ni == NULL) return -1;
        b->indices = ni;
        b->icap    = ncap;
    }
    memcpy(b->verts + base, verts, (size_t)vc * sizeof(ow_gpu_vertex));
    for (i = 0u; i < ic; i++) {
        b->indices[b->icount + i] = base + indices[i];
    }
    b->vcount += vc;
    b->icount += ic;
    return 0;
}

static void rs_draw_world_scene_graph(ow_render_scene *scene, const ow_sim *sim,
                                      ow_renderer *ren, const ow_camera *cam)
{
    ow_dpc_eval_options opts;
    const float *fwd = cam->front;
    int is_classic = (scene->visual_mode != OW_VMODE_ENHANCED);
    int32_t count, i;
    uint32_t bi;
    ow_draw_state st;

    memset(&opts, 0, sizeof(opts));
    opts.cam_pos[0]   = (int32_t)lroundf(cam->eye[0]);
    opts.cam_pos[1]   = (int32_t)lroundf(cam->eye[1]);
    opts.cam_pos[2]   = (int32_t)lroundf(cam->eye[2]);
    opts.cam_fwd[0]   = fwd[0];
    opts.cam_fwd[1]   = fwd[1];
    opts.cam_fwd[2]   = fwd[2];
    opts.use_cam_fwd  = 1;
    opts.detail_level = scene->detail_level;
    opts.use_switches = 1;
    opts.clip_range   = is_classic ? cam->zfar : 0.0f;

    if (scene->eval_inst_cap < 512u) {
        ow_dpc_draw_instance *ni = (ow_dpc_draw_instance *)realloc(
            scene->eval_instances, 512u * sizeof(ow_dpc_draw_instance));
        if (ni == NULL) return;
        scene->eval_instances = ni;
        scene->eval_inst_cap  = 512u;
    }

    count = ow_dpc_eval_frame(&sim->dpc, &opts, scene->eval_instances,
                              scene->eval_inst_cap, &scene->last_stats);
    scene->has_last_stats = (count >= 0) ? 1 : 0;
    if (count > (int32_t)scene->eval_inst_cap) {
        ow_dpc_draw_instance *ni = (ow_dpc_draw_instance *)realloc(
            scene->eval_instances, (size_t)count * sizeof(ow_dpc_draw_instance));
        if (ni != NULL) {
            scene->eval_instances = ni;
            scene->eval_inst_cap  = (uint32_t)count;
            count = ow_dpc_eval_frame(&sim->dpc, &opts, scene->eval_instances,
                                      scene->eval_inst_cap, &scene->last_stats);
        } else {
            count = (int32_t)scene->eval_inst_cap;
        }
    }
    if (count <= 0) return;

    rs_frame_buckets_reset(scene);

    for (i = 0; i < count; i++) {
        const ow_dpc_draw_instance *di = &scene->eval_instances[i];
        const ow_dpc_mesh_geom *mg;
        uint32_t pi;

        if (di->mesh_index < 0 || (uint32_t)di->mesh_index >= sim->dpc.sg_mesh_count) {
            continue;
        }
        mg = &sim->dpc.sg_meshes[di->mesh_index];
        for (pi = 0u; pi < mg->part_count; pi++) {
            const ow_dpc_mesh_part *part = &mg->parts[pi];
            int32_t slot = part->tex_slot;
            uint32_t vcount;
            ow_dpc_batch *bk;

            if (part->vcount == 0u || part->icount == 0u) continue;
            if (slot >= (int32_t)OW_RS_MAX_WORLD_TEX) {
                slot = -1;
            }
            if (rs_ensure_scratch(scene, part->vcount, 0u) != 0) continue;

            vcount = ow_dpc_transform_mesh_part(part, &di->rot[0][0], di->move, di->scale,
                                                cam->eye, fwd, is_classic,
                                                scene->scratch_verts);
            if (vcount == 0u) continue;
            bk = rs_frame_get_bucket(scene, slot, part->blend_mode,
                                     part->wrap_uv, part->fog_disable ? 0u : 1u, -1);
            if (bk != NULL) {
                (void)rs_batch_append_mesh(bk, scene->scratch_verts, vcount,
                                           part->indices, vcount);
            }
        }
        for (pi = 0u; pi < mg->sprite_count; pi++) {
            static const uint32_t k_qidx[6] = { 0u, 1u, 2u, 0u, 2u, 3u };
            const ow_dpc_sprite *sp = &mg->sprites[pi];
            ow_gpu_vertex qv[4];
            int32_t slot = sp->tex_slot;
            ow_dpc_batch *bk;

            if (slot >= (int32_t)OW_RS_MAX_WORLD_TEX) {
                slot = -1;
            }
            if (!ow_dpc_transform_sprite(sp, &di->rot[0][0], di->move, di->scale,
                                         cam->eye, fwd, cam->top, is_classic, qv)) {
                continue;
            }
            bk = rs_frame_get_bucket(scene, slot, sp->blend_mode,
                                     sp->wrap_uv, sp->fog_disable ? 0u : 1u, -1);
            if (bk != NULL) {
                (void)rs_batch_append_mesh(bk, qv, 4u, k_qidx, 6u);
            }
        }
    }

    memset(&st, 0, sizeof(st));
    st.is_screen_space = 0u;
    st.primitive       = OW_PRIM_TRIANGLES;
    st.depth_test      = 1u;
    st.depth_write     = 1u;

    /* Pass 1: opaque & alpha-key geometry */
    for (bi = 0u; bi < scene->frame_bucket_count; bi++) {
        const ow_rs_mesh_bucket *bk = &scene->frame_buckets[bi];
        if (bk->batch.icount == 0u) continue;
        if (bk->batch.blend_mode == OW_BLEND_SEMI_TRANS ||
            bk->batch.blend_mode == OW_BLEND_ADDITIVE) {
            continue;
        }
        st.texture_slot = bk->tex_slot;
        st.blend_mode   = bk->batch.blend_mode;
        st.wrap_uv      = bk->batch.wrap_uv;
        st.fog_enabled  = bk->fog_enabled;
        (void)ow_renderer_draw_primitives(ren, bk->batch.verts, bk->batch.vcount,
                                          bk->batch.indices, bk->batch.icount, &st);
    }

    /* Pass 2: translucent / additive geometry */
    st.depth_write = 0u;
    for (bi = 0u; bi < scene->frame_bucket_count; bi++) {
        const ow_rs_mesh_bucket *bk = &scene->frame_buckets[bi];
        if (bk->batch.icount == 0u) continue;
        if (bk->batch.blend_mode != OW_BLEND_SEMI_TRANS &&
            bk->batch.blend_mode != OW_BLEND_ADDITIVE) {
            continue;
        }
        st.texture_slot = bk->tex_slot;
        st.blend_mode   = bk->batch.blend_mode;
        st.wrap_uv      = bk->batch.wrap_uv;
        st.fog_enabled  = bk->fog_enabled;
        (void)ow_renderer_draw_primitives(ren, bk->batch.verts, bk->batch.vcount,
                                          bk->batch.indices, bk->batch.icount, &st);
    }
}

/* ---------------------------------------------------------------------------
 * Skeleton & Motion Clip Cache (units.ff + motion.ff)
 * --------------------------------------------------------------------------- */

static void rs_load_motion_clips(ow_render_scene *s, const ow_asset_archives *archives)
{
    static const char *const k_clip_names[2][OW_CLIP_COUNT] = {
        { "mstand1.mc", "mwalk1.mc", "mrun1.mc", "mglide1.mc", "mrock1.mc", "mdeath1.mc" },
        { "fstand1.mc", "fwalk1.mc", "frun1.mc", "fglide1.mc", "frock1.mc", "fdeath1.mc" }
    };
    int g, c;

    if (s == NULL || archives == NULL || archives->motion_ff == NULL) {
        return;
    }
    for (g = 0; g < 2; g++) {
        for (c = 0; c < OW_CLIP_COUNT; c++) {
            if (!s->clip_loaded[g][c]) {
                if (ow_mc_load_ff(archives->motion_ff, k_clip_names[g][c], &s->clips[g][c]) == 0) {
                    s->clip_loaded[g][c] = 1;
                }
            }
        }
    }
}

static float rs_compute_skel_z_bias(const ow_dpc_skeleton *skel)
{
    float mats[OW_SKEL_MAX_BONES][16];
    uint32_t n, m, vi;
    float min_z = 1e9f;
    int any = 0;

    ow_skeleton_eval_mc(skel, NULL, 0.0f, 1, mats);
    for (n = 0u; n < skel->node_count && n < OW_SKEL_MAX_NODES; n++) {
        const ow_dpc_bone_node *bn = &skel->nodes[n];
        const float *mat = ow_skeleton_node_matrix(skel, n, mats);
        if (mat == NULL) continue;
        for (m = 0u; m < bn->mesh_count; m++) {
            const ow_dpc_batch *b = &bn->meshes[m].batch;
            for (vi = 0u; vi < b->vcount; vi++) {
                float x = b->verts[vi].x;
                float y = b->verts[vi].y;
                float z = b->verts[vi].z;
                float wz = mat[2] * x + mat[6] * y + mat[10] * z + mat[14];
                if (!any || wz < min_z) {
                    min_z = wz;
                    any = 1;
                }
            }
        }
    }
    if (!any) return 0.0f;
    /* Align feet (min_z) to -96 world units (sim feet mover offset = (0,0,-96)). */
    if (min_z < -105.0f || min_z > -10.0f) {
        return -96.0f - min_z;
    }
    return 0.0f;
}

static ow_rs_skel_entry *rs_get_or_load_skel(ow_render_scene *s, const char *dpc_name)
{
    uint32_t i;
    const char *base;
    ow_rs_skel_entry *ent;
    int has_mc = 0;

    if (s == NULL || dpc_name == NULL || dpc_name[0] == '\0') {
        return NULL;
    }
    base = rs_basename(dpc_name);
    for (i = 0u; i < s->skel_count; i++) {
        if (rs_ci_eq(s->skels[i].name, base)) {
            return s->skels[i].loaded ? &s->skels[i] : NULL;
        }
    }
    if (s->archives == NULL || s->archives->units_ff == NULL ||
        s->skel_count >= OW_RS_MAX_SKEL_CACHE) {
        return NULL;
    }

    ent = &s->skels[s->skel_count++];
    memset(ent, 0, sizeof(*ent));
    rs_copy_str(ent->name, sizeof(ent->name), base);

    if (ow_skeleton_load_ff(s->archives->units_ff, base, &ent->skel) != 0) {
        ent->loaded = 0;
        return NULL;
    }

    for (i = 1u; i < OW_SKEL_MAX_BONES; i++) {
        if (ent->skel.bone_to_node[i] >= 0) {
            has_mc = 1;
            break;
        }
    }
    ent->has_mc_bones  = has_mc;
    ent->z_bias        = rs_compute_skel_z_bias(&ent->skel);
    ent->tex_slot_base = s->next_unit_tex_slot;
    if (ent->skel.has_tpc &&
        s->next_unit_tex_slot + ent->skel.tpc.count <= OW_RENDERER_MAX_TEXTURES) {
        s->next_unit_tex_slot += ent->skel.tpc.count;
    } else {
        ent->tex_slot_base = OW_RENDERER_MAX_TEXTURES; /* no slots left -> untextured */
    }
    ent->loaded = 1;
    s->unit_textures_uploaded = 0;
    return ent;
}

static ow_dpc_skeleton *rs_load_pose(const ow_render_scene *s, const ow_rs_skel_entry *ent, const ow_model_pose *pose)
{
    ow_dpc_skeleton *skel = (ow_dpc_skeleton *)calloc(1u, sizeof *skel);
    if (skel != NULL && ow_skeleton_load_pose(s->archives->units_ff, ent->name,
                                              ent->skel.has_tpc ? &ent->skel.tpc : NULL, pose, skel) != 0) {
        free(skel);
        skel = NULL;
    }
    return skel;
}

static void rs_free_pose(const ow_rs_skel_entry *ent, ow_dpc_skeleton *skel)
{
    if (skel == NULL || skel == &ent->skel) return;
    ow_skeleton_free(skel);
    free(skel);
}

/* A queen whose gun points somewhere else than down, or whose head sinks */
static const ow_dpc_skeleton *rs_moved_pose(ow_render_scene *s, ow_rs_skel_entry *ent, const ow_model_pose *pose)
{
    const ow_model_pose *was = &ent->moved_pose;
    if (ent->moved == NULL || was->motion != pose->motion || was->frame != pose->frame || was->sunk != pose->sunk ||
        memcmp(was->gun, pose->gun, sizeof pose->gun) != 0) {
        rs_free_pose(ent, ent->moved);
        ent->moved = rs_load_pose(s, ent, pose);
        ent->moved_pose = *pose;
    }
    return ent->moved != NULL ? ent->moved : &ent->skel;
}

/* The model as somebody of that class moves. A pose that does not load is the
 * file's own. */
enum { RS_MOTIONS = 8, RS_FRAMES = 40 };

static const ow_dpc_skeleton *rs_pose(ow_render_scene *s, ow_rs_skel_entry *ent, int32_t type,
                                      const ow_ai_member_view *v)
{
    const ow_model_pose pose = {type, v->motion, v->frame, {v->gun[0], v->gun[1], v->gun[2]}, v->sunk};
    ow_dpc_skeleton **at;
    if (v->marine || pose.motion < 0 || pose.motion >= RS_MOTIONS || pose.frame < 0 || pose.frame >= RS_FRAMES)
        return &ent->skel;
    if (ow_hy_queen_type(type) && (v->sunk != 0 || v->gun[0] != 0x400 || v->gun[2] != 0))
        return rs_moved_pose(s, ent, &pose);
    if (ent->poses == NULL)
        ent->poses = (ow_dpc_skeleton **)calloc((size_t)RS_MOTIONS * RS_FRAMES, sizeof *ent->poses);
    if (ent->poses == NULL)
        return &ent->skel;
    at = &ent->poses[pose.motion * RS_FRAMES + pose.frame];
    if (*at == NULL && (*at = rs_load_pose(s, ent, &pose)) == NULL)
        *at = &ent->skel;
    return *at;
}

static void rs_free_skel(ow_rs_skel_entry *ent)
{
    int i;
    for (i = 0; ent->poses != NULL && i < RS_MOTIONS * RS_FRAMES; i++)
        rs_free_pose(ent, ent->poses[i]);
    free(ent->poses);
    rs_free_pose(ent, ent->moved);
    if (ent->loaded) ow_skeleton_free(&ent->skel);
}

static void rs_upload_unit_textures(ow_render_scene *s, ow_renderer *ren)
{
    uint32_t i, t;
    if (s == NULL || ren == NULL) return;
    for (i = 0u; i < s->skel_count; i++) {
        const ow_rs_skel_entry *ent = &s->skels[i];
        if (!ent->loaded || !ent->skel.has_tpc) continue;
        if (ent->tex_slot_base >= OW_RENDERER_MAX_TEXTURES) continue;
        for (t = 0u; t < ent->skel.tpc.count; t++) {
            uint32_t slot = ent->tex_slot_base + t;
            if (slot < OW_RENDERER_MAX_TEXTURES) {
                (void)ow_renderer_upload_texture(ren, slot, &ent->skel.tpc.tex[t]);
            }
        }
    }
    s->uploaded_ren           = ren;
    s->unit_textures_uploaded = 1;
    s->picture_textures = 0;
}

/* ---------------------------------------------------------------------------
 * 3D Primitive Drawing Helpers (Skybox, Spheres, Boxes, Cones, Ribbons, Flags)
 * --------------------------------------------------------------------------- */

static void rs_draw_skybox(const ow_render_scene *scene, ow_renderer *ren,
                           const ow_sim *sim, const ow_camera *cam)
{
    const ow_p3_atmosphere *atmo = (scene != NULL && scene->has_active_atmo)
                                 ? &scene->active_atmo
                                 : &sim->mission.atmosphere;
    float radius = fminf(cam->zfar * 0.70f, 26000.0f);
    uint8_t hz[3], zn[3], gnd[3];
    ow_gpu_vertex verts[32];
    uint32_t idx[96];
    uint32_t vi = 0u, ii = 0u;
    int seg;
    const int k_segs = 12;
    ow_draw_state st;

    if (radius < 4000.0f) radius = 4000.0f;
    if (cam->zfar > 64.0f && radius > cam->zfar * 0.85f) {
        radius = cam->zfar * 0.85f;
    }

    /* Derive atmospheric zenith, horizon, and nadir colors from mission atmosphere */
    if (atmo->bg_rgb[0] == 0u && atmo->bg_rgb[1] == 0u && atmo->bg_rgb[2] == 0u &&
        atmo->fog_rgb[0] == 0u && atmo->fog_rgb[1] == 0u && atmo->fog_rgb[2] == 0u) {
        zn[0]  = 10u; zn[1]  = 16u; zn[2]  = 34u;
        hz[0]  = 34u; hz[1]  = 52u; hz[2]  = 78u;
        gnd[0] = 16u; gnd[1] = 20u; gnd[2] = 28u;
    } else {
        zn[0]  = rs_clamp_u8((float)atmo->bg_rgb[0] * 0.65f + 12.0f);
        zn[1]  = rs_clamp_u8((float)atmo->bg_rgb[1] * 0.72f + 16.0f);
        zn[2]  = rs_clamp_u8((float)atmo->bg_rgb[2] * 0.90f + 28.0f);
        hz[0]  = atmo->fog_enabled ? atmo->fog_rgb[0] : rs_clamp_u8((float)atmo->bg_rgb[0] * 1.15f + 18.0f);
        hz[1]  = atmo->fog_enabled ? atmo->fog_rgb[1] : rs_clamp_u8((float)atmo->bg_rgb[1] * 1.15f + 18.0f);
        hz[2]  = atmo->fog_enabled ? atmo->fog_rgb[2] : rs_clamp_u8((float)atmo->bg_rgb[2] * 1.10f + 22.0f);
        gnd[0] = rs_clamp_u8((float)hz[0] * 0.45f);
        gnd[1] = rs_clamp_u8((float)hz[1] * 0.45f);
        gnd[2] = rs_clamp_u8((float)hz[2] * 0.45f);
    }

    /* Vertex 0 = zenith, Vertex 1 = nadir */
    memset(verts, 0, sizeof(verts));
    verts[0].x = cam->eye[0];
    verts[0].y = cam->eye[1];
    verts[0].z = cam->eye[2] + radius;
    verts[0].w = 1.0f;
    verts[0].rgba[0] = zn[0]; verts[0].rgba[1] = zn[1]; verts[0].rgba[2] = zn[2]; verts[0].rgba[3] = 255u;

    verts[1].x = cam->eye[0];
    verts[1].y = cam->eye[1];
    verts[1].z = cam->eye[2] - radius * 0.55f;
    verts[1].w = 1.0f;
    verts[1].rgba[0] = gnd[0]; verts[1].rgba[1] = gnd[1]; verts[1].rgba[2] = gnd[2]; verts[1].rgba[3] = 255u;

    vi = 2u;
    for (seg = 0; seg < k_segs; seg++) {
        float ang = (float)seg * (2.0f * OW_PI_F / (float)k_segs);
        float ca = cosf(ang), sa = sinf(ang);
        /* Horizon ring */
        verts[vi].x = cam->eye[0] + ca * radius;
        verts[vi].y = cam->eye[1] + sa * radius;
        verts[vi].z = cam->eye[2] - radius * 0.04f;
        verts[vi].w = 1.0f;
        verts[vi].rgba[0] = hz[0]; verts[vi].rgba[1] = hz[1]; verts[vi].rgba[2] = hz[2]; verts[vi].rgba[3] = 255u;
        vi++;
    }

    for (seg = 0; seg < k_segs; seg++) {
        uint32_t a = 2u + (uint32_t)seg;
        uint32_t b = 2u + (uint32_t)((seg + 1) % k_segs);
        /* Upper dome */
        idx[ii++] = 0u; idx[ii++] = b; idx[ii++] = a;
        /* Lower horizon skirt */
        idx[ii++] = 1u; idx[ii++] = a; idx[ii++] = b;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_OPAQUE;
    st.fog_enabled  = 0u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 0u;
    st.depth_write  = 0u;
    (void)ow_renderer_draw_primitives(ren, verts, vi, idx, ii, &st);

    /* Subtle directional sun disc glow in the upper sky */
    {
        float sx = cam->eye[0] + 0.44f * radius * 0.85f;
        float sy = cam->eye[1] + 0.34f * radius * 0.85f;
        float sz = cam->eye[2] + 0.83f * radius * 0.85f;
        float sr = radius * 0.065f;
        ow_gpu_vertex sun[5];
        static const uint32_t sidx[12] = { 0,1,2, 0,2,3, 0,3,4, 0,4,1 };
        memset(sun, 0, sizeof(sun));
        sun[0].x = sx;      sun[0].y = sy;      sun[0].z = sz;      sun[0].w = 1.0f;
        sun[1].x = sx - sr; sun[1].y = sy + sr; sun[1].z = sz;      sun[1].w = 1.0f;
        sun[2].x = sx + sr; sun[2].y = sy - sr; sun[2].z = sz;      sun[2].w = 1.0f;
        sun[3].x = sx;      sun[3].y = sy;      sun[3].z = sz + sr; sun[3].w = 1.0f;
        sun[4].x = sx;      sun[4].y = sy;      sun[4].z = sz - sr; sun[4].w = 1.0f;
        sun[0].rgba[0] = 255u; sun[0].rgba[1] = 244u; sun[0].rgba[2] = 210u; sun[0].rgba[3] = 175u;
        for (seg = 1; seg < 5; seg++) {
            sun[seg].rgba[0] = 255u; sun[seg].rgba[1] = 210u; sun[seg].rgba[2] = 140u; sun[seg].rgba[3] = 0u;
        }
        st.blend_mode = OW_BLEND_ADDITIVE;
        (void)ow_renderer_draw_primitives(ren, sun, 5u, sidx, 12u, &st);
    }
}

static void rs_draw_box(ow_renderer *ren, const float center[3],
                        float hx, float hy, float hz, float yaw_rad,
                        const uint8_t rgba[4], uint32_t blend_mode,
                        uint32_t fog_en, const float eye[3])
{
    static const uint32_t idx[36] = {
        0,1,2, 0,2,3,  4,6,5, 4,7,6,
        0,4,5, 0,5,1,  1,5,6, 1,6,2,
        2,6,7, 2,7,3,  3,7,4, 3,4,0
    };
    ow_gpu_vertex v[8];
    ow_draw_state st;
    float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
    float dist = rs_dist3(center, eye);
    int i;

    for (i = 0; i < 8; i++) {
        float lx = (i == 1 || i == 2 || i == 5 || i == 6) ? hx : -hx;
        float ly = (i == 2 || i == 3 || i == 6 || i == 7) ? hy : -hy;
        float lz = (i >= 4) ? hz : -hz;
        float shade = (i >= 4) ? 1.0f : 0.72f;
        v[i].x = center[0] + lx * cy + ly * sy;
        v[i].y = center[1] - lx * sy + ly * cy;
        v[i].z = center[2] + lz;
        v[i].w = 1.0f;
        v[i].u = 0.0f;
        v[i].v = 0.0f;
        v[i].rgba[0] = rs_clamp_u8((float)rgba[0] * shade);
        v[i].rgba[1] = rs_clamp_u8((float)rgba[1] * shade);
        v[i].rgba[2] = rs_clamp_u8((float)rgba[2] * shade);
        v[i].rgba[3] = rgba[3];
        v[i].view_dist = dist;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = blend_mode;
    st.fog_enabled  = fog_en;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = (blend_mode == OW_BLEND_OPAQUE) ? 1u : 0u;
    (void)ow_renderer_draw_primitives(ren, v, 8u, idx, 36u, &st);
}

static void rs_draw_octahedron(ow_renderer *ren, const float center[3],
                               float r_xy, float r_z, float yaw_rad,
                               const uint8_t rgba[4], uint32_t blend_mode,
                               const float eye[3])
{
    static const uint32_t idx[24] = {
        0,2,3, 0,3,4, 0,4,5, 0,5,2,
        1,3,2, 1,4,3, 1,5,4, 1,2,5
    };
    ow_gpu_vertex v[6];
    ow_draw_state st;
    float cy = cosf(yaw_rad), sy = sinf(yaw_rad);
    float dist = rs_dist3(center, eye);
    int i;

    memset(v, 0, sizeof(v));
    v[0].x = center[0]; v[0].y = center[1]; v[0].z = center[2] + r_z;
    v[1].x = center[0]; v[1].y = center[1]; v[1].z = center[2] - r_z;
    v[2].x = center[0] + r_xy * cy; v[2].y = center[1] - r_xy * sy; v[2].z = center[2];
    v[3].x = center[0] + r_xy * sy; v[3].y = center[1] + r_xy * cy; v[3].z = center[2];
    v[4].x = center[0] - r_xy * cy; v[4].y = center[1] + r_xy * sy; v[4].z = center[2];
    v[5].x = center[0] - r_xy * sy; v[5].y = center[1] - r_xy * cy; v[5].z = center[2];

    for (i = 0; i < 6; i++) {
        float sh = (i == 0) ? 1.0f : ((i == 1) ? 0.65f : 0.86f);
        v[i].w = 1.0f;
        v[i].rgba[0] = rs_clamp_u8((float)rgba[0] * sh);
        v[i].rgba[1] = rs_clamp_u8((float)rgba[1] * sh);
        v[i].rgba[2] = rs_clamp_u8((float)rgba[2] * sh);
        v[i].rgba[3] = rgba[3];
        v[i].view_dist = dist;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = blend_mode;
    st.fog_enabled  = (blend_mode == OW_BLEND_ADDITIVE) ? 0u : 1u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = (blend_mode == OW_BLEND_OPAQUE) ? 1u : 0u;
    (void)ow_renderer_draw_primitives(ren, v, 6u, idx, 24u, &st);
}

static void rs_draw_ribbon(ow_renderer *ren, const float a[3], const float b[3],
                           float half_w, const uint8_t ca[4], const uint8_t cb[4],
                           const float eye[3])
{
    static const uint32_t idx[12] = { 0,1,2, 0,2,3, 4,5,6, 4,6,7 };
    ow_gpu_vertex v[8];
    ow_draw_state st;
    float dx = b[0] - a[0], dy = b[1] - a[1];
    float len2 = sqrtf(dx * dx + dy * dy);
    float px = (len2 > 0.001f) ? (-dy / len2 * half_w) : half_w;
    float py = (len2 > 0.001f) ? (dx / len2 * half_w) : 0.0f;
    float da = rs_dist3(a, eye), db = rs_dist3(b, eye);
    int i;

    memset(v, 0, sizeof(v));
    /* Horizontal cross-ribbon */
    v[0].x = a[0] - px; v[0].y = a[1] - py; v[0].z = a[2];
    v[1].x = a[0] + px; v[1].y = a[1] + py; v[1].z = a[2];
    v[2].x = b[0] + px; v[2].y = b[1] + py; v[2].z = b[2];
    v[3].x = b[0] - px; v[3].y = b[1] - py; v[3].z = b[2];
    /* Vertical cross-ribbon */
    v[4].x = a[0]; v[4].y = a[1]; v[4].z = a[2] - half_w;
    v[5].x = a[0]; v[5].y = a[1]; v[5].z = a[2] + half_w;
    v[6].x = b[0]; v[6].y = b[1]; v[6].z = b[2] + half_w;
    v[7].x = b[0]; v[7].y = b[1]; v[7].z = b[2] - half_w;

    for (i = 0; i < 8; i++) {
        int is_b = (i == 2 || i == 3 || i == 6 || i == 7);
        v[i].w = 1.0f;
        memcpy(v[i].rgba, is_b ? cb : ca, 4u);
        v[i].view_dist = is_b ? db : da;
    }

    memset(&st, 0, sizeof(st));
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_ADDITIVE;
    st.fog_enabled  = 0u;
    st.primitive    = OW_PRIM_TRIANGLES;
    st.depth_test   = 1u;
    st.depth_write  = 0u;
    (void)ow_renderer_draw_primitives(ren, v, 8u, idx, 12u, &st);
}

/* Articulated stylized fallback figure when units.ff is absent (synthetic tests). */
static void rs_draw_fallback_unit(ow_renderer *ren, const float pos[3], float yaw_deg,
                                  const uint8_t body_col[4], float anim_t, int moving,
                                  int glider, int jet_on, const float eye[3])
{
    float yaw_d = isfinite(yaw_deg) ? fmodf(yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    float cy = cosf(yaw_r), sy = sinf(yaw_r);
    float stride = moving ? sinf(anim_t * 9.0f) * 18.0f : 0.0f;
    float c[3];
    uint8_t dark[4], visor[4] = { 96u, 240u, 255u, 255u };

    dark[0] = (uint8_t)(body_col[0] / 2u);
    dark[1] = (uint8_t)(body_col[1] / 2u);
    dark[2] = (uint8_t)(body_col[2] / 2u);
    dark[3] = body_col[3];

    /* Torso */
    c[0] = pos[0]; c[1] = pos[1]; c[2] = pos[2] + 8.0f;
    rs_draw_box(ren, c, 28.0f, 18.0f, 36.0f, yaw_r, body_col, OW_BLEND_OPAQUE, 1u, eye);
    /* Helmet */
    c[2] = pos[2] + 58.0f;
    rs_draw_box(ren, c, 16.0f, 16.0f, 16.0f, yaw_r, body_col, OW_BLEND_OPAQUE, 1u, eye);
    /* Visor */
    c[0] = pos[0] + sy * 14.0f; c[1] = pos[1] + cy * 14.0f; c[2] = pos[2] + 60.0f;
    rs_draw_box(ren, c, 12.0f, 5.0f, 6.0f, yaw_r, visor, OW_BLEND_OPAQUE, 1u, eye);
    /* Left & right legs */
    c[0] = pos[0] - cy * 14.0f + sy * stride;
    c[1] = pos[1] + sy * 14.0f + cy * stride;
    c[2] = pos[2] - 54.0f;
    rs_draw_box(ren, c, 11.0f, 11.0f, 38.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);
    c[0] = pos[0] + cy * 14.0f - sy * stride;
    c[1] = pos[1] - sy * 14.0f - cy * stride;
    c[2] = pos[2] - 54.0f;
    rs_draw_box(ren, c, 11.0f, 11.0f, 38.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);
    /* Rifle barrel */
    c[0] = pos[0] + cy * 26.0f + sy * 28.0f;
    c[1] = pos[1] - sy * 26.0f + cy * 28.0f;
    c[2] = pos[2] + 12.0f;
    rs_draw_box(ren, c, 6.0f, 28.0f, 6.0f, yaw_r, dark, OW_BLEND_OPAQUE, 1u, eye);

    if (glider) {
        uint8_t wing_c[4] = { 160u, 220u, 255u, 210u };
        c[0] = pos[0] - sy * 16.0f; c[1] = pos[1] - cy * 16.0f; c[2] = pos[2] + 30.0f;
        rs_draw_box(ren, c, 130.0f, 28.0f, 4.0f, yaw_r, wing_c, OW_BLEND_SEMI_TRANS, 1u, eye);
    }
    if (jet_on) {
        uint8_t flame[4] = { 255u, 165u, 48u, 210u };
        c[0] = pos[0] - sy * 22.0f; c[1] = pos[1] - cy * 22.0f; c[2] = pos[2] - 28.0f;
        rs_draw_octahedron(ren, c, 14.0f, 44.0f, yaw_r, flame, OW_BLEND_ADDITIVE, eye);
    }
}

/* Where a figure stands, and where its right, front and top are */
typedef struct ow_rs_stance {
    float pos[3];
    float axis[3][3];
} ow_rs_stance;

static void rs_stand_upright(ow_rs_stance *st, const float pos[3], float yaw_deg)
{
    float yaw_d = isfinite(yaw_deg) ? fmodf(yaw_deg, 360.0f) : 0.0f;
    float yaw_r = yaw_d * (OW_PI_F / 180.0f);
    memset(st, 0, sizeof *st);
    memcpy(st->pos, pos, sizeof st->pos);
    st->axis[0][0] = st->axis[1][1] = cosf(yaw_r);
    st->axis[1][0] = sinf(yaw_r);
    st->axis[0][1] = -st->axis[1][0];
    st->axis[2][2] = 1.0f;
}

/* At a visual's place, turned as it is */
static void rs_stand_at(ow_rs_stance *st, const int32_t pos[3], const int16_t ang[3])
{
    int32_t rows[9];
    int i, k;
    ow_col_angles_to_matrix(ang, rows);
    for (i = 0; i < 3; i++) {
        st->pos[i] = (float)pos[i];
        for (k = 0; k < 3; k++) st->axis[i][k] = (float)rows[3 * i + k] / 4096.0f;
    }
}

/* Render an evaluated ow_dpc_skeleton, the entry's own or one of its poses, in
 * world space with directional lighting & cloak support. */
static void rs_draw_skeleton(ow_render_scene *s, ow_renderer *ren,
                             const ow_rs_skel_entry *ent, const ow_dpc_skeleton *skel,
                             const ow_mc_motion *clip, float anim_time_s, int loop,
                             const ow_rs_stance *at,
                             const uint8_t tint[4], int cloaked,
                             int glider, int jet_on, const float eye[3])
{
    float bone_mats[OW_SKEL_MAX_BONES][16];
    const float *right = at->axis[0], *front = at->axis[1], *top = at->axis[2];
    /* A suit's skeleton is evaluated with its face toward -Y and its right arm
     * toward -X; the models without joints face +Y. */
    const float side = ent->has_mc_bones ? -1.0f : 1.0f;
    /* Its motion puts a suit's feet on the ground; its joints' own places do not. */
    const float lift = ent->has_mc_bones && clip == NULL ? ent->z_bias : 0.0f;
    uint32_t n, m, vi;

    /* Ensure lazily-loaded unit textures are uploaded BEFORE the first draw. */
    if (!s->unit_textures_uploaded || s->uploaded_ren != ren) {
        rs_upload_unit_textures(s, ren);
    }

    ow_skeleton_eval_mc(skel, ent->has_mc_bones ? clip : NULL,
                        anim_time_s, loop, bone_mats);

    for (n = 0u; n < skel->node_count && n < OW_SKEL_MAX_NODES; n++) {
        const ow_dpc_bone_node *bn = &skel->nodes[n];
        const float *bm = ow_skeleton_node_matrix(skel, n, bone_mats);
        if (bm == NULL || bn->mesh_count == 0u) {
            continue;
        }

        for (m = 0u; m < bn->mesh_count; m++) {
            const ow_dpc_bone_mesh *sub = &bn->meshes[m];
            const ow_dpc_batch *b = &sub->batch;
            ow_draw_state st;
            int32_t slot = -1;
            uint32_t icount = 0u, k;

            if (b->icount == 0u || b->vcount == 0u) continue;
            if (rs_ensure_scratch(s, b->vcount, b->icount) != 0) continue;

            if (sub->texture_slot >= 0 &&
                ent->tex_slot_base + (uint32_t)sub->texture_slot < OW_RENDERER_MAX_TEXTURES) {
                slot = (int32_t)(ent->tex_slot_base + (uint32_t)sub->texture_slot);
            }

            for (vi = 0u; vi < b->vcount; vi++) {
                const ow_gpu_vertex *src = &b->verts[vi];
                ow_gpu_vertex *dst = &s->scratch_verts[vi];
                /* Bone-local -> model space */
                float mx = bm[0] * src->x + bm[4] * src->y + bm[8]  * src->z + bm[12];
                float my = bm[1] * src->x + bm[5] * src->y + bm[9]  * src->z + bm[13];
                float mz = bm[2] * src->x + bm[6] * src->y + bm[10] * src->z + bm[14];
                /* Model space -> world space */
                float lx = side * mx, ly = side * my, lz = mz + lift;
                float wx = at->pos[0] + right[0] * lx + front[0] * ly + top[0] * lz;
                float wy = at->pos[1] + right[1] * lx + front[1] * ly + top[1] * lz;
                float wz = at->pos[2] + right[2] * lx + front[2] * ly + top[2] * lz;
                float dx = wx - eye[0];
                float dy = wy - eye[1];
                float dz = wz - eye[2];

                dst->x = wx;
                dst->y = wy;
                dst->z = wz;
                dst->w = 1.0f;
                dst->u = src->u;
                dst->v = src->v;
                if (slot >= 0) {
                    dst->rgba[0] = (uint8_t)(((uint32_t)src->rgba[0] * (uint32_t)tint[0]) / 255u);
                    dst->rgba[1] = (uint8_t)(((uint32_t)src->rgba[1] * (uint32_t)tint[1]) / 255u);
                    dst->rgba[2] = (uint8_t)(((uint32_t)src->rgba[2] * (uint32_t)tint[2]) / 255u);
                } else {
                    dst->rgba[0] = (uint8_t)(((uint32_t)src->rgba[0] * (uint32_t)tint[0]) / 255u);
                    dst->rgba[1] = (uint8_t)(((uint32_t)src->rgba[1] * (uint32_t)tint[1]) / 255u);
                    dst->rgba[2] = (uint8_t)(((uint32_t)src->rgba[2] * (uint32_t)tint[2]) / 255u);
                }
                dst->rgba[3] = cloaked ? 84u : 255u;
                dst->view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
            }
            for (vi = 0u; vi + 2u < b->vcount; vi += 3u) {
                /* its polygon's normal, turned like the corners */
                const float *nrm = &sub->normals[vi];
                const float lx = side * (bm[0] * nrm[0] + bm[4] * nrm[1] + bm[8] * nrm[2]);
                const float ly = side * (bm[1] * nrm[0] + bm[5] * nrm[1] + bm[9] * nrm[2]);
                const float lz = bm[2] * nrm[0] + bm[6] * nrm[1] + bm[10] * nrm[2];
                const float wn[3] = {
                    right[0] * lx + front[0] * ly + top[0] * lz,
                    right[1] * lx + front[1] * ly + top[1] * lz,
                    right[2] * lx + front[2] * ly + top[2] * lz
                };
                if (!ow_dpc_faces(wn, &s->scratch_verts[vi], eye)) continue;
                for (k = 0u; k < 3u; k++) s->scratch_idx[icount++] = vi + k;
            }
            if (icount == 0u) continue;

            memset(&st, 0, sizeof(st));
            st.texture_slot = slot;
            st.blend_mode   = cloaked ? (uint32_t)OW_BLEND_SEMI_TRANS : b->blend_mode;
            st.fog_enabled  = 1u;
            st.primitive    = OW_PRIM_TRIANGLES;
            st.wrap_uv      = b->wrap_uv;
            st.depth_test   = 1u;
            st.depth_write  = cloaked ? 0u : 1u;
            (void)ow_renderer_draw_primitives(ren, s->scratch_verts, b->vcount,
                                              s->scratch_idx, icount, &st);
        }
    }

    /* Deployed glider wings & jetpack thruster flame cones */
    if (glider) {
        uint8_t wing_c[4] = { 170u, 224u, 255u, 210u };
        float wc[3];
        for (n = 0u; n < 3u; n++) wc[n] = at->pos[n] - front[n] * 18.0f + top[n] * 34.0f;
        rs_draw_box(ren, wc, 138.0f, 30.0f, 4.0f, atan2f(front[0], front[1]), wing_c, OW_BLEND_SEMI_TRANS, 1u, eye);
    }
    if (jet_on) {
        const float yaw_r = atan2f(front[0], front[1]);
        uint8_t f_outer[4] = { 255u, 148u, 36u, 200u };
        uint8_t f_core[4]  = { 255u, 240u, 160u, 230u };
        float fc[3];
        float flicker = 0.85f + 0.30f * sinf(s->time_s * 42.0f);
        for (n = 0u; n < 3u; n++) fc[n] = at->pos[n] - front[n] * 24.0f - top[n] * 26.0f;
        rs_draw_octahedron(ren, fc, 14.0f * flicker, 46.0f * flicker, yaw_r, f_outer, OW_BLEND_ADDITIVE, eye);
        rs_draw_octahedron(ren, fc, 7.0f * flicker, 26.0f * flicker, yaw_r, f_core, OW_BLEND_ADDITIVE, eye);
    }
}

static const uint8_t *rs_side_color(int32_t side)
{
    static const uint8_t k_side[3][4] = {
        { 64u, 232u, 112u, 255u }, { 240u, 72u, 56u, 255u }, { 240u, 216u, 64u, 255u }
    };
    return k_side[side == 0 || side == 1 ? side : 2];
}

/* A squad's members, each where his visual is */
static void rs_draw_squad(ow_render_scene *scene, ow_renderer *ren, const ow_sim *sim, uint32_t ui, const float eye[3])
{
    static const uint8_t white[4] = { 255u, 255u, 255u, 255u };
    enum { CLIP_GLIDE = 13 };
    const int mates = (int32_t)ui == sim->player.unit_index;
    const int n = ow_ai_member_count(sim, ui);
    int i;
    for (i = 0; i < n; i++) {
        ow_ai_member_view v;
        ow_rs_skel_entry *sk;
        ow_rs_stance at;
        if (!ow_ai_member_get(sim, ui, i, &v) || !v.shown) continue;
        rs_stand_at(&at, v.visual_pos, v.visual_ang);
        sk = rs_get_or_load_skel(scene, mates ? ow_mis_suit_file(&sim->mission, sim->mission.suit, v.female)
                                              : sim->mission.units[ui].unit_file);
        if (sk == NULL) {
            rs_draw_fallback_unit(ren, at.pos, atan2f(at.axis[1][0], at.axis[1][1]) * (180.0f / OW_PI_F),
                                  rs_side_color(sim->units[ui].side), (float)v.clip_time / 60.0f, v.clip != 0,
                                  v.gliding, v.thrust, eye);
            continue;
        }
        {
            const ow_mc_motion *mc = NULL;
            if (sk->has_mc_bones && sim->suit_motion[v.female] != NULL) {
                mc = &sim->suit_motion[v.female][v.gliding ? CLIP_GLIDE : v.clip];
                if (mc->frame_count == 0u) mc = NULL;
            }
            rs_draw_skeleton(scene, ren, sk, rs_pose(scene, sk, sim->mission.units[ui].type_id, &v), mc,
                             (float)v.clip_time / 60.0f, 0, &at, white, 0, v.gliding, v.thrust, eye);
        }
    }
}

/* ---------------------------------------------------------------------------
 * FX Pool Ingestion & Dynamic Visual Effects
 * --------------------------------------------------------------------------- */

static void rs_ingest_fx(ow_render_scene *s, const ow_sim *sim, uint32_t dt_ms)
{
    float dt_s = (float)dt_ms * 0.001f;
    uint32_t i;

    for (i = 0u; i < OW_RS_MAX_FX_POOL; i++) {
        if (!s->fx_pool[i].active) continue;
        s->fx_pool[i].age_s += dt_s;
        if (s->fx_pool[i].age_s >= s->fx_pool[i].max_age_s) {
            s->fx_pool[i].active = 0;
        }
    }

    if (sim->tick == s->last_fx_tick) {
        return;
    }
    s->last_fx_tick = sim->tick;

    for (i = 0u; i < sim->fx_event_count && i < OW_SIM_MAX_FX_EVENTS; i++) {
        const ow_sim_fx_event *ev = &sim->fx_events[i];
        uint32_t slot;
        if (ev->kind == OW_FX_EVT_NONE) continue;
        for (slot = 0u; slot < OW_RS_MAX_FX_POOL; slot++) {
            if (!s->fx_pool[slot].active) break;
        }
        if (slot >= OW_RS_MAX_FX_POOL) slot = i % OW_RS_MAX_FX_POOL;

        s->fx_pool[slot].active     = 1;
        s->fx_pool[slot].kind       = ev->kind;
        s->fx_pool[slot].pos[0]     = (float)ev->pos[0];
        s->fx_pool[slot].pos[1]     = (float)ev->pos[1];
        s->fx_pool[slot].pos[2]     = (float)ev->pos[2];
        s->fx_pool[slot].end_pos[0] = (float)ev->end_pos[0];
        s->fx_pool[slot].end_pos[1] = (float)ev->end_pos[1];
        s->fx_pool[slot].end_pos[2] = (float)ev->end_pos[2];
        s->fx_pool[slot].radius     = (ev->radius > 1.0f) ? ev->radius : 120.0f;
        s->fx_pool[slot].age_s      = 0.0f;
        s->fx_pool[slot].max_age_s  = (ev->ttl_ms > 0u) ? ((float)ev->ttl_ms * 0.001f) : 0.65f;
        memcpy(s->fx_pool[slot].rgba, ev->rgba, 4u);
        if (s->fx_pool[slot].rgba[3] == 0u) {
            s->fx_pool[slot].rgba[0] = 255u;
            s->fx_pool[slot].rgba[1] = 170u;
            s->fx_pool[slot].rgba[2] = 64u;
            s->fx_pool[slot].rgba[3] = 240u;
        }
    }
}

static void rs_draw_ctf_flag(ow_renderer *ren, const ow_flag_state *fl,
                             float time_s, const float eye[3])
{
    uint8_t pole_col[4] = { 200u, 210u, 224u, 255u };
    uint8_t flag_col[4];
    float c[3];
    float flutter = sinf(time_s * 6.5f) * 0.22f;

    if (!fl->active) return;

    /* 0x0AFA blue (team 0) / 0x0AFB red (team 1) */
    if (fl->team == 0) {
        flag_col[0] = 48u; flag_col[1] = 144u; flag_col[2] = 255u; flag_col[3] = 255u;
    } else {
        flag_col[0] = 255u; flag_col[1] = 56u; flag_col[2] = 48u; flag_col[3] = 255u;
    }

    /* Base pedestal at home_pos */
    c[0] = (float)fl->home_pos[0];
    c[1] = (float)fl->home_pos[1];
    c[2] = (float)fl->home_pos[2] - 80.0f;
    rs_draw_box(ren, c, 72.0f, 72.0f, 12.0f, 0.0f, flag_col, OW_BLEND_SEMI_TRANS, 1u, eye);

    /* Flag pole & fluttering pennant at live flag pos */
    c[0] = (float)fl->pos[0];
    c[1] = (float)fl->pos[1];
    c[2] = (float)fl->pos[2] + 70.0f;
    rs_draw_box(ren, c, 5.0f, 5.0f, 150.0f, 0.0f, pole_col, OW_BLEND_OPAQUE, 1u, eye);

    c[0] = (float)fl->pos[0] + 46.0f * cosf(flutter);
    c[1] = (float)fl->pos[1] + 46.0f * sinf(flutter);
    c[2] = (float)fl->pos[2] + 185.0f;
    rs_draw_box(ren, c, 46.0f, 4.0f, 34.0f, flutter, flag_col, OW_BLEND_OPAQUE, 1u, eye);
}

/* ---------------------------------------------------------------------------
 * Public Lifecycle & Frame Entrypoints
 * --------------------------------------------------------------------------- */

int ow_render_scene_init(ow_render_scene **out_scene, const ow_vfs *vfs,
                         const ow_asset_archives *archives)
{
    ow_render_scene *s;
    if (out_scene == NULL) return -1;
    *out_scene = NULL;

    s = (ow_render_scene *)calloc(1u, sizeof(ow_render_scene));
    if (s == NULL) return -1;

    s->vfs                = vfs;
    s->archives           = archives;
    s->detail_level       = (uint32_t)OW_DETAIL_HIGH;
    s->visual_mode        = OW_VMODE_CLASSIC_D3D;
    s->next_unit_tex_slot = OW_RS_UNIT_TEX_BASE;
    rs_load_motion_clips(s, archives);

    *out_scene = s;
    return 0;
}

void ow_render_scene_shutdown(ow_render_scene *scene)
{
    uint32_t i;
    int g, c;
    if (scene == NULL) return;

    rs_frame_buckets_free(scene);
    for (i = 0u; i < scene->skel_count; i++) {
        rs_free_skel(&scene->skels[i]);
    }
    for (g = 0; g < 2; g++) {
        for (c = 0; c < OW_CLIP_COUNT; c++) {
            if (scene->clip_loaded[g][c]) {
                ow_mc_free(&scene->clips[g][c]);
            }
        }
    }
    free(scene->scratch_verts);
    free(scene->scratch_idx);
    free(scene);
}

void ow_render_scene_set_detail_level(ow_render_scene *scene, uint32_t detail_level)
{
    if (scene == NULL) return;
    if (detail_level > (uint32_t)OW_DETAIL_HIGH) {
        detail_level = (uint32_t)OW_DETAIL_HIGH;
    }
    scene->detail_level = detail_level;
}

void ow_render_scene_set_visual_mode(ow_render_scene *scene, int32_t visual_mode)
{
    if (scene == NULL) return;
    scene->visual_mode = visual_mode;
}

void ow_render_scene_set_atmosphere(ow_render_scene *scene, const ow_p3_atmosphere *atmo)
{
    if (scene == NULL) return;
    if (atmo != NULL) {
        scene->active_atmo     = *atmo;
        scene->has_active_atmo = 1;
    } else {
        scene->has_active_atmo = 0;
    }
}

int ow_render_scene_get_last_stats(const ow_render_scene *scene, ow_dpc_eval_stats *out_stats)
{
    if (scene == NULL || !scene->has_last_stats) {
        if (out_stats != NULL) memset(out_stats, 0, sizeof(*out_stats));
        return 0;
    }
    if (out_stats != NULL) {
        *out_stats = scene->last_stats;
    }
    return 1;
}

int ow_render_scene_load_mission(ow_render_scene *scene, const ow_sim *sim,
                                 const ow_vfs *vfs, const ow_asset_archives *archives,
                                 ow_renderer *ren)
{
    uint32_t i;
    if (scene == NULL || sim == NULL) {
        return -1;
    }

    scene->vfs                    = vfs;
    scene->archives               = archives;
    scene->time_s                 = 0.0f;
    scene->last_fx_tick           = 0u;
    scene->unit_textures_uploaded = 0;
    scene->picture_textures        = 0;
    scene->has_last_stats         = 0;
    memset(&scene->last_stats, 0, sizeof(scene->last_stats));
    memset(scene->player_anim, 0, sizeof(scene->player_anim));
    memset(scene->unit_anim, 0, sizeof(scene->unit_anim));
    memset(scene->fx_pool, 0, sizeof(scene->fx_pool));

    rs_load_motion_clips(scene, archives);

    /* Pre-warm suit & mission unit skeletons from units.ff */
    if (archives != NULL && archives->units_ff != NULL) {
        (void)rs_get_or_load_skel(scene, ow_mis_suit_file(&sim->mission, sim->player.combat.suit_class,
                                                          sim->player.combat.gender));
        for (i = 0u; i < sim->mission.unit_count && i < OW_MIS_MAX_UNITS; i++) {
            if (sim->mission.units[i].unit_file[0] != '\0') {
                (void)rs_get_or_load_skel(scene, sim->mission.units[i].unit_file);
            }
        }
    }

    if (ren != NULL) {
        rs_upload_unit_textures(scene, ren);
    }
    return 0;
}

/* A normal in-game view already has the exact meshes, posed actors and
 * billboards collected by the last simulation tick. Only project them here.
 * Replaying their animations in this pass would make them depend on fps. */
static int rs_picture_textures(ow_render_scene *s, ow_renderer *ren, const ow_textures *t, uint32_t card)
{
    if (s->uploaded_ren != ren || s->picture_textures > t->count || s->picture_card != card)
        s->picture_textures = 0;
    s->picture_card = card;
    s->unit_textures_uploaded = 0;
    s->uploaded_ren = ren;
    while (s->picture_textures < t->count) {
        const int32_t index = s->picture_textures;
        const ow_mesh_texture *x = &t->all[index];
        const uint8_t *pal = t->palettes[index];
        uint16_t colours[OW_TEXTURE_COLOURS];
        ow_p3_tex_desc desc;
        int i;
        if (pal == NULL) return 0;
        for (i = 0; i < OW_TEXTURE_COLOURS; i++)
            colours[i] = (uint16_t)(pal[2 * i] | (uint16_t)pal[2 * i + 1] << 8);
        memset(&desc, 0, sizeof desc);
        desc.palette = colours;
        desc.pixels = x->picture.dots;
        desc.width = x->picture.width;
        desc.height = x->picture.height;
        desc.see_through = (x->keyed ? OW_TEX_KEY_INDEX_255 : 0u) | card;
        desc.flag_40 = (t->flags[index] & 0x40u) != 0u;
        desc.flag_80 = (t->flags[index] & 0x80u) != 0u;
        if (desc.width && desc.height && ow_renderer_upload_texture(ren, (uint32_t)index, &desc) != 0) return 0;
        s->picture_textures++;
    }
    return 1;
}

/* Use each face's rank as depth. This preserves the original's stable order
 * (including its explicit overrides) while batching by material. Clip W is
 * still distance, so the hardware interpolates textures in perspective. */
static int rs_picture_face(ow_render_scene *s, const ow_classic *c, uint32_t rank)
{
    const uint32_t id = c->list.order[rank];
    const ow_poly *p = &c->list.polys[id];
    const ow_mesh_vertex *points = c->list.faces[id].vertices;
    const int shadow = (p->flags & OW_POLY_SHADOW) != 0;
    const int32_t slot = (p->flags & OW_POLY_TEXTURED) ? p->texture : -1;
    const int32_t lamp = (p->flags & OW_POLY_LAMP) && !shadow ? p->lamp : -1;
    const uint32_t blend = shadow ? OW_BLEND_SEMI_TRANS :
                           (p->flags & OW_POLY_KEYED) ? OW_BLEND_ALPHA_KEY : OW_BLEND_OPAQUE;
    const float depth = (float)(rank + 1u) / (float)(c->list.count + 1u);
    ow_gpu_vertex v[OW_POLY_CORNERS];
    uint32_t idx[(OW_POLY_CORNERS - 2) * 3], i, ic = 0u;
    uint8_t colour[4] = {255, 255, 255, 255};
    uint32_t wrap = 0u;
    float fog = 0.0f, u = 0.0f, t = 0.0f;
    ow_dpc_batch *b;
    if (p->count < 3 || p->count > OW_POLY_CORNERS) return 1;
    if (slot >= 0) {
        const ow_mesh_texture *tex;
        if (slot >= c->textures.count) return 1;
        tex = &c->textures.all[slot];
        if (!tex->picture.width || !tex->picture.height) return 1;
        u = 1.0f / (4096.0f * (float)tex->picture.width);
        t = 1.0f / (4096.0f * (float)tex->picture.height);
        if (!shadow && tex->lit && !(p->flags & OW_POLY_CLEAR) && p->range > 0.0f)
            fog = 1.0f / p->range;
    } else {
        colour[0] = (uint8_t)((p->colour >> 11) * 255u / 31u);
        colour[1] = (uint8_t)(((p->colour >> 5) & 63u) * 255u / 63u);
        colour[2] = (uint8_t)((p->colour & 31u) * 255u / 31u);
    }
    if (shadow) {
        colour[0] = colour[1] = colour[2] = 0;
        colour[3] = 128;
    }
    for (i = 0; i < (uint32_t)p->count; i++) {
        v[i].x = points[i].p[0];
        v[i].y = points[i].p[1];
        v[i].z = points[i].p[2];
        v[i].w = depth;
        v[i].u = points[i].uv[0] * u;
        v[i].v = points[i].uv[1] * t;
        if (v[i].u < 0.0f || v[i].v < 0.0f || v[i].u > 1.0f || v[i].v > 1.0f) wrap = 1u;
        v[i].view_dist = fog * v[i].z;
        memcpy(v[i].rgba, colour, sizeof colour);
        if (i >= 2u) {
            idx[ic++] = 0u;
            idx[ic++] = i - 1u;
            idx[ic++] = i;
        }
    }
    b = rs_frame_get_bucket(s, slot, blend, wrap, 0u, lamp);
    return b && rs_batch_append_mesh(b, v, (uint32_t)p->count, idx, ic) == 0;
}

int ow_render_scene_draw_picture(ow_render_scene *s, ow_classic *c, ow_sim *sim,
                                 ow_renderer *ren, const ow_camera *cam)
{
    float mvp[16] = {0}, extent[2];
    uint32_t pass, i;
    if (!s || !c || !sim || !ren || !cam || sim->picture.scene != &c->scene ||
        !sim->tick || !sim->picture.level.raw || !c->scene.frame.turns) return 0;

    /* The simulation always collects at the original lens, independently of
     * what is shown. Undo that lens here and fit the actual output window. */
    mvp[0] = cam->scale[0] / c->scene.frame.longer[0];
    mvp[5] = -cam->scale[1] / c->scene.frame.longer[1];
    mvp[9] = cam->middle;
    mvp[11] = 1.0f;
    extent[0] = 1.001f / mvp[0];
    extent[1] = (1.001f + fabsf(cam->middle)) / -mvp[5];
    if (!ow_classic_faces(c, sim, sim->sim_time_us, extent)) return 0;
    rs_frame_buckets_reset(s);
    for (i = 0u; i < c->list.count; i++)
        if (!rs_picture_face(s, c, i)) return 0;
    if (!rs_picture_textures(s, ren, &c->textures, 0u)) return 0;

    ow_renderer_set_view_proj(ren, mvp);
    for (pass = 0; pass < 2; pass++) {
        for (i = 0; i < s->frame_bucket_count; i++) {
            const ow_rs_mesh_bucket *bk = &s->frame_buckets[i];
            const ow_dpc_batch *b = &bk->batch;
            ow_draw_state st;
            if (!b->icount || (b->blend_mode == OW_BLEND_SEMI_TRANS) != (pass == 1u)) continue;
            memset(&st, 0, sizeof st);
            st.texture_slot = bk->tex_slot;
            st.blend_mode = b->blend_mode;
            st.wrap_uv = b->wrap_uv;
            st.is_screen_space = OW_SPACE_PICTURE;
            st.primitive = OW_PRIM_TRIANGLES;
            st.depth_test = st.depth_write = 1u;
            if (bk->lamp >= 0 && bk->lamp < OW_MESH_LAMPS) {
                const ow_mesh_lamp *l = &c->scene.frame.lamps[bk->lamp];
                if (l->shine.reach > 0.0f) {
                    memcpy(st.lamp, l->at, sizeof st.lamp);
                    st.lamp_inverse_reach = 1.0f / l->shine.reach;
                    st.lamp_strength = l->shine.bright / 4096.0f;
                }
            }
            if (ow_renderer_draw_primitives(ren, b->verts, b->vcount, b->indices, b->icount, &st) != 0) {
                ow_renderer_set_view_proj(ren, cam->view_proj);
                return 0;
            }
        }
    }
    ow_renderer_set_view_proj(ren, cam->view_proj);
    return 1;
}

/* How the card is told to draw it (0x4F15B4). It has a mode for what makes
 * things darker, which is the same as mixing in black without fog. */
static ow_draw_state rs_hard_state(const ow_hard_poly *p)
{
    ow_draw_state st;
    memset(&st, 0, sizeof st);
    st.texture_slot = p->texture;
    st.blend_mode   = p->mode == OW_HARD_SOLID ? OW_BLEND_OPAQUE : OW_BLEND_SEMI_TRANS;
    st.mixed        = 1u;
    st.fog_enabled  = p->foggy && p->mode != OW_HARD_DARKER;
    st.wrap_uv      = 1u;
    st.primitive    = OW_PRIM_TRIANGLES;
    return st;
}

/* Black above and below a scene without the panel */
static int rs_hard_edges(ow_render_scene *s, ow_renderer *ren, int down)
{
    const float edge[4] = {0.0f, (float)down, (float)(down + OW_SCENE_HEIGHT), (float)OW_PANEL_HEIGHT};
    ow_draw_state st;
    uint32_t i;
    memset(&st, 0, sizeof st);
    st.texture_slot = -1;
    st.blend_mode   = OW_BLEND_OPAQUE;
    st.primitive    = OW_PRIM_TRIANGLES;
    if (rs_ensure_scratch(s, 8u, 12u) != 0) return 0;
    memset(s->scratch_verts, 0, 8u * sizeof *s->scratch_verts);
    for (i = 0u; i < 8u; i++) {
        ow_gpu_vertex *v = &s->scratch_verts[i];
        v->x = i & 1u ? 1.0f : -1.0f;
        v->y = 1.0f - edge[i >> 1] / 240.0f;
        v->z = v->w = 1.0f;
        v->rgba[3] = 255u;
    }
    for (i = 0u; i < 12u; i++) {
        static const uint8_t corner[6] = {0u, 1u, 2u, 2u, 1u, 3u};
        s->scratch_idx[i] = corner[i % 6u] + i / 6u * 4u;
    }
    return ow_renderer_draw_primitives(ren, s->scratch_verts, 8u, s->scratch_idx, 12u, &st) == 0;
}

int ow_render_scene_draw_hard(ow_render_scene *s, ow_classic *c, ow_sim *sim,
                              ow_renderer *ren, float fog_end, int down, int rows)
{
    /* Its dots have their middle on the whole numbers, and one that lies on a
     * left or a top edge belongs to the polygon. So it is a hair less here. */
    const float half = (0.5f - 1.0f / 256.0f) * (float)OW_PANEL_HEIGHT / (float)rows;
    float to_clip[16] = {0};
    ow_draw_state st = {0};
    uint32_t left, vc = 0u, ic = 0u;
    if (!s || !c || !sim || !ren || rows <= 0 || sim->picture.scene != &c->scene ||
        !sim->tick || !sim->picture.level.raw || !c->scene.frame.turns) return 0;
    if (!ow_classic_hard(c, sim, sim->sim_time_us) ||
        !rs_picture_textures(s, ren, &c->textures, OW_TEX_CARD)) return 0;

    /* The corners are in the picture already. Put back what the card divides
     * by, so that it goes over the textures in perspective. */
    to_clip[0] = to_clip[5] = to_clip[11] = 1.0f;
    ow_renderer_set_view_proj(ren, to_clip);
    for (left = c->list.count; left > 0u; left--) {
        const ow_hard_poly *p = &c->list.hard[c->list.order[left - 1u]];
        const ow_draw_state next = rs_hard_state(p);
        uint32_t i;
        if (p->count < 3 || p->count > OW_POLY_CORNERS) continue;
        if (vc != 0u && memcmp(&st, &next, sizeof st) != 0) {
            if (ow_renderer_draw_primitives(ren, s->scratch_verts, vc, s->scratch_idx, ic, &st) != 0) return 0;
            vc = ic = 0u;
        }
        st = next;
        if (rs_ensure_scratch(s, vc + (uint32_t)p->count, ic + ((uint32_t)p->count - 2u) * 3u) != 0) return 0;
        for (i = 0u; i < (uint32_t)p->count; i++) {
            const ow_hard_corner *from = &p->corners[i];
            ow_gpu_vertex *v = &s->scratch_verts[vc + i];
            v->x = ((from->x + half) / 320.0f - 1.0f) * from->z;
            v->y = (1.0f - (from->y + half + (float)down) / 240.0f) * from->z;
            v->z = from->z;
            v->w = 1.0f;
            v->u = from->uv[0];
            v->v = from->uv[1];
            v->rgba[0] = p->mode == OW_HARD_DARKER ? 0u : (uint8_t)(from->colour >> 16);
            v->rgba[1] = p->mode == OW_HARD_DARKER ? 0u : (uint8_t)(from->colour >> 8);
            v->rgba[2] = p->mode == OW_HARD_DARKER ? 0u : (uint8_t)from->colour;
            v->rgba[3] = (uint8_t)(from->colour >> 24);
            v->view_dist = (float)(255u - (from->clear >> 24)) / 255.0f * fog_end;
            if (i >= 2u) {
                s->scratch_idx[ic++] = vc;
                s->scratch_idx[ic++] = vc + i - 1u;
                s->scratch_idx[ic++] = vc + i;
            }
        }
        vc += (uint32_t)p->count;
    }
    if (vc != 0u && ow_renderer_draw_primitives(ren, s->scratch_verts, vc, s->scratch_idx, ic, &st) != 0) return 0;
    return down == 0 || rs_hard_edges(s, ren, down);
}

int ow_render_scene_draw_frame(ow_render_scene *scene, const ow_sim *sim,
                               ow_renderer *ren, const ow_camera *cam,
                               uint32_t dt_ms)
{
    uint32_t i;
    float dt_s = (float)((dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS) * 0.001f;

    if (scene == NULL || sim == NULL || ren == NULL || cam == NULL || !sim->loaded) {
        return 0;
    }

    if (!scene->unit_textures_uploaded || scene->uploaded_ren != ren) {
        rs_upload_unit_textures(scene, ren);
    }

    scene->time_s += dt_s;
    rs_ingest_fx(scene, sim, (dt_ms > 0u) ? dt_ms : OW_SIM_DEFAULT_DT_MS);

    /* 1. Skybox dome: Enhanced mode draws atmospheric gradient + sun; Classic modes
     *    keep the exact .MIS background_rgb clear color (matching 0x4E1C1C). */
    if (scene->visual_mode == OW_VMODE_ENHANCED) {
        rs_draw_skybox(scene, ren, sim, cam);
    }

    /* 2. World DPC geometry: evaluate preserved scene graph (LOD, Zones, Switches)
     *    every frame; fall back to synthetic flat batches only when sg_node_count == 0. */
    if (sim->has_dpc && sim->dpc.sg_node_count > 0u) {
        rs_draw_world_scene_graph(scene, sim, ren, cam);
    } else if (sim->has_dpc) {
        /* Fallback when raw DPC wasn't on VFS (synthetic in-memory DPC tests) */
        ow_draw_state st;
        memset(&st, 0, sizeof(st));
        st.fog_enabled = 1u;
        st.primitive   = OW_PRIM_TRIANGLES;
        st.depth_test  = 1u;
        st.depth_write = 1u;
        st.wrap_uv     = 1u;

        if (sim->dpc.untextured.icount > 0u) {
            uint32_t vc = sim->dpc.untextured.vcount;
            uint32_t ic = sim->dpc.untextured.icount;
            if (rs_ensure_scratch(scene, vc, ic) == 0) {
                uint32_t vi;
                memcpy(scene->scratch_verts, sim->dpc.untextured.verts, (size_t)vc * sizeof(ow_gpu_vertex));
                memcpy(scene->scratch_idx, sim->dpc.untextured.indices, (size_t)ic * sizeof(uint32_t));
                for (vi = 0u; vi < vc; vi++) {
                    float dx = scene->scratch_verts[vi].x - cam->eye[0];
                    float dy = scene->scratch_verts[vi].y - cam->eye[1];
                    float dz = scene->scratch_verts[vi].z - cam->eye[2];
                    scene->scratch_verts[vi].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
                }
                st.texture_slot = -1;
                st.blend_mode   = OW_BLEND_OPAQUE;
                (void)ow_renderer_draw_primitives(ren, scene->scratch_verts, vc,
                                                  scene->scratch_idx, ic, &st);
            }
        }
        for (i = 0u; i < OW_RENDERER_MAX_TEXTURES; i++) {
            const ow_dpc_batch *b = &sim->dpc.textured[i];
            if (b->icount == 0u) continue;
            if (rs_ensure_scratch(scene, b->vcount, b->icount) == 0) {
                uint32_t vi;
                memcpy(scene->scratch_verts, b->verts, (size_t)b->vcount * sizeof(ow_gpu_vertex));
                memcpy(scene->scratch_idx, b->indices, (size_t)b->icount * sizeof(uint32_t));
                for (vi = 0u; vi < b->vcount; vi++) {
                    float dx = scene->scratch_verts[vi].x - cam->eye[0];
                    float dy = scene->scratch_verts[vi].y - cam->eye[1];
                    float dz = scene->scratch_verts[vi].z - cam->eye[2];
                    scene->scratch_verts[vi].view_dist = sqrtf(dx * dx + dy * dy + dz * dz);
                }
                st.texture_slot = (int32_t)i;
                st.blend_mode   = b->blend_mode;
                st.wrap_uv      = b->wrap_uv;
                (void)ow_renderer_draw_primitives(ren, scene->scratch_verts, b->vcount,
                                                  scene->scratch_idx, b->icount, &st);
            }
        }
    }

    /* 3. Local player, but not from his own eyes */
    if (sim->camera.view != OW_VIEW_FIRST && sim->player.hp > 0) {
        ow_rs_entity_anim *pa = &scene->player_anim[0];
        float ppos[3] = {
            (float)sim->player.pos[0],
            (float)sim->player.pos[1],
            (float)sim->player.pos[2]
        };
        float hspd = sqrtf(sim->player.vel[0] * sim->player.vel[0] +
                           sim->player.vel[1] * sim->player.vel[1]);
        int gender = sim->player.combat.gender ? 1 : 0;
        int clip_id = OW_CLIP_STAND;
        int jet_on = (!sim->player.grounded && sim->player.jets_enabled &&
                      sim->player.jet_fuel > 0 &&
                      ((ow_sim_resolve_actions(&sim->input) & OW_SIM_ACT_JUMP) != 0u || sim->player.vel[2] > 60.0f));
        int cloaked = (sim->player.cloak_ms > 0 || sim->player.combat.cloak_ticks > 0);
        ow_rs_skel_entry *sk = rs_get_or_load_skel(scene,
            ow_mis_suit_file(&sim->mission, sim->player.combat.suit_class, gender));
        uint8_t white[4] = { 255u, 255u, 255u, 255u };
        uint8_t fb_col[4] = { 64u, 220u, 255u, 255u };

        if (sim->player.combat.glider_active || jet_on) {
            clip_id = OW_CLIP_GLIDE;
        } else if (sim->player.fire_cooldown_ms > 0) {
            clip_id = OW_CLIP_FIRE;
        } else if (hspd > 520.0f) {
            clip_id = OW_CLIP_RUN;
        } else if (hspd > 40.0f) {
            clip_id = OW_CLIP_WALK;
        }
        pa->anim_time_s += dt_s * ((hspd > 520.0f) ? 1.25f : 1.0f);

        if (sk != NULL) {
            const ow_mc_motion *mc = scene->clip_loaded[gender][clip_id]
                                   ? &scene->clips[gender][clip_id] : NULL;
            ow_rs_stance at;
            rs_stand_upright(&at, ppos, sim->player.yaw_deg);
            rs_draw_skeleton(scene, ren, sk, &sk->skel, mc, pa->anim_time_s, 1,
                             &at, white, cloaked,
                             sim->player.combat.glider_active, jet_on, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, ppos, sim->player.yaw_deg, fb_col,
                                  pa->anim_time_s, hspd > 40.0f,
                                  sim->player.combat.glider_active, jet_on, cam->eye);
        }
    }

    /* 4. Remote MP players (slots != local_player_slot) */
    for (i = 0u; i < OW_SIM_MAX_PLAYERS; i++) {
        const ow_sim_remote_player *rp = &sim->players[i];
        ow_rs_entity_anim *pa = &scene->player_anim[i];
        float rpos[3];
        float hspd;
        int gender, clip_id;
        ow_rs_skel_entry *sk;
        uint8_t tint[4];

        if (!rp->active || (int32_t)i == sim->local_player_slot) continue;
        if (!rp->alive && pa->death_time_s > 2.0f) continue;

        rpos[0] = (float)rp->pos[0];
        rpos[1] = (float)rp->pos[1];
        rpos[2] = (float)rp->pos[2];
        hspd    = sqrtf(rp->vel[0] * rp->vel[0] + rp->vel[1] * rp->vel[1]);
        gender  = rp->combat.gender ? 1 : 0;

        if (!rp->alive) {
            clip_id = OW_CLIP_DEATH;
            pa->death_time_s += dt_s;
        } else {
            pa->death_time_s = 0.0f;
            if (rp->combat.glider_active || !rp->grounded) clip_id = OW_CLIP_GLIDE;
            else if (hspd > 520.0f) clip_id = OW_CLIP_RUN;
            else if (hspd > 40.0f)  clip_id = OW_CLIP_WALK;
            else clip_id = OW_CLIP_STAND;
            pa->anim_time_s += dt_s;
        }

        if (rp->combat.team == 0) {
            tint[0] = 180u; tint[1] = 225u; tint[2] = 255u; tint[3] = 255u;
        } else {
            tint[0] = 255u; tint[1] = 175u; tint[2] = 170u; tint[3] = 255u;
        }
        sk = rs_get_or_load_skel(scene, ow_mis_suit_file(&sim->mission, rp->combat.suit_class, gender));
        if (sk != NULL) {
            const ow_mc_motion *mc = scene->clip_loaded[gender][clip_id]
                                   ? &scene->clips[gender][clip_id] : NULL;
            ow_rs_stance at;
            rs_stand_upright(&at, rpos, rp->yaw_deg);
            rs_draw_skeleton(scene, ren, sk, &sk->skel, mc,
                             rp->alive ? pa->anim_time_s : pa->death_time_s,
                             rp->alive ? 1 : 0, &at, tint,
                             rp->combat.cloak_ticks > 0,
                             rp->combat.glider_active, !rp->grounded, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, rpos, rp->yaw_deg, tint,
                                  pa->anim_time_s, hspd > 40.0f,
                                  rp->combat.glider_active, !rp->grounded, cam->eye);
        }
    }

    /* 5. Mission AI units (friendlies, enemies, turrets, neutral craft) */
    for (i = 0u; i < sim->unit_count && i < OW_MIS_MAX_UNITS; i++) {
        const ow_sim_unit *u = &sim->units[i];
        const ow_mis_unit *mu = &sim->mission.units[i];
        ow_rs_entity_anim *ua = &scene->unit_anim[i];
        float upos[3];
        float speed = 0.0f;
        int clip_id;
        ow_rs_skel_entry *sk = NULL;
        uint8_t tint[4] = { 255u, 255u, 255u, 255u };

        if (!u->active || ow_ai_out_of_sight(sim, i)) continue;
        if (ow_ai_member_count(sim, i) > 0) {
            rs_draw_squad(scene, ren, sim, i, cam->eye);
            continue;
        }
        if (u->is_player || (int32_t)i == sim->player.unit_index) continue;

        if (!u->alive || u->hp <= 0) continue; /* they have burst (ow_ai_kill) */
        if (ua->initialized && dt_s > 0.001f) {
            float dx = (float)((int64_t)u->pos[0] - (int64_t)ua->last_pos[0]);
            float dy = (float)((int64_t)u->pos[1] - (int64_t)ua->last_pos[1]);
            speed = sqrtf(dx * dx + dy * dy) / dt_s;
        }
        ua->last_pos[0] = u->pos[0];
        ua->last_pos[1] = u->pos[1];
        ua->last_pos[2] = u->pos[2];
        ua->initialized = 1;
        ua->anim_time_s += dt_s;

        if (u->fire_cd_ticks > 0) clip_id = OW_CLIP_FIRE;
        else if (speed > 450.0f)  clip_id = OW_CLIP_RUN;
        else if (speed > 30.0f)   clip_id = OW_CLIP_WALK;
        else                      clip_id = OW_CLIP_STAND;

        upos[0] = (float)u->pos[0];
        upos[1] = (float)u->pos[1];
        upos[2] = (float)u->pos[2];

        if (mu->unit_file[0] != '\0') {
            sk = rs_get_or_load_skel(scene, mu->unit_file);
        }
        if (sk == NULL && u->side == 0) {
            sk = rs_get_or_load_skel(scene, "scout_ma.dpc");
        }

        if (sk != NULL) {
            const ow_mc_motion *mc = (sk->has_mc_bones && scene->clip_loaded[0][clip_id])
                                   ? &scene->clips[0][clip_id] : NULL;
            float t_use = (u->anim_time_s > 0.0f) ? u->anim_time_s : ua->anim_time_s;
            ow_rs_stance at;
            rs_stand_upright(&at, upos, u->yaw_deg);
            if (mc == NULL) at.pos[2] += sk->z_bias;
            rs_draw_skeleton(scene, ren, sk, &sk->skel, mc, t_use, 1,
                             &at, tint, 0, 0, 0, cam->eye);
        } else {
            rs_draw_fallback_unit(ren, upos, u->yaw_deg, rs_side_color(u->side),
                                  ua->anim_time_s, speed > 30.0f, 0, 0, cam->eye);
        }
    }

    /* 6. Glowing Pickups */
    for (i = 0u; i < sim->pickup_count; i++) {
        const ow_sim_pickup *pk = &sim->pickups[i];
        float c[3];
        uint8_t col[4];
        uint8_t glow[4];
        float bob = sinf(scene->time_s * 3.5f + (float)i) * 10.0f;
        float spin = scene->time_s * 2.0f + (float)i * 0.7f;

        /* the original's pickup pass skips records without the live byte or
         * with the hidden byte (+0x90, +0x91) */
        if (!pk->active || pk->hidden) continue;
        c[0] = (float)pk->pos[0];
        c[1] = (float)pk->pos[1];
        c[2] = (float)pk->pos[2] + 28.0f + bob;

        if (pk->item_id == OW_ITEM_HEALTH) {
            col[0] = 48u; col[1] = 245u; col[2] = 96u; col[3] = 255u;
        } else if (pk->item_id == OW_ITEM_ARMOR) {
            col[0] = 64u; col[1] = 200u; col[2] = 255u; col[3] = 255u;
        } else if (pk->item_id == OW_ITEM_CLOAK || pk->item_id == OW_ITEM_SENSOR_SHIELD) {
            col[0] = 200u; col[1] = 96u; col[2] = 255u; col[3] = 255u;
        } else {
            col[0] = 255u; col[1] = 208u; col[2] = 64u; col[3] = 255u;
        }
        glow[0] = col[0]; glow[1] = col[1]; glow[2] = col[2]; glow[3] = 96u;

        rs_draw_box(ren, c, 24.0f, 24.0f, 24.0f, spin, col, OW_BLEND_OPAQUE, 1u, cam->eye);
        rs_draw_octahedron(ren, c, 40.0f, 40.0f, -spin, glow, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 7. CTF Flags & Cyball / Outball */
    rs_draw_ctf_flag(ren, &sim->ctf_flags[0], scene->time_s, cam->eye);
    rs_draw_ctf_flag(ren, &sim->ctf_flags[1], scene->time_s, cam->eye);
    if (sim->cyball_active) {
        float bc[3] = {
            (float)sim->cyball_pos[0],
            (float)sim->cyball_pos[1],
            (float)sim->cyball_pos[2] + 32.0f
        };
        uint8_t orb[4] = { 255u, 224u, 72u, 230u };
        rs_draw_octahedron(ren, bc, 36.0f, 36.0f, scene->time_s * 4.0f, orb, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 8. Visible Nav Beacons */
    for (i = 0u; i < sim->mission.nav_count; i++) {
        const ow_mis_nav_point *np = &sim->mission.nav_points[i];
        float c[3];
        uint8_t col_beam[4] = { 48u, 224u, 255u, 88u };
        uint8_t col_top[4]  = { 120u, 255u, 255u, 220u };
        if ((np->flags & 1u) != 0u) continue;
        c[0] = (float)np->world_pos[0];
        c[1] = (float)np->world_pos[1];
        c[2] = (float)np->world_pos[2] + 180.0f;
        rs_draw_box(ren, c, 14.0f, 14.0f, 180.0f, scene->time_s, col_beam, OW_BLEND_ADDITIVE, 0u, cam->eye);
        c[2] = (float)np->world_pos[2] + 380.0f + sinf(scene->time_s * 4.0f) * 18.0f;
        rs_draw_octahedron(ren, c, 32.0f, 44.0f, scene->time_s * 2.5f, col_top, OW_BLEND_ADDITIVE, cam->eye);
    }

    /* 9. Mines, and Shots with their Tracer Ribbons */
    for (i = 0u; i < OW_SIM_MAX_PROJECTILES; i++) {
        const ow_sim_projectile *pr = &sim->projectiles[i];
        const float *vel;
        float head[3], tail[3];
        float vlen, inv;
        uint8_t c_head[4], c_tail[4];

        if (!pr->active) continue;
        head[0] = (float)pr->pos[0];
        head[1] = (float)pr->pos[1];
        head[2] = (float)pr->pos[2];
        if (ow_proj_mover_of(ow_proj_kind_of(pr->weapon_id)) == OW_PROJ_MOVER_MINE) {
            const int waits = pr->ttl >= OW_PROJ_MINE_ARMED;
            uint8_t body[4] = { 96u, 108u, 118u, 255u };
            uint8_t led[4]  = { waits ? 64u : 255u, waits ? 224u : 48u, 48u, 230u };
            head[2] += 6.0f;
            rs_draw_box(ren, head, 16.0f, 16.0f, 6.0f, 0.0f, body, OW_BLEND_OPAQUE, 1u, cam->eye);
            head[2] += 10.0f;
            if (sinf(scene->time_s * 10.0f + (float)i) <= 0.0f) led[3] = 70u;
            rs_draw_octahedron(ren, head, 8.0f, 8.0f, 0.0f, led, OW_BLEND_ADDITIVE, cam->eye);
            continue;
        }
        vel  = pr->move.vel;
        vlen = sqrtf(vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2]);
        inv  = (vlen > 1.0f) ? (1.0f / vlen) : 0.0f;
        tail[0] = head[0] - vel[0] * inv * 140.0f;
        tail[1] = head[1] - vel[1] * inv * 140.0f;
        tail[2] = head[2] - vel[2] * inv * 140.0f;

        if (pr->weapon_id == OW_WEAP_PLASMA_CANNON || pr->weapon_id == OW_WEAP_PULSE_RIFLE) {
            c_head[0] = 110u; c_head[1] = 240u; c_head[2] = 255u; c_head[3] = 255u;
        } else if (pr->weapon_id == OW_WEAP_NAPALM_GRENADE || pr->weapon_id == OW_WEAP_FLAMETHROWER) {
            c_head[0] = 255u; c_head[1] = 120u; c_head[2] = 24u; c_head[3] = 255u;
        } else if (pr->weapon_id == OW_WEAP_ANTI_JUMP || pr->weapon_id == OW_WEAP_ECM_GRENADE) {
            c_head[0] = 96u; c_head[1] = 255u; c_head[2] = 128u; c_head[3] = 255u;
        } else {
            c_head[0] = 255u; c_head[1] = 224u; c_head[2] = 96u; c_head[3] = 255u;
        }
        c_tail[0] = c_head[0]; c_tail[1] = c_head[1]; c_tail[2] = c_head[2]; c_tail[3] = 24u;

        rs_draw_octahedron(ren, head, 14.0f, 14.0f, scene->time_s * 8.0f, c_head, OW_BLEND_ADDITIVE, cam->eye);
        if (vlen > 10.0f) {
            rs_draw_ribbon(ren, head, tail, 8.0f, c_head, c_tail, cam->eye);
        }
    }

    /* 10. Napalm Fire Pools (when ow_combat is linked) */
    {
        const ow_combat_state *cs = ow_combat_get_state(sim);
        if (cs != NULL) {
            for (i = 0u; i < OW_COMBAT_MAX_NAPALM; i++) {
                const ow_napalm_pool *np = &cs->napalm[i];
                float nc[3];
                float r;
                int k;
                if (!np->active) continue;
                r = (np->radius > 0) ? (float)np->radius : 320.0f;
                nc[0] = (float)np->pos[0]; nc[1] = (float)np->pos[1]; nc[2] = (float)np->pos[2] + 8.0f;
                {
                    uint8_t pool_col[4] = { 255u, 92u, 16u, 150u };
                    rs_draw_box(ren, nc, r * 0.72f, r * 0.72f, 8.0f, scene->time_s * 0.5f,
                                pool_col, OW_BLEND_ADDITIVE, 0u, cam->eye);
                }
                for (k = 0; k < 5; k++) {
                    float a = (float)k * (2.0f * OW_PI_F / 5.0f) + scene->time_s * 1.8f;
                    float flick = 0.75f + 0.35f * sinf(scene->time_s * 14.0f + (float)k * 1.7f);
                    float fc[3];
                    uint8_t fire[4] = { 255u, 172u, 40u, 195u };
                    fc[0] = nc[0] + cosf(a) * r * 0.35f;
                    fc[1] = nc[1] + sinf(a) * r * 0.35f;
                    fc[2] = nc[2] + 45.0f * flick;
                    rs_draw_octahedron(ren, fc, 36.0f * flick, 70.0f * flick, a, fire, OW_BLEND_ADDITIVE, cam->eye);
                }
            }
        }
    }

    /* 11. Dynamic FX Pool (Explosions, Sparks, Tracers, ECM Bursts, Collapse Smoke) */
    for (i = 0u; i < OW_RS_MAX_FX_POOL; i++) {
        const ow_rs_fx_item *fx = &scene->fx_pool[i];
        float t, inv_t;
        uint8_t c[4];

        if (!fx->active || fx->max_age_s <= 0.001f) continue;
        t = fx->age_s / fx->max_age_s;
        if (t > 1.0f) t = 1.0f;
        inv_t = 1.0f - t;

        c[0] = fx->rgba[0];
        c[1] = fx->rgba[1];
        c[2] = fx->rgba[2];
        c[3] = rs_clamp_u8((float)fx->rgba[3] * inv_t);

        if (fx->kind == OW_FX_EVT_BEAM_TRACER) {
            uint8_t c2[4] = { c[0], c[1], c[2], (uint8_t)(c[3] / 4u) };
            rs_draw_ribbon(ren, fx->pos, fx->end_pos, 10.0f * inv_t + 2.0f, c, c2, cam->eye);
        } else if (fx->kind == OW_FX_EVT_EXPLOSION || fx->kind == OW_FX_EVT_NUKE_FLASH ||
                   fx->kind == OW_FX_EVT_DESTRUCT_COLLAPSE) {
            float r = fx->radius * (0.25f + 0.85f * t);
            uint8_t core[4] = { 255u, 245u, 196u, rs_clamp_u8(230.0f * inv_t * inv_t) };
            rs_draw_octahedron(ren, fx->pos, r, r, t * 4.0f, c, OW_BLEND_ADDITIVE, cam->eye);
            rs_draw_octahedron(ren, fx->pos, r * 0.55f, r * 0.55f, -t * 6.0f, core, OW_BLEND_ADDITIVE, cam->eye);
        } else {
            float r = fx->radius * (0.4f + 0.6f * t);
            rs_draw_octahedron(ren, fx->pos, r * 0.5f, r * 0.5f, t * 5.0f, c, OW_BLEND_ADDITIVE, cam->eye);
        }
    }

    return 1;
}
