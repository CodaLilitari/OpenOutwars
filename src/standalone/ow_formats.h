#ifndef OW_FORMATS_H
#define OW_FORMATS_H

/* OpenOutwars Phase 4: Pure 64-bit C11 data format loaders over ow_vfs.
 *
 * Strictly read-only parsers matching docs/data-files.md and tools Python scripts:
 *   - .MML  network mission list (outwars.mml)
 *   - .MIS  Mission Builder v1.8 / v1.9 missions (campaign, network & fan-made)
 *   - .DPC  3D hierarchy, meshes, switches, volumes, scale nodes & heightfields
 *   - .TPC  8-bit paletted textures + flags (own & shared palettes)
 *   - .GPC/.RPC terrain ramp groups & ramps (exact world_ground_at math)
 *   - .MC   marine skeleton animations inside motion.ff
 *   - .SPT  shell front-end scripts & mission briefing text (shelldb/, misn/)
 */

#include "phase3/ow_phase3_abi.h"
#include "renderer/ow_renderer.h"
#include "vfs/ow_vfs.h"

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Game-wide format limits matching Builder.exe & outwars.exe */
#define OW_MML_MAX_ENTRIES        32u
#define OW_MML_RECORD_BYTES       64u

#define OW_MIS_MAX_MODELS         64u
#define OW_MIS_MAX_UNIT_FILES     64u
#define OW_MIS_MAX_FLAGS          32u
#define OW_MIS_MAX_COUNTERS       32u
#define OW_MIS_MAX_TRIGGERS       50u
#define OW_MIS_MAX_ACTIONS        200u
#define OW_MIS_MAX_NAV_POINTS     100u
#define OW_MIS_MAX_OBJECTS        64u
#define OW_MIS_MAX_UNITS          64u
#define OW_MIS_MAX_UNIT_ORDERS    16u
#define OW_MIS_MAX_PICKUPS        64u
#define OW_MIS_TEXT_LINE_COUNT    5u
#define OW_MIS_STR_CAP            160u
#define OW_MIS_LABEL_CAP          64u

#define OW_DPC_MAX_SWITCHES       512u /* the largest shipped level (anub02) has 297 switch nodes */
#define OW_DPC_MAX_VOLUMES        64u
#define OW_DPC_MAX_HEIGHTFIELDS   64u

#define OW_RAMPS_MAX_GROUPS       200u
#define OW_RAMPS_MAX_RAMPS        1000u

#define OW_MC_VECTORS_PER_FRAME   19u

#define OW_SPT_MAX_CONTROLS       120u
#define OW_SPT_MAX_IMAGES         64u
#define OW_SPT_MAX_HOTSPOT_PTS    8u
#define OW_DPC_HUD_PANEL_COUNT    8u
#define OW_DPC_HUD_WEAPON_COUNT   42u
#define OW_DPC_HUD_DAMAGE_COUNT   5u
#define OW_SPT_MAX_IMAGES         64u

/* ---------------------------------------------------------------------------
 * .MML Mission List
 * --------------------------------------------------------------------------- */
typedef struct ow_mml_list {
    uint32_t count;
    char     names[OW_MML_MAX_ENTRIES][OW_MML_RECORD_BYTES];
    uint32_t tail_bytes;
} ow_mml_list;

int ow_mml_parse(const uint8_t *data, size_t size, ow_mml_list *out);
int ow_mml_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_mml_list *out);

/* ---------------------------------------------------------------------------
 * .MIS Mission (v1.8 & v1.9)
 * --------------------------------------------------------------------------- */
typedef struct ow_mis_include_file {
    char     name[OW_MIS_STR_CAP];
    uint16_t special_id;
} ow_mis_include_file;

typedef struct ow_mis_bound {
    int32_t value;
    uint8_t type; /* 0 = soft, 1 = hard, 2 = death */
} ow_mis_bound;

typedef struct ow_mis_atmosphere_raw {
    uint16_t fog_on;
    uint32_t fog_range;
    uint8_t  fog_rgb[3];
    float    fog_power[3];
    uint8_t  background_rgb[3];
    uint32_t clip_range;
    uint32_t sensor_degradation;
    uint32_t lantern_range;
    uint32_t lantern_intensity;
    int16_t  sound_use_special_id;
    int16_t  cd_track;
} ow_mis_atmosphere_raw;

typedef struct ow_mis_flag {
    char    label[OW_MIS_LABEL_CAP];
    uint8_t initial_value;
} ow_mis_flag;

typedef struct ow_mis_counter {
    char    label[OW_MIS_LABEL_CAP];
    int32_t initial_value;
} ow_mis_counter;

