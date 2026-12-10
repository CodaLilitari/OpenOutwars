; Assembly thunks between the game's __watcall register contract and the
; __watcall C replacements. Watcom's own convention already matches the
; game's (args EAX, EDX, EBX, ECX; return EAX), so a thunk only has to
; preserve the extra registers the original function saved but __watcall
; treats as caller-saved (ECX, EDX). Assemble with wasm -3 -mf.

        .386
        .model flat

        extern ow_cd_find_win32 : proc    ; __watcall: EAX = label (name pinned by pragma aux)
        extern ow_angles_win32 : proc     ; __watcall: EAX = angles, EDX = out
        extern ow_mul_vec_win32 : proc    ; EAX = matrix, EDX = vector, EBX = out
        extern ow_mul_vec_t_win32 : proc
        extern ow_mul_vec_i16_win32 : proc
        extern ow_normalize_win32 : proc  ; EAX = in vector, EDX = out vector
        extern ow_distance_win32 : proc   ; EAX/EDX = vectors, returns EAX
        extern ow_atan2_win32 : proc      ; EAX = y, EDX = x, returns EAX
        extern ow_premul_win32 : proc     ; EAX = matrix, EDX = out (global from proxy)
        extern ow_xform_f_win32 : proc    ; EAX = in i32 vec, EDX = out float vec
        extern ow_xform_f_off_win32 : proc
        extern ow_xform_f16_win32 : proc  ; EAX = in i16 vec, EDX = out float vec
        extern ow_project_win32 : proc    ; EAX = vertex struct (in place)
        extern ow_wrap3_i32_win32 : proc  ; EAX = i32 angles[3]
        extern ow_wrap3_i16_win32 : proc  ; EAX = i16 angles[3]
        extern ow_wrap_i32_win32 : proc   ; EAX = i32 angle*
        extern ow_wrap_i16_win32 : proc   ; EAX = i16 angle*
        extern ow_blend_win32 : proc      ; EAX cur, EDX target, EBX out, stack float
        extern ow_channel_win32 : proc    ; EAX slot, EDX record, EBX time, ECX loop
        extern ow_root_win32 : proc       ; EAX motion, EDX out, EBX time, ECX period
        extern ow_ff_init_win32 : proc    ; EAX archive*
        extern ow_ff_open_entry_win32 : proc ; EAX archive*, EDX name
        extern ow_ff_read_win32 : proc    ; EAX archive*, EDX slot, EBX dst, ECX size
        extern ow_ff_seek_win32 : proc    ; EDX slot, EBX offset, ECX whence
        extern ow_ff_close_win32 : proc   ; EAX archive*
        extern ow_ff_close_entry_win32 : proc ; EDX slot
        extern ow_ff_get_ptr_win32 : proc ; EAX arc, EDX slot, EBX off, ECX size
        extern ow_ff_release_ptr_win32 : proc ; same as get_ptr
        extern ow_ff_tell_win32 : proc    ; EDX slot
        extern ow_path_join_win32 : proc  ; EAX dst, EDX size, EBX dir, ECX name
        extern ow_ff_open_win32 : proc    ; EAX arc, EDX path, EBX max slots
        extern ow_ff_set_current_win32 : proc ; EAX arc
        extern ow_ff_open_shell_win32 : proc ; EAX path, EDX max slots
        extern ow_ff_close_shell_win32 : proc ; no args
        extern ow_spt_keyword_win32 : proc ; EAX token, returns id in EAX
        extern ow_control_ctor_win32 : proc ; EAX record
        extern ow_label_ctor_win32 : proc   ; EAX record
        extern ow_spt_read_token_win32 : proc ; EAX FILE*, EDX token buffer
        extern ow_atoi_win32 : proc       ; EAX string, returns EAX
        extern ow_strcmp_win32 : proc     ; EAX a, EDX b
        extern ow_strrchr_win32 : proc    ; EAX s, DL ch (in EDX)
        extern ow_strncpy_win32 : proc    ; EAX dst, EDX src, EBX n
        extern ow_tpc_load_win32 : proc   ; EAX .tpc data, EDX append flag
        extern ow_file_read_into_win32 : proc ; EAX buf, EDX path, EBX/ECX/stack flags
        extern ow_world_load_ramps_win32 : proc ; EAX world, EDX .GPC, EBX .RPC
        extern ow_hf_point_win32 : proc
        extern ow_cell_ray_win32 : proc
        extern ow_motion_load_system_win32 : proc
        extern ow_skeleton_add_node_win32 : proc
        extern ow_skeleton_clear_win32 : proc
        extern ow_actor_set_skeleton_win32 : proc
        extern ow_motion_read_named_win32 : proc
        extern ow_motion_load_win32 : proc
        extern ow_motion_start_win32 : proc
        extern ow_motion_set_start_win32 : proc
        extern ow_motion_advance_win32 : proc
        extern ow_motion_apply_win32 : proc
        extern ow_motion_ended_win32 : proc
        extern ow_motion_ended_or_looping_win32 : proc
        extern ow_motion_pool_reset_win32 : proc
        extern ow_motion_read_file_win32 : proc
        extern ow_approach_win32 : proc
        extern ow_approach_diff_win32 : proc
        extern ow_rand_win32 : proc
        extern ow_srand_win32 : proc
        extern ow_depth_quantize_win32 : proc
        extern ow_colour_lerp_win32 : proc
        extern ow_textures_clear_win32 : proc
        extern ow_texture_bind_win32 : proc
        extern ow_player_set_field_win32 : proc
        extern ow_mission_end_queue_win32 : proc
        extern ow_mission_end_queue_clear_win32 : proc
        extern ow_skeleton_bind_win32 : proc
        extern ow_skeleton_table_for_win32 : proc
        extern ow_skeleton_bind_b_win32 : proc
        extern ow_blow_tower_win32 : proc
        extern ow_destroy_all_win32 : proc
        extern ow_raycast_win32 : proc
        extern ow_unit_create_win32 : proc   ; EAX node, EDX point, EBX shift, ECX out1, stack out2
        extern ow_group_at_win32 : proc   ; EAX world, EDX point
        extern ow_ground_at_win32 : proc  ; EAX world, EDX query
        extern ow_file_open_win32 : proc  ; EAX path, EDX size-out, EBX/ECX/stack flags
        extern ow_walk_named_win32 : proc ; EAX root, EDX shift, EBX callback
        extern ow_dpc_fixup_win32 : proc  ; EAX node, EDX file base, EBX texture slot
        extern ow_mesh_relocate_win32 : proc ; EAX mesh, EDX slot
        extern ow_model_setup_win32 : proc ; EAX .dpc data, EDX texture slot
        extern ow_set_shift_win32 : proc  ; EAX shift
        extern ow_env_setup_win32 : proc  ; EAX arg (threshold-compared)
        extern ow_env_cb_win32 : proc     ; EAX id, EDX node, EBX pos, ECX group
        extern ow_part_alloc_win32 : proc
        extern ow_object_create_win32 : proc
        extern ow_ctf_flag_create_win32 : proc
        extern ow_cyball_create_win32 : proc ; returns part in EAX
        extern ow_part_init_win32 : proc  ; EAX part
        extern ow_part_link_win32 : proc  ; EAX part
        extern ow_part_setnode_win32 : proc ; EAX part, EDX node addr
        extern ow_part_fieldc_win32 : proc ; EAX part, EDX byte
        extern ow_part_register_win32 : proc ; EAX part
        extern ow_part_table_add_win32 : proc ; EAX node
        extern ow_mission_read_win32 : proc ; EAX name, DL is-net
        extern ow_mission_alloc_win32 : proc
        extern ow_mission_free_win32 : proc
        extern ow_mission_world_win32 : proc ; EAX arg
        extern ow_path_gpc_win32 : proc   ; EAX name -> EAX buffer
        extern ow_path_rpc_win32 : proc
        extern ow_path_wf_win32 : proc
        extern ow_path_bfg_win32 : proc
        extern ow_path_dbfg_win32 : proc
        extern ow_path_fbfg_win32 : proc
        extern ow_mission_load_win32 : proc ; EAX squad, EDX suit, EBX weapons, ECX climate outs
        extern ow_entities_win32 : proc
        extern ow_orders_win32 : proc     ; EAX unit index, EDX file ptr -> EAX consumed
        extern ow_mission_start_win32 : proc ; EAX setup struct
        extern ow_trigger_match_win32 : proc ; EAX trig, EDX event -> EAX
        extern ow_trigger_fire_win32 : proc  ; EAX trigger index
        extern ow_action_run_win32 : proc    ; EAX action index
        extern ow_triggers_update_win32 : proc
        extern ow_unit_release_link_win32 : proc
        extern ow_unit_spawn_pos_win32 : proc
        extern ow_unit_activate_win32 : proc
        extern ow_unit_kill_win32 : proc
        extern ow_unit_give_item_win32 : proc
        extern ow_player_give_item_win32 : proc
        extern ow_units_load_win32 : proc
        extern ow_fog_set_enabled_win32 : proc
        extern ow_fog_set_colour_win32 : proc
        extern ow_fog_get_colour_win32 : proc
        extern ow_fog_get_colour_dword_win32 : proc
        extern ow_fog_set_range_win32 : proc
        extern ow_fog_set_factors_win32 : proc
        extern ow_settings_load_win32 : proc
        extern ow_pickup_create_win32 : proc
        extern ow_countdown_display_win32 : proc
        extern ow_mission_reset_state_win32 : proc
        extern ow_settings_save_win32 : proc
        extern ow_detail_level_0_win32 : proc
        extern ow_detail_level_1_win32 : proc
        extern ow_detail_level_2_win32 : proc
        extern ow_unit_get_win32 : proc
        extern ow_orders_on_trigger_win32 : proc
        extern ow_unit_set_invulnerable_win32 : proc
        extern ow_unit_set_unarmed_win32 : proc
        extern ow_unit_set_wounded_win32 : proc
        extern ow_unit_join_player_win32 : proc

