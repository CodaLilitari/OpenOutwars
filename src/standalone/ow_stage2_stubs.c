/* OpenOutwars Stage 2 Wave 0: Feature-Gated Subsystem Stubs.
 *
 * ============================================================================
 * STAGE 2 WAVE 1 CMAKE PLUGIN CONTRACT (ZERO SHARED-FILE EDITS REQUIRED!)
 * ============================================================================
 * Each parallel Wave 1 worker drops in ONE `cmake/Stage2_<Worker>.cmake` file
 * that is auto-included (OPTIONAL) by root `CMakeLists.txt`,
 * `cmake/Module4Standalone.cmake`, and `cmake/Module4Wasm.cmake`:
 *
 *   - parity-combat        -> cmake/Stage2_Combat.cmake      (OW_STAGE2_HAVE_COMBAT=1)
 *   - parity-ai-campaign   -> cmake/Stage2_AiCampaign.cmake  (OW_STAGE2_HAVE_AI_CAMPAIGN=1)
 *   - parity-render-shell  -> cmake/Stage2_RenderShell.cmake (OW_STAGE2_HAVE_RENDER_SHELL=1)
 *   - parity-mp-dogfood    -> cmake/Stage2_MpDogfood.cmake   (OW_STAGE2_HAVE_MP_PROTO=1)
 *   - parity-assets-android-> cmake/Stage2_Assets.cmake      (OW_STAGE2_HAVE_ASSETS=1)
 *
 * Variables each `cmake/Stage2_*.cmake` may append to (using `list(APPEND ...)`):
 *   1. OW_STAGE2_VFS_SOURCES        : C11 sources added to `ow_vfs` (linked by both
 *                                     native standalone and Emscripten WASM; guard any
 *                                     native-only OS code with `#if !defined(__EMSCRIPTEN__)`).
 *   2. OW_STAGE2_VFS_LIBS           : Optional native-only libs linked into `ow_vfs`
 *                                     (only linked when `NOT EMSCRIPTEN`).
 *   3. OW_STAGE2_STANDALONE_SOURCES : C11/C++ sources added to `ow_standalone_core`.
 *   4. OW_STAGE2_WASM_SOURCES       : Emscripten-compatible C11 sources added to
 *                                     `openoutwars_wasm`.
 *   5. OW_STAGE2_WASM_EXPORTS       : Extra exported C symbol names (e.g. `_ow_wasm_foo`)
 *                                     appended to `-sEXPORTED_FUNCTIONS=...`.
 *   6. OW_STAGE2_WASM_LIBS          : Optional Emscripten-only link libraries/flags.
 *   7. OW_STAGE2_DEFS               : Compile definitions (e.g. `OW_STAGE2_HAVE_COMBAT=1`)
 *                                     applied PUBLIC to `ow_vfs`, `ow_standalone_core`,
 *                                     and PRIVATE to `openoutwars_wasm`.
 *   8. OW_STAGE2_EXTRA_LIBS         : Optional native libraries linked into
 *                                     `ow_standalone_core` (not linked into WASM).
 *   9. OW_STAGE2_TEST_SETUP         : CMake function/macro name(s) OR `.cmake` file path(s)
 *                                     invoked inside `Module4Standalone.cmake` after
 *                                     `ow_standalone_core` is defined (when `OW_ENABLE_TESTS`
 *                                     is ON) to register worker CTest suites!
 *
 * Example `cmake/Stage2_Combat.cmake`:
 *   list(APPEND OW_STAGE2_STANDALONE_SOURCES
 *       src/standalone/ow_weapons_table.c
 *       src/standalone/ow_combat.c
 *   )
 *   list(APPEND OW_STAGE2_WASM_SOURCES
 *       src/standalone/ow_weapons_table.c
 *       src/standalone/ow_combat.c
 *   )
 *   list(APPEND OW_STAGE2_DEFS OW_STAGE2_HAVE_COMBAT=1)
 *   function(ow_stage2_register_combat_tests)
 *       add_executable(test_combat_parity tests/phase4/test_combat_parity.c)
 *       target_link_libraries(test_combat_parity PRIVATE ow_standalone_core ow_warnings)
 *       add_test(NAME stage2_combat_parity COMMAND test_combat_parity)
 *   endfunction()
 *   list(APPEND OW_STAGE2_TEST_SETUP ow_stage2_register_combat_tests)
 * ============================================================================
 */

#include "standalone/ow_ai.h"
#include "standalone/ow_campaign.h"
#include "standalone/ow_combat.h"
#include "standalone/ow_net_proto.h"
#include "standalone/ow_render_scene.h"
#include "standalone/ow_shell.h"

#include <stdio.h>
#include <string.h>

/* Always-present symbol so ISO C11 -Wpedantic never sees an empty translation unit
 * even when all five OW_STAGE2_HAVE_* flags are enabled in Wave 2. */