typedef struct ow_mis_trigger {
    char    label[OW_MIS_LABEL_CAP];
    uint8_t kind;      /* 0 model, 1 unit, 2 destructible, 3 flag, 4 counter, 5 time, 6 random */
    int32_t params[4];
} ow_mis_trigger;

typedef struct ow_mis_action {
    char    label[OW_MIS_LABEL_CAP];
    int32_t trigger_index;
    uint8_t kind;      /* 0 multimedia, 1 model, 2 unit, 3 flag, 4 counter, 5 switch, 6 end, 7 countdown */
    int32_t params[4];
} ow_mis_action;

typedef struct ow_mis_nav_point {
    char    label[OW_MIS_LABEL_CAP];
    int32_t file_pos[3];
    int32_t world_pos[3];         /* file_pos * 32 */
    int32_t acceptance_radius;    /* file units */
    int32_t deviation_radius;     /* file units */
    uint8_t flags;                /* bit 0 = invisible */
} ow_mis_nav_point;

typedef struct ow_mis_object {
    char    label[OW_MIS_LABEL_CAP];
    char    model[OW_MIS_STR_CAP];
    int16_t type_id;
    int32_t file_pos[3];
    int32_t world_pos[3];
    int32_t angles[3];
} ow_mis_object;

typedef struct ow_mis_unit_order {
    int32_t trigger_index; /* -1 = active from start */
    uint8_t command;       /* 0..12 */
    uint8_t target;        /* 0 unit, 1 model, 2 point, 3 point list, 4 area, 5 current, 255 none */
    int32_t params[9];
} ow_mis_unit_order;

typedef struct ow_mis_unit {
    char              name[OW_MIS_LABEL_CAP];
    uint8_t           squad_size;
    uint8_t           formation;
    char              unit_file[OW_MIS_STR_CAP];
    int16_t           type_id;
    int32_t           side;            /* 0 friend, 1 enemy, 2 neutral */
    int32_t           file_pos[3];
    int32_t           world_pos[3];    /* file_pos * 32 */
    int32_t           angles[3];       /* degrees H, P, R */
    int32_t           ammunition_type;
    uint8_t           flags;           /* 0x01 active, 0x02 invuln, 0x04 unarmed, 0x08 wounded, 0x10 striker, 0x20 player */
    uint32_t          order_count;
    ow_mis_unit_order orders[OW_MIS_MAX_UNIT_ORDERS];
} ow_mis_unit;

typedef struct ow_mis_pickup {
    int32_t item_id;
    int32_t visible_range;
    int32_t collision_range;
    int32_t file_pos[3];
    int32_t world_pos[3];
} ow_mis_pickup;

typedef struct ow_mis_mission {
    char                  version[32];
    int                   is_v19;
    char                  title[OW_MIS_STR_CAP];
    int32_t               multiplayer;
    char                  default_codename[OW_MIS_STR_CAP];
    int32_t               max_players;
    int32_t               game_type;
    uint8_t               game_options;
    int32_t               tech_level;
    int32_t               squadmates[3];
    int32_t               suit;
    int32_t               weapons[5];
    char                  environment_file[OW_MIS_STR_CAP];
    char                  environment_stem[OW_MIS_STR_CAP];
    uint16_t              environment_id;
    int32_t               climate;
    uint32_t              model_file_count;
    ow_mis_include_file   model_files[OW_MIS_MAX_MODELS];
    uint32_t              unit_file_count;
    ow_mis_include_file   unit_files[OW_MIS_MAX_UNIT_FILES];
    int32_t               time_limit;

    /* Environment block */
    int32_t               map_size[2];
    int32_t               mission_start;
    ow_mis_bound          bounds[6]; /* N, S, E, W, Top, Bottom */
    ow_mis_atmosphere_raw atmo_raw;
    ow_p3_atmosphere      atmosphere;
    char                  map_files[4][OW_MIS_STR_CAP];
    int32_t               map_z[4][2];
    int32_t               map_dimensions[2];
    int32_t               map_offset[2];
    char                  panorama_file[OW_MIS_STR_CAP];

    /* Body */
    char                  text_lines[OW_MIS_TEXT_LINE_COUNT][OW_MIS_STR_CAP];
    uint32_t              flag_count;
    ow_mis_flag           flags[OW_MIS_MAX_FLAGS];
    uint32_t              counter_count;
    ow_mis_counter        counters[OW_MIS_MAX_COUNTERS];
    uint32_t              trigger_count;
    ow_mis_trigger        triggers[OW_MIS_MAX_TRIGGERS];
    uint32_t              action_count;
    ow_mis_action         actions[OW_MIS_MAX_ACTIONS];
    uint32_t              nav_count;
    ow_mis_nav_point      nav_points[OW_MIS_MAX_NAV_POINTS];
    uint32_t              object_count;
    ow_mis_object         objects[OW_MIS_MAX_OBJECTS];
    uint32_t              unit_count;
    ow_mis_unit           units[OW_MIS_MAX_UNITS];
    uint32_t              pickup_count;
    ow_mis_pickup         pickups[OW_MIS_MAX_PICKUPS];

    size_t                decoded_bytes;
    size_t                trailing_bytes;
} ow_mis_mission;