_TEXT   segment dword public use32 'CODE'

        public ow_hook_cd_find_
ow_hook_cd_find_ proc near
        push    ecx             ; the original saved ECX and EDX too;
        push    edx             ; __watcall does not, so preserve them here
        call    ow_cd_find_win32
        pop     edx
        pop     ecx
        ret
ow_hook_cd_find_ endp

        public ow_hook_angles_
ow_hook_angles_ proc near
        push    ecx             ; the original also saved ECX; EBX/ESI/EDI/EBP
        call    ow_angles_win32 ; are __watcall callee-saved, EDX carries arg 2
        pop     ecx
        ret
ow_hook_angles_ endp

        public ow_hook_mul_vec_
ow_hook_mul_vec_ proc near
        push    ecx
        call    ow_mul_vec_win32
        pop     ecx
        ret
ow_hook_mul_vec_ endp

        public ow_hook_mul_vec_t_
ow_hook_mul_vec_t_ proc near
        push    ecx
        call    ow_mul_vec_t_win32
        pop     ecx
        ret
ow_hook_mul_vec_t_ endp

        public ow_hook_mul_vec_i16_
ow_hook_mul_vec_i16_ proc near
        push    ecx
        call    ow_mul_vec_i16_win32
        pop     ecx
        ret
ow_hook_mul_vec_i16_ endp

        public ow_hook_normalize_