uint32_t ow_stage2_compiled_features_mask(void);
uint32_t ow_stage2_compiled_features_mask(void)
{
    uint32_t mask = 0u;
#if defined(OW_STAGE2_HAVE_COMBAT) && OW_STAGE2_HAVE_COMBAT
    mask |= 1u << 0;
#endif
#if defined(OW_STAGE2_HAVE_AI_CAMPAIGN) && OW_STAGE2_HAVE_AI_CAMPAIGN
    mask |= 1u << 1;
#endif
#if defined(OW_STAGE2_HAVE_RENDER_SHELL) && OW_STAGE2_HAVE_RENDER_SHELL
    mask |= 1u << 2;
#endif
#if defined(OW_STAGE2_HAVE_MP_PROTO) && OW_STAGE2_HAVE_MP_PROTO
    mask |= 1u << 3;
#endif
#if defined(OW_STAGE2_HAVE_ASSETS) && OW_STAGE2_HAVE_ASSETS
    mask |= 1u << 4;
#endif
    return mask;
}

/* ===========================================================================
 * 1. Combat Stubs (!OW_STAGE2_HAVE_COMBAT)
 * =========================================================================== */
#if !defined(OW_STAGE2_HAVE_COMBAT) || !OW_STAGE2_HAVE_COMBAT

int32_t ow_combat_mount_weapon(int suit, int mount, int32_t index)
{
    (void)suit; (void)mount; (void)index;
    return -1;
}

const ow_weapon_spec *ow_weapon_get(int id)
{
    (void)id;
    return NULL;
}

const ow_suit_spec *ow_suit_get(int cls)
{
    (void)cls;
    return NULL;
}

int32_t ow_suit_model_id(int suit_cls, int gender)
{
    int g = gender ? 50 : 0;
    if (suit_cls <= 0) {
        return 100 + g;
    }
    return 100 * (suit_cls - 1) + 100 + g;
}

int ow_combat_init(ow_sim *sim)
{
    (void)sim;
    return 0;
}

void ow_combat_shutdown(ow_sim *sim)
{
    (void)sim;
}

void ow_combat_reset(ow_sim *sim)
{
    (void)sim;
}

int ow_combat_step(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim;
    (void)dt_ms;
    return 0; /* Stub: fall back to core body tick in ow_sim.c */
}

int ow_combat_step_exact(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim;
    (void)dt_ms;
    return 0;
}

int ow_combat_step_world_pre(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim;
    (void)dt_ms;
    return 0;
}

int ow_combat_step_players(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim;
    (void)dt_ms;
    return 0;
}

void ow_combat_apply_suit_loadout(ow_sim *sim, int player_slot, int suit_cls,
                                  int gender, const int32_t weapons_5[5])
{
    (void)weapons_5;
    if (sim == NULL || suit_cls < 0 || suit_cls > 4) return;
    if (player_slot == sim->local_player_slot) {
        sim->player.combat.suit_class = suit_cls;
        sim->player.combat.gender     = gender ? 1 : 0;
    }
    if (player_slot >= 0 && (uint32_t)player_slot < OW_SIM_MAX_PLAYERS) {
        sim->players[player_slot].combat.suit_class = suit_cls;
        sim->players[player_slot].combat.gender     = gender ? 1 : 0;
    }
}

int ow_combat_apply_player_hit(ow_sim *sim, int player_slot, int raw_dmg, int min_dmg,
                               int attacker_slot, float dir_x, float dir_y, float dir_z)
{
    (void)sim; (void)player_slot; (void)raw_dmg; (void)min_dmg;
    (void)attacker_slot; (void)dir_x; (void)dir_y; (void)dir_z;
    return 0;
}

void ow_combat_place_player(ow_sim *sim, int slot, const int32_t pos[3], const int16_t ang[3], int32_t armour)
{
    (void)sim; (void)slot; (void)pos; (void)ang; (void)armour;
}

void ow_combat_revive_player(ow_sim *sim, int slot, const int32_t weapons[5], const int32_t pos[3], const int16_t ang[3],
                             int32_t armour)
{
    (void)sim; (void)slot; (void)weapons; (void)pos; (void)ang; (void)armour;
}

void ow_combat_peer_died(ow_sim *sim, int slot)
{
    (void)sim; (void)slot;
}

int32_t ow_combat_rounds(const ow_sim *sim, int mount)
{
    return mount >= 0 && (uint32_t)mount < OW_SIM_MAX_WEAPON_SLOTS ? sim->player.combat.weapon_ammo[mount] : 0;
}

void ow_combat_peer_fires(ow_sim *sim, int slot, int mount, int32_t weapon, const int16_t at[2])
{
    (void)sim; (void)slot; (void)mount; (void)weapon; (void)at;
}

int ow_combat_fire_slot(ow_sim *sim, int player_slot, int slot_idx)
{
    (void)sim; (void)player_slot; (void)slot_idx;
    return 0;
}

int ow_combat_detonate_remote_mines(ow_sim *sim, int player_slot)
{
    (void)sim; (void)player_slot;
    return 0;
}