/* 0xA026D4, set for the start "Glider Wing": the player and his squad begin on
 * their wings. In the other missions nobody has any. */
static inline int ow_mis_has_wings(const ow_mis_mission *mis) { return mis->mission_start == 2; }

/* The file of a suit's model (0x48CFB0, 0x529D60). It is painted for the
 * jungle or the desert there, and the infantry's never is. */
const char *ow_mis_suit_file(const ow_mis_mission *mis, int suit, int female);

int ow_mis_parse(const uint8_t *data, size_t size, ow_mis_mission *out);
int ow_mis_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_mis_mission *out);
int ow_mis_load_file(const char *os_path, ow_mis_mission *out);

/* ---------------------------------------------------------------------------
 * .TPC Texture Bank
 * --------------------------------------------------------------------------- */
typedef struct ow_tpc_bank {
    uint8_t       *raw_buf;
    size_t         raw_size;
    uint32_t       timestamp;
    uint32_t       count;
    ow_p3_tex_desc tex[OW_RENDERER_MAX_TEXTURES];
    uint32_t       palette_owner[OW_RENDERER_MAX_TEXTURES];
} ow_tpc_bank;

int  ow_tpc_parse_copy(const uint8_t *data, size_t size, ow_tpc_bank *out);
int  ow_tpc_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_tpc_bank *out);
void ow_tpc_free(ow_tpc_bank *bank);

/* ---------------------------------------------------------------------------
 * .DPC Model / Level Database (Geometry + Heightfields + Switches + Volumes)
 * --------------------------------------------------------------------------- */
typedef struct ow_dpc_heightfield {
    uint32_t node_offset;
    uint16_t special_id;
    int32_t  node_shift;   /* e.g. 3 under opcode-12 scale node in mik01.dpc */
    int32_t  root_shift;   /* header root shift, e.g. 5 */
    int32_t  origin[3];
    int32_t  extent[2];
    int32_t  world_offset[3]; /* accumulated parent translation in node-local shift units */
    uint8_t  cell_shift_x;
    uint8_t  sub_shift_x;
    uint8_t  cell_shift_y;
    uint8_t  sub_shift_y;
    uint8_t  flags;        /* bit 0 = two layers */
    uint32_t cols;
    uint32_t rows;
    uint32_t stride;       /* 20 or 40 bytes per cell */
    uint8_t *cells;        /* heap-owned copy of cell table */
    size_t   cells_bytes;
} ow_dpc_heightfield;

typedef struct ow_dpc_switch {
    uint32_t node_offset;
    uint16_t special_id;
    uint16_t instance;
    uint8_t  child_count;
    uint8_t  initial_state;
    uint8_t  state;
    int      destroyed;
} ow_dpc_switch;

typedef struct ow_dpc_volume {
    uint32_t node_offset;
    uint16_t special_id;
    uint16_t instance;
    uint8_t  plane_count;
    int32_t  planes[6][4]; /* nx, ny, nz (4.12 fixed), d */
    int32_t  origin[3];
    int32_t  place[3];     /* +0x70: where it is, for a door's sound or a flag */
} ow_dpc_volume;

typedef struct ow_dpc_batch {
    ow_gpu_vertex *verts;
    uint32_t      *indices;
    uint32_t       vcount;
    uint32_t       vcap;
    uint32_t       icount;
    uint32_t       icap;
    uint32_t       blend_mode;
    uint32_t       wrap_uv;
} ow_dpc_batch;

#define OW_DPC_MAX_VOLUME_ROOTS 8u
typedef struct ow_dpc_hud_sprite {
    uint8_t  u0;
    uint8_t  v0;
    uint8_t  du;
    uint8_t  dv;
    uint16_t tex_word;
    int16_t  tex_slot; /* low 9 bits of tex_word (& 0x1FFu), or -1 if invalid */
    uint8_t  valid;
} ow_dpc_hud_sprite;