ow_hook_normalize_ proc near
        push    ecx
        call    ow_normalize_win32
        pop     ecx
        ret
ow_hook_normalize_ endp

        public ow_hook_distance_
ow_hook_distance_ proc near
        push    ecx
        call    ow_distance_win32
        pop     ecx
        ret
ow_hook_distance_ endp

        public ow_hook_atan2_
ow_hook_atan2_ proc near
        push    ecx
        call    ow_atan2_win32
        pop     ecx
        ret
ow_hook_atan2_ endp

        public ow_hook_premul_
ow_hook_premul_ proc near
        push    ecx
        call    ow_premul_win32
        pop     ecx
        ret
ow_hook_premul_ endp

        public ow_hook_xform_f_
ow_hook_xform_f_ proc near
        call    ow_xform_f_win32
        ret
ow_hook_xform_f_ endp

        public ow_hook_xform_f_off_
ow_hook_xform_f_off_ proc near
        call    ow_xform_f_off_win32
        ret
ow_hook_xform_f_off_ endp

        public ow_hook_xform_f16_
ow_hook_xform_f16_ proc near
        call    ow_xform_f16_win32
        ret
ow_hook_xform_f16_ endp

        public ow_hook_project_
ow_hook_project_ proc near
        call    ow_project_win32
        ret
ow_hook_project_ endp

        public ow_hook_wrap3_i32_
ow_hook_wrap3_i32_ proc near
        push    ecx
        push    edx
        call    ow_wrap3_i32_win32
        pop     edx
        pop     ecx
        ret
ow_hook_wrap3_i32_ endp

        public ow_hook_wrap3_i16_
ow_hook_wrap3_i16_ proc near
        push    edx
        call    ow_wrap3_i16_win32
        pop     edx
        ret
ow_hook_wrap3_i16_ endp

        public ow_hook_wrap_i32_
ow_hook_wrap_i32_ proc near
        push    edx
        call    ow_wrap_i32_win32
        pop     edx
        ret
ow_hook_wrap_i32_ endp

        public ow_hook_wrap_i16_
ow_hook_wrap_i16_ proc near
        push    edx
        call    ow_wrap_i16_win32
        pop     edx
        ret
ow_hook_wrap_i16_ endp

        public ow_hook_blend_
ow_hook_blend_ proc near
        push    ecx
        mov     ecx, dword ptr [esp + 8]  ; float factor bits -> 4th register arg
        call    ow_blend_win32
        pop     ecx
        ret     4               ; the original pops its float argument
ow_hook_blend_ endp

        public ow_hook_channel_