int ow_combat_launch(ow_sim *sim, const ow_combat_shot *shot)
{
    (void)sim; (void)shot;
    return -1;
}

int ow_combat_pickup_check(ow_sim *sim, int player_slot)
{
    (void)sim; (void)player_slot;
    return 0;
}

void ow_combat_mp_rules_step(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim; (void)dt_ms;
}

void ow_combat_respawn_player(ow_sim *sim, int player_slot)
{
    (void)sim; (void)player_slot;
}

void ow_combat_respawn_at(ow_sim *sim, int player_slot, const int32_t spawn_pos[3])
{
    (void)sim; (void)player_slot; (void)spawn_pos;
}

const ow_combat_state *ow_combat_get_state(const ow_sim *sim)
{
    (void)sim;
    return NULL;
}

int ow_combat_in_fire(const ow_sim *sim, const int32_t pos[3], int *owner_slot)
{
    (void)sim; (void)pos; (void)owner_slot;
    return 0;
}

int ow_combat_give_item(ow_sim *sim, int player_slot, int32_t item)
{
    (void)sim; (void)player_slot; (void)item;
    return 0;
}

void ow_combat_escort_loadout(int suit, const int32_t weapons[5], int32_t slots[3])
{
    (void)suit; (void)weapons;
    memset(slots, 0, 3u * sizeof slots[0]);
}

#endif /* !OW_STAGE2_HAVE_COMBAT */

/* ===========================================================================
 * 2. AI & Campaign Stubs (!OW_STAGE2_HAVE_AI_CAMPAIGN)
 * =========================================================================== */
#if !defined(OW_STAGE2_HAVE_AI_CAMPAIGN) || !OW_STAGE2_HAVE_AI_CAMPAIGN

ow_ray_hit ow_raycast_world(const ow_dpc_scene *dpc, const ow_ramps_world *ramps,
                            float ox, float oy, float oz,
                            float dx, float dy, float dz, float max_dist)
{
    ow_ray_hit h;
    (void)dpc; (void)ramps; (void)ox; (void)oy; (void)oz;
    (void)dx; (void)dy; (void)dz; (void)max_dist;
    memset(&h, 0, sizeof(h));
    h.entity_index = -1;
    return h;
}

ow_ray_hit ow_raycast_sim(const ow_sim *sim,
                          float ox, float oy, float oz,
                          float dx, float dy, float dz, float max_dist,
                          int ignore_unit, int ignore_player)
{
    ow_ray_hit h;
    (void)sim; (void)ox; (void)oy; (void)oz; (void)dx; (void)dy; (void)dz;
    (void)max_dist; (void)ignore_unit; (void)ignore_player;
    memset(&h, 0, sizeof(h));
    h.entity_index = -1;
    return h;
}

int ow_ai_has_los(const ow_sim *sim, const int32_t from_pos[3], const int32_t to_pos[3])
{
    (void)sim; (void)from_pos; (void)to_pos;
    return 1;
}

ow_unit_class_spec ow_unit_stats_get(uint16_t unit_type)
{
    ow_unit_class_spec s;
    memset(&s, 0, sizeof(s));
    s.type_id          = unit_type;
    s.name             = "unit";
    s.max_hp           = 50;
    s.armor            = 2;
    s.move_speed       = 420;
    s.radar_sig        = 150;
    s.sight_range      = 12000;
    s.primary_weapon   = 0;
    s.secondary_weapon = -1;
    return s;
}

void ow_ai_formation_offset(uint8_t formation, uint32_t member_idx,
                            float leader_yaw_deg, float out_offset[3])
{
    (void)formation; (void)member_idx; (void)leader_yaw_deg;
    if (out_offset != NULL) {
        out_offset[0] = 0.0f;
        out_offset[1] = 0.0f;
        out_offset[2] = 0.0f;
    }
}

int ow_ai_init(ow_sim *sim)
{
    (void)sim;
    return 0;
}