typedef struct ow_dpc_hud_art {
    int               has_panels;
    ow_dpc_hud_sprite panels[OW_DPC_HUD_PANEL_COUNT];   /* special 6000 (0x1770) */
    int               has_weapons;
    ow_dpc_hud_sprite weapons[OW_DPC_HUD_WEAPON_COUNT]; /* special 6010 (0x177A) */
    int               has_damage;
    ow_dpc_hud_sprite damage[OW_DPC_HUD_DAMAGE_COUNT];  /* special 6020 (0x1784) */
} ow_dpc_hud_art;

/* ---------------------------------------------------------------------------
 * Preserved .DPC Scene Graph (per-frame LOD, Zone, Switch & Scale evaluation,
 * matching src/hook/render.c ow_render_hierarchy 0x4DDB1C)
 * --------------------------------------------------------------------------- */

typedef struct ow_dpc_lod_band {
    uint32_t far_dist;   /* +0x00: exclusive upper bound (q < far_dist) */
    uint32_t near_dist;  /* +0x04: inclusive lower bound (q >= near_dist) */
    int32_t  child_node; /* index into sg_nodes[], or -1 */
} ow_dpc_lod_band;

typedef struct ow_dpc_zone_volume {
    uint8_t plane_count; /* +0x00: 1..6 convex planes */
    int32_t m0[9];       /* +0x04: 3x3 4.12 fixed plane normals (planes 0..2) */
    int32_t d0[3];       /* +0x28: plane distances 0..2 */
    int32_t m1[9];       /* +0x34: 3x3 4.12 fixed plane normals (planes 3..5) */
    int32_t d1[3];       /* +0x58: plane distances 3..5 */
} ow_dpc_zone_volume;

typedef struct ow_dpc_mesh_part {
    int32_t        tex_slot;    /* -1 = untextured, else 0..OW_RENDERER_MAX_TEXTURES-1 */
    uint32_t       blend_mode;  /* ow_blend_mode */
    uint32_t       wrap_uv;     /* 1 = repeat UV */
    uint32_t       fog_disable; /* 1 = polygon fog index 63 (0x7E) */
    ow_gpu_vertex *verts;       /* local-space xyz, uv, unshaded base rgba */
    float         *normals;     /* 3 floats per vertex (unit local face/corner normal) */
    uint32_t      *indices;
    uint32_t       vcount;
    uint32_t       vcap;
    uint32_t       icount;
    uint32_t       icap;
} ow_dpc_mesh_part;

typedef struct ow_dpc_sprite {
    int32_t  tex_slot;
    uint32_t blend_mode;
    uint32_t wrap_uv;
    uint32_t fog_disable;
    uint8_t  is_vertical; /* 0 = billboard (0x4D6E10), 1 = Z-vertical sprite (0x4D6F40) */
    uint8_t  rgba[4];
    float    center[3];   /* local vertex center */
    float    half_w;      /* signed half-width in local units */
    float    half_h;      /* signed half-height in local units */
    float    u[4];        /* 4 corner UVs (TL, TR, BR, BL) */
    float    v[4];
} ow_dpc_sprite;

typedef struct ow_dpc_mesh_geom {
    uint32_t          node_offset;
    uint16_t          special_id;
    int32_t           sphere_center[3]; /* +0x1C */
    int32_t           sphere_radius;    /* +0x28 */
    uint32_t          tri_count;
    ow_dpc_mesh_part *parts;
    uint32_t          part_count;
    uint32_t          part_cap;
    ow_dpc_sprite    *sprites;
    uint32_t          sprite_count;
    uint32_t          sprite_cap;
} ow_dpc_mesh_geom;

typedef struct ow_dpc_sg_node {
    uint8_t  opcode;         /* 0,1,2,3,4,5,9,11,12,15 */
    uint8_t  flags;          /* op1:+0x15, op4:+0x13, op5:+0x37, op11:+0x04 */
    uint16_t special_id;     /* +0x02 */
    uint16_t instance;       /* op9:+0x04 authored switch instance */
    uint8_t  default_state;  /* op3:+0x0C or op9:+0x07 */
    uint8_t  anim_type;      /* op3:+0x0A */
    uint32_t node_offset;    /* byte offset in .dpc */

    uint32_t first_child;    /* slice in sg_children[] (op 1,3,4,5,9,12,15) */
    uint32_t child_count;

    int32_t  mesh_index;     /* op0: index in sg_meshes[], else -1 */

    int32_t  vec3[3];        /* op1: sphere center; op2: lod center; op4/5: translation */
    int32_t  radius;         /* op1: sphere radius */

    uint32_t first_band;     /* op2: slice in sg_lod_bands[] */
    uint32_t band_count;

    int32_t  mat_fixed[9];   /* op5: verbatim 9 x i32 at +0x04 (rows for 0x4C6610) */
    uint16_t bone_id;        /* op5: +0x34 */

    int32_t  switch_index;   /* op9: index in switches[] or -1 */

    int32_t  zone_outside;   /* op11: outside child node index (+0x08) or -1 */
    int32_t  zone_inside;    /* op11: inside child node index (+0x0C) or -1 */
    uint32_t first_zone_vol; /* op11: slice in sg_zone_vols[] */
    uint32_t zone_vol_count;

    int32_t  scale_shift;    /* op12: coordinate shift (+0x04) */
} ow_dpc_sg_node;