ow_hook_channel_ proc near
        call    ow_channel_win32
        ret
ow_hook_channel_ endp

        public ow_hook_root_
ow_hook_root_ proc near
        call    ow_root_win32
        ret
ow_hook_root_ endp

        public ow_hook_ff_init_
ow_hook_ff_init_ proc near
        push    eax             ; original writes memory only; keep every
        push    ecx             ; register callers could be relying on
        push    edx
        mov     eax, dword ptr [esp + 8]  ; the saved EAX (archive*)
        call    ow_ff_init_win32
        pop     edx
        pop     ecx
        pop     eax
        ret
ow_hook_ff_init_ endp

        public ow_hook_ff_open_entry_
ow_hook_ff_open_entry_ proc near
        push    ecx
        call    ow_ff_open_entry_win32
        pop     ecx
        ret
ow_hook_ff_open_entry_ endp

        public ow_hook_ff_read_
ow_hook_ff_read_ proc near
        push    edx
        call    ow_ff_read_win32
        pop     edx
        ret
ow_hook_ff_read_ endp

        public ow_hook_ff_seek_
ow_hook_ff_seek_ proc near
        push    edx
        call    ow_ff_seek_win32
        pop     edx
        ret
ow_hook_ff_seek_ endp

        public ow_hook_ff_close_
ow_hook_ff_close_ proc near
        push    ecx
        push    edx
        call    ow_ff_close_win32
        pop     edx
        pop     ecx
        ret
ow_hook_ff_close_ endp

        public ow_hook_ff_close_entry_
ow_hook_ff_close_entry_ proc near
        push    ecx
        push    edx
        call    ow_ff_close_entry_win32
        pop     edx
        pop     ecx
        ret
ow_hook_ff_close_entry_ endp

        public ow_hook_ff_get_ptr_
ow_hook_ff_get_ptr_ proc near
        push    edx
        call    ow_ff_get_ptr_win32
        pop     edx
        ret
ow_hook_ff_get_ptr_ endp

        public ow_hook_ff_release_ptr_
ow_hook_ff_release_ptr_ proc near
        push    ecx
        call    ow_ff_release_ptr_win32
        pop     ecx
        ret
ow_hook_ff_release_ptr_ endp

        public ow_hook_ff_tell_
ow_hook_ff_tell_ proc near
        push    ecx
        call    ow_ff_tell_win32
        pop     ecx
        ret
ow_hook_ff_tell_ endp

        public ow_hook_path_join_
ow_hook_path_join_ proc near
        call    ow_path_join_win32
        ret
ow_hook_path_join_ endp

        public ow_hook_ff_open_
ow_hook_ff_open_ proc near
        push    ecx
        call    ow_ff_open_win32
        pop     ecx
        ret
ow_hook_ff_open_ endp

        public ow_hook_ff_set_current_
ow_hook_ff_set_current_ proc near
        push    ecx
        push    edx
        call    ow_ff_set_current_win32
        pop     edx
        pop     ecx
        ret
ow_hook_ff_set_current_ endp

        public ow_hook_ff_open_shell_
ow_hook_ff_open_shell_ proc near
        push    ecx
        call    ow_ff_open_shell_win32
        pop     ecx
        ret
ow_hook_ff_open_shell_ endp

        public ow_hook_ff_close_shell_
ow_hook_ff_close_shell_ proc near
        push    ecx
        push    edx
        call    ow_ff_close_shell_win32
        pop     edx
        pop     ecx
        ret
ow_hook_ff_close_shell_ endp

        public ow_hook_spt_keyword_
ow_hook_spt_keyword_ proc near
        push    ecx
        push    edx
        call    ow_spt_keyword_win32
        pop     edx
        pop     ecx
        ret
ow_hook_spt_keyword_ endp

        public ow_hook_control_ctor_
ow_hook_control_ctor_ proc near
        push    edx
        call    ow_control_ctor_win32
        pop     edx
        ret
ow_hook_control_ctor_ endp

        public ow_hook_label_ctor_
ow_hook_label_ctor_ proc near
        push    edx
        call    ow_label_ctor_win32
        pop     edx
        ret
ow_hook_label_ctor_ endp

        public ow_hook_spt_read_token_
ow_hook_spt_read_token_ proc near
        push    ecx
        call    ow_spt_read_token_win32
        pop     ecx
        ret
ow_hook_spt_read_token_ endp

        public ow_hook_atoi_
ow_hook_atoi_ proc near
        push    ecx
        push    edx
        call    ow_atoi_win32
        pop     edx
        pop     ecx
        ret
ow_hook_atoi_ endp

        public ow_hook_strcmp_