void ow_ai_shutdown(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_reset(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_load_actors(ow_sim *sim, uint32_t rng_at_load)
{
    (void)sim;
    (void)rng_at_load;
}

int ow_ai_actor_load_stats(const ow_sim *sim, uint32_t *begin, uint32_t *end, uint32_t *draws)
{
    (void)sim;
    (void)begin;
    (void)end;
    (void)draws;
    return -1;
}

int ow_ai_shot_contact(const ow_sim *sim, uint32_t ui, int spared, int32_t extra,
                       const int32_t start[3], const int32_t end[3], int32_t hit_pos[3])
{
    (void)sim;
    (void)ui;
    (void)spared;
    (void)extra;
    (void)start;
    (void)hit_pos;
    (void)end;
    return OW_AI_SQUAD_ONLY;
}

int ow_ai_blast(ow_sim *sim, uint32_t ui, int32_t blast[3], int32_t radius,
                ow_ai_blast_kind kind, const ow_ai_hit *hit)
{
    (void)sim; (void)ui; (void)blast; (void)radius; (void)kind; (void)hit;
    return 0;
}

void ow_ai_picture(ow_sim *sim, const ow_anim_view *view, ow_anim_clock *clock)
{
    (void)sim; (void)view; (void)clock;
}

void ow_ai_noises(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_wings(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_debris_step(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_impacts_show(const ow_sim *sim, ow_scene *scene)
{
    (void)sim; (void)scene;
}

void ow_ai_pieces_show(const ow_sim *sim, ow_scene *scene)
{
    (void)sim; (void)scene;
}

void ow_ai_break(ow_sim *sim, uint32_t node, const int32_t pos[3], int32_t up, int32_t life)
{
    (void)sim; (void)node; (void)pos; (void)up; (void)life;
}

ow_motion_pose *ow_ai_player_pose(ow_sim *sim)
{
    (void)sim;
    return NULL;
}

ow_motion_pose *ow_ai_pilot_pose(ow_sim *sim, int slot)
{
    (void)sim; (void)slot;
    return NULL;
}

int ow_ai_pilot_shown(const ow_sim *sim, int slot)
{
    (void)sim; (void)slot;
    return 0;
}

int ow_ai_pilot_turn(const ow_sim *sim, int k)
{
    (void)sim;
    return k;
}

const ow_col_joint *ow_ai_suit_joint(const ow_sim *sim, const ow_dpc_scene *model)
{
    (void)sim; (void)model;
    return NULL;
}

int ow_ai_member_count(const ow_sim *sim, uint32_t ui)
{
    (void)sim; (void)ui;
    return 0;
}

int ow_ai_out_of_sight(const ow_sim *sim, uint32_t ui)
{
    (void)sim; (void)ui;
    return 0;
}

int ow_ai_member_get(const ow_sim *sim, uint32_t ui, int member, ow_ai_member_view *out)
{
    (void)sim; (void)ui; (void)member; (void)out;
    return 0;
}

int ow_ai_kill(ow_sim *sim, uint32_t ui)
{
    (void)sim;
    (void)ui;
    return 0;
}

void ow_ai_activate(ow_sim *sim, uint32_t ui)
{
    (void)sim;
    (void)ui;
}

void ow_ai_join_player(ow_sim *sim, uint32_t ui)
{
    (void)sim;
    (void)ui;
}

int ow_ai_next_mate(const ow_sim *sim, int32_t *ui, int *member, ow_ai_member_view *out)
{
    (void)sim;
    (void)ui;
    (void)member;
    (void)out;
    return 0;
}

int ow_ai_is_mates(const ow_sim *sim, uint32_t ui)
{
    (void)sim; (void)ui;
    return 0;
}

int ow_ai_squad_command(ow_sim *sim, int32_t command)
{
    (void)sim; (void)command;
    return 0;
}

void ow_ai_lock_actors(const ow_sim *sim, int32_t side, ow_lock_actor *out, int32_t cap)
{
    (void)sim; (void)side;
    memset(out, 0, (size_t)cap * sizeof *out);
}

int32_t ow_ai_actor_unit(const ow_sim *sim, int32_t index)
{
    (void)sim; (void)index;
    return -1;
}

int32_t ow_ai_squad_wish(const ow_sim *sim, int *cease_fire)
{
    (void)sim;
    if (cease_fire != NULL) *cease_fire = 0;
    return OW_ORD_ESCORT;
}

int32_t ow_ai_actor_health(const ow_sim *sim, int32_t index, int32_t pos[3], int32_t *maximum)
{
    (void)sim; (void)index; (void)pos; (void)maximum;
    return 0;
}

int ow_ai_actor_pos(const ow_sim *sim, int32_t index, int32_t out[3])
{
    (void)sim; (void)index; (void)out;
    return 0;
}

int32_t ow_ai_player_actor(const ow_sim *sim, int slot)
{
    (void)sim; (void)slot;
    return 0;
}

int ow_ai_actor_player(const ow_sim *sim, int32_t index)
{
    (void)sim; (void)index;
    return -1;
}

void ow_ai_member_dies(ow_sim *sim, int32_t type, int32_t actor)
{
    (void)sim; (void)type; (void)actor;
}

void ow_ai_crowd_of_peers(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_sides_of_nobody(ow_sim *sim)
{
    (void)sim;
}

void ow_ai_spawn_impacts(ow_sim *sim, const int32_t pos[3], int count, int type)
{
    (void)sim;
    (void)pos;
    (void)count;
    (void)type;
}

void ow_ai_reset_target_scan(ow_sim *sim, uint32_t ui)
{
    (void)sim;
    (void)ui;
}

void ow_ai_touched(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit)
{
    (void)sim; (void)ui; (void)member; (void)hit;
}

void ow_ai_carry(ow_sim *sim, uint32_t ui, int member, const int32_t pos[3])
{
    (void)sim; (void)ui; (void)member; (void)pos;
}

void ow_ai_hurt(ow_sim *sim, uint32_t ui, int member, const ow_ai_hit *hit)
{
    (void)member;
    ow_sim_damage_unit(sim, ui, hit->damage);
}

int ow_ai_squad_arrived(const ow_sim *sim, uint32_t ui, const int32_t nav[3],
                        int32_t radius, int *handled)
{
    (void)sim;
    (void)ui;
    (void)nav;
    (void)radius;
    if (handled != NULL)
        *handled = 0;
    return 0;
}

int ow_ai_step(ow_sim *sim, uint32_t dt_ms)
{
    (void)sim;
    (void)dt_ms;
    return 0; /* Stub: fall back to legacy Phase 4 AI step */
}

int ow_cmp_parse(const uint8_t *data, size_t size, ow_cmp_campaign *out)
{
    (void)data; (void)size;
    if (out != NULL) memset(out, 0, sizeof(*out));
    return -1;
}

int ow_cmp_load_vfs(const ow_vfs *vfs, const char *rel_path, ow_cmp_campaign *out)
{
    (void)vfs; (void)rel_path;
    if (out != NULL) memset(out, 0, sizeof(*out));
    return -1;
}

const ow_cmp_record *ow_cmp_find(const ow_cmp_campaign *cmp, const char *mission_name,
                                 uint32_t *out_index)
{
    (void)cmp; (void)mission_name;
    if (out_index != NULL) *out_index = 0u;
    return NULL;
}

void ow_campaign_save_defaults(ow_campaign_save *save, const char *profile_name)
{
    if (save == NULL) return;
    memset(save, 0, sizeof(*save));
    snprintf(save->profile_name, sizeof(save->profile_name), "%s",
             (profile_name != NULL && profile_name[0] != '\0') ? profile_name : "Pilot");
    save->suit_class    = 1;
    save->squadmates[0] = -1;
    save->squadmates[1] = -1;
    save->squadmates[2] = -1;
    save->difficulty    = 1;
}

int ow_campaign_save_load(const char *path, ow_campaign_save *out_save)
{
    (void)path;
    if (out_save != NULL) ow_campaign_save_defaults(out_save, "Pilot");
    return -1;
}

int ow_campaign_save_write(const char *path, const ow_campaign_save *save)
{
    (void)path; (void)save;
    return -1;
}

int ow_campaign_default_save_path(const char *profile_name, char *out_path, size_t out_cap)
{
    (void)profile_name;
    if (out_path != NULL && out_cap > 0u) out_path[0] = '\0';
    return -1;
}

int ow_campaign_advance_on_victory(ow_campaign_save *save, const ow_cmp_campaign *cmp,
                                   uint32_t mission_idx, int32_t score)
{
    (void)save; (void)cmp; (void)mission_idx; (void)score;
    return -1;
}

int ow_campaign_load_briefing(const ow_vfs *vfs, const char *mis_stem, int kind,
                              char *buf, size_t cap)
{
    if (kind == OW_BRIEF_MISSION && vfs != NULL && mis_stem != NULL) {
        return ow_briefing_load_vfs(vfs, mis_stem, buf, cap);
    }
    if (buf != NULL && cap > 0u) buf[0] = '\0';
    return -1;
}

#endif /* !OW_STAGE2_HAVE_AI_CAMPAIGN */

/* ===========================================================================
 * 3. Render Scene, Audio Bridge, Shell & HUD Stubs (!OW_STAGE2_HAVE_RENDER_SHELL)
 * =========================================================================== */
#if !defined(OW_STAGE2_HAVE_RENDER_SHELL) || !OW_STAGE2_HAVE_RENDER_SHELL

int ow_skeleton_parse_dpc(const uint8_t *dpc_data, size_t dpc_size,
                          const ow_tpc_bank *tpc_opt, ow_dpc_skeleton *out_skel)
{
    (void)dpc_data; (void)dpc_size; (void)tpc_opt;
    if (out_skel != NULL) memset(out_skel, 0, sizeof(*out_skel));
    return -1;
}

int ow_skeleton_load_ff(const ow_ff_vfs_archive *units_ff, const char *dpc_name,
                        ow_dpc_skeleton *out_skel)
{
    (void)units_ff; (void)dpc_name;
    if (out_skel != NULL) memset(out_skel, 0, sizeof(*out_skel));
    return -1;
}

void ow_skeleton_free(ow_dpc_skeleton *skel)
{
    if (skel != NULL) memset(skel, 0, sizeof(*skel));
}

void ow_skeleton_eval_mc(const ow_dpc_skeleton *skel, const ow_mc_motion *clip,
                         float time_s, int loop,
                         float out_bone_mats[OW_SKEL_MAX_BONES][16])
{
    uint32_t b;
    (void)skel; (void)clip; (void)time_s; (void)loop;
    if (out_bone_mats == NULL) return;
    for (b = 0u; b < OW_SKEL_MAX_BONES; b++) {
        memset(out_bone_mats[b], 0, 16u * sizeof(float));
        out_bone_mats[b][0]  = 1.0f;
        out_bone_mats[b][5]  = 1.0f;
        out_bone_mats[b][10] = 1.0f;
        out_bone_mats[b][15] = 1.0f;
    }
}

const float *ow_skeleton_node_matrix(const ow_dpc_skeleton *skel, uint32_t node,
                                     float bone_mats[OW_SKEL_MAX_BONES][16])
{
    (void)skel; (void)node; (void)bone_mats;
    return NULL;
}

int ow_render_scene_init(ow_render_scene **out_scene, const ow_vfs *vfs,
                         const ow_asset_archives *archives)
{
    (void)vfs; (void)archives;
    if (out_scene != NULL) *out_scene = NULL;
    return 0;
}

void ow_render_scene_shutdown(ow_render_scene *scene)
{
    (void)scene;
}

int ow_render_scene_load_mission(ow_render_scene *scene, const ow_sim *sim,
                                 const ow_vfs *vfs, const ow_asset_archives *archives,
                                 ow_renderer *ren)
{
    (void)scene; (void)sim; (void)vfs; (void)archives; (void)ren;
    return 0;
}

int ow_render_scene_draw_picture(ow_render_scene *scene, struct ow_classic *picture, ow_sim *sim,
                                 ow_renderer *ren, const ow_camera *cam)
{
    (void)scene; (void)picture; (void)sim; (void)ren; (void)cam;
    return 0;
}

int ow_render_scene_draw_hard(ow_render_scene *scene, struct ow_classic *picture, ow_sim *sim,
                              ow_renderer *ren, float fog_end, int down, int rows)
{
    (void)scene; (void)picture; (void)sim; (void)ren; (void)fog_end; (void)down; (void)rows;
    return 0;
}

int ow_render_scene_draw_frame(ow_render_scene *scene, const ow_sim *sim,
                               ow_renderer *ren, const ow_camera *cam,
                               uint32_t dt_ms)
{
    (void)scene; (void)sim; (void)ren; (void)cam; (void)dt_ms;
    return 0; /* Stub: fall back to Phase 4 marker renderer */
}

void ow_render_scene_set_detail_level(ow_render_scene *scene, uint32_t detail_level)
{
    (void)scene; (void)detail_level;
}

void ow_render_scene_set_visual_mode(ow_render_scene *scene, int32_t visual_mode)
{
    (void)scene; (void)visual_mode;
}

void ow_render_scene_set_atmosphere(ow_render_scene *scene, const ow_p3_atmosphere *atmo)
{
    (void)scene; (void)atmo;
}

int ow_render_scene_get_last_stats(const ow_render_scene *scene, ow_dpc_eval_stats *out_stats)
{
    (void)scene;
    if (out_stats != NULL) {
        memset(out_stats, 0, sizeof(*out_stats));
    }
    return 0;
}

int ow_audio_bridge_init(ow_audio_bridge **out_bridge)
{
    if (out_bridge != NULL) *out_bridge = NULL;
    return 0;
}

void ow_audio_bridge_shutdown(ow_audio_bridge *bridge)
{
    (void)bridge;
}

int ow_audio_bridge_on_mission_load(ow_audio_bridge *bridge, const ow_sim *sim,
                                    struct ow_audio_ctx *audio)
{
    (void)bridge; (void)sim; (void)audio;
    return 0;
}

void ow_audio_bridge_quiet(ow_audio_bridge *bridge, struct ow_audio_ctx *audio)
{
    (void)bridge;
    (void)audio;
}

void ow_audio_bridge_menu(ow_audio_bridge *bridge, ow_sim *sim, struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    (void)bridge;
    (void)sim;
    (void)audio;
    (void)dt_ms;
}

int ow_audio_bridge_sync(ow_audio_bridge *bridge, ow_sim *sim,
                         struct ow_audio_ctx *audio, uint32_t dt_ms)
{
    (void)bridge; (void)sim; (void)audio; (void)dt_ms;
    return 0; /* Stub: fall back to Phase 4 audio listener sync */
}

int ow_audio_bridge_drain_web_events_json(ow_audio_bridge *bridge, ow_sim *sim,
                                          char *out_buf, size_t out_cap)
{
    (void)bridge; (void)sim;
    if (out_buf == NULL || out_cap < 3u) return -1;
    out_buf[0] = '[';
    out_buf[1] = ']';
    out_buf[2] = '\0';
    return 2;
}

int ow_shell_init(ow_shell **out_shell, struct ow_game *game)
{
    (void)game;
    if (out_shell != NULL) *out_shell = NULL;
    return 0;
}

void ow_shell_shutdown(ow_shell *shell)
{
    (void)shell;
}

int ow_shell_is_active(const ow_shell *shell)
{
    (void)shell;
    return 0;
}

ow_shell_screen ow_shell_get_screen(const ow_shell *shell)
{
    (void)shell;
    return OW_SHELL_IN_GAME;
}

int ow_shell_get_presentation(const ow_shell *shell, ow_shell_presentation *out)
{
    (void)shell;
    if (out) memset(out, 0, sizeof *out);
    return 0;
}

void ow_shell_sync_audio(ow_shell *shell, struct ow_audio_ctx *audio)
{
    (void)shell;
    (void)audio;
}

int ow_shell_music(const ow_shell *shell)
{
    (void)shell;
    return OW_MUSIC_NOT_YET;
}

int ow_shell_set_save_directory(ow_shell *shell, const char *directory)
{
    (void)shell; (void)directory;
    return -1;
}

void ow_shell_set_screen(ow_shell *shell, ow_shell_screen screen)
{
    (void)shell; (void)screen;
}

int ow_shell_handle_event(ow_shell *shell, struct ow_game *game,
                          const ow_shell_event *ev)
{
    (void)shell; (void)game; (void)ev;
    return 0;
}

int ow_shell_step(ow_shell *shell, struct ow_game *game, uint32_t dt_ms)
{
    (void)shell; (void)game; (void)dt_ms;
    return 0;
}

int ow_shell_render(ow_shell *shell, struct ow_game *game,
                    ow_renderer *ren, int fb_w, int fb_h)
{
    (void)shell; (void)game; (void)ren; (void)fb_w; (void)fb_h;
    return 0;
}

void ow_shell_push_chat(ow_shell *shell, const char *sender,
                        const char *text, int is_system)
{
    (void)shell; (void)sender; (void)text; (void)is_system;
}

uint32_t ow_shell_get_chat(const ow_shell *shell, ow_shell_chat_line *out_lines,
                           uint32_t max_lines)
{
    (void)shell; (void)out_lines; (void)max_lines;
    return 0u;
}

int ow_shell_serialize_state_json(const ow_shell *shell, char *out_buf, size_t out_cap)
{
    int n;
    (void)shell;
    if (out_buf == NULL || out_cap < 32u) return -1;
    n = snprintf(out_buf, out_cap, "{\"active\":false,\"screen\":\"in_game\"}");
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

int ow_hud_init(ow_hud **out_hud, const ow_vfs *vfs)
{
    (void)vfs;
    if (out_hud != NULL) *out_hud = NULL;
    return 0;
}

void ow_hud_shutdown(ow_hud *hud)
{
    (void)hud;
}

void ow_hud_set_style(ow_hud *hud, int32_t hud_style)
{
    (void)hud; (void)hud_style;
}

int32_t ow_hud_get_style(const ow_hud *hud)
{
    (void)hud;
    return OW_HUD_STYLE_AUTO;
}

void ow_hud_set_visual_mode(ow_hud *hud, int32_t visual_mode)
{
    (void)hud; (void)visual_mode;
}

int32_t ow_hud_effective_style(const ow_hud *hud)
{
    (void)hud;
    return OW_HUD_STYLE_CLASSIC;
}

void ow_hud_set_res_strings(ow_hud *hud, const ow_pe_string_table *tbl)
{
    (void)hud; (void)tbl;
}

void ow_hud_set_camera(ow_hud *hud, const struct ow_camera *cam)
{
    (void)hud; (void)cam;
}

const uint16_t *ow_hud_software(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                                const struct ow_classic *software, int hidden)
{
    (void)hud; (void)sim; (void)shell; (void)software; (void)hidden;
    return NULL;
}

int ow_hud_render(ow_hud *hud, const ow_sim *sim, const ow_shell *shell,
                  ow_renderer *ren, int fb_w, int fb_h)
{
    (void)hud; (void)sim; (void)shell; (void)ren; (void)fb_w; (void)fb_h;
    return 0; /* Stub: fall back to Phase 4 bar HUD */
}

#endif /* !OW_STAGE2_HAVE_RENDER_SHELL */

/* ===========================================================================
 * 4. OWP2 Multiplayer Protocol, Session & Lobby Stubs (!OW_STAGE2_HAVE_MP_PROTO)
 * =========================================================================== */
#if !defined(OW_STAGE2_HAVE_MP_PROTO) || !OW_STAGE2_HAVE_MP_PROTO

int ow_net_proto_peek_header(const uint8_t *buf, size_t len, ow_net_hdr *out_hdr)
{
    (void)buf; (void)len;
    if (out_hdr != NULL) memset(out_hdr, 0, sizeof(*out_hdr));
    return -1;
}

int ow_net_proto_pack_hello(const ow_msg_hello *msg, uint32_t seq,
                            uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_hello(const uint8_t *buf, size_t len,
                              ow_msg_hello *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_welcome(const ow_msg_welcome *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_welcome(const uint8_t *buf, size_t len,
                                ow_msg_welcome *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_loadout(const ow_msg_loadout *msg, uint32_t seq,
                              uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_loadout(const uint8_t *buf, size_t len,
                                ow_msg_loadout *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_input(const ow_msg_client_input *msg,
                            uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_input(const uint8_t *buf, size_t len,
                              ow_msg_client_input *out)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    return -1;
}

int ow_net_proto_pack_snapshot(const ow_msg_world_snapshot *msg, uint32_t seq,
                               uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_snapshot(const uint8_t *buf, size_t len,
                                 ow_msg_world_snapshot *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_damage(const ow_msg_damage_event *msg, uint32_t seq,
                             uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_damage(const uint8_t *buf, size_t len,
                               ow_msg_damage_event *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_kill(const ow_msg_kill_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_kill(const uint8_t *buf, size_t len,
                             ow_msg_kill_event *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_flag(const ow_msg_flag_event *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_flag(const uint8_t *buf, size_t len,
                             ow_msg_flag_event *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

int ow_net_proto_pack_chat(const ow_msg_chat *msg, uint32_t seq,
                           uint8_t *out, size_t cap, size_t *out_len)
{
    (void)msg; (void)seq; (void)out; (void)cap;
    if (out_len != NULL) *out_len = 0u;
    return -1;
}

int ow_net_proto_unpack_chat(const uint8_t *buf, size_t len,
                             ow_msg_chat *out, uint32_t *out_seq)
{
    (void)buf; (void)len;
    if (out != NULL) memset(out, 0, sizeof(*out));
    if (out_seq != NULL) *out_seq = 0u;
    return -1;
}

void ow_net_session_config_defaults(ow_net_session_config *cfg)
{
    if (cfg == NULL) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->backend     = "webrtc";
    cfg->callsign    = "Pilot";
    cfg->max_players = OW_NET_MAX_PEERS;
    cfg->seed        = 1u;
}

int ow_net_session_create(ow_net_session **out_sess)
{
    if (out_sess != NULL) *out_sess = NULL;
    return 0;
}

void ow_net_session_destroy(ow_net_session *sess)
{
    (void)sess;
}

int ow_net_session_host(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    (void)sess; (void)sim; (void)cfg;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_join(ow_net_session *sess, ow_sim *sim,
                        const ow_net_session_config *cfg)
{
    (void)sess; (void)sim; (void)cfg;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_net_session_step(ow_net_session *sess, ow_sim *sim, uint32_t dt_ms)
{
    (void)sess; (void)sim; (void)dt_ms;
    return 0;
}

int ow_net_session_send_chat(ow_net_session *sess, const char *text)
{
    (void)sess; (void)text;
    return OW_NET_ERR_UNSUPPORTED;
}

void ow_net_session_disconnect(ow_net_session *sess)
{
    (void)sess;
}

ow_net_session_role ow_net_session_get_role(const ow_net_session *sess)
{
    (void)sess;
    return OW_NET_ROLE_OFFLINE;
}

int ow_net_session_is_connected(const ow_net_session *sess)
{
    (void)sess;
    return 0;
}

int ow_net_session_local_slot(const ow_net_session *sess)
{
    (void)sess;
    return 0;
}

int ow_net_session_get_signal_url(const ow_net_session *sess,
                                  char *out_buf, size_t out_cap)
{
    (void)sess;
    if (out_buf != NULL && out_cap > 0u) out_buf[0] = '\0';
    return -1;
}

int ow_net_session_serialize_status_json(const ow_net_session *sess,
                                         char *out_buf, size_t out_cap)
{
    int n;
    (void)sess;
    if (out_buf == NULL || out_cap < 32u) return -1;
    n = snprintf(out_buf, out_cap, "{\"role\":\"offline\",\"connected\":false,\"slot\":0}");
    return (n < 0 || (size_t)n >= out_cap) ? -1 : n;
}

int ow_lobby_list_games(const char *lobby_url, const char *room_opt,
                        ow_lobby_game_info *out_games, uint32_t max_games,
                        uint32_t *out_count)
{
    (void)lobby_url; (void)room_opt; (void)out_games; (void)max_games;
    if (out_count != NULL) *out_count = 0u;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_create_game(const char *lobby_url, const ow_lobby_create_req *req,
                         ow_lobby_created_game *out_created)
{
    (void)lobby_url; (void)req;
    if (out_created != NULL) memset(out_created, 0, sizeof(*out_created));
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_heartbeat_game(const char *lobby_url, const char *game_id,
                            const char *host_token, uint32_t cur_players)
{
    (void)lobby_url; (void)game_id; (void)host_token; (void)cur_players;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_close_game(const char *lobby_url, const char *game_id,
                        const char *host_token)
{
    (void)lobby_url; (void)game_id; (void)host_token;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_list_missions(const char *lobby_url,
                           ow_lobby_mission_info *out_missions, uint32_t max_missions,
                           uint32_t *out_count)
{
    (void)lobby_url; (void)out_missions; (void)max_missions;
    if (out_count != NULL) *out_count = 0u;
    return OW_NET_ERR_UNSUPPORTED;
}

int ow_lobby_download_mission(const char *lobby_url, const char *mission_name,
                              const char *dest_dir, char *out_saved_path, size_t out_cap)
{
    (void)lobby_url; (void)mission_name; (void)dest_dir;
    if (out_saved_path != NULL && out_cap > 0u) out_saved_path[0] = '\0';
    return OW_NET_ERR_UNSUPPORTED;
}

#endif /* !OW_STAGE2_HAVE_MP_PROTO */