typedef struct ow_dpc_eval_options {
    int32_t  cam_pos[3];      /* camera position in root world units (root_shift) */
    float    cam_fwd[3];      /* optional unit forward vector for view-Z far-clip culling */
    int      use_cam_fwd;     /* 1 = test view_z - radius > clip_range (0x4DE950), 0 = radial */
    uint32_t detail_level;    /* 0=Low, 1=Medium, 2=High */
    int32_t  lod_shift;       /* 0 normal; matches [0x12D6A40] */
    int      force_lod_band0; /* 0 normal; 1 matches [0x12D6A50] */
    int      use_switches;    /* 1 = obey live scene->switches[] state & destroyed */
    float    clip_range;      /* >0 = cull mesh bounding spheres beyond clip_range (world units) */
} ow_dpc_eval_options;

typedef struct ow_dpc_draw_instance {
    int32_t mesh_index; /* index into scene->sg_meshes[] */
    float   rot[3][3];  /* local-to-world rotation */
    float   move[3];    /* local-to-world translation */
    float   scale;      /* 2^(root_shift - node_shift) */
    int32_t shift;      /* node coordinate shift */
} ow_dpc_draw_instance;

typedef struct ow_dpc_eval_stats {
    uint32_t nodes_visited;
    uint32_t meshes_emitted;
    uint32_t meshes_sphere_culled;
    uint32_t tris_emitted;
    uint32_t lod_nodes_evaluated;
    uint32_t lod_band_hits[8]; /* selections per band index 0..7 */
    uint32_t lod_culled;       /* LOD nodes where q matched no band */
    uint32_t zones_evaluated;
    uint32_t zones_inside;     /* zones selecting inside child (+0x0C) */
    uint32_t zones_outside;    /* zones selecting outside child (+0x08) */
    uint32_t switches_evaluated;
    int32_t  lod_divisor;      /* 2248 (Low/Med) or 4095 (High) */
} ow_dpc_eval_stats;

/* The coarse grid of a level (header +0x1C, 0x4DFA10): a bit for each cell in
 * which something is. */
typedef struct ow_dpc_grid {
    int32_t  min[3], size[3], cell; /* in units of the level >> root_shift; cell 0: no grid */
    uint32_t bits;                  /* where they begin in the file */
} ow_dpc_grid;

typedef struct ow_dpc_scene {
    uint32_t           timestamp;
    uint32_t           root_shift;
    uint16_t           root_special_id;
    uint32_t           total_nodes;
    uint32_t           total_meshes;
    uint32_t           total_tris;
    uint32_t           total_lod_nodes;
    uint32_t           total_zone_nodes;
    float              bounds_min[3];
    float              bounds_max[3];
    int                has_bounds;

    /* Raw DPC image preserved for 64-bit offset-based hierarchy_collide (0x4E82E4),
     * hierarchy_raycast (0x4C8FD0), and world_point_query (0x4E32A0). */
    uint8_t           *raw_data;
    uint8_t           *raw_pristine; /* the image as loaded, for ow_dpc_restore_raw */
    size_t             raw_size;
    uint32_t           raw_base;
    uint32_t           root_offset;
    uint32_t           volume_root_count;
    uint32_t           volume_roots[OW_DPC_MAX_VOLUME_ROOTS];
    uint8_t            zones_tell; /* there is a zone with a command for another node */
    ow_dpc_grid        grid;

    uint32_t           heightfield_count;
    ow_dpc_heightfield heightfields[OW_DPC_MAX_HEIGHTFIELDS];

    uint32_t           switch_count;
    ow_dpc_switch      switches[OW_DPC_MAX_SWITCHES];

    uint32_t           volume_count;
    ow_dpc_volume      volumes[OW_DPC_MAX_VOLUMES];

    ow_dpc_hud_art     hud_art;

    /* Preserved scene graph (populated by ow_dpc_parse; zero load-time LOD/zone flattening) */
    int32_t            *sg_roots;
    uint32_t            sg_root_count;
    ow_dpc_sg_node     *sg_nodes;
    uint32_t            sg_node_count;
    uint32_t            sg_node_cap;
    int32_t            *sg_children;
    uint32_t            sg_child_count;
    uint32_t            sg_child_cap;
    ow_dpc_lod_band    *sg_lod_bands;
    uint32_t            sg_lod_band_count;
    uint32_t            sg_lod_band_cap;
    ow_dpc_zone_volume *sg_zone_vols;
    uint32_t            sg_zone_vol_count;
    uint32_t            sg_zone_vol_cap;
    ow_dpc_mesh_geom   *sg_meshes;
    uint32_t            sg_mesh_count;
    uint32_t            sg_mesh_cap;

    /* Legacy flat batches: unused by ow_dpc_parse(), retained for synthetic in-memory tests */
    ow_dpc_batch       untextured;
    ow_dpc_batch       textured[OW_RENDERER_MAX_TEXTURES];
} ow_dpc_scene;