ow_hook_strcmp_ proc near
        push    ecx
        call    ow_strcmp_win32
        pop     ecx
        ret
ow_hook_strcmp_ endp

        public ow_hook_strrchr_
ow_hook_strrchr_ proc near
        push    ecx
        call    ow_strrchr_win32
        pop     ecx
        ret
ow_hook_strrchr_ endp

        public ow_hook_strncpy_
ow_hook_strncpy_ proc near
        push    ecx
        call    ow_strncpy_win32
        pop     ecx
        ret
ow_hook_strncpy_ endp

        public ow_hook_tpc_load_
ow_hook_tpc_load_ proc near
        push    ecx
        call    ow_tpc_load_win32
        pop     ecx
        ret
ow_hook_tpc_load_ endp

        public ow_hook_file_read_into_
ow_hook_file_read_into_ proc near
        jmp     ow_file_read_into_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_file_read_into_ endp

        public ow_hook_world_load_ramps_
ow_hook_world_load_ramps_ proc near
        push    ecx
        call    ow_world_load_ramps_win32
        pop     ecx
        ret
ow_hook_world_load_ramps_ endp

        public ow_hook_cell_ray_
ow_hook_cell_ray_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_cell_ray_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_cell_ray_ endp

        public ow_hook_raycast_
ow_hook_raycast_ proc near
        jmp     ow_raycast_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_raycast_ endp

        public ow_hook_blow_tower_
ow_hook_blow_tower_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_blow_tower_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_blow_tower_ endp

        public ow_hook_destroy_all_
ow_hook_destroy_all_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_destroy_all_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_destroy_all_ endp

        public ow_hook_unit_create_
ow_hook_unit_create_ proc near
        jmp     ow_unit_create_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_unit_create_ endp

        public ow_hook_motion_load_system_
ow_hook_motion_load_system_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_load_system_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_load_system_ endp

        public ow_hook_motion_read_named_
ow_hook_motion_read_named_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_read_named_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_motion_read_named_ endp

        public ow_hook_skeleton_bind_
ow_hook_skeleton_bind_ proc near
        push    edx
        call    ow_skeleton_bind_win32
        pop     edx
        ret
ow_hook_skeleton_bind_ endp

        public ow_hook_skeleton_table_for_
ow_hook_skeleton_table_for_ proc near
        call    ow_skeleton_table_for_win32
        ret
ow_hook_skeleton_table_for_ endp

        public ow_hook_skeleton_bind_b_
ow_hook_skeleton_bind_b_ proc near
        push    ebx
        call    ow_skeleton_bind_b_win32
        pop     ebx
        ret
ow_hook_skeleton_bind_b_ endp

        public ow_hook_skeleton_add_node_
ow_hook_skeleton_add_node_ proc near
        push    ebx
        call    ow_skeleton_add_node_win32
        pop     ebx
        ret
ow_hook_skeleton_add_node_ endp

        public ow_hook_skeleton_clear_
ow_hook_skeleton_clear_ proc near
        push    ebx
        push    edx
        call    ow_skeleton_clear_win32
        pop     edx
        pop     ebx
        ret
ow_hook_skeleton_clear_ endp

        public ow_hook_actor_set_skeleton_
ow_hook_actor_set_skeleton_ proc near
        push    ebx
        call    ow_actor_set_skeleton_win32
        pop     ebx
        ret
ow_hook_actor_set_skeleton_ endp

        public ow_hook_motion_load_
ow_hook_motion_load_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_load_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_load_ endp

        public ow_hook_motion_start_
ow_hook_motion_start_ proc near
        push    ecx
        call    ow_motion_start_win32
        pop     ecx
        ret
ow_hook_motion_start_ endp

        public ow_hook_motion_set_start_
ow_hook_motion_set_start_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_set_start_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_motion_set_start_ endp

        public ow_hook_motion_advance_
ow_hook_motion_advance_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_advance_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_advance_ endp

        public ow_hook_motion_apply_
ow_hook_motion_apply_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_apply_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_apply_ endp

        public ow_hook_motion_ended_
ow_hook_motion_ended_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_motion_ended_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_ended_ endp

        public ow_hook_motion_ended_or_looping_
ow_hook_motion_ended_or_looping_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_motion_ended_or_looping_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_ended_or_looping_ endp

        public ow_hook_motion_pool_reset_
ow_hook_motion_pool_reset_ proc near
        push    edx
        call    ow_motion_pool_reset_win32
        pop     edx
        ret
ow_hook_motion_pool_reset_ endp

        public ow_hook_motion_read_file_
ow_hook_motion_read_file_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_read_file_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_read_file_ endp

        public ow_hook_approach_
ow_hook_approach_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_approach_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_approach_ endp

        public ow_hook_approach_diff_
ow_hook_approach_diff_ proc near
        push    esi
        push    edi
        call    ow_approach_diff_win32
        pop     edi
        pop     esi
        ret
ow_hook_approach_diff_ endp

        public ow_hook_rand_
ow_hook_rand_ proc near
        push    edx
        call    ow_rand_win32
        pop     edx
        ret
ow_hook_rand_ endp

        public ow_hook_srand_
ow_hook_srand_ proc near
        push    edx
        call    ow_srand_win32
        pop     edx
        ret
ow_hook_srand_ endp

        public ow_hook_depth_quantize_
ow_hook_depth_quantize_ proc near
        push    ebx
        call    ow_depth_quantize_win32
        pop     ebx
        ret
ow_hook_depth_quantize_ endp

        public ow_hook_colour_lerp_
ow_hook_colour_lerp_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+20h]  ; copy arg4 over the saves
        push    dword ptr [esp+20h]  ; arg3 (offsets stay 20h per push)
        push    dword ptr [esp+20h]  ; arg2
        push    dword ptr [esp+20h]  ; arg1
        push    dword ptr [esp+20h]  ; arg0
        call    ow_colour_lerp_win32 ; __stdcall pops the copies
        pop     edx
        pop     ecx
        pop     ebx
        ret     14h                  ; and the real args, like the game
ow_hook_colour_lerp_ endp

        public ow_hook_textures_clear_
ow_hook_textures_clear_ proc near
        push    ebx
        push    edx
        call    ow_textures_clear_win32
        pop     edx
        pop     ebx
        ret
ow_hook_textures_clear_ endp

        public ow_hook_texture_bind_
ow_hook_texture_bind_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_texture_bind_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_texture_bind_ endp

        public ow_hook_player_set_field_
ow_hook_player_set_field_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_player_set_field_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_player_set_field_ endp

        public ow_hook_mission_end_queue_
ow_hook_mission_end_queue_ proc near
        push    ebx
        push    ecx
        call    ow_mission_end_queue_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_end_queue_ endp

        public ow_hook_mission_end_queue_clear_
ow_hook_mission_end_queue_clear_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_mission_end_queue_clear_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_end_queue_clear_ endp

        public ow_hook_hf_point_
ow_hook_hf_point_ proc near
        jmp     ow_hf_point_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_hf_point_ endp

        public ow_hook_group_at_
ow_hook_group_at_ proc near
        push    ecx
        call    ow_group_at_win32
        pop     ecx
        ret
ow_hook_group_at_ endp

        public ow_hook_ground_at_
ow_hook_ground_at_ proc near
        push    ecx
        call    ow_ground_at_win32
        pop     ecx
        ret
ow_hook_ground_at_ endp

        public ow_hook_file_open_
ow_hook_file_open_ proc near
        jmp     ow_file_open_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_file_open_ endp

        public ow_hook_walk_named_
ow_hook_walk_named_ proc near
        push    ecx
        call    ow_walk_named_win32
        pop     ecx
        ret
ow_hook_walk_named_ endp

        public ow_hook_dpc_fixup_
ow_hook_dpc_fixup_ proc near
        push    ecx
        call    ow_dpc_fixup_win32
        pop     ecx
        ret
ow_hook_dpc_fixup_ endp

        public ow_hook_mesh_relocate_
ow_hook_mesh_relocate_ proc near
        push    ecx
        call    ow_mesh_relocate_win32
        pop     ecx
        ret
ow_hook_mesh_relocate_ endp

        public ow_hook_model_setup_
ow_hook_model_setup_ proc near
        push    ecx
        call    ow_model_setup_win32
        pop     ecx
        ret
ow_hook_model_setup_ endp

        public ow_hook_set_shift_
ow_hook_set_shift_ proc near
        push    edx
        call    ow_set_shift_win32
        pop     edx
        ret
ow_hook_set_shift_ endp

        public ow_hook_env_setup_
ow_hook_env_setup_ proc near
        push    ecx
        push    edx
        call    ow_env_setup_win32
        pop     edx
        pop     ecx
        ret
ow_hook_env_setup_ endp

        public ow_hook_env_cb_
ow_hook_env_cb_ proc near
        call    ow_env_cb_win32
        ret
ow_hook_env_cb_ endp

        public ow_hook_object_create_
ow_hook_object_create_ proc near
        push    ecx
        push    esi
        call    ow_object_create_win32
        pop     esi
        pop     ecx
        ret
ow_hook_object_create_ endp

        public ow_hook_ctf_flag_create_
ow_hook_ctf_flag_create_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_ctf_flag_create_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_ctf_flag_create_ endp

        public ow_hook_cyball_create_