/* Result of a heightfield contact query matching Phase 2 0x50EE30 / 0x42F8E0 */
typedef struct ow_hf_contact {
    int     hit;
    int32_t hf_index;
    int32_t node_shift;
    int32_t root_shift;
    int32_t shift_delta;     /* node_shift - root_shift (e.g. -2 for shift-3 in shift-5 root) */
    int32_t local_pt[3];     /* queried point in heightfield coordinates */
    int16_t plane[4];        /* A, B, C (4.12 fixed), D */
    int32_t depth_hf;        /* signed distance in heightfield units (< 0 = penetrating) */
    int32_t world_depth;     /* positive penetration depth in world units */
    int32_t push[3];         /* exact integer normal push ((n*wdepth)>>12) */
    int32_t surface_z_world; /* ground surface Z at (wx, wy) in world units */
} ow_hf_contact;

/* Validated single-root unit model. Zero when no matching bounds exist. */
int32_t ow_dpc_actor_radius(const uint8_t *data, size_t size, int16_t type);
int  ow_dpc_parse(const uint8_t *data, size_t size,
                  const ow_tpc_bank *tpc, ow_dpc_scene *out);

/* Whether nothing is in the level's cell around a place (0x4DFB18). Nothing
 * stops a probe there, even below the ground. */
int  ow_dpc_cell_empty(const ow_dpc_scene *scene, const int32_t pos[3]);
int  ow_dpc_load_vfs(const ow_vfs *vfs, const char *rel_path,
                     const ow_tpc_bank *tpc, ow_dpc_scene *out);
void ow_dpc_free(ow_dpc_scene *scene);
void ow_dpc_set_switch_state(ow_dpc_scene *scene, uint32_t switch_idx, uint8_t state);
/* Write a switch node's state byte (+7) in the raw image, as the original
 * writes it (no range check), and mirror it into the tracked switch. */
void ow_dpc_set_node_switch_state(ow_dpc_scene *scene, uint32_t node_off, uint8_t state);
/* node_command (0x4DF204) for a switch: it shows its first picture (0), its
 * next one (1, after the last the first) or its last (2). A switch can pass a
 * command on when it comes to a picture of its own (+8, +9, +0xC). */
void ow_dpc_node_command(ow_dpc_scene *scene, uint32_t node_off, uint32_t command);
/* The command that a zone (kind 13) gives when somebody stands in it (+6, +8) */
void ow_dpc_zone_command(ow_dpc_scene *scene, uint32_t zone_off);
/* Put the raw image back as loaded (the original reloads the file for each
 * mission) and reset every tracked switch to its initial state. */
void ow_dpc_restore_raw(ow_dpc_scene *scene);
/* Move a node that shifts what hangs from it (opcode 4) or turns it as well
 * (opcode 5, with a matrix, or NULL to leave it), for everybody who meets it
 * and in the picture. */
void ow_dpc_move_node(ow_dpc_scene *scene, uint32_t node_off, const int32_t mat[9], const int32_t pos[3]);
/* Where such a node stands. Returns 0 when it is none. */
int  ow_dpc_node_place(const ow_dpc_scene *scene, uint32_t node_off, int32_t pos[3]);

/* Exact original LOD arithmetic (0x4DDE3F..0x4DDF80, src/hook/render.c case 2):
 * divide by detail-level divisor FIRST (0x4DDF42), then multiply by 4096 (0x4DDF48). */
int32_t  ow_dpc_lod_divisor_for_detail(uint32_t detail_level);
uint32_t ow_dpc_eval_lod_metric(const int32_t work[3],
                                const int32_t center[3],
                                int32_t shift,
                                int32_t lod_divisor,
                                int32_t lod_shift);