ow_hook_cyball_create_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_cyball_create_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_cyball_create_ endp

        public ow_hook_part_alloc_
ow_hook_part_alloc_ proc near
        push    edx
        call    ow_part_alloc_win32
        pop     edx
        ret
ow_hook_part_alloc_ endp

        public ow_hook_part_init_
ow_hook_part_init_ proc near
        push    ecx
        push    edx
        call    ow_part_init_win32
        pop     edx
        pop     ecx
        ret
ow_hook_part_init_ endp

        public ow_hook_part_link_
ow_hook_part_link_ proc near
        push    edx
        call    ow_part_link_win32
        pop     edx
        ret
ow_hook_part_link_ endp

        public ow_hook_part_setnode_
ow_hook_part_setnode_ proc near
        call    ow_part_setnode_win32
        ret
ow_hook_part_setnode_ endp

        public ow_hook_part_fieldc_
ow_hook_part_fieldc_ proc near
        call    ow_part_fieldc_win32
        ret
ow_hook_part_fieldc_ endp

        public ow_hook_part_register_
ow_hook_part_register_ proc near
        push    edx
        call    ow_part_register_win32
        pop     edx
        ret
ow_hook_part_register_ endp

        public ow_hook_part_table_add_
ow_hook_part_table_add_ proc near
        push    edx
        call    ow_part_table_add_win32
        pop     edx
        ret
ow_hook_part_table_add_ endp

        public ow_hook_mission_read_
ow_hook_mission_read_ proc near
        push    ecx
        call    ow_mission_read_win32
        pop     ecx
        ret
ow_hook_mission_read_ endp

        public ow_hook_mission_alloc_
ow_hook_mission_alloc_ proc near
        call    ow_mission_alloc_win32
        ret
ow_hook_mission_alloc_ endp

        public ow_hook_mission_free_
ow_hook_mission_free_ proc near
        call    ow_mission_free_win32
        ret
ow_hook_mission_free_ endp

        public ow_hook_mission_world_
ow_hook_mission_world_ proc near
        push    ecx
        push    edx
        call    ow_mission_world_win32
        pop     edx
        pop     ecx
        ret
ow_hook_mission_world_ endp

        public ow_hook_path_gpc_
ow_hook_path_gpc_ proc near
        call    ow_path_gpc_win32
        ret
ow_hook_path_gpc_ endp

        public ow_hook_path_rpc_
ow_hook_path_rpc_ proc near
        call    ow_path_rpc_win32
        ret
ow_hook_path_rpc_ endp

        public ow_hook_path_wf_
ow_hook_path_wf_ proc near
        push    edx
        call    ow_path_wf_win32
        pop     edx
        ret
ow_hook_path_wf_ endp

        public ow_hook_path_bfg_
ow_hook_path_bfg_ proc near
        push    edx
        call    ow_path_bfg_win32
        pop     edx
        ret
ow_hook_path_bfg_ endp

        public ow_hook_path_dbfg_
ow_hook_path_dbfg_ proc near
        push    edx
        call    ow_path_dbfg_win32
        pop     edx
        ret
ow_hook_path_dbfg_ endp

        public ow_hook_path_fbfg_
ow_hook_path_fbfg_ proc near
        push    edx
        call    ow_path_fbfg_win32
        pop     edx
        ret
ow_hook_path_fbfg_ endp

        public ow_hook_mission_load_
ow_hook_mission_load_ proc near
        call    ow_mission_load_win32
        ret
ow_hook_mission_load_ endp

        public ow_hook_entities_
ow_hook_entities_ proc near
        push    ecx
        push    edx
        call    ow_entities_win32
        pop     edx
        pop     ecx
        ret
ow_hook_entities_ endp

        public ow_hook_orders_
ow_hook_orders_ proc near
        push    ecx
        call    ow_orders_win32
        pop     ecx
        ret
ow_hook_orders_ endp

        public ow_hook_mission_start_
ow_hook_mission_start_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_mission_start_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_start_ endp

        public ow_hook_trigger_match_
ow_hook_trigger_match_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_trigger_match_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_trigger_match_ endp

        public ow_hook_trigger_fire_
ow_hook_trigger_fire_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_trigger_fire_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_trigger_fire_ endp

        public ow_hook_action_run_
ow_hook_action_run_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_action_run_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_action_run_ endp

        public ow_hook_unit_get_
ow_hook_unit_get_ proc near
        push    edx
        call    ow_unit_get_win32
        pop     edx
        ret
ow_hook_unit_get_ endp

        public ow_hook_orders_on_trigger_
ow_hook_orders_on_trigger_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_orders_on_trigger_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_orders_on_trigger_ endp

        public ow_hook_unit_set_invulnerable_
ow_hook_unit_set_invulnerable_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_unit_set_invulnerable_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_set_invulnerable_ endp

        public ow_hook_unit_set_unarmed_
ow_hook_unit_set_unarmed_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_unit_set_unarmed_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_set_unarmed_ endp

        public ow_hook_unit_set_wounded_
ow_hook_unit_set_wounded_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_unit_set_wounded_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_set_wounded_ endp

        public ow_hook_unit_join_player_
ow_hook_unit_join_player_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_unit_join_player_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_join_player_ endp

        public ow_hook_unit_release_link_
ow_hook_unit_release_link_ proc near
        push    ebx
        push    edx
        call    ow_unit_release_link_win32
        pop     edx
        pop     ebx
        ret
ow_hook_unit_release_link_ endp

        public ow_hook_unit_spawn_pos_
ow_hook_unit_spawn_pos_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_unit_spawn_pos_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_unit_spawn_pos_ endp

        public ow_hook_unit_activate_
ow_hook_unit_activate_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_unit_activate_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_activate_ endp

        public ow_hook_unit_kill_
ow_hook_unit_kill_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_unit_kill_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_kill_ endp

        public ow_hook_unit_give_item_
ow_hook_unit_give_item_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_unit_give_item_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_unit_give_item_ endp

        public ow_hook_player_give_item_
ow_hook_player_give_item_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_player_give_item_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_player_give_item_ endp

        public ow_hook_units_load_
ow_hook_units_load_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        call    ow_units_load_win32
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_units_load_ endp

        public ow_hook_fog_set_enabled_
ow_hook_fog_set_enabled_ proc near
        push    edx
        call    ow_fog_set_enabled_win32
        pop     edx
        ret
ow_hook_fog_set_enabled_ endp

        public ow_hook_fog_set_colour_
ow_hook_fog_set_colour_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_fog_set_colour_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_fog_set_colour_ endp

        public ow_hook_fog_get_colour_
ow_hook_fog_get_colour_ proc near
        push    ecx
        call    ow_fog_get_colour_win32
        pop     ecx
        ret
ow_hook_fog_get_colour_ endp

        public ow_hook_fog_get_colour_dword_
ow_hook_fog_get_colour_dword_ proc near
        call    ow_fog_get_colour_dword_win32
        ret
ow_hook_fog_get_colour_dword_ endp

        public ow_hook_fog_set_range_
ow_hook_fog_set_range_ proc near
        jmp     ow_fog_set_range_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_fog_set_range_ endp

        public ow_hook_fog_set_factors_
ow_hook_fog_set_factors_ proc near
        jmp     ow_fog_set_factors_win32   ; stack args must stay put: tail-jmp so the
                               ; __watcall body sees them at [esp+4..] and
                               ; its ret N returns straight to the caller
ow_hook_fog_set_factors_ endp

        public ow_hook_settings_load_
ow_hook_settings_load_ proc near
        push    ebx
        push    edx
        push    edi
        call    ow_settings_load_win32
        pop     edi
        pop     edx
        pop     ebx
        ret
ow_hook_settings_load_ endp

        public ow_hook_settings_save_
ow_hook_settings_save_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_settings_save_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_settings_save_ endp

        public ow_hook_detail_level_0_
ow_hook_detail_level_0_ proc near
        push    ebx
        push    edx
        call    ow_detail_level_0_win32
        pop     edx
        pop     ebx
        ret
ow_hook_detail_level_0_ endp

        public ow_hook_detail_level_1_
ow_hook_detail_level_1_ proc near
        push    ebx
        push    edx
        call    ow_detail_level_1_win32
        pop     edx
        pop     ebx
        ret
ow_hook_detail_level_1_ endp

        public ow_hook_detail_level_2_
ow_hook_detail_level_2_ proc near
        push    ebx
        push    edx
        call    ow_detail_level_2_win32
        pop     edx
        pop     ebx
        ret
ow_hook_detail_level_2_ endp

        public ow_hook_pickup_create_
ow_hook_pickup_create_ proc near
        push    esi
        push    edi
        call    ow_pickup_create_win32
        pop     edi
        pop     esi
        ret
ow_hook_pickup_create_ endp

        public ow_hook_countdown_display_
ow_hook_countdown_display_ proc near
        push    ebx
        call    ow_countdown_display_win32
        pop     ebx
        ret
ow_hook_countdown_display_ endp

        public ow_hook_mission_reset_state_
ow_hook_mission_reset_state_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_mission_reset_state_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_reset_state_ endp

        public ow_hook_triggers_update_
ow_hook_triggers_update_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_triggers_update_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_triggers_update_ endp

_TEXT   ends
        end