int32_t  ow_dpc_select_lod_band(const ow_dpc_lod_band *bands,
                                uint32_t band_count,
                                uint32_t q,
                                int force_first_band);

/* Exact original opcode-11 zone volume test (src/hook/render.c case 0xB). */
int      ow_dpc_zone_volume_contains(const ow_dpc_zone_volume *zv,
                                     const int32_t work[3]);

/* Per-frame scene graph evaluation (matching src/hook/render.c ow_render_hierarchy 0x4DDB1C).
 * Populates up to max_instances visible mesh instances and optional telemetry stats.
 * Returns total visible mesh instances found (may exceed max_instances), or -1 on error. */
int32_t  ow_dpc_eval_frame(const ow_dpc_scene *scene,
                           const ow_dpc_eval_options *opts,
                           ow_dpc_draw_instance *out_instances,
                           uint32_t max_instances,
                           ow_dpc_eval_stats *out_stats);

/* render_mesh's test (0x4D510D): a polygon is drawn when its normal, as the file
 * has it, points to the side of its first corner on which the camera is. */
static inline int ow_dpc_faces(const float normal[3], const ow_gpu_vertex *corner, const float cam_eye[3])
{
    return normal[0] * (corner->x - cam_eye[0]) + normal[1] * (corner->y - cam_eye[1]) +
               normal[2] * (corner->z - cam_eye[2]) < 0.0f;
}

/* Transform a local-space ow_dpc_mesh_part into world-space ow_gpu_vertex array
 * with rotated normal lighting and view-space fog distance. Polygons that look
 * away from the camera are left out. Returns how many vertices there are, three
 * in turn for each triangle, as in part->indices.
 * rot9 points to a 3x3 row-major matrix (&di->rot[0][0]). */
uint32_t ow_dpc_transform_mesh_part(const ow_dpc_mesh_part *part,
                                    const float *rot9,
                                    const float move[3],
                                    float scale,
                                    const float cam_eye[3],
                                    const float cam_fwd[3],
                                    int use_view_z_fog,
                                    ow_gpu_vertex *out_verts);

/* Expand a local-space DPC billboard (kind 0, 0x4D6E10) or Z-vertical sprite
 * (kind 1, 0x4D6F40) into 4 world-space corners (TL, TR, BR, BL).
 * cam_top: what is up in the picture, or NULL for a level camera.
 * Returns 1 if visible/valid, 0 if degenerate. */
int      ow_dpc_transform_sprite(const ow_dpc_sprite *sp,
                                 const float *rot9,
                                 const float move[3],
                                 float scale,
                                 const float cam_eye[3],
                                 const float cam_fwd[3],
                                 const float cam_top[3],
                                 int use_view_z_fog,
                                 ow_gpu_vertex out_quad[4]);

/* Exact Phase 2 heightfield_point_test (0x50EE30) on a single extracted heightfield. */
int  ow_dpc_heightfield_point_test(const ow_dpc_heightfield *hf,
                                   const int32_t local_pt[3],
                                   int16_t out1[4], int16_t out2[4]);

/* Exact Phase 2 shift-delta heightfield contact query (matching mik01.dpc shift=3
 * under root_shift=5 with mover offset (0, 0, -96) from docs/handoff.md:1300-1315). */
int  ow_dpc_query_heightfield_contact(const ow_dpc_scene *scene,
                                      const int32_t world_pos[3],
                                      const int32_t mover_offset[3],
                                      ow_hf_contact *out_contact);

/* Query heightfield surface Z at world (wx, wy) near reference wz. Returns 1 if found. */
int  ow_dpc_query_heightfield_surface_z(const ow_dpc_scene *scene,
                                        int32_t wx, int32_t wy, int32_t ref_wz,
                                        int32_t *out_z, int16_t out_normal[3]);

/* Test if world point is inside an opcode-13 convex volume. */
int  ow_dpc_volume_contains(const ow_dpc_volume *vol, const int32_t world_pos[3]);

/* ---------------------------------------------------------------------------
 * .GPC / .RPC Ramps & Groups Ground Height Table (matching src/hook/world.c)
 * --------------------------------------------------------------------------- */
typedef struct ow_ramps_world {
    uint32_t group_count;
    uint32_t ramp_count;
    uint32_t timestamp_gpc;
    uint32_t timestamp_rpc;
    uint8_t  groups[OW_RAMPS_MAX_GROUPS * 32u];
    uint8_t  ramps[OW_RAMPS_MAX_RAMPS * 40u];
    int      loaded;
} ow_ramps_world;

int ow_ramps_parse(const uint8_t *gpc_data, size_t gpc_size,
                   const uint8_t *rpc_data, size_t rpc_size,
                   ow_ramps_world *out);
int ow_ramps_load_vfs(const ow_vfs *vfs, const char *env_stem, ow_ramps_world *out);
int ow_ramps_ground_at(const ow_ramps_world *rw, int32_t wx, int32_t wy, int32_t wz,
                       int32_t *out_ground_z);

/* ---------------------------------------------------------------------------
 * .MC Skeleton Animations (motion.ff)
 * --------------------------------------------------------------------------- */
typedef struct ow_mc_frame {
    int16_t root_pos[3];
    int16_t bone_angles[18][3]; /* 4096 steps per turn */
} ow_mc_frame;

typedef struct ow_mc_motion {
    uint32_t     frame_count;
    ow_mc_frame *frames;
} ow_mc_motion;

int  ow_mc_parse(const uint8_t *data, size_t size, ow_mc_motion *out);
int  ow_mc_load_ff(const ow_ff_vfs_archive *motion_ff, const char *mc_name, ow_mc_motion *out);
void ow_mc_sample(const ow_mc_motion *m, float frame_f, int loop, ow_mc_frame *out_pose);
void ow_mc_free(ow_mc_motion *m);

/* ---------------------------------------------------------------------------
 * .SPT Front-End Shell Script, .PCX Image & Mission Briefing Loader
 * --------------------------------------------------------------------------- */
typedef struct ow_spt_control {
    int32_t  id;
    char     kind[24];
    int32_t  x, y, w, h;
    char     text[128];
    int32_t  disabled;
    int32_t  invisible;
    int32_t  transparent;

    /* Retail .SPT layout, sprite state, hotspot, and focus-graph metadata */
    int32_t  has_hotspot_rect;
    int32_t  hx, hy, hw, hh;
    uint32_t hotspot_poly_count;
    int32_t  hpoly_x[OW_SPT_MAX_HOTSPOT_PTS];
    int32_t  hpoly_y[OW_SPT_MAX_HOTSPOT_PTS];

    int32_t  pic_idx[4];      /* normal, disabled, pressed, highlighted (#n or -1) */
    char     pic_file[128];   /* optional literal PCX path on PICTURE "..." */
    int32_t  sel_pic_idx[4];  /* TOGGLE SELECTED #n, ... */
    int32_t  focus_pic_idx;   /* FOCUS_PICTURE #n x y (-1 if absent) */
    int32_t  focus_x;
    int32_t  focus_y;

    int32_t  nav_above;
    int32_t  nav_below;
    int32_t  nav_left;
    int32_t  nav_right;
    int32_t  nav_next;
    int32_t  nav_prev;

    int32_t  group_id;
    uint8_t  text_rgb[3];
    int      has_text_rgb;
    char     text_file[128];

    char     anim_prefix[128];
    int32_t  anim_frames;
    int32_t  anim_fps;
} ow_spt_control;

typedef struct ow_spt_screen {
    char           db_path[128];
    char           background[128];
    uint32_t       controls_mask;
    uint32_t       image_count;
    char           image_files[OW_SPT_MAX_IMAGES][128];
    uint32_t       control_count;
    ow_spt_control controls[OW_SPT_MAX_CONTROLS];
} ow_spt_screen;

typedef struct ow_pcx_image {
    int32_t  width;
    int32_t  height;
    uint8_t *rgb24; /* width * height * 3 bytes (R, G, B) */
} ow_pcx_image;

int  ow_spt_parse(const char *text, size_t len, ow_spt_screen *out);
int  ow_spt_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_spt_screen *out);
int  ow_spt_control_hit_test(const ow_spt_control *ctrl, int32_t x, int32_t y);
int  ow_briefing_load_vfs(const ow_vfs *vfs, const char *mission_name,
                          char *out_buf, size_t out_cap);

int  ow_pcx_decode(const uint8_t *data, size_t size, ow_pcx_image *out);
void ow_pcx_free(ow_pcx_image *img);
int  ow_pcx_load_shell(const ow_vfs *vfs, const ow_ff_vfs_archive *screen_ff,
                       const char *spt_path, ow_pcx_image *out);

/* ---------------------------------------------------------------------------
 * Unit & Motion Archive Catalog (units.ff + motion.ff)
 * --------------------------------------------------------------------------- */
typedef struct ow_asset_archives {
    ow_ff_vfs_archive *units_ff;
    ow_ff_vfs_archive *motion_ff;
} ow_asset_archives;

int  ow_asset_archives_open(const ow_vfs *vfs, ow_asset_archives *out);
void ow_asset_archives_close(ow_asset_archives *arc);

#ifdef __cplusplus
}
#endif

#endif /* OW_FORMATS_H */
