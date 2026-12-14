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
        extern ow_ff_close_wrap_win32 : proc ; EAX archive*
        extern ow_render_set_clip_range_win32 : proc ; EAX value
        extern ow_render_set_lod_divisor_win32 : proc ; EAX value
        extern ow_nuke_set_position_win32 : proc ; EAX nuke, EDX pos
        extern ow_nuke_set_level_win32 : proc   ; EAX nuke, EDX level
        extern ow_d3d_is_enabled_win32 : proc   ; returns AL-style 0/1
        extern ow_display_is_565_win32 : proc   ; returns AL byte
        extern ow_render_mode_query_win32 : proc ; returns mode dword
        extern ow_free_tracked_allocs_win32 : proc
        extern ow_convert_palette_alloc_win32 : proc ; EAX palette
        extern ow_pixel16_to_rgb_win32 : proc   ; EAX texel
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
        extern ow_spt_common_win32 : proc  ; EAX control, EDX keyword, EBX stream
        extern ow_spt_load_picture_win32 : proc ; EAX dir, EDX name, EBX out slot
        extern ow_spt_parse_pictures_win32 : proc ; EAX picset, EDX stream, EBX namebuf
        extern ow_spt_button_attrs_win32 : proc   ; EAX control, EDX keyword, EBX stream
        extern ow_spt_toggle_attrs_win32 : proc   ; EAX control, EDX keyword, EBX stream
        extern ow_spt_slider_attrs_win32 : proc   ; EAX control, EDX keyword, EBX stream
        extern ow_spt_listbox_attrs_win32 : proc  ; EAX control, EDX keyword, EBX stream
        extern ow_label_set_text_win32 : proc     ; EAX label, EDX text
        extern ow_spt_parse_file_win32 : proc     ; EAX screen, EDX path
        extern ow_shell_screen_load_win32 : proc  ; EAX screen, EDX path, EBX handler
        extern ow_live_unit_at_win32 : proc       ; EAX index
        extern ow_player_record_win32 : proc      ; EAX index
        extern ow_world_get_win32 : proc          ; no args
        extern ow_set_startup_callback_win32 : proc ; EAX callback
        extern ow_frame_dt_ms_win32 : proc        ; no args
        extern ow_frame_scale_get_win32 : proc    ; no args
        extern ow_spt_zero8_win32 : proc          ; EAX record
        extern ow_cd_detect_discs_win32 : proc    ; no args
        extern ow_cd_get_drive_win32 : proc       ; EAX disc
        extern ow_cd_require_disc_win32 : proc    ; EAX disc, EDX flag
        extern ow_world_clear_ramps_win32 : proc  ; EAX world
        extern ow_sound_play_named_win32 : proc   ; EDX path, EBX slot, ECX flag
        extern ow_voice_play_win32 : proc         ; EAX id, EDX selector
        extern ow_lightning_bolt_spawn_win32 : proc ; EAX/EDX/EBX/ECX + stack kind (jmp only)
        extern ow_string_load_win32 : proc        ; __cdecl stack args (jmp only)
        extern ow_string_load_args_win32 : proc   ; __cdecl stack args (jmp only)
        extern ow_ui_message_box_res_win32 : proc ; __cdecl varargs (jmp only)
        extern ow_sound_set_fields_win32 : proc   ; EAX state, EDX, EBX
        extern ow_sound_event_4b679c_win32 : proc ; EAX state
        extern ow_sound_event_4b3544_win32 : proc ; EAX state
        extern ow_listbox_refresh_win32 : proc    ; EAX record
        extern ow_listview_finish_win32 : proc    ; EAX record
        extern ow_scrollbar_rects_48b19c_win32 : proc ; EAX record
        extern ow_sound_play_win32 : proc         ; AL flag byte
        extern ow_scrollbar_colour_k0_win32 : proc
        extern ow_scrollbar_colour_k1_win32 : proc
        extern ow_scrollbar_colour_k2_win32 : proc
        extern ow_scrollbar_colour_k3_win32 : proc
        extern ow_scrollbar_colour_k4_win32 : proc
        extern ow_scrollbar_colour_k5_win32 : proc
        extern ow_scrollbar_colour_k6_win32 : proc
        extern ow_scrollbar_colour_k7_win32 : proc
        extern ow_scrollbar_colour_k8_win32 : proc
        extern ow_scrollbar_colour_k9_win32 : proc
        extern ow_scrollbar_colour_k10_win32 : proc
        extern ow_scrollbar_store_170_win32 : proc
        extern ow_scrollbar_store_24c_win32 : proc
        extern ow_scrollbar_store_fc_win32 : proc
        extern ow_scrollbar_store_10c_win32 : proc
        extern ow_scrollbar_store_27c_win32 : proc
        extern ow_scrollbar_store_174_win32 : proc
        extern ow_scrollbar_pair_ec_win32 : proc
        extern ow_scrollbar_pair_104_win32 : proc
        extern ow_scrollbar_pair_140_win32 : proc
        extern ow_scrollbar_gated_238_win32 : proc
        extern ow_listbox_colour_k0_win32 : proc
        extern ow_listbox_colour_k1_win32 : proc
        extern ow_listbox_colour_k2_win32 : proc
        extern ow_listbox_colour_k3_win32 : proc
        extern ow_listbox_colour_k4_win32 : proc
        extern ow_listbox_colour_k5_win32 : proc
        extern ow_listbox_colour_k6_win32 : proc
        extern ow_listbox_colour_k7_win32 : proc
        extern ow_listbox_colour_k8_win32 : proc
        extern ow_listbox_colour_k9_win32 : proc
        extern ow_listview_colour_k0_win32 : proc
        extern ow_listview_colour_k1_win32 : proc
        extern ow_listview_colour_k2_win32 : proc
        extern ow_listview_colour_k3_win32 : proc
        extern ow_listview_colour_k4_win32 : proc
        extern ow_listview_colour_k5_win32 : proc
        extern ow_listview_colour_k6_win32 : proc
        extern ow_listview_colour_k7_win32 : proc
        extern ow_listview_colour_k8_win32 : proc
        extern ow_listview_colour_k9_win32 : proc
        extern ow_listbox_quad_win32 : proc
        extern ow_listview_quad_win32 : proc
        extern ow_listbox_set_gated_win32 : proc
        extern ow_listview_set_gated_win32 : proc
        extern ow_listbox_store_win32 : proc
        extern ow_listview_store_win32 : proc
        extern ow_sound_load_named_win32 : proc   ; EDX name
        extern ow_textbox_quad_win32 : proc           ; EAX/EDX/EBX/ECX + stack (jmp only)
        extern ow_textbox_set_473c_win32 : proc
        extern ow_textbox_set_4750_win32 : proc
        extern ow_textbox_set_4758_win32 : proc
        extern ow_textbox_colour_bg_normal_win32 : proc
        extern ow_textbox_colour_bg_hilight_win32 : proc
        extern ow_textbox_colour_bg_focus_win32 : proc
        extern ow_textbox_colour_bg_disabled_win32 : proc
        extern ow_textbox_colour_text_win32 : proc
        extern ow_textbox_colour_hilight_win32 : proc
        extern ow_textbox_colour_focus_win32 : proc
        extern ow_textbox_colour_disable_win32 : proc
        extern ow_textbox_colour_cursor_win32 : proc
        extern ow_textbox_set_text_48c8_win32 : proc ; EAX record, EDX text
        extern ow_textbox_get_text_48f8_win32 : proc ; EAX record, EDX out
        extern ow_local_player_win32 : proc       ; no args
        extern ow_net_leader_4367cc_win32 : proc  ; EAX player
        extern ow_game_reset_all_win32 : proc     ; no args
        extern ow_display_obj_47adc0_win32 : proc  ; no args
        extern ow_global_47adc8_win32 : proc       ; no args
        extern ow_net_game_active_win32 : proc     ; no args
        extern ow_net_cond_455584_win32 : proc     ; EAX id
        extern ow_net_cond_4555a4_win32 : proc     ; no args
        extern ow_net_global_4555bc_win32 : proc   ; no args
        extern ow_net_field48_4555c4_win32 : proc  ; no args
        extern ow_net_field8_4555d0_win32 : proc   ; no args
        extern ow_net_find98_4555dc_win32 : proc   ; EAX id
        extern ow_net_local_player_win32 : proc    ; no args
        extern ow_net_role_455630_win32 : proc     ; EAX id
        extern ow_drive_is_cdrom_win32 : proc      ; EAX letter
        extern ow_cd_next_cdrom_drive_win32 : proc ; EAX first
        extern ow_net_split_4f70e8_win32 : proc    ; EAX obj, EDX value
        extern ow_net_combine_4f7100_win32 : proc  ; EAX obj
        extern ow_net_lock_4f714c_win32 : proc     ; EAX obj
        extern ow_net_unlock_4f7164_win32 : proc   ; EAX obj
        extern ow_net_find_slot_4f5b44_win32 : proc ; EAX obj, EDX id
        extern ow_net_find_slot_4f5b78_win32 : proc ; EAX obj, EDX key
        extern ow_net_find98_4f5ba0_win32 : proc   ; EAX obj, EDX key
        extern ow_net_find98_4f5bd4_win32 : proc   ; EAX obj, EDX id
        extern ow_net_find18_4f5c14_win32 : proc   ; EAX obj, EDX key
        extern ow_net_find18_4f5c48_win32 : proc   ; EAX obj, EDX id
        extern ow_net_find0_4f5c88_win32 : proc    ; EAX obj, EDX id
        extern ow_net_findc_4f5cc8_win32 : proc    ; EAX obj, EDX key
        extern ow_net_find10_4f5cfc_win32 : proc   ; EAX obj, EDX id
        extern ow_net_find10_4f5d3c_win32 : proc   ; EAX obj, EDX key
        extern ow_net_stride_get_4f5d70_win32 : proc ; + EBX sel
        extern ow_net_stride_get_4f5dec_win32 : proc ; + EBX sel
        extern ow_net_find8_4f5e5c_win32 : proc    ; EAX obj, EDX id
        extern ow_net_find8_4f5e9c_win32 : proc    ; EAX obj, EDX key
        extern ow_net_set8_4f5ed0_win32 : proc     ; + EBX value
        extern ow_net_setc_4f5f00_win32 : proc     ; + EBX value
        extern ow_net_set10_4f5f30_win32 : proc    ; + EBX value, ECX flag
        extern ow_net_set10_4f5f8c_win32 : proc    ; + EBX value, ECX flag
        extern ow_net_mod10_4f5fdc_win32 : proc    ; + EBX value, ECX flag
        extern ow_net_mod10_4f6040_win32 : proc    ; + EBX value, ECX flag
        extern ow_net_stride_set_4f6098_win32 : proc ; + EBX sel, ECX value
        extern ow_net_stride_set_4f610c_win32 : proc ; + EBX sel, ECX value
        extern ow_display_select_set_47add0_win32 : proc ; EAX which
        extern ow_display_select_test_47ade8_win32 : proc ; no args
        extern ow_display_select_test_ne_47adfc_win32 : proc ; no args
        extern ow_obj_47ae10_win32 : proc          ; no args
        extern ow_obj_47ae18_win32 : proc          ; no args
        extern ow_savegame_name_482590_win32 : proc ; EAX dst
        extern ow_net_local_id_4555f0_win32 : proc ; no args
        extern ow_net_set_e8_4f6184_win32 : proc   ; EAX obj, EDX src
        extern ow_net_e8_4f6198_win32 : proc       ; EAX obj
        extern ow_net_set_68_4f61a0_win32 : proc   ; EAX obj, EDX src
        extern ow_net_start_win32 : proc           ; no args
        extern ow_net_notify_455288_win32 : proc   ; EAX byte source
        extern ow_net_set_slot_4552a4_win32 : proc ; EAX value
        extern ow_net_close_455c84_win32 : proc    ; EAX, EDX, EBX in
        extern ow_file_set_buffer_win32 : proc     ; EAX buf, EDX size
        extern ow_snd_exists_4d2ee4_win32 : proc   ; EAX in, EDX id
        extern ow_insert_disc_4d9980_win32 : proc  ; EAX in
        extern ow_nuke_create_4e7020_win32 : proc  ; + 1 stack arg
        extern ow_nuke_create_4e70a0_win32 : proc  ; + 1 stack arg
        extern ow_nuke_create_4e7138_win32 : proc  ; + 3 stack args
        extern ow_time_now_us_win32 : proc         ; no args
        extern ow_d3d_set_texture_filter_win32 : proc ; EAX obj, EDX value
        extern ow_d3d_release_device_win32 : proc  ; EAX obj
        extern ow_ddraw_get_caps_win32 : proc      ; EAX obj, EDX out
        extern ow_ddraw_create_surface_win32 : proc ; + 2 stack args
        extern ow_ddraw_release_surface_4ef050_win32 : proc ; EAX obj, EDX slot
        extern ow_surface_attach_clipper_win32 : proc ; EAX obj, EDX outer, EBX=ESI residue
        extern ow_surface_detach_clipper_4ef3d4_win32 : proc ; EAX obj, EBX=ESI residue
        extern ow_d3d_create_device_win32 : proc   ; EAX obj
        extern ow_display_set_mode_win32 : proc    ; EAX obj, EDX/EBX/ECX mode
        extern ow_display_create_flip_chain_win32 : proc ; EAX obj
        extern ow_display_set_fullscreen_win32 : proc ; EAX obj
        extern ow_display_set_windowed_4ef210_win32 : proc ; EAX obj
        extern ow_display_surface_pair_4ef2b8_win32 : proc ; EAX obj
        extern ow_display_set_cursor_4ef1f0_win32 : proc ; EAX obj, EDX value
        extern ow_d3d_viewport_setup_win32 : proc  ; EAX obj
        extern ow_d3d_set_background_colour_4f11a0_win32 : proc ; EAX obj, EDX/EBX/ECX rgb
        extern ow_d3d_query_win32 : proc           ; EAX obj
        extern ow_d3d_release_all_4f06ac_win32 : proc ; EAX obj
        extern ow_d3d_get_device_caps_4f06ec_win32 : proc ; EAX obj, EDX dest
        extern ow_net_session_update_win32 : proc  ; EAX obj
        extern ow_net_set_str_f4_4f7088_win32 : proc ; EAX obj, EDX src
        extern ow_net_str_f4_4f709c_win32 : proc   ; EAX obj
        extern ow_net_set_str_174_4f70a4_win32 : proc ; EAX obj, EDX src
        extern ow_net_str_174_4f70b8_win32 : proc  ; EAX obj
        extern ow_net_host_win32 : proc            ; EAX obj
        extern ow_net_host_4dacec_win32 : proc     ; + 1 stack arg
        extern ow_net_init_win32 : proc            ; EAX obj, EDX guid
        extern ow_net_shutdown_4d9e08_win32 : proc ; EAX obj
        extern ow_net_set_name_4d9f08_win32 : proc ; EAX obj, EDX src
        extern ow_net_name_4d9f1c_win32 : proc     ; EAX obj
        extern ow_rand_seed_ptr_win32 : proc       ; no args
        extern ow_particle_spawn_win32 : proc      ; EAX pos, EDX size, EBX kind
        extern ow_comet_spawn_win32 : proc         ; no args
        extern ow_mission_load_assets_win32 : proc ; EAX world
        extern ow_net_player_present_455704_win32 : proc ; EAX index
        extern ow_net_mode_win32 : proc
        extern ow_net_slot_status_win32 : proc
        extern ow_net_rule_read_win32 : proc
        extern ow_net_rule_write_win32 : proc
        extern ow_strnicmp_win32 : proc            ; EAX a, EDX b, EBX n
        extern ow_snd_load_4d2f20_win32 : proc     ; EAX obj, EDX path, EBX id
        extern ow_snd_free_4d31d4_win32 : proc     ; EDX slot
        extern ow_snd_channel_done_4d32ac_win32 : proc ; no args
        extern ow_snd_free_callback_4d2ff8_win32 : proc ; __stdcall 3 stack args
        extern ow_snd_play_4d32e0_win32 : proc     ; EAX obj, EDX id
        extern ow_snd_stop_4d34f0_win32 : proc     ; no args
        extern ow_sin_4c51c4_win32 : proc          ; EAX angle
        extern ow_lightning_sweep_win32 : proc     ; EAX recs, EDX count
        extern ow_player_records_base_472714_win32 : proc ; no args
        extern ow_mission_post_ramps_setup_435668_win32 : proc ; entry regs
        extern ow_ddraw_init_win32 : proc          ; EAX obj, EDX arg
        extern ow_surface_present_4f2bf4_win32 : proc ; EAX obj, EDX/EBX/ECX
        extern ow_dd_enumerate_probe_4f2de8_win32 : proc ; no args
        extern ow_dd_enum_probe_callback_4f2dfc_win32 : proc ; __stdcall 4 stack args
        extern ow_dpc_tpc_load_named_win32 : proc ; EAX name
        extern ow_net_build_address_win32 : proc ; EAX obj, EDX out ptr, EBX out size, ECX record
        extern ow_texture_upload_507c34_win32 : proc ; EAX dest, EDX index, EBX/ECX scale ptrs
        extern ow_current_node_win32 : proc
        extern ow_polygon_gradients_win32 : proc
        extern ow_packet_software_win32 : proc
        extern ow_project_corner_win32 : proc
        extern ow_packet_d3d_win32 : proc
        extern ow_rgb_to_pixel16_win32 : proc
        extern ow_sprite_point_win32 : proc
        extern ow_sprite_segment_win32 : proc
        extern ow_uv_pair_win32 : proc
        extern ow_uv_waves_win32 : proc
        extern ow_sound_queue_init_win32 : proc
        extern ow_sound_first_empty_win32 : proc
        extern ow_sound_count_id_win32 : proc
        extern ow_sound_update_win32 : proc
        extern ow_sound_submit_win32 : proc
        extern ow_sound_stop_request_win32 : proc
        extern ow_sound_clear_slot_win32 : proc
        extern ow_sound_sweep_win32 : proc
        extern ow_sound_flush_slots_win32 : proc
        extern ow_sound_refresh_win32 : proc
        extern ow_dispatch_object_win32 : proc
        extern ow_dispatch_player_win32 : proc
        extern ow_dispatch_actor_win32 : proc
        extern ow_view_transform_win32 : proc
        extern ow_dispatch_node_win32 : proc
        extern ow_selector_reset_win32 : proc
        extern ow_selector_parent_win32 : proc
        extern ow_selector_bind_win32 : proc
        extern ow_selector_attach_win32 : proc
        extern ow_selector_child_win32 : proc
        extern ow_selector_set_win32 : proc
        extern ow_view_offset_win32 : proc
        extern ow_view_basis_win32 : proc
        extern ow_track_step_win32 : proc
        extern ow_track_update_win32 : proc
        extern ow_dispatch_object_frame_win32 : proc
        extern ow_dispatch_object_track_win32 : proc
        extern ow_object_frame_flag_win32 : proc
        extern ow_mission_overlay_enabled_win32 : proc
        extern ow_overlay_set_104_win32 : proc
        extern ow_mission_menu_active_win32 : proc
        extern ow_player_setup_enable_win32 : proc
        extern ow_player_setup_disable_win32 : proc
        extern ow_player_body_win32 : proc
        extern ow_triggers_pause_win32 : proc
        extern ow_triggers_resume_win32 : proc
        extern ow_frame_count_get_win32 : proc
        extern ow_session_exchange_win32 : proc
        extern ow_render_latch_frame_win32 : proc
        extern ow_render_set_range_pair_win32 : proc
        extern ow_render_force_visible_enable_win32 : proc
        extern ow_render_switch_updates_disable_win32 : proc
        extern ow_render_switch_updates_enable_win32 : proc
        extern ow_view_rect_win32 : proc
        extern ow_fog_rgb_win32 : proc
        extern ow_display_fill_view_win32 : proc
        extern ow_render_shift_a_win32 : proc
        extern ow_display_fill_rect_win32 : proc
        extern ow_input_pause_key_win32 : proc
        extern ow_render_shift_b_win32 : proc
        extern ow_render_shift_c_win32 : proc
        extern ow_hud_set_triple_win32 : proc
        extern ow_hud_clear_field_win32 : proc
        extern ow_local_hud_refresh_win32 : proc
        extern ow_hud_prepare_win32 : proc
        extern ow_hud_finish_win32 : proc
        extern ow_hud_clear_win32 : proc
        extern ow_hud_draw_win32 : proc
        extern ow_hud_view_packets_win32 : proc
        extern ow_hud_update_win32 : proc
        extern ow_sound_frame_win32 : proc
        extern ow_sound_frame_38_win32 : proc
        extern ow_sound_frame_positions_win32 : proc
        extern ow_render_part_transform_win32 : proc
        extern ow_render_part_visible_win32 : proc
        extern ow_render_part_head_win32 : proc
        extern ow_render_scale_entry_win32 : proc
        extern ow_render_scale_win32 : proc
        extern ow_render_clip_integer_win32 : proc
        extern ow_sprite_bounds_win32 : proc
        extern ow_mesh_bounds_win32 : proc
        extern ow_sprite_submit_win32 : proc
        extern ow_render_option_win32 : proc
        extern ow_render_collect_win32 : proc
        extern ow_view_words_win32 : proc
        extern ow_view_setup_win32 : proc
        extern ow_part_effects_win32 : proc
        extern ow_prepare_lights_win32 : proc
        extern ow_surface_get_dc_win32 : proc
        extern ow_surface_release_dc_win32 : proc
        extern ow_solid_queue_win32 : proc
        extern ow_solid_fill_mmx_win32 : proc
        extern ow_solid_fill_scalar_win32 : proc
        extern ow_textured_queue_win32 : proc
        extern ow_sw_line_win32 : proc
        extern ow_sw_line_alt_win32 : proc
        extern ow_sw_perspective_lit_win32 : proc
        extern ow_sw_perspective_simple_win32 : proc
        extern ow_sw_perspective_mask_win32 : proc
        extern ow_sw_draw_mmx_mode_win32 : proc
        extern ow_sw_draw_mmx_win32 : proc
        extern ow_sw_draw_scalar_mode_win32 : proc
        extern ow_sw_draw_scalar_win32 : proc
        extern ow_sw_draw_lit_win32 : proc
        extern ow_sw_draw_overlap_win32 : proc
        extern ow_sw_draw_mask_win32 : proc
        extern ow_packet_submit_software_win32 : proc
        extern ow_edge_scan_win32 : proc
        extern ow_edge_ratio_ : proc
        extern ow_edge_prepare_ : proc
        extern ow_packet_submit_d3d_win32 : proc
        extern ow_d3d_set_blend_win32 : proc

        extern ow_impact_reset_win32 : proc
        extern ow_impact_first_free_win32 : proc
        extern ow_impact_spawn_win32 : proc
        extern ow_impact_step_win32 : proc
        extern ow_impact_draw_win32 : proc
        extern ow_node_cycle_win32 : proc
        extern ow_node_bounce_win32 : proc
        extern ow_node_random_win32 : proc
        extern ow_node_weighted_win32 : proc
        extern ow_node_delay_win32 : proc
        extern ow_node_command_win32 : proc
        extern ow_view_parameters_win32 : proc
        extern ow_view_slot_free_win32 : proc
        extern ow_surface_lock_win32 : proc
        extern ow_surface_unlock_win32 : proc
        extern ow_backbuffer_lock_win32 : proc
        extern ow_backbuffer_unlock_win32 : proc
        extern ow_buckets_device_win32 : proc
        extern ow_packet_device_win32 : proc
        extern ow_buckets_d3d_win32 : proc
        extern ow_buckets_begin_win32 : proc
        extern ow_buckets_begin_alt_win32 : proc
        extern ow_buckets_reverse_win32 : proc
        extern ow_buckets_forward_win32 : proc
        extern ow_packet_draw_win32 : proc
        extern ow_buckets_draw_win32 : proc
        extern ow_light_accumulate_win32 : proc ; no args
        extern ow_net_probe_providers_win32 : proc ; EAX obj
        extern ow_motion_read_bvh_win32 : proc ; EAX name
        extern ow_textures_fit_memory_win32 : proc ; no args
        extern ow_render_mesh_win32 : proc ; EAX a0, EDX meshes, EBX count, ECX tex base + 1 stack arg
        extern ow_render_hierarchy_win32 : proc ; EAX obj, EDX root
        extern ow_hierarchy_collide_win32 : proc ; EAX obj, EDX pos, EBX movers, ECX extra
        extern ow_player_take_hit_win32 : proc       ; + 1 stack arg
        extern ow_net_join_win32 : proc            ; EAX obj, EDX src
        extern ow_net_player_reset_4f581c_win32 : proc ; EAX player
        extern ow_net_player_claim_4f5844_win32 : proc ; EAX player
        extern ow_net_player_bump_4f587c_win32 : proc ; EAX player
        extern ow_net_set_str_74_4f7074_win32 : proc ; EAX obj, EDX src
        extern ow_listbox_add_item_win32 : proc   ; EAX record, EDX text
        extern ow_listbox_load_file_win32 : proc  ; EAX record, EDX path
        extern ow_hud_broadcast_text_win32 : proc ; EAX param
        extern ow_stat_add_436764_win32 : proc    ; EAX index, EDX value
        extern ow_stat_add_436778_win32 : proc    ; EAX index, EDX value
        extern ow_stat_add_43678c_win32 : proc    ; EAX/EDX idx, EBX value
        extern ow_stat_add_4367ac_win32 : proc    ; EAX/EDX idx, EBX value
        extern ow_startup_callback_win32 : proc   ; EAX code
        extern ow_input_device_status_win32 : proc
        extern ow_input_poll_win32 : proc
        extern ow_display_get_mode_state_win32 : proc
        extern ow_input_bank_mode_win32 : proc
        extern ow_input_reset_merged_win32 : proc
        extern ow_input_reset_banks_win32 : proc
        extern ow_input_key_read_win32 : proc
        extern ow_input_key_set_win32 : proc
        extern ow_input_key_clear_win32 : proc
        extern ow_input_reset_events_win32 : proc
        extern ow_input_clear_50_win32 : proc
        extern ow_input_clear_8_win32 : proc
        extern ow_display_present_frame_win32 : proc
        extern ow_render_begin_scene_win32 : proc
        extern ow_render_end_scene_win32 : proc
        extern ow_display_release_surfaces_win32 : proc
        extern ow_display_restore_win32 : proc
        extern ow_display_present_win32 : proc
        extern ow_d3d_begin_scene_win32 : proc
        extern ow_d3d_end_scene_win32 : proc
        extern ow_sw_begin_scene_win32 : proc
        extern ow_listbox_layout_win32 : proc
        extern ow_listbox_reset_win32 : proc
        extern ow_listbox_select_win32 : proc
        extern ow_listbox_previous_win32 : proc
        extern ow_listbox_deselect_win32 : proc
        extern ow_listbox_scroll_to_win32 : proc
        extern ow_environment_name_win32 : proc
        extern ow_font_slot_win32 : proc
        extern ow_control_rect_win32 : proc
        extern ow_input_set_keyboard_flag_win32 : proc
        extern ow_sound_activate_win32 : proc
        extern ow_sound_deactivate_win32 : proc
        extern ow_control_pictures_dtor_win32 : proc
        extern ow_textbox_dtor_win32 : proc
        extern ow_live_object_release_win32 : proc
        extern ow_music_stop_win32 : proc
        extern ow_cd_music_stop_win32 : proc
        extern ow_cd_audio_command_win32 : proc
        extern ow_cd_has_audio_tracks_win32 : proc
        extern ow_listbox_scrollbar_setup_win32 : proc
        extern ow_listview_scrollbar_setup_win32 : proc
        extern ow_display_mode_count_win32 : proc
        extern ow_font_text_height_win32 : proc
        extern ow_cd_music_available_win32 : proc
        extern ow_mission_menu_init_win32 : proc
        extern ow_file_size_win32 : proc
        extern ow_qmix_open_wave_search_win32 : proc
        extern ow_pickups_draw_win32 : proc
        extern ow_nuke_clear_win32 : proc
        extern ow_particles_step_win32 : proc
        extern ow_countdown_draw_win32 : proc
        extern ow_text_draw_win32 : proc
        extern ow_hud_view_project_offset_win32 : proc
        extern ow_hud_reticle_win32 : proc
        extern ow_player_camera_update_win32 : proc
        extern ow_view_scale_x_win32 : proc
        extern ow_view_scale_y_win32 : proc
        extern ow_view_dimensions_win32 : proc
        extern ow_view_center_win32 : proc
        extern ow_player_hud_message_push_win32 : proc
        extern ow_hud_msg_set_win32 : proc
        extern ow_player_hud_message_tick_win32 : proc
        extern ow_hud_panel_bg_draw_win32 : proc
        extern ow_hud_overlay_draw_win32 : proc
        extern ow_binding_key_code_win32 : proc
        extern ow_mission_hotkeys_poll_win32 : proc
        extern ow_view_scale_set_4c576c_win32 : proc
        extern ow_view_center_set_4c56b0_win32 : proc
        extern ow_view_frustum_init_4e0d04_win32 : proc
        extern ow_view_zoom_4e11b0_win32 : proc
        extern ow_view_setup_4e1498_win32 : proc
        extern ow_view_transform_4e1750_win32 : proc
        extern ow_input_consume_key_win32 : proc
        extern ow_mission_menu_draw_win32 : proc
        extern ow_mission_menu_input_win32 : proc
        extern ow_mission_menu_update_win32 : proc
        extern ow_particles_draw_win32 : proc
        extern ow_fx_draw_dispatch_win32 : proc
        extern ow_fx_beams_draw_win32 : proc
        extern ow_fx_flares_draw_win32 : proc
        extern ow_fx_stream_spawn_win32 : proc
        extern ow_fx_ribbons_draw_win32 : proc
        extern ow_fx_lightning_draw_win32 : proc
        extern ow_fx_trigger_lightning_draw_win32 : proc
        extern ow_fx_debris_sync_win32 : proc
        extern ow_health_bars_draw_win32 : proc
        extern ow_clip_point_to_rect_win32 : proc
        extern ow_beacon_reticle_draw_win32 : proc
        extern ow_line_packet_draw_clipped_win32 : proc
        extern ow_clip_rect_set_win32 : proc
        extern ow_poly_backface_cull_win32 : proc
        extern ow_sky_geometry_draw_win32 : proc
        extern ow_cos_4c5230_win32 : proc
        extern ow_fps_get_4cc524_win32 : proc
        extern ow_hud_help_close_win32 : proc
        extern ow_hud_set_redraw_5299d0_win32 : proc
        extern ow_hud_icon_set_frames_win32 : proc
        extern ow_hud_damage_level_set_win32 : proc
        extern ow_text_set_fg_rgb_win32 : proc
        extern ow_text_set_bg_rgb_win32 : proc
        extern ow_text_measure_4ed820_win32 : proc
        extern ow_text_style_ctor_win32 : proc
        extern ow_text_style_dtor_win32 : proc
        extern ow_hud_line_draw_clipped_win32 : proc
        extern ow_hud_blip_shape_draw_win32 : proc
        extern ow_clip_line_2d_win32 : proc
        extern ow_hud_bitmap_draw_win32 : proc
        extern ow_hud_weapon_icon_draw_win32 : proc
        extern ow_hud_label_draw_win32 : proc
        extern ow_hud_centered_label_draw_win32 : proc
        extern ow_hud_damage_icon_draw_win32 : proc
        extern ow_hud_bar_draw_win32 : proc
        extern ow_hud_target_brackets_draw_win32 : proc
        extern ow_hud_unit_names_draw_win32 : proc
        extern ow_hud_radar_draw_win32 : proc
        extern ow_hud_overlay_screen_draw_win32 : proc
        extern ow_hud_finish_inner_win32 : proc
        extern ow_hud_draw_inner_win32 : proc
        extern ow_hud_prepare_inner_win32 : proc
        extern ow_hud_stat_update_win32 : proc
        extern ow_entity_slot_426958_win32 : proc
        extern ow_sound_event_loop_win32 : proc
        extern ow_sound_closest2_vec3_win32 : proc
        extern ow_sound_mission7_emitter_win32 : proc
        extern ow_music_cue_set_win32 : proc
        extern ow_music_track_switch_win32 : proc
        extern ow_ambient_sound_tick_win32 : proc
        extern ow_music_state_transition_win32 : proc
        extern ow_music_combat_check_win32 : proc
        extern ow_music_mission_tick_win32 : proc
        extern ow_cd_track_play_segment_win32 : proc
        extern ow_time_mark_us_win32 : proc
        extern ow_qmix_music_play_win32 : proc
        extern ow_qmix_music_get_pos_win32 : proc
        extern ow_qmix_music_set_vol_win32 : proc
        extern ow_qmix_music_stop_win32 : proc
        extern ow_qmix_ambient_play_win32 : proc
        extern ow_qmix_ambient_set_vol_win32 : proc
        extern ow_qmix_ambient_stop_win32 : proc
        extern ow_cd_set_play_range_win32 : proc
        extern ow_cd_status_pos_win32 : proc
        extern ow_cd_status_mode_win32 : proc
        extern ow_cd_music_play_win32 : proc
        extern ow_cd_music_pause_win32 : proc
        extern ow_cd_music_pos_win32 : proc
        extern ow_mixer_set_cd_volume_win32 : proc
        extern ow_mixer_apply_preset_win32 : proc
        extern ow_mixer_set_line_volume_win32 : proc
        extern ow_crt_strstr_win32 : proc
        extern ow_door_anim_tick_win32 : proc
        extern ow_blow_tower_tick_win32 : proc
        extern ow_structure_collapse_reset_win32 : proc
        extern ow_structure_collapse_tick_win32 : proc
        extern ow_vec3_jitter_rand_win32 : proc
        extern ow_patrol_mover_tick_win32 : proc
        extern ow_particle_spawn_vel_win32 : proc
        extern ow_collapse_marker_trigger_win32 : proc
        extern ow_unit_slot_436740_win32 : proc
        extern ow_target_overlay_tick_win32 : proc
        extern ow_net_queue_event4_win32 : proc
        extern ow_powerup_respawn_tick_win32 : proc
        extern ow_player_health_pct_win32 : proc
        extern ow_world_switch_set_state_win32 : proc
        extern ow_vec3_look_angles_win32 : proc
        extern ow_mission_voice_timer_tick_win32 : proc
        extern ow_camera_tick_win32 : proc
        extern ow_camera_wall_clip_win32 : proc
        extern ow_sound_stop_current_win32 : proc
        extern ow_sound_door_pos_get_win32 : proc
        extern ow_sound_special_door_pos_win32 : proc
        extern ow_sound_set_player_pos_win32 : proc
        extern ow_sound_set_player_hp_win32 : proc
        extern ow_sound_set_underwater_win32 : proc
        extern ow_sound_set_splash_state_win32 : proc
        extern ow_sound_emitter_set_pos_win32 : proc
        extern ow_angle_approach_i16_win32 : proc
        extern ow_world_raycast_win32 : proc
        extern ow_frame_dt_sec_win32 : proc
        extern ow_frame_dt_scaled_sec_win32 : proc
        extern ow_anim_node_set_frame_win32 : proc
        extern ow_shatter_collect_tris_win32 : proc
        extern ow_camera_set_look_target_win32 : proc
        extern ow_view_set_angles_win32 : proc
        extern ow_view_set_pos_win32 : proc
        extern ow_shatter_spawn_win32 : proc
        extern ow_shatter_record_parts_win32 : proc
        extern ow_unit_count_get_win32 : proc
        extern ow_squad_waypoint_tick_win32 : proc
        extern ow_squad_abstract_combat_win32 : proc
        extern ow_squad_unmaterialized_order_tick_win32 : proc
        extern ow_units_update_tick_win32 : proc
        extern ow_squad_materialize_win32 : proc
        extern ow_squad_abstract_move_win32 : proc
        extern ow_units_lod_materialize_win32 : proc
        extern ow_squad_acquire_target_win32 : proc
        extern ow_formation_offset_local_win32 : proc
        extern ow_formation_offset_world_win32 : proc
        extern ow_actor_list_count_win32 : proc
        extern ow_actor_list_base_win32 : proc
        extern ow_live_unit_attach_visual_win32 : proc
        extern ow_live_unit_arrived_win32 : proc
        extern ow_actor_bind_node_win32 : proc
        extern ow_actor_set_pos_win32 : proc
        extern ow_actor_set_angles_win32 : proc
        extern ow_nav_point_get_win32 : proc
        extern ow_trigger_event_fire_win32 : proc
        extern ow_mission_unit_find_win32 : proc
        extern ow_proj_env_pool_tick_win32 : proc
        extern ow_trail_ribbon_tick_win32 : proc
        extern ow_homing_mover_tick_win32 : proc
        extern ow_homing_steer_angles_win32 : proc
        extern ow_ballistic_mover_tick_win32 : proc
        extern ow_swarm_mover_tick_win32 : proc
        extern ow_burn_pool_tick_win32 : proc
        extern ow_burn_slot_step_win32 : proc
        extern ow_proj_linear_step_win32 : proc
        extern ow_proj_free_win32 : proc
        extern ow_proj_loop_sound_id_win32 : proc
        extern ow_ballistic_slot_free_win32 : proc
        extern ow_homing_slot_free_win32 : proc
        extern ow_swarm_slot_free_win32 : proc
        extern ow_proj_collide_step_win32 : proc
        extern ow_actor_segment_hit_win32 : proc
        extern ow_ground_height_query_win32 : proc
        extern ow_terrain_height_at_win32 : proc
        extern ow_collide_push_vec_win32 : proc
        extern ow_part_collide_world_win32 : proc
        extern ow_voxel_grid_cell_empty_win32 : proc
        extern ow_vec3_normalize_q12_win32 : proc
        extern ow_proj_world_ray_hit_win32 : proc
        extern ow_world_ray_segment_win32 : proc
        extern ow_world_cell_ray_win32 : proc
        extern ow_ballistic_ground_test_win32 : proc
        extern ow_proj_detonate_win32 : proc
        extern ow_explosion_particle_spawn_win32 : proc
        extern ow_destructible_splash_loop_win32 : proc
        extern ow_player_world_bounds_check_win32 : proc
        extern ow_pickup_find_near_win32 : proc
        extern ow_trigger_player_area_tick_win32 : proc
        extern ow_player_hud_nav_markers_win32 : proc
        extern ow_player_hud_trail_push_win32 : proc
        extern ow_hud_marker_init_win32 : proc
        extern ow_hud_marker_add_win32 : proc
        extern ow_hud_compass_marker_push_win32 : proc
        extern ow_player_aim_origin_set_win32 : proc
        extern ow_auto_target_scan_win32 : proc
        extern ow_target_slot_clear_win32 : proc
        extern ow_target_validate_win32 : proc
        extern ow_reticle_state_set_win32 : proc
        extern ow_target_box_update_win32 : proc
        extern ow_target_box_clear_win32 : proc
        extern ow_weapon_cooldown_tick_win32 : proc
        extern ow_hud_ammo_format_win32 : proc
        extern ow_hud_player_pos_update_win32 : proc
        extern ow_burn_zone_check_win32 : proc
        extern ow_hud_flag_get_win32 : proc
        extern ow_hud_flag_set_win32 : proc
        extern ow_input_action_read_win32 : proc
        extern ow_input_dev_any_pressed_win32 : proc
        extern ow_input_any_move_pressed_win32 : proc
        extern ow_kbd_turn_read_win32 : proc
        extern ow_kbd_walk_read_win32 : proc
        extern ow_kbd_pitch_read_win32 : proc
        extern ow_kbd_airborne_read_win32 : proc
        extern ow_player_angles_integrate_win32 : proc
        extern ow_player_pos_integrate_win32 : proc
        extern ow_player_physics_collide_win32 : proc
        extern ow_world_point_query_win32 : proc
        extern ow_world_query_scale_get_win32 : proc
        extern ow_player_slide_response_win32 : proc
        extern ow_player_anim_posture_step_win32 : proc
        extern ow_action_cheat_dispatch_win32 : proc
        extern ow_player_body_control_tick_win32 : proc
        extern ow_mission_sim_tick_win32 : proc
        extern ow_unit_stats_init_by_type_win32 : proc
        extern ow_player_local_actions_tick_win32 : proc
        extern ow_player_sim_tick_win32 : proc
        extern ow_input_keyboard_flag_win32 : proc
        extern ow_input_merge_keys_win32 : proc
        extern ow_input_joystick_win32 : proc
        extern ow_input_keyboard_win32 : proc
        extern ow_input_pointer_win32 : proc
        extern ow_joystick_refresh_win32 : proc
        extern ow_joystick_button_win32 : proc
        extern ow_joystick_x_pos_win32 : proc
        extern ow_joystick_x_neg_win32 : proc
        extern ow_joystick_y_pos_win32 : proc
        extern ow_joystick_y_neg_win32 : proc
        extern ow_joystick_z_pos_win32 : proc
        extern ow_joystick_z_neg_win32 : proc
        extern ow_joystick_rx_pos_win32 : proc
        extern ow_joystick_rx_neg_win32 : proc
        extern ow_joystick_ry_pos_win32 : proc
        extern ow_joystick_ry_neg_win32 : proc
        extern ow_joystick_rz_pos_win32 : proc
        extern ow_joystick_rz_neg_win32 : proc
        extern ow_joystick_pov_win32 : proc
        extern ow_joystick_caps_win32 : proc
        extern ow_joystick_button_count_win32 : proc
        extern ow_pointer_refresh_win32 : proc
        extern ow_pointer_x_win32 : proc
        extern ow_pointer_y_win32 : proc
        extern ow_pointer_button0_win32 : proc
        extern ow_pointer_button2_win32 : proc
        extern ow_pointer_button1_win32 : proc
        extern ow_input_sequence_win32 : proc
        extern ow_input_read_keys_win32 : proc
        extern ow_input_read_events_win32 : proc
        extern ow_input_clear_merged_key_win32 : proc
        extern ow_input_first_key_win32 : proc
        extern ow_binding_first_joystick_win32 : proc
        extern ow_binding_joystick_win32 : proc
        extern ow_binding_first_key_win32 : proc
        extern ow_binding_keyboard_win32 : proc
        extern ow_binding_first_pointer_win32 : proc
        extern ow_binding_pointer_win32 : proc
        extern ow_input_tree_init_win32 : proc
        extern ow_input_tree_build_win32 : proc
        extern ow_message_pump_win32 : proc
        extern ow_pump_mode_set_win32 : proc
        extern ow_movie_close_win32 : proc
        extern ow_sw_tiles_begin_win32 : proc
        extern ow_sw_tiles_init_win32 : proc
        extern ow_sw_view_setup_win32 : proc
        extern ow_sw_view_select_win32 : proc
        extern ow_sw_tiles_pitch_win32 : proc
        extern ow_sw_target_set_win32 : proc
        extern ow_action_flags_reset_win32 : proc
        extern ow_action_flags_reset_extra_win32 : proc
        extern ow_action_flag_enable_win32 : proc
        extern ow_action_flag_set_win32 : proc
        extern ow_action_flag_get_win32 : proc
        extern ow_action_gate_set_win32 : proc
        extern ow_input_flush_win32 : proc
        extern ow_display_width_win32 : proc
        extern ow_display_height_win32 : proc
        extern ow_display_flip_gdi_win32 : proc
        extern ow_movie_scaling_win32 : proc
        extern ow_movie_place_win32 : proc
        extern ow_movie_open_win32 : proc
        extern ow_movie_start_win32 : proc
        extern ow_movie_seek_win32 : proc
        extern ow_movie_step_win32 : proc
        extern ow_movie_stopped_win32 : proc
        extern ow_movie_play_win32 : proc
        extern ow_movie_playing_win32 : proc
        extern ow_movie_finished_win32 : proc
        extern ow_movie_wait_win32 : proc
        extern ow_transform_basis_win32 : proc
        extern ow_transform_float_basis_win32 : proc
        extern ow_transform_offset_win32 : proc
        extern ow_transform_float_offset_win32 : proc
        extern ow_transform_transpose_win32 : proc
        extern ow_frame_clock_update_win32 : proc
        extern ow_frame_rate_win32 : proc
        extern ow_clip_plane_win32 : proc
        extern ow_display_change_win32 : proc
        extern ow_main_window_win32 : proc
        extern ow_mesh_slot_win32 : proc
        extern ow_display_flip_set_win32 : proc
        extern ow_display_cursor_win32 : proc
        extern ow_sound_request_reset_win32 : proc
        extern ow_sound_device_state_win32 : proc
        extern ow_sound_channel_state_win32 : proc
        extern ow_hierarchy_visible_win32 : proc
        extern ow_input_state_win32 : proc        ; EAX binding, EDX source
        extern ow_dd_enum_modes_win32 : proc      ; __stdcall callback (jmp only)
        extern ow_sound_event_win32 : proc        ; EDX mode
        extern ow_force_field_tick_win32 : proc   ; EDX pos
        extern ow_nearest_track1_win32 : proc     ; EDX pos
        extern ow_nearest_track2_win32 : proc     ; EDX pos
        extern ow_player_spawn_finalize_win32 : proc ; no args
        extern ow_spt_pic_table_add_win32 : proc  ; EDX name
        extern ow_spt_runanimation_body_win32 : proc ; EAX screen, EDX control, EBX buf, ECX stream
        extern ow_spt_transrot_attrs_win32 : proc ; EAX control, EDX keyword, EBX stream
        extern ow_spt_moveto_attrs_win32 : proc   ; EAX control, EDX keyword, EBX stream
        extern ow_spt_animation_body_win32 : proc ; EDX control, EBX buf, ECX stream
        extern ow_spt_object3d_attrs_win32 : proc ; EAX control, EDX keyword, EBX stream
        extern ow_spt_object19_body_win32 : proc  ; EDX control, EBX buf, ECX stream
        extern ow_spt_listview_attrs_win32 : proc ; EAX control, EDX keyword, EBX stream
        extern ow_spt_container_attrs_win32 : proc ; EAX control, EDX keyword, EBX stream
        extern ow_spt_container_body_win32 : proc  ; EDX control, EBX buf, ECX stream
        extern ow_spt_listview_body_win32 : proc  ; EDX control, EBX buf, ECX stream
        extern ow_spt_listbox_body_win32 : proc   ; EDX control, EBX buf, ECX stream
        extern ow_spt_scrollbar_attrs_win32 : proc ; EAX control, EDX keyword, EBX stream
        extern ow_spt_scrollbar_body_win32 : proc  ; EDX control, EBX buf, ECX stream
        extern ow_spt_textbox_attrs_win32 : proc  ; EAX control, EDX keyword, EBX stream
        extern ow_spt_textbox_body_win32 : proc   ; EDX control, EBX buf, ECX stream
        extern ow_spt_button_body_win32 : proc    ; EDX control, EBX buf, ECX stream
        extern ow_spt_toggle_body_win32 : proc    ; EDX control, EBX buf, ECX stream
        extern ow_control_ctor_win32 : proc ; EAX record
        extern ow_label_ctor_win32 : proc   ; EAX record
        extern ow_scrollbar_ctor_win32 : proc ; EAX record
        extern ow_hscrollbar_ctor_win32 : proc ; EAX record
        extern ow_vscrollbar_ctor_win32 : proc ; EAX record
        extern ow_animation_ctor_win32 : proc ; EAX record
        extern ow_textbox_ctor_win32 : proc   ; EAX record
        extern ow_listbox_ctor_win32 : proc   ; EAX record
        extern ow_listview_ctor_win32 : proc  ; EAX record
        extern ow_scrollbar_set_224_win32 : proc ; EAX scrollbar, EDX value
        extern ow_scrollbar_set_228_win32 : proc ; EAX scrollbar, EDX value
        extern ow_scrollbar_set_15c_win32 : proc ; EAX scrollbar, EDX value
        extern ow_scrollbar_layout_a_win32 : proc ; EAX record
        extern ow_scrollbar_layout_b_win32 : proc ; EAX record
        extern ow_listview_item_init_win32 : proc ; EAX record, EDX index
        extern ow_scrollbar_thumb_win32 : proc  ; EAX record
        extern ow_scrollbar_finish_win32 : proc ; EAX record
        extern ow_scrollbar_set_rect_win32 : proc ; EAX/EDX/EBX/ECX + stack h (jmp only)
        extern ow_textbox_finish_win32 : proc   ; EAX record
        extern ow_control_dirty_win32 : proc   ; EAX record
        extern ow_control_sync_win32 : proc    ; EAX record
        extern ow_scrollbar_dirty_win32 : proc ; EAX record
        extern ow_scrollbar_sync_win32 : proc  ; EAX record
        extern ow_container_ctor_win32 : proc ; EAX record
        extern ow_container_finish_win32 : proc ; EAX record
        extern ow_container_add_win32 : proc  ; EAX record, EDX item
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
        extern ow_segment_sphere_win32 : proc
        extern ow_clip_grid_win32 : proc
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
        push    ebx
        push    eax
        call    ow_mul_vec_win32
        pop     eax             ; input matrix survives
        pop     ebx
        mov     edx, [ebx+8]    ; final transformed component
        pop     ecx
        ret
ow_hook_mul_vec_ endp

        public ow_hook_mul_vec_t_
ow_hook_mul_vec_t_ proc near
        push    ecx
        push    ebx
        push    eax
        call    ow_mul_vec_t_win32
        pop     eax             ; input matrix survives
        pop     ebx
        mov     edx, [ebx+8]    ; final transformed component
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
        push    edx
        call    ow_premul_win32
        pop     edx
        mov     eax, edx        ; 0x4C5C1D also returns the destination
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

        public ow_hook_ff_close_wrap_
ow_hook_ff_close_wrap_ proc near
        push    ebx
        call    ow_ff_close_wrap_win32
        pop     ebx
        ret
ow_hook_ff_close_wrap_ endp

        public ow_hook_render_set_clip_range_
ow_hook_render_set_clip_range_ proc near
        call    ow_render_set_clip_range_win32
        ret
ow_hook_render_set_clip_range_ endp

        public ow_hook_render_set_lod_divisor_
ow_hook_render_set_lod_divisor_ proc near
        call    ow_render_set_lod_divisor_win32
        ret
ow_hook_render_set_lod_divisor_ endp


        public ow_hook_nuke_set_position_
ow_hook_nuke_set_position_ proc near
        push    ebx
        call    ow_nuke_set_position_win32
        pop     ebx
        ret
ow_hook_nuke_set_position_ endp

        public ow_hook_nuke_set_level_
ow_hook_nuke_set_level_ proc near
        call    ow_nuke_set_level_win32
        ret
ow_hook_nuke_set_level_ endp

        public ow_hook_d3d_is_enabled_
ow_hook_d3d_is_enabled_ proc near
        call    ow_d3d_is_enabled_win32
        ret
ow_hook_d3d_is_enabled_ endp

        public ow_hook_display_is_565_
ow_hook_display_is_565_ proc near
        call    ow_display_is_565_win32
        ret
ow_hook_display_is_565_ endp

        public ow_hook_render_mode_query_
ow_hook_render_mode_query_ proc near
        call    ow_render_mode_query_win32
        ret
ow_hook_render_mode_query_ endp

        public ow_hook_free_tracked_allocs_
ow_hook_free_tracked_allocs_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_free_tracked_allocs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_free_tracked_allocs_ endp

        public ow_hook_convert_palette_alloc_
ow_hook_convert_palette_alloc_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_convert_palette_alloc_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_convert_palette_alloc_ endp

        public ow_hook_pixel16_to_rgb_
ow_hook_pixel16_to_rgb_ proc near
        push    ebx
        push    edx
        call    ow_pixel16_to_rgb_win32
        pop     edx
        pop     ebx
        ret
ow_hook_pixel16_to_rgb_ endp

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

        public ow_hook_spt_common_
ow_hook_spt_common_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_common_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_common_ endp

        public ow_hook_spt_load_picture_
ow_hook_spt_load_picture_ proc near
        push    esi
        call    ow_spt_load_picture_win32
        pop     esi
        ret
ow_hook_spt_load_picture_ endp

        public ow_hook_spt_parse_pictures_
ow_hook_spt_parse_pictures_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_parse_pictures_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_parse_pictures_ endp

        public ow_hook_spt_button_attrs_
ow_hook_spt_button_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_spt_button_attrs_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_button_attrs_ endp

        public ow_hook_spt_toggle_attrs_
ow_hook_spt_toggle_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_spt_toggle_attrs_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_toggle_attrs_ endp

        public ow_hook_spt_slider_attrs_
ow_hook_spt_slider_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_spt_slider_attrs_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_slider_attrs_ endp

        public ow_hook_spt_listbox_attrs_
ow_hook_spt_listbox_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_listbox_attrs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_listbox_attrs_ endp

        public ow_hook_label_set_text_
ow_hook_label_set_text_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_label_set_text_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_label_set_text_ endp

        public ow_hook_spt_parse_file_
ow_hook_spt_parse_file_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_parse_file_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_spt_parse_file_ endp

        public ow_hook_shell_screen_load_
ow_hook_shell_screen_load_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_shell_screen_load_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_shell_screen_load_ endp

        public ow_hook_live_unit_at_
ow_hook_live_unit_at_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_live_unit_at_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_live_unit_at_ endp

        public ow_hook_player_record_
ow_hook_player_record_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_player_record_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_player_record_ endp

        public ow_hook_world_get_
ow_hook_world_get_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_world_get_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_world_get_ endp

        public ow_hook_set_startup_callback_
ow_hook_set_startup_callback_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_set_startup_callback_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_set_startup_callback_ endp

        public ow_hook_frame_dt_ms_
ow_hook_frame_dt_ms_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_frame_dt_ms_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_frame_dt_ms_ endp

        public ow_hook_frame_scale_get_
ow_hook_frame_scale_get_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_frame_scale_get_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_frame_scale_get_ endp

        public ow_hook_spt_zero8_
ow_hook_spt_zero8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_zero8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_spt_zero8_ endp

        public ow_hook_cd_detect_discs_
ow_hook_cd_detect_discs_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_cd_detect_discs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_cd_detect_discs_ endp

        public ow_hook_cd_get_drive_
ow_hook_cd_get_drive_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_cd_get_drive_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_cd_get_drive_ endp

        public ow_hook_cd_require_disc_
ow_hook_cd_require_disc_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_cd_require_disc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_cd_require_disc_ endp

        public ow_hook_world_clear_ramps_
ow_hook_world_clear_ramps_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_world_clear_ramps_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_world_clear_ramps_ endp

        public ow_hook_sound_play_named_
ow_hook_sound_play_named_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_sound_play_named_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_sound_play_named_ endp

        public ow_hook_voice_play_
ow_hook_voice_play_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_voice_play_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_voice_play_ endp

        public ow_hook_lightning_bolt_spawn_
ow_hook_lightning_bolt_spawn_ proc near
        jmp     ow_lightning_bolt_spawn_win32 ; stack kind arg must stay put: tail-jmp
ow_hook_lightning_bolt_spawn_ endp

        public ow_hook_string_load_
ow_hook_string_load_ proc near
        jmp     ow_string_load_win32 ; __cdecl varargs frame must stay put: tail-jmp
ow_hook_string_load_ endp

        public ow_hook_string_load_args_
ow_hook_string_load_args_ proc near
        jmp     ow_string_load_args_win32 ; __cdecl stack frame must stay put: tail-jmp
ow_hook_string_load_args_ endp

        public ow_hook_ui_message_box_res_
ow_hook_ui_message_box_res_ proc near
        jmp     ow_ui_message_box_res_win32 ; __cdecl varargs frame must stay put: tail-jmp
ow_hook_ui_message_box_res_ endp

        public ow_hook_sound_set_fields_
ow_hook_sound_set_fields_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_sound_set_fields_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_sound_set_fields_ endp

        public ow_hook_sound_event_4b679c_
ow_hook_sound_event_4b679c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_sound_event_4b679c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_sound_event_4b679c_ endp

        public ow_hook_sound_event_4b3544_
ow_hook_sound_event_4b3544_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_sound_event_4b3544_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_sound_event_4b3544_ endp

        public ow_hook_listbox_refresh_
ow_hook_listbox_refresh_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_refresh_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_listbox_refresh_ endp

        public ow_hook_listview_finish_
ow_hook_listview_finish_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_listview_finish_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_listview_finish_ endp

        public ow_hook_scrollbar_rects_48b19c_
ow_hook_scrollbar_rects_48b19c_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_scrollbar_rects_48b19c_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_rects_48b19c_ endp

        public ow_hook_sound_play_
ow_hook_sound_play_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_sound_play_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_sound_play_ endp
        public ow_hook_scrollbar_colour_k0_
ow_hook_scrollbar_colour_k0_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k0_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k0_ endp


        public ow_hook_scrollbar_colour_k1_
ow_hook_scrollbar_colour_k1_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k1_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k1_ endp


        public ow_hook_scrollbar_colour_k2_
ow_hook_scrollbar_colour_k2_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k2_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k2_ endp


        public ow_hook_scrollbar_colour_k3_
ow_hook_scrollbar_colour_k3_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k3_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k3_ endp


        public ow_hook_scrollbar_colour_k4_
ow_hook_scrollbar_colour_k4_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k4_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k4_ endp


        public ow_hook_scrollbar_colour_k5_
ow_hook_scrollbar_colour_k5_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k5_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k5_ endp


        public ow_hook_scrollbar_colour_k6_
ow_hook_scrollbar_colour_k6_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k6_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k6_ endp


        public ow_hook_scrollbar_colour_k7_
ow_hook_scrollbar_colour_k7_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k7_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k7_ endp


        public ow_hook_scrollbar_colour_k8_
ow_hook_scrollbar_colour_k8_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k8_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k8_ endp


        public ow_hook_scrollbar_colour_k9_
ow_hook_scrollbar_colour_k9_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k9_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k9_ endp


        public ow_hook_scrollbar_colour_k10_
ow_hook_scrollbar_colour_k10_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_colour_k10_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_colour_k10_ endp


        public ow_hook_scrollbar_store_170_
ow_hook_scrollbar_store_170_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_170_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_170_ endp


        public ow_hook_scrollbar_store_24c_
ow_hook_scrollbar_store_24c_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_24c_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_24c_ endp


        public ow_hook_scrollbar_store_fc_
ow_hook_scrollbar_store_fc_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_fc_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_fc_ endp


        public ow_hook_scrollbar_store_10c_
ow_hook_scrollbar_store_10c_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_10c_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_10c_ endp


        public ow_hook_scrollbar_store_27c_
ow_hook_scrollbar_store_27c_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_27c_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_27c_ endp


        public ow_hook_scrollbar_store_174_
ow_hook_scrollbar_store_174_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_store_174_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_store_174_ endp


        public ow_hook_scrollbar_pair_ec_
ow_hook_scrollbar_pair_ec_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_pair_ec_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_pair_ec_ endp


        public ow_hook_scrollbar_pair_104_
ow_hook_scrollbar_pair_104_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_pair_104_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_pair_104_ endp


        public ow_hook_scrollbar_pair_140_
ow_hook_scrollbar_pair_140_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_pair_140_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_pair_140_ endp


        public ow_hook_scrollbar_gated_238_
ow_hook_scrollbar_gated_238_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_gated_238_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_scrollbar_gated_238_ endp

        public ow_hook_listbox_colour_k0_
ow_hook_listbox_colour_k0_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k0_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k0_ endp


        public ow_hook_listbox_colour_k1_
ow_hook_listbox_colour_k1_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k1_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k1_ endp


        public ow_hook_listbox_colour_k2_
ow_hook_listbox_colour_k2_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k2_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k2_ endp


        public ow_hook_listbox_colour_k3_
ow_hook_listbox_colour_k3_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k3_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k3_ endp


        public ow_hook_listbox_colour_k4_
ow_hook_listbox_colour_k4_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k4_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k4_ endp


        public ow_hook_listbox_colour_k5_
ow_hook_listbox_colour_k5_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k5_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k5_ endp


        public ow_hook_listbox_colour_k6_
ow_hook_listbox_colour_k6_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k6_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k6_ endp


        public ow_hook_listbox_colour_k7_
ow_hook_listbox_colour_k7_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k7_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k7_ endp


        public ow_hook_listbox_colour_k8_
ow_hook_listbox_colour_k8_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k8_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k8_ endp


        public ow_hook_listbox_colour_k9_
ow_hook_listbox_colour_k9_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_colour_k9_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_colour_k9_ endp


        public ow_hook_listview_colour_k0_
ow_hook_listview_colour_k0_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k0_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k0_ endp


        public ow_hook_listview_colour_k1_
ow_hook_listview_colour_k1_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k1_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k1_ endp


        public ow_hook_listview_colour_k2_
ow_hook_listview_colour_k2_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k2_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k2_ endp


        public ow_hook_listview_colour_k3_
ow_hook_listview_colour_k3_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k3_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k3_ endp


        public ow_hook_listview_colour_k4_
ow_hook_listview_colour_k4_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k4_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k4_ endp


        public ow_hook_listview_colour_k5_
ow_hook_listview_colour_k5_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k5_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k5_ endp


        public ow_hook_listview_colour_k6_
ow_hook_listview_colour_k6_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k6_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k6_ endp


        public ow_hook_listview_colour_k7_
ow_hook_listview_colour_k7_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k7_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k7_ endp


        public ow_hook_listview_colour_k8_
ow_hook_listview_colour_k8_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k8_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k8_ endp


        public ow_hook_listview_colour_k9_
ow_hook_listview_colour_k9_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_colour_k9_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_colour_k9_ endp


        public ow_hook_listbox_quad_
ow_hook_listbox_quad_ proc near
        jmp     ow_listbox_quad_win32 ; stack arg must stay put: tail-jmp
ow_hook_listbox_quad_ endp

        public ow_hook_listview_quad_
ow_hook_listview_quad_ proc near
        jmp     ow_listview_quad_win32 ; stack arg must stay put: tail-jmp
ow_hook_listview_quad_ endp


        public ow_hook_listbox_set_gated_
ow_hook_listbox_set_gated_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_set_gated_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_set_gated_ endp


        public ow_hook_listview_set_gated_
ow_hook_listview_set_gated_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_set_gated_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_set_gated_ endp


        public ow_hook_listbox_store_
ow_hook_listbox_store_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_store_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listbox_store_ endp


        public ow_hook_listview_store_
ow_hook_listview_store_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_listview_store_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_listview_store_ endp


        public ow_hook_sound_load_named_
ow_hook_sound_load_named_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_sound_load_named_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_sound_load_named_ endp
        public ow_hook_textbox_quad_
ow_hook_textbox_quad_ proc near
        jmp     ow_textbox_quad_win32 ; stack arg must stay put: tail-jmp
ow_hook_textbox_quad_ endp


        public ow_hook_textbox_set_473c_
ow_hook_textbox_set_473c_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_set_473c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_set_473c_ endp


        public ow_hook_textbox_set_4750_
ow_hook_textbox_set_4750_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_set_4750_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_set_4750_ endp


        public ow_hook_textbox_set_4758_
ow_hook_textbox_set_4758_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_set_4758_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_set_4758_ endp


        public ow_hook_textbox_colour_bg_normal_
ow_hook_textbox_colour_bg_normal_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_bg_normal_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_bg_normal_ endp


        public ow_hook_textbox_colour_bg_hilight_
ow_hook_textbox_colour_bg_hilight_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_bg_hilight_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_bg_hilight_ endp


        public ow_hook_textbox_colour_bg_focus_
ow_hook_textbox_colour_bg_focus_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_bg_focus_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_bg_focus_ endp


        public ow_hook_textbox_colour_bg_disabled_
ow_hook_textbox_colour_bg_disabled_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_bg_disabled_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_bg_disabled_ endp


        public ow_hook_textbox_colour_text_
ow_hook_textbox_colour_text_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_text_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_text_ endp


        public ow_hook_textbox_colour_hilight_
ow_hook_textbox_colour_hilight_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_hilight_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_hilight_ endp


        public ow_hook_textbox_colour_focus_
ow_hook_textbox_colour_focus_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_focus_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_focus_ endp


        public ow_hook_textbox_colour_disable_
ow_hook_textbox_colour_disable_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_disable_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_disable_ endp


        public ow_hook_textbox_colour_cursor_
ow_hook_textbox_colour_cursor_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_colour_cursor_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_textbox_colour_cursor_ endp


        public ow_hook_textbox_set_text_48c8_
ow_hook_textbox_set_text_48c8_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_set_text_48c8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_set_text_48c8_ endp


        public ow_hook_textbox_get_text_48f8_
ow_hook_textbox_get_text_48f8_ proc near
        push    ebx
        push    esi
        push    edi
        push    ebp
        call    ow_textbox_get_text_48f8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ebx
        ret
ow_hook_textbox_get_text_48f8_ endp


        public ow_hook_local_player_
ow_hook_local_player_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_local_player_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_local_player_ endp

        public ow_hook_net_leader_4367cc_
ow_hook_net_leader_4367cc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_net_leader_4367cc_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_leader_4367cc_ endp

        public ow_hook_game_reset_all_
ow_hook_game_reset_all_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_game_reset_all_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_game_reset_all_ endp

        public ow_hook_display_obj_47adc0_
ow_hook_display_obj_47adc0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_obj_47adc0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_obj_47adc0_ endp

        public ow_hook_global_47adc8_
ow_hook_global_47adc8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_global_47adc8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_global_47adc8_ endp

        public ow_hook_net_game_active_
ow_hook_net_game_active_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_game_active_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_game_active_ endp

        public ow_hook_net_cond_455584_
ow_hook_net_cond_455584_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_cond_455584_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_cond_455584_ endp

        public ow_hook_net_cond_4555a4_
ow_hook_net_cond_4555a4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_cond_4555a4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_cond_4555a4_ endp

        public ow_hook_net_global_4555bc_
ow_hook_net_global_4555bc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_global_4555bc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_global_4555bc_ endp

        public ow_hook_net_field48_4555c4_
ow_hook_net_field48_4555c4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_field48_4555c4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_field48_4555c4_ endp

        public ow_hook_net_field8_4555d0_
ow_hook_net_field8_4555d0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_field8_4555d0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_field8_4555d0_ endp

        public ow_hook_net_find98_4555dc_
ow_hook_net_find98_4555dc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find98_4555dc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find98_4555dc_ endp

        public ow_hook_net_local_player_
ow_hook_net_local_player_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_local_player_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_local_player_ endp

        public ow_hook_net_role_455630_
ow_hook_net_role_455630_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_role_455630_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_role_455630_ endp

        public ow_hook_drive_is_cdrom_
ow_hook_drive_is_cdrom_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_drive_is_cdrom_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_drive_is_cdrom_ endp

        public ow_hook_cd_next_cdrom_drive_
ow_hook_cd_next_cdrom_drive_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_cd_next_cdrom_drive_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_cd_next_cdrom_drive_ endp

        public ow_hook_net_split_4f70e8_
ow_hook_net_split_4f70e8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_split_4f70e8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_split_4f70e8_ endp

        public ow_hook_net_combine_4f7100_
ow_hook_net_combine_4f7100_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_combine_4f7100_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_combine_4f7100_ endp

        public ow_hook_net_lock_4f714c_
ow_hook_net_lock_4f714c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_lock_4f714c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_lock_4f714c_ endp

        public ow_hook_net_unlock_4f7164_
ow_hook_net_unlock_4f7164_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_unlock_4f7164_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_unlock_4f7164_ endp

        public ow_hook_net_find_slot_4f5b44_
ow_hook_net_find_slot_4f5b44_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find_slot_4f5b44_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find_slot_4f5b44_ endp

        public ow_hook_net_find_slot_4f5b78_
ow_hook_net_find_slot_4f5b78_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find_slot_4f5b78_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find_slot_4f5b78_ endp

        public ow_hook_net_find98_4f5ba0_
ow_hook_net_find98_4f5ba0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find98_4f5ba0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find98_4f5ba0_ endp

        public ow_hook_net_find98_4f5bd4_
ow_hook_net_find98_4f5bd4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find98_4f5bd4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find98_4f5bd4_ endp

        public ow_hook_net_find18_4f5c14_
ow_hook_net_find18_4f5c14_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find18_4f5c14_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find18_4f5c14_ endp

        public ow_hook_net_find18_4f5c48_
ow_hook_net_find18_4f5c48_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find18_4f5c48_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find18_4f5c48_ endp

        public ow_hook_net_find0_4f5c88_
ow_hook_net_find0_4f5c88_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find0_4f5c88_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find0_4f5c88_ endp

        public ow_hook_net_findc_4f5cc8_
ow_hook_net_findc_4f5cc8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_findc_4f5cc8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_findc_4f5cc8_ endp

        public ow_hook_net_find10_4f5cfc_
ow_hook_net_find10_4f5cfc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find10_4f5cfc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find10_4f5cfc_ endp

        public ow_hook_net_find10_4f5d3c_
ow_hook_net_find10_4f5d3c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find10_4f5d3c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find10_4f5d3c_ endp

        public ow_hook_net_stride_get_4f5d70_
ow_hook_net_stride_get_4f5d70_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_stride_get_4f5d70_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_stride_get_4f5d70_ endp

        public ow_hook_net_stride_get_4f5dec_
ow_hook_net_stride_get_4f5dec_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_stride_get_4f5dec_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_stride_get_4f5dec_ endp

        public ow_hook_net_find8_4f5e5c_
ow_hook_net_find8_4f5e5c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find8_4f5e5c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find8_4f5e5c_ endp

        public ow_hook_net_find8_4f5e9c_
ow_hook_net_find8_4f5e9c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_find8_4f5e9c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_find8_4f5e9c_ endp

        public ow_hook_net_set8_4f5ed0_
ow_hook_net_set8_4f5ed0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set8_4f5ed0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set8_4f5ed0_ endp

        public ow_hook_net_setc_4f5f00_
ow_hook_net_setc_4f5f00_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_setc_4f5f00_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_setc_4f5f00_ endp

        public ow_hook_net_set10_4f5f30_
ow_hook_net_set10_4f5f30_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set10_4f5f30_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set10_4f5f30_ endp

        public ow_hook_net_set10_4f5f8c_
ow_hook_net_set10_4f5f8c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set10_4f5f8c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set10_4f5f8c_ endp

        public ow_hook_net_mod10_4f5fdc_
ow_hook_net_mod10_4f5fdc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_mod10_4f5fdc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_mod10_4f5fdc_ endp

        public ow_hook_net_mod10_4f6040_
ow_hook_net_mod10_4f6040_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_mod10_4f6040_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_mod10_4f6040_ endp

        public ow_hook_net_stride_set_4f6098_
ow_hook_net_stride_set_4f6098_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_stride_set_4f6098_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_stride_set_4f6098_ endp

        public ow_hook_net_stride_set_4f610c_
ow_hook_net_stride_set_4f610c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_stride_set_4f610c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_stride_set_4f610c_ endp

        public ow_hook_display_select_set_47add0_
ow_hook_display_select_set_47add0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_select_set_47add0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_select_set_47add0_ endp

        public ow_hook_display_select_test_47ade8_
ow_hook_display_select_test_47ade8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_select_test_47ade8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_select_test_47ade8_ endp

        public ow_hook_display_select_test_ne_47adfc_
ow_hook_display_select_test_ne_47adfc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_select_test_ne_47adfc_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_select_test_ne_47adfc_ endp

        public ow_hook_obj_47ae10_
ow_hook_obj_47ae10_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_obj_47ae10_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_obj_47ae10_ endp

        public ow_hook_obj_47ae18_
ow_hook_obj_47ae18_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_obj_47ae18_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_obj_47ae18_ endp

        public ow_hook_savegame_name_482590_
ow_hook_savegame_name_482590_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_savegame_name_482590_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_savegame_name_482590_ endp

        public ow_hook_net_local_id_4555f0_
ow_hook_net_local_id_4555f0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_local_id_4555f0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_local_id_4555f0_ endp

        public ow_hook_net_set_e8_4f6184_
ow_hook_net_set_e8_4f6184_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_e8_4f6184_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_e8_4f6184_ endp

        public ow_hook_net_e8_4f6198_
ow_hook_net_e8_4f6198_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_e8_4f6198_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_e8_4f6198_ endp

        public ow_hook_net_set_68_4f61a0_
ow_hook_net_set_68_4f61a0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_68_4f61a0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_68_4f61a0_ endp

        public ow_hook_net_start_
ow_hook_net_start_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_start_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_start_ endp

        public ow_hook_net_notify_455288_
ow_hook_net_notify_455288_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_notify_455288_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_notify_455288_ endp

        public ow_hook_net_set_slot_4552a4_
ow_hook_net_set_slot_4552a4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_slot_4552a4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_slot_4552a4_ endp

        public ow_hook_net_close_455c84_
ow_hook_net_close_455c84_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_close_455c84_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_close_455c84_ endp

        public ow_hook_file_set_buffer_
ow_hook_file_set_buffer_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_file_set_buffer_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_file_set_buffer_ endp

        public ow_hook_snd_exists_4d2ee4_
ow_hook_snd_exists_4d2ee4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_exists_4d2ee4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_exists_4d2ee4_ endp

        public ow_hook_insert_disc_4d9980_
ow_hook_insert_disc_4d9980_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_insert_disc_4d9980_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_insert_disc_4d9980_ endp

        public ow_hook_nuke_create_4e7020_
ow_hook_nuke_create_4e7020_ proc near
        jmp     ow_nuke_create_4e7020_win32 ; stack arg must stay put: tail-jmp
ow_hook_nuke_create_4e7020_ endp

        public ow_hook_nuke_create_4e70a0_
ow_hook_nuke_create_4e70a0_ proc near
        jmp     ow_nuke_create_4e70a0_win32 ; stack arg must stay put: tail-jmp
ow_hook_nuke_create_4e70a0_ endp

        public ow_hook_nuke_create_4e7138_
ow_hook_nuke_create_4e7138_ proc near
        jmp     ow_nuke_create_4e7138_win32 ; stack args must stay put: tail-jmp
ow_hook_nuke_create_4e7138_ endp

        public ow_hook_time_now_us_
ow_hook_time_now_us_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_time_now_us_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_time_now_us_ endp

        public ow_hook_d3d_set_texture_filter_
ow_hook_d3d_set_texture_filter_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_set_texture_filter_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_set_texture_filter_ endp

        public ow_hook_d3d_release_device_
ow_hook_d3d_release_device_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_release_device_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_release_device_ endp

        public ow_hook_ddraw_get_caps_
ow_hook_ddraw_get_caps_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_ddraw_get_caps_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_ddraw_get_caps_ endp

        public ow_hook_ddraw_create_surface_
ow_hook_ddraw_create_surface_ proc near
        jmp     ow_ddraw_create_surface_win32 ; stack args must stay put: tail-jmp
ow_hook_ddraw_create_surface_ endp

        public ow_hook_ddraw_release_surface_4ef050_
ow_hook_ddraw_release_surface_4ef050_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_ddraw_release_surface_4ef050_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_ddraw_release_surface_4ef050_ endp

        public ow_hook_surface_attach_clipper_
ow_hook_surface_attach_clipper_ proc near
        push    ebx
        mov     ebx, esi
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_surface_attach_clipper_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_surface_attach_clipper_ endp

        public ow_hook_surface_detach_clipper_4ef3d4_
ow_hook_surface_detach_clipper_4ef3d4_ proc near
        push    ebx
        mov     ebx, esi
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_surface_detach_clipper_4ef3d4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_surface_detach_clipper_4ef3d4_ endp

        public ow_hook_d3d_create_device_
ow_hook_d3d_create_device_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_create_device_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_create_device_ endp

        public ow_hook_display_set_mode_
ow_hook_display_set_mode_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_set_mode_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_set_mode_ endp

        public ow_hook_display_create_flip_chain_
ow_hook_display_create_flip_chain_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_create_flip_chain_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_create_flip_chain_ endp

        public ow_hook_display_set_fullscreen_
ow_hook_display_set_fullscreen_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_set_fullscreen_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_set_fullscreen_ endp

        public ow_hook_display_set_windowed_4ef210_
ow_hook_display_set_windowed_4ef210_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_set_windowed_4ef210_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_set_windowed_4ef210_ endp

        public ow_hook_display_surface_pair_4ef2b8_
ow_hook_display_surface_pair_4ef2b8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_surface_pair_4ef2b8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_surface_pair_4ef2b8_ endp

        public ow_hook_display_set_cursor_4ef1f0_
ow_hook_display_set_cursor_4ef1f0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_display_set_cursor_4ef1f0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_set_cursor_4ef1f0_ endp

        public ow_hook_d3d_viewport_setup_
ow_hook_d3d_viewport_setup_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_viewport_setup_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_viewport_setup_ endp

        public ow_hook_d3d_set_background_colour_4f11a0_
ow_hook_d3d_set_background_colour_4f11a0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_set_background_colour_4f11a0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_set_background_colour_4f11a0_ endp

        public ow_hook_d3d_query_
ow_hook_d3d_query_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_query_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_query_ endp

        public ow_hook_d3d_release_all_4f06ac_
ow_hook_d3d_release_all_4f06ac_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_release_all_4f06ac_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_release_all_4f06ac_ endp

        public ow_hook_d3d_get_device_caps_4f06ec_
ow_hook_d3d_get_device_caps_4f06ec_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_d3d_get_device_caps_4f06ec_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_get_device_caps_4f06ec_ endp

        public ow_hook_net_session_update_
ow_hook_net_session_update_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_session_update_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_session_update_ endp

        public ow_hook_net_set_str_f4_4f7088_
ow_hook_net_set_str_f4_4f7088_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_str_f4_4f7088_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_str_f4_4f7088_ endp

        public ow_hook_net_str_f4_4f709c_
ow_hook_net_str_f4_4f709c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_str_f4_4f709c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_str_f4_4f709c_ endp

        public ow_hook_net_set_str_174_4f70a4_
ow_hook_net_set_str_174_4f70a4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_str_174_4f70a4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_str_174_4f70a4_ endp

        public ow_hook_net_str_174_4f70b8_
ow_hook_net_str_174_4f70b8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_str_174_4f70b8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_str_174_4f70b8_ endp

        public ow_hook_net_host_
ow_hook_net_host_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_host_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_host_ endp

        public ow_hook_net_host_4dacec_
ow_hook_net_host_4dacec_ proc near
        jmp     ow_net_host_4dacec_win32 ; stack arg must stay put: tail-jmp
ow_hook_net_host_4dacec_ endp

        public ow_hook_net_init_
ow_hook_net_init_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_init_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_init_ endp

        public ow_hook_net_shutdown_4d9e08_
ow_hook_net_shutdown_4d9e08_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_shutdown_4d9e08_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_shutdown_4d9e08_ endp

        public ow_hook_net_set_name_4d9f08_
ow_hook_net_set_name_4d9f08_ proc near
        jmp     ow_net_set_name_4d9f08_win32 ; original saves ECX/EDX only: tail-jmp
ow_hook_net_set_name_4d9f08_ endp

        public ow_hook_net_name_4d9f1c_
ow_hook_net_name_4d9f1c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_name_4d9f1c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_name_4d9f1c_ endp

        public ow_hook_rand_seed_ptr_
ow_hook_rand_seed_ptr_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_rand_seed_ptr_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_rand_seed_ptr_ endp

        public ow_hook_particle_spawn_
ow_hook_particle_spawn_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_particle_spawn_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_particle_spawn_ endp

        public ow_hook_comet_spawn_
ow_hook_comet_spawn_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_comet_spawn_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_comet_spawn_ endp

        public ow_hook_player_take_hit_
ow_hook_player_take_hit_ proc near
        jmp     ow_player_take_hit_win32 ; stack arg must stay put: tail-jmp
ow_hook_player_take_hit_ endp

        public ow_hook_net_join_
ow_hook_net_join_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_join_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_join_ endp

        public ow_hook_net_player_reset_4f581c_
ow_hook_net_player_reset_4f581c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_player_reset_4f581c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_player_reset_4f581c_ endp

        public ow_hook_net_player_claim_4f5844_
ow_hook_net_player_claim_4f5844_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_player_claim_4f5844_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_player_claim_4f5844_ endp

        public ow_hook_net_player_bump_4f587c_
ow_hook_net_player_bump_4f587c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_player_bump_4f587c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_player_bump_4f587c_ endp

        public ow_hook_net_set_str_74_4f7074_
ow_hook_net_set_str_74_4f7074_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_set_str_74_4f7074_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_set_str_74_4f7074_ endp

        public ow_hook_listbox_add_item_
ow_hook_listbox_add_item_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_add_item_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_listbox_add_item_ endp

        public ow_hook_listbox_load_file_
ow_hook_listbox_load_file_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_load_file_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_listbox_load_file_ endp

        public ow_hook_hud_broadcast_text_
ow_hook_hud_broadcast_text_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        call    ow_hud_broadcast_text_win32
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_hud_broadcast_text_ endp

        public ow_hook_stat_add_436764_
ow_hook_stat_add_436764_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_stat_add_436764_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_stat_add_436764_ endp

        public ow_hook_stat_add_436778_
ow_hook_stat_add_436778_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_stat_add_436778_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_stat_add_436778_ endp

        public ow_hook_stat_add_43678c_
ow_hook_stat_add_43678c_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_stat_add_43678c_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_stat_add_43678c_ endp

        public ow_hook_stat_add_4367ac_
ow_hook_stat_add_4367ac_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_stat_add_4367ac_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_stat_add_4367ac_ endp


        public ow_hook_startup_callback_
ow_hook_startup_callback_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_startup_callback_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_startup_callback_ endp

        ; These adapters return EAX and preserve the other
        ; integer registers. In particular callers keep EDX across poll.
reg_thunk macro entry_name, adapter_name
        public entry_name
entry_name proc near
        push    ebx
        push    ecx
        push    edx
        call    adapter_name
        pop     edx
        pop     ecx
        pop     ebx
        ret
entry_name endp
endm

        ; 4556F8 is a load and tail jump to another load.
        public ow_hook_net_mode_
ow_hook_net_mode_ proc near
        pushfd
        push    ebx
        push    ecx
        push    edx
        call    ow_net_mode_win32
        pop     edx
        pop     ecx
        pop     ebx
        popfd
        ret
ow_hook_net_mode_ endp

        reg_thunk ow_hook_net_slot_status_, ow_net_slot_status_win32

        ; The shifts are the ow_net_rule values in owhook.h. The
        ; reader has no input. The writer takes its value in EAX.
        ; 43568E sets EDX before calling the minutes reader again.
rule_pair macro reader, writer, bit_index
        public reader
reader proc near
        push    ebx
        push    ecx
        push    edx
        mov     eax,bit_index
        call    ow_net_rule_read_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
reader endp

        public writer
writer proc near
        push    ebx
        push    ecx
        push    edx
        mov     edx,bit_index
        call    ow_net_rule_write_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
writer endp
endm

        rule_pair ow_hook_net_rule_byte0_, ow_hook_net_write_byte0_, 0
        rule_pair ow_hook_net_rule_minutes_, ow_hook_net_write_minutes_, 8
        rule_pair ow_hook_net_rule_score_, ow_hook_net_write_score_, 16
        rule_pair ow_hook_net_rule_bit27_, ow_hook_net_write_bit27_, 27
        rule_pair ow_hook_net_rule_bit28_, ow_hook_net_write_bit28_, 28
        rule_pair ow_hook_net_rule_bit29_, ow_hook_net_write_bit29_, 29
        rule_pair ow_hook_net_rule_bit30_, ow_hook_net_write_bit30_, 30
        rule_pair ow_hook_net_rule_bit31_, ow_hook_net_write_bit31_, 31

        reg_thunk ow_hook_current_node_, ow_current_node_win32
        reg_thunk ow_hook_polygon_gradients_, ow_polygon_gradients_win32
        reg_thunk ow_hook_packet_software_, ow_packet_software_win32
        reg_thunk ow_hook_project_corner_, ow_project_corner_win32
        reg_thunk ow_hook_packet_d3d_, ow_packet_d3d_win32
        reg_thunk ow_hook_rgb_to_pixel16_, ow_rgb_to_pixel16_win32
        reg_thunk ow_hook_sprite_point_, ow_sprite_point_win32
        reg_thunk ow_hook_sprite_segment_, ow_sprite_segment_win32
        reg_thunk ow_hook_uv_pair_, ow_uv_pair_win32
        reg_thunk ow_hook_uv_waves_, ow_uv_waves_win32
        reg_thunk ow_hook_sound_queue_init_, ow_sound_queue_init_win32
        reg_thunk ow_hook_sound_first_empty_, ow_sound_first_empty_win32
        reg_thunk ow_hook_sound_count_id_, ow_sound_count_id_win32
        reg_thunk ow_hook_sound_update_, ow_sound_update_win32
        reg_thunk ow_hook_sound_submit_, ow_sound_submit_win32
        reg_thunk ow_hook_sound_stop_request_, ow_sound_stop_request_win32
        reg_thunk ow_hook_sound_clear_slot_, ow_sound_clear_slot_win32
        reg_thunk ow_hook_sound_sweep_, ow_sound_sweep_win32
        reg_thunk ow_hook_sound_flush_slots_, ow_sound_flush_slots_win32
        reg_thunk ow_hook_sound_refresh_, ow_sound_refresh_win32
; Watcom returns a 64-bit integer in EDX:EAX. Both halves are
; observable on the selector paths, so do not restore incoming EDX.
selector_thunk macro entry_name, adapter_name
        public entry_name
entry_name proc near
        push    ebx
        push    ecx
        call    adapter_name
        pop     ecx
        pop     ebx
        ret
entry_name endp
endm

        reg_thunk ow_hook_dispatch_object_, ow_dispatch_object_win32
        reg_thunk ow_hook_dispatch_player_, ow_dispatch_player_win32
        reg_thunk ow_hook_dispatch_actor_, ow_dispatch_actor_win32
        reg_thunk ow_hook_view_transform_, ow_view_transform_win32
        reg_thunk ow_hook_dispatch_node_, ow_dispatch_node_win32
        reg_thunk ow_hook_selector_reset_, ow_selector_reset_win32
        reg_thunk ow_hook_selector_parent_, ow_selector_parent_win32
        selector_thunk ow_hook_selector_bind_, ow_selector_bind_win32
        reg_thunk ow_hook_selector_attach_, ow_selector_attach_win32
        selector_thunk ow_hook_selector_child_, ow_selector_child_win32
        selector_thunk ow_hook_selector_set_, ow_selector_set_win32
        reg_thunk ow_hook_view_offset_, ow_view_offset_win32
        reg_thunk ow_hook_view_basis_, ow_view_basis_win32
        selector_thunk ow_hook_track_step_, ow_track_step_win32
        reg_thunk ow_hook_track_update_, ow_track_update_win32
        reg_thunk ow_hook_dispatch_object_frame_, ow_dispatch_object_frame_win32
        reg_thunk ow_hook_dispatch_object_track_, ow_dispatch_object_track_win32
        reg_thunk ow_hook_object_frame_flag_, ow_object_frame_flag_win32
        reg_thunk ow_hook_mission_overlay_enabled_, ow_mission_overlay_enabled_win32
        reg_thunk ow_hook_overlay_set_104_, ow_overlay_set_104_win32
        reg_thunk ow_hook_mission_menu_active_, ow_mission_menu_active_win32
        reg_thunk ow_hook_player_setup_enable_, ow_player_setup_enable_win32
        reg_thunk ow_hook_player_setup_disable_, ow_player_setup_disable_win32
        reg_thunk ow_hook_player_body_, ow_player_body_win32
        reg_thunk ow_hook_triggers_pause_, ow_triggers_pause_win32
        reg_thunk ow_hook_triggers_resume_, ow_triggers_resume_win32
        reg_thunk ow_hook_frame_count_get_, ow_frame_count_get_win32
        selector_thunk ow_hook_session_exchange_, ow_session_exchange_win32
        reg_thunk ow_hook_render_latch_frame_, ow_render_latch_frame_win32
        reg_thunk ow_hook_render_set_range_pair_, ow_render_set_range_pair_win32
        reg_thunk ow_hook_render_force_visible_enable_, ow_render_force_visible_enable_win32
        reg_thunk ow_hook_render_switch_updates_disable_, ow_render_switch_updates_disable_win32
        reg_thunk ow_hook_render_switch_updates_enable_, ow_render_switch_updates_enable_win32
        reg_thunk ow_hook_view_rect_, ow_view_rect_win32
        reg_thunk ow_hook_fog_rgb_, ow_fog_rgb_win32
        reg_thunk ow_hook_display_fill_view_, ow_display_fill_view_win32
        reg_thunk ow_hook_render_shift_a_, ow_render_shift_a_win32
        reg_thunk ow_hook_display_fill_rect_, ow_display_fill_rect_win32
        reg_thunk ow_hook_input_pause_key_, ow_input_pause_key_win32
        reg_thunk ow_hook_render_shift_b_, ow_render_shift_b_win32
        reg_thunk ow_hook_render_shift_c_, ow_render_shift_c_win32
        selector_thunk ow_hook_hud_set_triple_, ow_hud_set_triple_win32
        reg_thunk ow_hook_hud_clear_field_, ow_hud_clear_field_win32
        reg_thunk ow_hook_local_hud_refresh_, ow_local_hud_refresh_win32
        reg_thunk ow_hook_hud_prepare_, ow_hud_prepare_win32
        reg_thunk ow_hook_hud_finish_, ow_hud_finish_win32
        reg_thunk ow_hook_hud_clear_, ow_hud_clear_win32
        reg_thunk ow_hook_hud_draw_, ow_hud_draw_win32
        reg_thunk ow_hook_hud_view_packets_, ow_hud_view_packets_win32
        reg_thunk ow_hook_hud_update_, ow_hud_update_win32
        reg_thunk ow_hook_sound_frame_, ow_sound_frame_win32
        reg_thunk ow_hook_sound_frame_38_, ow_sound_frame_38_win32
        reg_thunk ow_hook_sound_frame_positions_, ow_sound_frame_positions_win32
        reg_thunk ow_hook_sound_activate_, ow_sound_activate_win32
        reg_thunk ow_hook_sound_deactivate_, ow_sound_deactivate_win32
        selector_thunk ow_hook_control_pictures_dtor_, ow_control_pictures_dtor_win32
        selector_thunk ow_hook_textbox_dtor_, ow_textbox_dtor_win32
        reg_thunk ow_hook_live_object_release_, ow_live_object_release_win32
        reg_thunk ow_hook_music_stop_, ow_music_stop_win32
        reg_thunk ow_hook_cd_music_stop_, ow_cd_music_stop_win32
        reg_thunk ow_hook_cd_audio_command_, ow_cd_audio_command_win32
        selector_thunk ow_hook_cd_has_audio_tracks_, ow_cd_has_audio_tracks_win32
        reg_thunk ow_hook_listbox_scrollbar_setup_, ow_listbox_scrollbar_setup_win32
        reg_thunk ow_hook_listview_scrollbar_setup_, ow_listview_scrollbar_setup_win32
        reg_thunk ow_hook_display_mode_count_, ow_display_mode_count_win32
        reg_thunk ow_hook_font_text_height_, ow_font_text_height_win32
        reg_thunk ow_hook_cd_music_available_, ow_cd_music_available_win32
        reg_thunk ow_hook_mission_menu_init_, ow_mission_menu_init_win32
        reg_thunk ow_hook_file_size_, ow_file_size_win32
        reg_thunk ow_hook_pickups_draw_, ow_pickups_draw_win32
        reg_thunk ow_hook_nuke_clear_, ow_nuke_clear_win32
        reg_thunk ow_hook_particles_step_, ow_particles_step_win32
        reg_thunk ow_hook_countdown_draw_, ow_countdown_draw_win32
        reg_thunk ow_hook_hud_view_project_offset_, ow_hud_view_project_offset_win32
        reg_thunk ow_hook_hud_reticle_, ow_hud_reticle_win32
        reg_thunk ow_hook_player_camera_update_, ow_player_camera_update_win32
        reg_thunk ow_hook_view_scale_x_, ow_view_scale_x_win32
        reg_thunk ow_hook_view_scale_y_, ow_view_scale_y_win32
        reg_thunk ow_hook_view_dimensions_, ow_view_dimensions_win32
        reg_thunk ow_hook_view_center_, ow_view_center_win32
        reg_thunk ow_hook_player_hud_message_push_, ow_player_hud_message_push_win32
        reg_thunk ow_hook_hud_msg_set_, ow_hud_msg_set_win32
        reg_thunk ow_hook_player_hud_message_tick_, ow_player_hud_message_tick_win32
        reg_thunk ow_hook_hud_panel_bg_draw_, ow_hud_panel_bg_draw_win32
        reg_thunk ow_hook_hud_overlay_draw_, ow_hud_overlay_draw_win32
        reg_thunk ow_hook_binding_key_code_, ow_binding_key_code_win32
        reg_thunk ow_hook_mission_hotkeys_poll_, ow_mission_hotkeys_poll_win32
        reg_thunk ow_hook_view_scale_set_4c576c_, ow_view_scale_set_4c576c_win32
        reg_thunk ow_hook_view_center_set_4c56b0_, ow_view_center_set_4c56b0_win32
        reg_thunk ow_hook_view_zoom_4e11b0_, ow_view_zoom_4e11b0_win32
        reg_thunk ow_hook_view_transform_4e1750_, ow_view_transform_4e1750_win32
        reg_thunk ow_hook_input_consume_key_, ow_input_consume_key_win32
        reg_thunk ow_hook_mission_menu_draw_, ow_mission_menu_draw_win32
        reg_thunk ow_hook_mission_menu_input_, ow_mission_menu_input_win32
        reg_thunk ow_hook_mission_menu_update_, ow_mission_menu_update_win32
        reg_thunk ow_hook_particles_draw_, ow_particles_draw_win32
        reg_thunk ow_hook_fx_draw_dispatch_, ow_fx_draw_dispatch_win32
        reg_thunk ow_hook_fx_beams_draw_, ow_fx_beams_draw_win32
        reg_thunk ow_hook_fx_flares_draw_, ow_fx_flares_draw_win32
        reg_thunk ow_hook_fx_stream_spawn_, ow_fx_stream_spawn_win32
        reg_thunk ow_hook_fx_ribbons_draw_, ow_fx_ribbons_draw_win32
        reg_thunk ow_hook_fx_lightning_draw_, ow_fx_lightning_draw_win32
        reg_thunk ow_hook_fx_trigger_lightning_draw_, ow_fx_trigger_lightning_draw_win32
        reg_thunk ow_hook_fx_debris_sync_, ow_fx_debris_sync_win32
        reg_thunk ow_hook_health_bars_draw_, ow_health_bars_draw_win32
        reg_thunk ow_hook_beacon_reticle_draw_, ow_beacon_reticle_draw_win32
        reg_thunk ow_hook_line_packet_draw_clipped_, ow_line_packet_draw_clipped_win32
        reg_thunk ow_hook_clip_rect_set_, ow_clip_rect_set_win32
        reg_thunk ow_hook_poly_backface_cull_, ow_poly_backface_cull_win32
        reg_thunk ow_hook_sky_geometry_draw_, ow_sky_geometry_draw_win32
        reg_thunk ow_hook_cos_4c5230_, ow_cos_4c5230_win32
        reg_thunk ow_hook_fps_get_4cc524_, ow_fps_get_4cc524_win32
        reg_thunk ow_hook_hud_help_close_, ow_hud_help_close_win32
        reg_thunk ow_hook_hud_set_redraw_5299d0_, ow_hud_set_redraw_5299d0_win32
        reg_thunk ow_hook_hud_icon_set_frames_, ow_hud_icon_set_frames_win32
        reg_thunk ow_hook_hud_damage_level_set_, ow_hud_damage_level_set_win32
        reg_thunk ow_hook_text_set_fg_rgb_, ow_text_set_fg_rgb_win32
        reg_thunk ow_hook_text_set_bg_rgb_, ow_text_set_bg_rgb_win32
        reg_thunk ow_hook_text_measure_4ed820_, ow_text_measure_4ed820_win32
        reg_thunk ow_hook_text_style_ctor_, ow_text_style_ctor_win32
        reg_thunk ow_hook_text_style_dtor_, ow_text_style_dtor_win32
        reg_thunk ow_hook_hud_line_draw_clipped_, ow_hud_line_draw_clipped_win32
        reg_thunk ow_hook_hud_bitmap_draw_, ow_hud_bitmap_draw_win32
        reg_thunk ow_hook_hud_weapon_icon_draw_, ow_hud_weapon_icon_draw_win32
        reg_thunk ow_hook_hud_label_draw_, ow_hud_label_draw_win32
        reg_thunk ow_hook_hud_centered_label_draw_, ow_hud_centered_label_draw_win32
        reg_thunk ow_hook_hud_damage_icon_draw_, ow_hud_damage_icon_draw_win32
        reg_thunk ow_hook_hud_bar_draw_, ow_hud_bar_draw_win32
        reg_thunk ow_hook_hud_target_brackets_draw_, ow_hud_target_brackets_draw_win32
        reg_thunk ow_hook_hud_unit_names_draw_, ow_hud_unit_names_draw_win32
        reg_thunk ow_hook_hud_radar_draw_, ow_hud_radar_draw_win32
        reg_thunk ow_hook_hud_overlay_screen_draw_, ow_hud_overlay_screen_draw_win32
        reg_thunk ow_hook_hud_finish_inner_, ow_hud_finish_inner_win32
        reg_thunk ow_hook_hud_draw_inner_, ow_hud_draw_inner_win32
        reg_thunk ow_hook_hud_prepare_inner_, ow_hud_prepare_inner_win32
        reg_thunk ow_hook_hud_stat_update_, ow_hud_stat_update_win32
        reg_thunk ow_hook_entity_slot_426958_, ow_entity_slot_426958_win32
        reg_thunk ow_hook_sound_event_loop_, ow_sound_event_loop_win32
        reg_thunk ow_hook_sound_mission7_emitter_, ow_sound_mission7_emitter_win32
        reg_thunk ow_hook_music_track_switch_, ow_music_track_switch_win32
        reg_thunk ow_hook_ambient_sound_tick_, ow_ambient_sound_tick_win32
        reg_thunk ow_hook_music_state_transition_, ow_music_state_transition_win32
        reg_thunk ow_hook_music_combat_check_, ow_music_combat_check_win32
        reg_thunk ow_hook_music_mission_tick_, ow_music_mission_tick_win32
        reg_thunk ow_hook_cd_track_play_segment_, ow_cd_track_play_segment_win32
        reg_thunk ow_hook_time_mark_us_, ow_time_mark_us_win32
        reg_thunk ow_hook_qmix_music_play_, ow_qmix_music_play_win32
        reg_thunk ow_hook_qmix_music_get_pos_, ow_qmix_music_get_pos_win32
        reg_thunk ow_hook_qmix_music_set_vol_, ow_qmix_music_set_vol_win32
        reg_thunk ow_hook_qmix_music_stop_, ow_qmix_music_stop_win32
        reg_thunk ow_hook_qmix_ambient_play_, ow_qmix_ambient_play_win32
        reg_thunk ow_hook_qmix_ambient_set_vol_, ow_qmix_ambient_set_vol_win32
        reg_thunk ow_hook_qmix_ambient_stop_, ow_qmix_ambient_stop_win32
        reg_thunk ow_hook_cd_set_play_range_, ow_cd_set_play_range_win32
        reg_thunk ow_hook_cd_status_pos_, ow_cd_status_pos_win32
        reg_thunk ow_hook_cd_status_mode_, ow_cd_status_mode_win32
        reg_thunk ow_hook_cd_music_play_, ow_cd_music_play_win32
        reg_thunk ow_hook_cd_music_pause_, ow_cd_music_pause_win32
        reg_thunk ow_hook_cd_music_pos_, ow_cd_music_pos_win32
        reg_thunk ow_hook_mixer_set_cd_volume_, ow_mixer_set_cd_volume_win32
        reg_thunk ow_hook_mixer_apply_preset_, ow_mixer_apply_preset_win32
        reg_thunk ow_hook_mixer_set_line_volume_, ow_mixer_set_line_volume_win32
        reg_thunk ow_hook_crt_strstr_, ow_crt_strstr_win32
        reg_thunk ow_hook_door_anim_tick_, ow_door_anim_tick_win32
        reg_thunk ow_hook_blow_tower_tick_, ow_blow_tower_tick_win32
        reg_thunk ow_hook_structure_collapse_reset_, ow_structure_collapse_reset_win32
        reg_thunk ow_hook_structure_collapse_tick_, ow_structure_collapse_tick_win32
        reg_thunk ow_hook_vec3_jitter_rand_, ow_vec3_jitter_rand_win32
        reg_thunk ow_hook_patrol_mover_tick_, ow_patrol_mover_tick_win32
        reg_thunk ow_hook_particle_spawn_vel_, ow_particle_spawn_vel_win32
        reg_thunk ow_hook_collapse_marker_trigger_, ow_collapse_marker_trigger_win32
        reg_thunk ow_hook_unit_slot_436740_, ow_unit_slot_436740_win32
        reg_thunk ow_hook_target_overlay_tick_, ow_target_overlay_tick_win32
        reg_thunk ow_hook_net_queue_event4_, ow_net_queue_event4_win32
        reg_thunk ow_hook_powerup_respawn_tick_, ow_powerup_respawn_tick_win32
        reg_thunk ow_hook_player_health_pct_, ow_player_health_pct_win32
        reg_thunk ow_hook_world_switch_set_state_, ow_world_switch_set_state_win32
        reg_thunk ow_hook_vec3_look_angles_, ow_vec3_look_angles_win32
        reg_thunk ow_hook_mission_voice_timer_tick_, ow_mission_voice_timer_tick_win32
        reg_thunk ow_hook_camera_tick_, ow_camera_tick_win32
        reg_thunk ow_hook_camera_wall_clip_, ow_camera_wall_clip_win32
        reg_thunk ow_hook_sound_stop_current_, ow_sound_stop_current_win32
        reg_thunk ow_hook_sound_door_pos_get_, ow_sound_door_pos_get_win32
        reg_thunk ow_hook_sound_special_door_pos_, ow_sound_special_door_pos_win32
        reg_thunk ow_hook_sound_set_player_pos_, ow_sound_set_player_pos_win32
        reg_thunk ow_hook_sound_set_player_hp_, ow_sound_set_player_hp_win32
        reg_thunk ow_hook_sound_set_underwater_, ow_sound_set_underwater_win32
        reg_thunk ow_hook_sound_set_splash_state_, ow_sound_set_splash_state_win32
        reg_thunk ow_hook_sound_emitter_set_pos_, ow_sound_emitter_set_pos_win32
        reg_thunk ow_hook_angle_approach_i16_, ow_angle_approach_i16_win32
        reg_thunk ow_hook_frame_dt_sec_, ow_frame_dt_sec_win32
        reg_thunk ow_hook_frame_dt_scaled_sec_, ow_frame_dt_scaled_sec_win32
        reg_thunk ow_hook_anim_node_set_frame_, ow_anim_node_set_frame_win32
        reg_thunk ow_hook_shatter_collect_tris_, ow_shatter_collect_tris_win32
        reg_thunk ow_hook_camera_set_look_target_, ow_camera_set_look_target_win32
        reg_thunk ow_hook_view_set_angles_, ow_view_set_angles_win32
        reg_thunk ow_hook_view_set_pos_, ow_view_set_pos_win32
        reg_thunk ow_hook_shatter_spawn_, ow_shatter_spawn_win32
        reg_thunk ow_hook_shatter_record_parts_, ow_shatter_record_parts_win32
        reg_thunk ow_hook_unit_count_get_, ow_unit_count_get_win32
        reg_thunk ow_hook_squad_waypoint_tick_, ow_squad_waypoint_tick_win32
        reg_thunk ow_hook_squad_abstract_combat_, ow_squad_abstract_combat_win32
        reg_thunk ow_hook_squad_unmaterialized_order_tick_, ow_squad_unmaterialized_order_tick_win32
        reg_thunk ow_hook_units_update_tick_, ow_units_update_tick_win32
        reg_thunk ow_hook_squad_materialize_, ow_squad_materialize_win32
        reg_thunk ow_hook_squad_abstract_move_, ow_squad_abstract_move_win32
        reg_thunk ow_hook_units_lod_materialize_, ow_units_lod_materialize_win32
        reg_thunk ow_hook_squad_acquire_target_, ow_squad_acquire_target_win32
        reg_thunk ow_hook_formation_offset_local_, ow_formation_offset_local_win32
        reg_thunk ow_hook_actor_list_count_, ow_actor_list_count_win32
        reg_thunk ow_hook_actor_list_base_, ow_actor_list_base_win32
        reg_thunk ow_hook_live_unit_attach_visual_, ow_live_unit_attach_visual_win32
        reg_thunk ow_hook_live_unit_arrived_, ow_live_unit_arrived_win32
        reg_thunk ow_hook_actor_bind_node_, ow_actor_bind_node_win32
        reg_thunk ow_hook_actor_set_pos_, ow_actor_set_pos_win32
        reg_thunk ow_hook_actor_set_angles_, ow_actor_set_angles_win32
        reg_thunk ow_hook_nav_point_get_, ow_nav_point_get_win32
        reg_thunk ow_hook_trigger_event_fire_, ow_trigger_event_fire_win32
        reg_thunk ow_hook_mission_unit_find_, ow_mission_unit_find_win32
        reg_thunk ow_hook_trail_ribbon_tick_, ow_trail_ribbon_tick_win32
        reg_thunk ow_hook_homing_mover_tick_, ow_homing_mover_tick_win32
        reg_thunk ow_hook_ballistic_mover_tick_, ow_ballistic_mover_tick_win32
        reg_thunk ow_hook_swarm_mover_tick_, ow_swarm_mover_tick_win32
        reg_thunk ow_hook_proj_free_, ow_proj_free_win32
        reg_thunk ow_hook_proj_loop_sound_id_, ow_proj_loop_sound_id_win32
        reg_thunk ow_hook_ballistic_slot_free_, ow_ballistic_slot_free_win32
        reg_thunk ow_hook_homing_slot_free_, ow_homing_slot_free_win32
        reg_thunk ow_hook_swarm_slot_free_, ow_swarm_slot_free_win32
        reg_thunk ow_hook_proj_collide_step_, ow_proj_collide_step_win32
        reg_thunk ow_hook_ground_height_query_, ow_ground_height_query_win32
        reg_thunk ow_hook_terrain_height_at_, ow_terrain_height_at_win32
        reg_thunk ow_hook_collide_push_vec_, ow_collide_push_vec_win32
        reg_thunk ow_hook_voxel_grid_cell_empty_, ow_voxel_grid_cell_empty_win32
        reg_thunk ow_hook_vec3_normalize_q12_, ow_vec3_normalize_q12_win32
        reg_thunk ow_hook_proj_world_ray_hit_, ow_proj_world_ray_hit_win32
        reg_thunk ow_hook_world_ray_segment_, ow_world_ray_segment_win32
        reg_thunk ow_hook_world_cell_ray_, ow_world_cell_ray_win32
        reg_thunk ow_hook_ballistic_ground_test_, ow_ballistic_ground_test_win32
        reg_thunk ow_hook_proj_detonate_, ow_proj_detonate_win32
        reg_thunk ow_hook_explosion_particle_spawn_, ow_explosion_particle_spawn_win32
        reg_thunk ow_hook_destructible_splash_loop_, ow_destructible_splash_loop_win32

        public ow_hook_proj_env_pool_tick_
ow_hook_proj_env_pool_tick_ proc near
        jmp     ow_proj_env_pool_tick_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_proj_env_pool_tick_ endp

        public ow_hook_homing_steer_angles_
ow_hook_homing_steer_angles_ proc near
        jmp     ow_homing_steer_angles_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_homing_steer_angles_ endp

        public ow_hook_burn_pool_tick_
ow_hook_burn_pool_tick_ proc near
        jmp     ow_burn_pool_tick_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_burn_pool_tick_ endp

        public ow_hook_burn_slot_step_
ow_hook_burn_slot_step_ proc near
        jmp     ow_burn_slot_step_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_burn_slot_step_ endp

        public ow_hook_proj_linear_step_
ow_hook_proj_linear_step_ proc near
        jmp     ow_proj_linear_step_win32 ; 2 stack args (ret 8): tail-jmp
ow_hook_proj_linear_step_ endp

        public ow_hook_actor_segment_hit_
ow_hook_actor_segment_hit_ proc near
        jmp     ow_actor_segment_hit_win32 ; 2 stack args (ret 8): tail-jmp
ow_hook_actor_segment_hit_ endp

        public ow_hook_part_collide_world_
ow_hook_part_collide_world_ proc near
        jmp     ow_part_collide_world_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_part_collide_world_ endp

        reg_thunk ow_hook_player_world_bounds_check_, ow_player_world_bounds_check_win32
        reg_thunk ow_hook_pickup_find_near_, ow_pickup_find_near_win32
        reg_thunk ow_hook_trigger_player_area_tick_, ow_trigger_player_area_tick_win32
        reg_thunk ow_hook_player_hud_nav_markers_, ow_player_hud_nav_markers_win32
        reg_thunk ow_hook_player_hud_trail_push_, ow_player_hud_trail_push_win32
        reg_thunk ow_hook_hud_marker_init_, ow_hud_marker_init_win32
        reg_thunk ow_hook_hud_marker_add_, ow_hud_marker_add_win32
        reg_thunk ow_hook_hud_compass_marker_push_, ow_hud_compass_marker_push_win32
        reg_thunk ow_hook_player_aim_origin_set_, ow_player_aim_origin_set_win32
        reg_thunk ow_hook_target_slot_clear_, ow_target_slot_clear_win32
        reg_thunk ow_hook_reticle_state_set_, ow_reticle_state_set_win32
        reg_thunk ow_hook_target_box_update_, ow_target_box_update_win32
        reg_thunk ow_hook_target_box_clear_, ow_target_box_clear_win32
        reg_thunk ow_hook_weapon_cooldown_tick_, ow_weapon_cooldown_tick_win32
        reg_thunk ow_hook_hud_ammo_format_, ow_hud_ammo_format_win32
        reg_thunk ow_hook_hud_player_pos_update_, ow_hud_player_pos_update_win32
        reg_thunk ow_hook_burn_zone_check_, ow_burn_zone_check_win32
        reg_thunk ow_hook_hud_flag_get_, ow_hud_flag_get_win32
        reg_thunk ow_hook_hud_flag_set_, ow_hud_flag_set_win32
        reg_thunk ow_hook_input_action_read_, ow_input_action_read_win32
        reg_thunk ow_hook_input_dev_any_pressed_, ow_input_dev_any_pressed_win32
        reg_thunk ow_hook_input_any_move_pressed_, ow_input_any_move_pressed_win32
        reg_thunk ow_hook_kbd_turn_read_, ow_kbd_turn_read_win32
        reg_thunk ow_hook_kbd_walk_read_, ow_kbd_walk_read_win32
        reg_thunk ow_hook_kbd_pitch_read_, ow_kbd_pitch_read_win32
        reg_thunk ow_hook_kbd_airborne_read_, ow_kbd_airborne_read_win32
        reg_thunk ow_hook_player_angles_integrate_, ow_player_angles_integrate_win32
        reg_thunk ow_hook_player_pos_integrate_, ow_player_pos_integrate_win32
        reg_thunk ow_hook_player_physics_collide_, ow_player_physics_collide_win32
        reg_thunk ow_hook_world_point_query_, ow_world_point_query_win32
        reg_thunk ow_hook_world_query_scale_get_, ow_world_query_scale_get_win32
        reg_thunk ow_hook_player_slide_response_, ow_player_slide_response_win32
        reg_thunk ow_hook_player_anim_posture_step_, ow_player_anim_posture_step_win32
        reg_thunk ow_hook_action_cheat_dispatch_, ow_action_cheat_dispatch_win32
        reg_thunk ow_hook_player_body_control_tick_, ow_player_body_control_tick_win32
        reg_thunk ow_hook_mission_sim_tick_, ow_mission_sim_tick_win32
        reg_thunk ow_hook_unit_stats_init_by_type_, ow_unit_stats_init_by_type_win32
        reg_thunk ow_hook_player_local_actions_tick_, ow_player_local_actions_tick_win32
        reg_thunk ow_hook_player_sim_tick_, ow_player_sim_tick_win32

        public ow_hook_auto_target_scan_
ow_hook_auto_target_scan_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        push    dword ptr [esp+1ch]  ; float scale (ret 4)
        call    ow_auto_target_scan_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret     4
ow_hook_auto_target_scan_ endp

        public ow_hook_target_validate_
ow_hook_target_validate_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        push    dword ptr [esp+1ch]  ; float scale (ret 4)
        call    ow_target_validate_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret     4
ow_hook_target_validate_ endp

        public ow_hook_formation_offset_world_
ow_hook_formation_offset_world_ proc near
        jmp     ow_formation_offset_world_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_formation_offset_world_ endp

        public ow_hook_world_raycast_
ow_hook_world_raycast_ proc near
        jmp     ow_world_raycast_win32 ; 2 stack args (ret 8): tail-jmp
ow_hook_world_raycast_ endp

        public ow_hook_sound_closest2_vec3_
ow_hook_sound_closest2_vec3_ proc near
        jmp     ow_sound_closest2_vec3_win32 ; 1 stack arg (ret 4): tail-jmp
ow_hook_sound_closest2_vec3_ endp

        public ow_hook_music_cue_set_
ow_hook_music_cue_set_ proc near
        push    edx
        push    ecx
        push    esi
        lea     esi, [esp+10h]       ; 3 saves (12) + retaddr (4) -> &s[0]
        push    esi                  ; 5th __watcall arg (popped by ret 4)
        call    ow_music_cue_set_win32
        pop     esi
        pop     ecx
        pop     edx
        ret     30h                  ; pop 12 caller stack dwords (0x30)
ow_hook_music_cue_set_ endp

        public ow_hook_hud_blip_shape_draw_
ow_hook_hud_blip_shape_draw_ proc near
        jmp     ow_hud_blip_shape_draw_win32 ; 4 stack args (ret 10h): tail-jmp
ow_hook_hud_blip_shape_draw_ endp

        public ow_hook_clip_line_2d_
ow_hook_clip_line_2d_ proc near
        jmp     ow_clip_line_2d_win32 ; 4 stack args (ret 10h): tail-jmp
ow_hook_clip_line_2d_ endp

        public ow_hook_clip_point_to_rect_
ow_hook_clip_point_to_rect_ proc near
        jmp     ow_clip_point_to_rect_win32 ; 3 stack args (ret 0Ch): tail-jmp
ow_hook_clip_point_to_rect_ endp

        public ow_hook_view_frustum_init_4e0d04_
ow_hook_view_frustum_init_4e0d04_ proc near
        push    ebx
        push    ecx
        push    edx
        lea     edx, [esp+16]
        call    ow_view_frustum_init_4e0d04_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     24
ow_hook_view_frustum_init_4e0d04_ endp

        public ow_hook_view_setup_4e1498_
ow_hook_view_setup_4e1498_ proc near
        push    ebx
        push    ecx
        push    edx
        lea     edx, [esp+16]
        call    ow_view_setup_4e1498_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     24
ow_hook_view_setup_4e1498_ endp

        public ow_hook_text_draw_
ow_hook_text_draw_ proc near
        jmp     ow_text_draw_win32      ; 5th arg on stack (ret 4): tail-jmp
ow_hook_text_draw_ endp

        public ow_hook_qmix_open_wave_search_
ow_hook_qmix_open_wave_search_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+20h]     ; arg4 (flags)
        push    dword ptr [esp+20h]     ; arg3 (a3)
        push    dword ptr [esp+20h]     ; arg2 (rel_path)
        push    dword ptr [esp+20h]     ; arg1 (session)
        push    dword ptr [esp+20h]     ; arg0 (obj)
        call    ow_qmix_open_wave_search_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     14h
ow_hook_qmix_open_wave_search_ endp

        public ow_hook_render_part_transform_
ow_hook_render_part_transform_ proc near
        push    ecx
        push    eax
        call    ow_render_part_transform_win32
        pop     ebx
        add     ebx, 18h
        pop     ecx
        ret
ow_hook_render_part_transform_ endp

        selector_thunk ow_hook_render_part_visible_, ow_render_part_visible_win32
        reg_thunk ow_hook_render_part_head_, ow_render_part_head_win32
        reg_thunk ow_hook_render_scale_entry_, ow_render_scale_entry_win32
        reg_thunk ow_hook_render_scale_, ow_render_scale_win32
        reg_thunk ow_hook_render_clip_integer_, ow_render_clip_integer_win32
        selector_thunk ow_hook_sprite_bounds_, ow_sprite_bounds_win32

        public ow_hook_mesh_bounds_
ow_hook_mesh_bounds_ proc near
        jmp     ow_mesh_bounds_win32
ow_hook_mesh_bounds_ endp

        selector_thunk ow_hook_sprite_submit_, ow_sprite_submit_win32
        reg_thunk ow_hook_render_option_, ow_render_option_win32
        selector_thunk ow_hook_render_collect_, ow_render_collect_win32
        reg_thunk ow_hook_view_words_, ow_view_words_win32

        public ow_hook_view_setup_
ow_hook_view_setup_ proc near
        push    ebx
        push    ecx
        push    edx
        lea     edx, [esp+16]
        call    ow_view_setup_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     24
ow_hook_view_setup_ endp

        reg_thunk ow_hook_part_effects_, ow_part_effects_win32
        reg_thunk ow_hook_prepare_lights_, ow_prepare_lights_win32

        public ow_hook_surface_get_dc_
ow_hook_surface_get_dc_ proc near
        push    ecx
        call    ow_surface_get_dc_win32
        mov     ebx, edx
        pop     ecx
        ret
ow_hook_surface_get_dc_ endp


        public ow_hook_surface_release_dc_
ow_hook_surface_release_dc_ proc near
        push    ecx
        call    ow_surface_release_dc_win32
        mov     ebx, edx
        pop     ecx
        ret
ow_hook_surface_release_dc_ endp


        reg_thunk ow_hook_solid_queue_, ow_solid_queue_win32
        reg_thunk ow_hook_solid_fill_mmx_, ow_solid_fill_mmx_win32
        reg_thunk ow_hook_solid_fill_scalar_, ow_solid_fill_scalar_win32
        reg_thunk ow_hook_textured_queue_, ow_textured_queue_win32
        selector_thunk ow_hook_sw_line_, ow_sw_line_win32
        selector_thunk ow_hook_sw_line_alt_, ow_sw_line_alt_win32
        reg_thunk ow_hook_sw_perspective_lit_, ow_sw_perspective_lit_win32
        reg_thunk ow_hook_sw_perspective_simple_, ow_sw_perspective_simple_win32
        reg_thunk ow_hook_sw_perspective_mask_, ow_sw_perspective_mask_win32
        reg_thunk ow_hook_sw_draw_mmx_mode_, ow_sw_draw_mmx_mode_win32
        reg_thunk ow_hook_sw_draw_mmx_, ow_sw_draw_mmx_win32
        reg_thunk ow_hook_sw_draw_scalar_mode_, ow_sw_draw_scalar_mode_win32
        reg_thunk ow_hook_sw_draw_scalar_, ow_sw_draw_scalar_win32
        reg_thunk ow_hook_sw_draw_lit_, ow_sw_draw_lit_win32
        reg_thunk ow_hook_sw_draw_overlap_, ow_sw_draw_overlap_win32
        reg_thunk ow_hook_sw_draw_mask_, ow_sw_draw_mask_win32
        reg_thunk ow_hook_packet_submit_software_, ow_packet_submit_software_win32
        reg_thunk ow_hook_edge_scan_, ow_edge_scan_win32

        public ow_hook_edge_ratio_
ow_hook_edge_ratio_ proc near
        push    ebx
        push    ecx
        call    ow_edge_ratio_
        pop     ecx
        pop     ebx
        ret
ow_hook_edge_ratio_ endp

; 4FB8B4 returns all three of EAX, EDX and EBX.
        public ow_hook_edge_prepare_
ow_hook_edge_prepare_ proc near
        push    ecx
        sub     esp, 4
        mov     ecx, esp
        call    ow_edge_prepare_
        pop     ebx
        pop     ecx
        ret
ow_hook_edge_prepare_ endp

        public ow_hook_packet_submit_d3d_
ow_hook_packet_submit_d3d_ proc near
        push    ebx
        push    ecx
        mov     ebx, ecx
        call    ow_packet_submit_d3d_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_packet_submit_d3d_ endp

        public ow_hook_d3d_set_blend_
ow_hook_d3d_set_blend_ proc near
        push    ebx
        push    ecx
        mov     ebx, ecx
        call    ow_d3d_set_blend_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_d3d_set_blend_ endp

        reg_thunk ow_hook_impact_reset_, ow_impact_reset_win32
        reg_thunk ow_hook_impact_first_free_, ow_impact_first_free_win32
        selector_thunk ow_hook_impact_spawn_, ow_impact_spawn_win32
        reg_thunk ow_hook_impact_step_, ow_impact_step_win32
        selector_thunk ow_hook_impact_draw_, ow_impact_draw_win32
        reg_thunk ow_hook_node_cycle_, ow_node_cycle_win32
        reg_thunk ow_hook_node_bounce_, ow_node_bounce_win32
        reg_thunk ow_hook_node_random_, ow_node_random_win32
        reg_thunk ow_hook_node_weighted_, ow_node_weighted_win32
        selector_thunk ow_hook_node_delay_, ow_node_delay_win32
        selector_thunk ow_hook_node_command_, ow_node_command_win32
        reg_thunk ow_hook_view_parameters_, ow_view_parameters_win32
        reg_thunk ow_hook_view_slot_free_, ow_view_slot_free_win32
        ; 4EEBCC takes a stacked rectangle after the four registers.
        ; The C callee pops its copy and returns success ECX in EDX.
        public ow_hook_surface_lock_
ow_hook_surface_lock_ proc near
        push dword ptr [esp+4]
        call ow_surface_lock_win32
        mov ecx,edx
        mov edx,eax
        mov ebx,[esp+4]
        ret 4
ow_hook_surface_lock_ endp

        ; 437971 relies on cleared EDX for the next unlock at 43797D.
        public ow_hook_surface_unlock_
ow_hook_surface_unlock_ proc near
        push ebx
        push ecx
        call ow_surface_unlock_win32
        pop ecx
        pop ebx
        xor edx,edx
        ret
ow_hook_surface_unlock_ endp

        reg_thunk ow_hook_backbuffer_lock_, ow_backbuffer_lock_win32
        reg_thunk ow_hook_backbuffer_unlock_, ow_backbuffer_unlock_win32
; 0x4F1564 returns the incoming EDI in EAX. Forward the
; caller's value explicitly through the C traversal.
        public ow_hook_buckets_device_
ow_hook_buckets_device_ proc near
        push    ebx
        push    ecx
        push    edx
        mov     edx,edi
        call    ow_buckets_device_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_buckets_device_ endp
; The original single-packet path passes ECX through both mode queries.
packet_thunk macro entry_name, adapter_name
        public entry_name
entry_name proc near
        push    ebx
        push    ecx
        push    edx
        mov     edx, ecx
        call    adapter_name
        pop     edx
        pop     ecx
        pop     ebx
        ret
entry_name endp
endm

        packet_thunk ow_hook_packet_device_, ow_packet_device_win32
; 0x4F1564 returns the incoming EDI in EAX. Forward the
; caller's value explicitly through the C traversal.
        public ow_hook_buckets_d3d_
ow_hook_buckets_d3d_ proc near
        push    ebx
        push    ecx
        mov     ebx,edi
        call    ow_buckets_d3d_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_buckets_d3d_ endp
        selector_thunk ow_hook_buckets_begin_, ow_buckets_begin_win32
        selector_thunk ow_hook_buckets_begin_alt_, ow_buckets_begin_alt_win32
        selector_thunk ow_hook_buckets_reverse_, ow_buckets_reverse_win32
        selector_thunk ow_hook_buckets_forward_, ow_buckets_forward_win32
        packet_thunk ow_hook_packet_draw_, ow_packet_draw_win32
; 0x4F1564 returns the incoming EDI in EAX. Forward the
; caller's value explicitly through the C traversal.
        public ow_hook_buckets_draw_
ow_hook_buckets_draw_ proc near
        push    ebx
        push    ecx
        push    edx
        mov     edx,edi
        call    ow_buckets_draw_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_buckets_draw_ endp
        reg_thunk ow_hook_input_device_status_, ow_input_device_status_win32
        reg_thunk ow_hook_input_poll_, ow_input_poll_win32
        reg_thunk ow_hook_display_get_mode_state_, ow_display_get_mode_state_win32
        reg_thunk ow_hook_input_bank_mode_, ow_input_bank_mode_win32
        reg_thunk ow_hook_input_reset_merged_, ow_input_reset_merged_win32
        reg_thunk ow_hook_input_reset_banks_, ow_input_reset_banks_win32
        reg_thunk ow_hook_input_key_read_, ow_input_key_read_win32
        reg_thunk ow_hook_input_key_set_, ow_input_key_set_win32
        reg_thunk ow_hook_input_key_clear_, ow_input_key_clear_win32
        reg_thunk ow_hook_input_reset_events_, ow_input_reset_events_win32
        reg_thunk ow_hook_input_clear_50_, ow_input_clear_50_win32
        reg_thunk ow_hook_input_clear_8_, ow_input_clear_8_win32


        public ow_hook_display_present_frame_
ow_hook_display_present_frame_ proc near
        push    ebx
        push    ecx
        push    edx
        mov     eax, esi
        call    ow_display_present_frame_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_present_frame_ endp

        reg_thunk ow_hook_render_begin_scene_, ow_render_begin_scene_win32
        reg_thunk ow_hook_render_end_scene_, ow_render_end_scene_win32

        public ow_hook_display_release_surfaces_
ow_hook_display_release_surfaces_ proc near
        push    ebx
        push    ecx
        push    edx
        mov     ebx, esi
        call    ow_display_release_surfaces_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_release_surfaces_ endp

        reg_thunk ow_hook_display_restore_, ow_display_restore_win32

        public ow_hook_display_present_
ow_hook_display_present_ proc near
        push    ebx
        push    ecx
        push    edx
        mov     edx, esi
        call    ow_display_present_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_display_present_ endp

        reg_thunk ow_hook_d3d_begin_scene_, ow_d3d_begin_scene_win32
        reg_thunk ow_hook_d3d_end_scene_, ow_d3d_end_scene_win32
        reg_thunk ow_hook_sw_begin_scene_, ow_sw_begin_scene_win32

        reg_thunk ow_hook_listbox_layout_, ow_listbox_layout_win32
        reg_thunk ow_hook_listbox_reset_, ow_listbox_reset_win32
        reg_thunk ow_hook_listbox_previous_, ow_listbox_previous_win32
        reg_thunk ow_hook_listbox_deselect_, ow_listbox_deselect_win32
        reg_thunk ow_hook_listbox_scroll_to_, ow_listbox_scroll_to_win32

        ; 44B70C has a second result in EDX, including on failure.
        public ow_hook_listbox_select_
ow_hook_listbox_select_ proc near
        push    ebx
        push    ecx
        call    ow_listbox_select_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_listbox_select_ endp

        ; 490DB0 consumes a stacked height. EAX and ECX return
        ; the end of the original scratch array, EDX is base+20h.
        public ow_hook_control_rect_
ow_hook_control_rect_ proc near
        push    eax
        push    ebx
        push    dword ptr [esp+12]
        call    ow_control_rect_win32
        pop     ebx
        pop     edx
        lea     edx,[edx+20h]
        lea     eax,[esp-12]
        mov     ecx,eax
        ret     4
ow_hook_control_rect_ endp

        ; Both the terminating NUL and the slot lookup leave ZF set.
        public ow_hook_environment_name_
ow_hook_environment_name_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_environment_name_win32
        pop     edx
        pop     ecx
        pop     ebx
        cmp     eax,eax
        ret
ow_hook_environment_name_ endp

        public ow_hook_font_slot_
ow_hook_font_slot_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_font_slot_win32
        pop     edx
        pop     ecx
        pop     ebx
        cmp     eax,eax
        ret
ow_hook_font_slot_ endp

        public ow_hook_input_set_keyboard_flag_
ow_hook_input_set_keyboard_flag_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_input_set_keyboard_flag_win32
        movzx   edx,al
        test    edx,edx
        jz      keyboard_flag_done
        cmp     edx,1
keyboard_flag_done:
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_input_set_keyboard_flag_ endp

        reg_thunk ow_hook_input_keyboard_flag_, ow_input_keyboard_flag_win32
        reg_thunk ow_hook_input_merge_keys_, ow_input_merge_keys_win32
        reg_thunk ow_hook_input_joystick_, ow_input_joystick_win32
        reg_thunk ow_hook_input_keyboard_, ow_input_keyboard_win32
        reg_thunk ow_hook_input_pointer_, ow_input_pointer_win32
        reg_thunk ow_hook_joystick_refresh_, ow_joystick_refresh_win32
        reg_thunk ow_hook_joystick_button_, ow_joystick_button_win32
        reg_thunk ow_hook_joystick_x_pos_, ow_joystick_x_pos_win32
        reg_thunk ow_hook_joystick_x_neg_, ow_joystick_x_neg_win32
        reg_thunk ow_hook_joystick_y_pos_, ow_joystick_y_pos_win32
        reg_thunk ow_hook_joystick_y_neg_, ow_joystick_y_neg_win32
        reg_thunk ow_hook_joystick_z_pos_, ow_joystick_z_pos_win32
        reg_thunk ow_hook_joystick_z_neg_, ow_joystick_z_neg_win32
        reg_thunk ow_hook_joystick_rx_pos_, ow_joystick_rx_pos_win32
        reg_thunk ow_hook_joystick_rx_neg_, ow_joystick_rx_neg_win32
        reg_thunk ow_hook_joystick_ry_pos_, ow_joystick_ry_pos_win32
        reg_thunk ow_hook_joystick_ry_neg_, ow_joystick_ry_neg_win32
        reg_thunk ow_hook_joystick_rz_pos_, ow_joystick_rz_pos_win32
        reg_thunk ow_hook_joystick_rz_neg_, ow_joystick_rz_neg_win32

        ; 0x502C0E leaves valid indices multiplied by four in EDX.
        public ow_hook_joystick_pov_
ow_hook_joystick_pov_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_joystick_pov_win32
        pop     edx
        cmp     edx, 4
        jae     pov_done
        shl     edx, 2
pov_done:
        pop     ecx
        pop     ebx
        ret
ow_hook_joystick_pov_ endp

        reg_thunk ow_hook_joystick_caps_, ow_joystick_caps_win32
        reg_thunk ow_hook_joystick_button_count_, ow_joystick_button_count_win32
        reg_thunk ow_hook_pointer_refresh_, ow_pointer_refresh_win32
        reg_thunk ow_hook_pointer_x_, ow_pointer_x_win32
        reg_thunk ow_hook_pointer_y_, ow_pointer_y_win32
        reg_thunk ow_hook_pointer_button0_, ow_pointer_button0_win32
        reg_thunk ow_hook_pointer_button2_, ow_pointer_button2_win32
        reg_thunk ow_hook_pointer_button1_, ow_pointer_button1_win32

        reg_thunk ow_hook_input_sequence_, ow_input_sequence_win32
        reg_thunk ow_hook_input_read_keys_, ow_input_read_keys_win32
        reg_thunk ow_hook_input_read_events_, ow_input_read_events_win32

        reg_thunk ow_hook_input_clear_merged_key_, ow_input_clear_merged_key_win32
        reg_thunk ow_hook_input_first_key_, ow_input_first_key_win32
        reg_thunk ow_hook_binding_first_joystick_, ow_binding_first_joystick_win32
        reg_thunk ow_hook_binding_joystick_, ow_binding_joystick_win32
        reg_thunk ow_hook_binding_first_key_, ow_binding_first_key_win32
        reg_thunk ow_hook_binding_keyboard_, ow_binding_keyboard_win32
        reg_thunk ow_hook_binding_first_pointer_, ow_binding_first_pointer_win32
        reg_thunk ow_hook_binding_pointer_, ow_binding_pointer_win32

        reg_thunk ow_hook_input_tree_init_, ow_input_tree_init_win32
        reg_thunk ow_hook_input_tree_build_, ow_input_tree_build_win32
        reg_thunk ow_hook_message_pump_, ow_message_pump_win32
        reg_thunk ow_hook_pump_mode_set_, ow_pump_mode_set_win32
        reg_thunk ow_hook_movie_close_, ow_movie_close_win32

        reg_thunk ow_hook_sw_tiles_begin_, ow_sw_tiles_begin_win32
        reg_thunk ow_hook_sw_tiles_init_, ow_sw_tiles_init_win32

        public ow_hook_sw_view_setup_
ow_hook_sw_view_setup_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+18h]  ; bottom
        push    dword ptr [esp+18h]  ; top
        push    dword ptr [esp+18h]  ; right
        call    ow_sw_view_setup_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     0ch                  ; discard the three original args
ow_hook_sw_view_setup_ endp

        reg_thunk ow_hook_sw_view_select_, ow_sw_view_select_win32
        reg_thunk ow_hook_sw_tiles_pitch_, ow_sw_tiles_pitch_win32
        reg_thunk ow_hook_sw_target_set_, ow_sw_target_set_win32

        reg_thunk ow_hook_action_flags_reset_, ow_action_flags_reset_win32
        reg_thunk ow_hook_action_flags_reset_extra_, ow_action_flags_reset_extra_win32
        reg_thunk ow_hook_action_flag_enable_, ow_action_flag_enable_win32
        reg_thunk ow_hook_action_flag_set_, ow_action_flag_set_win32
        reg_thunk ow_hook_action_flag_get_, ow_action_flag_get_win32
        reg_thunk ow_hook_action_gate_set_, ow_action_gate_set_win32
        reg_thunk ow_hook_input_flush_, ow_input_flush_win32
        reg_thunk ow_hook_display_width_, ow_display_width_win32
        reg_thunk ow_hook_display_height_, ow_display_height_win32
        reg_thunk ow_hook_display_flip_gdi_, ow_display_flip_gdi_win32
        reg_thunk ow_hook_movie_scaling_, ow_movie_scaling_win32
        reg_thunk ow_hook_movie_place_, ow_movie_place_win32

        public ow_hook_movie_open_
ow_hook_movie_open_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+10h]  ; height
        call    ow_movie_open_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     4
ow_hook_movie_open_ endp

        reg_thunk ow_hook_movie_start_, ow_movie_start_win32
        reg_thunk ow_hook_movie_seek_, ow_movie_seek_win32
        reg_thunk ow_hook_movie_step_, ow_movie_step_win32
        reg_thunk ow_hook_movie_stopped_, ow_movie_stopped_win32

        public ow_hook_movie_play_
ow_hook_movie_play_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+14h]  ; flags
        push    dword ptr [esp+14h]  ; height
        call    ow_movie_play_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret     8
ow_hook_movie_play_ endp

        reg_thunk ow_hook_movie_playing_, ow_movie_playing_win32
        reg_thunk ow_hook_movie_finished_, ow_movie_finished_win32
        reg_thunk ow_hook_movie_wait_, ow_movie_wait_win32

        reg_thunk ow_hook_transform_basis_, ow_transform_basis_win32
        reg_thunk ow_hook_transform_float_basis_, ow_transform_float_basis_win32
        reg_thunk ow_hook_transform_offset_, ow_transform_offset_win32
        reg_thunk ow_hook_transform_float_offset_, ow_transform_float_offset_win32
        public ow_hook_transform_transpose_
ow_hook_transform_transpose_ proc near
        push    ebx
        push    ecx
        call    ow_transform_transpose_win32
        mov     edx, [eax+20h]  ; last source value after the final store
        pop     ecx
        pop     ebx
        ret
ow_hook_transform_transpose_ endp
        reg_thunk ow_hook_frame_clock_update_, ow_frame_clock_update_win32
        reg_thunk ow_hook_frame_rate_, ow_frame_rate_win32
        public ow_hook_clip_plane_
ow_hook_clip_plane_ proc near
        jmp     ow_clip_plane_win32 ; keep the operation on the caller's stack
ow_hook_clip_plane_ endp
        reg_thunk ow_hook_display_change_, ow_display_change_win32
        reg_thunk ow_hook_main_window_, ow_main_window_win32
        reg_thunk ow_hook_mesh_slot_, ow_mesh_slot_win32
        reg_thunk ow_hook_display_flip_set_, ow_display_flip_set_win32
        reg_thunk ow_hook_display_cursor_, ow_display_cursor_win32

        reg_thunk ow_hook_sound_request_reset_, ow_sound_request_reset_win32
        reg_thunk ow_hook_sound_device_state_, ow_sound_device_state_win32
        reg_thunk ow_hook_sound_channel_state_, ow_sound_channel_state_win32
        public ow_hook_hierarchy_visible_
ow_hook_hierarchy_visible_ proc near
        jmp     ow_hierarchy_visible_win32 ; preserve both stack arguments
ow_hook_hierarchy_visible_ endp

        public ow_hook_input_state_
ow_hook_input_state_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_input_state_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_input_state_ endp

        public ow_hook_dd_enum_modes_callback_
ow_hook_dd_enum_modes_callback_ proc near
        jmp     ow_dd_enum_modes_win32 ; __stdcall stack frame must stay put: tail-jmp
ow_hook_dd_enum_modes_callback_ endp

        public ow_hook_sound_event_
ow_hook_sound_event_ proc near
        push    ebx
        push    ecx
        push    esi
        push    ebp
        call    ow_sound_event_win32
        pop     ebp
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_sound_event_ endp

        public ow_hook_force_field_tick_
ow_hook_force_field_tick_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_force_field_tick_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_force_field_tick_ endp

        public ow_hook_nearest_track1_
ow_hook_nearest_track1_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_nearest_track1_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_nearest_track1_ endp

        public ow_hook_nearest_track2_
ow_hook_nearest_track2_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_nearest_track2_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_nearest_track2_ endp

        public ow_hook_player_spawn_finalize_
ow_hook_player_spawn_finalize_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_player_spawn_finalize_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_player_spawn_finalize_ endp

        public ow_hook_spt_pic_table_add_
ow_hook_spt_pic_table_add_ proc near
        push    ebx
        push    ecx
        call    ow_spt_pic_table_add_win32
        pop     ecx
        pop     ebx
        ret
ow_hook_spt_pic_table_add_ endp

        public ow_hook_spt_runanimation_body_
ow_hook_spt_runanimation_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_runanimation_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_runanimation_body_ endp

        public ow_hook_spt_transrot_attrs_
ow_hook_spt_transrot_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_transrot_attrs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_transrot_attrs_ endp

        public ow_hook_spt_moveto_attrs_
ow_hook_spt_moveto_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_moveto_attrs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_moveto_attrs_ endp

        public ow_hook_spt_animation_body_
ow_hook_spt_animation_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_animation_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_animation_body_ endp

        public ow_hook_spt_object3d_attrs_
ow_hook_spt_object3d_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_spt_object3d_attrs_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_object3d_attrs_ endp

        public ow_hook_spt_object19_body_
ow_hook_spt_object19_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_object19_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_object19_body_ endp

        public ow_hook_spt_listview_attrs_
ow_hook_spt_listview_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_listview_attrs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_listview_attrs_ endp

        public ow_hook_spt_container_attrs_
ow_hook_spt_container_attrs_ proc near
        push    ecx
        push    esi
        call    ow_spt_container_attrs_win32
        pop     esi
        pop     ecx
        ret
ow_hook_spt_container_attrs_ endp

        public ow_hook_spt_container_body_
ow_hook_spt_container_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_container_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_container_body_ endp




        public ow_hook_spt_listview_body_
ow_hook_spt_listview_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_listview_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_listview_body_ endp

        public ow_hook_spt_listbox_body_
ow_hook_spt_listbox_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_listbox_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_listbox_body_ endp

        public ow_hook_spt_scrollbar_attrs_
ow_hook_spt_scrollbar_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        call    ow_spt_scrollbar_attrs_win32
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_scrollbar_attrs_ endp

        public ow_hook_spt_scrollbar_body_
ow_hook_spt_scrollbar_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_scrollbar_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_scrollbar_body_ endp

        public ow_hook_spt_textbox_attrs_
ow_hook_spt_textbox_attrs_ proc near
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_spt_textbox_attrs_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        ret
ow_hook_spt_textbox_attrs_ endp

        public ow_hook_spt_textbox_body_
ow_hook_spt_textbox_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_textbox_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_textbox_body_ endp

        public ow_hook_spt_button_body_
ow_hook_spt_button_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_button_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_button_body_ endp

        public ow_hook_spt_toggle_body_
ow_hook_spt_toggle_body_ proc near
        push    esi
        push    edi
        push    ebp
        call    ow_spt_toggle_body_win32
        pop     ebp
        pop     edi
        pop     esi
        ret
ow_hook_spt_toggle_body_ endp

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

        public ow_hook_scrollbar_ctor_
ow_hook_scrollbar_ctor_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_scrollbar_ctor_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_ctor_ endp

        public ow_hook_hscrollbar_ctor_
ow_hook_hscrollbar_ctor_ proc near
        call    ow_hscrollbar_ctor_win32
        ret
ow_hook_hscrollbar_ctor_ endp

        public ow_hook_vscrollbar_ctor_
ow_hook_vscrollbar_ctor_ proc near
        call    ow_vscrollbar_ctor_win32
        ret
ow_hook_vscrollbar_ctor_ endp

        public ow_hook_animation_ctor_
ow_hook_animation_ctor_ proc near
        push    ebx
        push    edx
        call    ow_animation_ctor_win32
        pop     edx
        pop     ebx
        ret
ow_hook_animation_ctor_ endp

        public ow_hook_textbox_ctor_
ow_hook_textbox_ctor_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_textbox_ctor_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_ctor_ endp

        public ow_hook_listbox_ctor_
ow_hook_listbox_ctor_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_listbox_ctor_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_listbox_ctor_ endp

        public ow_hook_listview_ctor_
ow_hook_listview_ctor_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_listview_ctor_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_listview_ctor_ endp

        public ow_hook_scrollbar_set_224_
ow_hook_scrollbar_set_224_ proc near
        call    ow_scrollbar_set_224_win32
        ret
ow_hook_scrollbar_set_224_ endp

        public ow_hook_scrollbar_set_228_
ow_hook_scrollbar_set_228_ proc near
        call    ow_scrollbar_set_228_win32
        ret
ow_hook_scrollbar_set_228_ endp

        public ow_hook_scrollbar_set_15c_
ow_hook_scrollbar_set_15c_ proc near
        call    ow_scrollbar_set_15c_win32
        ret
ow_hook_scrollbar_set_15c_ endp

        public ow_hook_scrollbar_layout_a_
ow_hook_scrollbar_layout_a_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_layout_a_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_layout_a_ endp

        public ow_hook_scrollbar_layout_b_
ow_hook_scrollbar_layout_b_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_layout_b_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_layout_b_ endp

        public ow_hook_listview_item_init_
ow_hook_listview_item_init_ proc near
        push    ebx
        push    ecx
        push    esi
        push    edi
        push    ebp
        call    ow_listview_item_init_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     ecx
        pop     ebx
        ret
ow_hook_listview_item_init_ endp

        public ow_hook_scrollbar_thumb_
ow_hook_scrollbar_thumb_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_scrollbar_thumb_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_thumb_ endp

        public ow_hook_scrollbar_finish_
ow_hook_scrollbar_finish_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_scrollbar_finish_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_finish_ endp

        public ow_hook_scrollbar_set_rect_
ow_hook_scrollbar_set_rect_ proc near
        jmp     ow_scrollbar_set_rect_win32 ; 5th arg on the stack: tail-jmp
ow_hook_scrollbar_set_rect_ endp

        public ow_hook_textbox_finish_
ow_hook_textbox_finish_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_textbox_finish_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_textbox_finish_ endp

        public ow_hook_control_dirty_
ow_hook_control_dirty_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_control_dirty_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_control_dirty_ endp

        public ow_hook_control_sync_
ow_hook_control_sync_ proc near
        push    edx
        call    ow_control_sync_win32
        pop     edx
        ret
ow_hook_control_sync_ endp

        public ow_hook_scrollbar_dirty_
ow_hook_scrollbar_dirty_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        call    ow_scrollbar_dirty_win32
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_scrollbar_dirty_ endp

        public ow_hook_scrollbar_sync_
ow_hook_scrollbar_sync_ proc near
        push    edx
        call    ow_scrollbar_sync_win32
        pop     edx
        ret
ow_hook_scrollbar_sync_ endp

        public ow_hook_container_ctor_
ow_hook_container_ctor_ proc near
        push    ebx
        push    edx
        call    ow_container_ctor_win32
        pop     edx
        pop     ebx
        ret
ow_hook_container_ctor_ endp

        public ow_hook_container_finish_
ow_hook_container_finish_ proc near
        push    ebx
        push    ecx
        push    edx
        call    ow_container_finish_win32
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_container_finish_ endp

        public ow_hook_container_add_
ow_hook_container_add_ proc near
        push    ebx
        call    ow_container_add_win32
        pop     ebx
        ret
ow_hook_container_add_ endp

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

        public ow_hook_segment_sphere_
ow_hook_segment_sphere_ proc near
        push    ecx             ; the original keeps the segment end
        call    ow_segment_sphere_win32
        pop     ecx
        ret
ow_hook_segment_sphere_ endp

        public ow_hook_clip_grid_
ow_hook_clip_grid_ proc near
        jmp     ow_clip_grid_win32 ; Y bounds on the stack, ret 8
ow_hook_clip_grid_ endp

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

        public ow_hook_mission_load_assets_
ow_hook_mission_load_assets_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_mission_load_assets_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_load_assets_ endp

        public ow_hook_net_player_present_455704_
ow_hook_net_player_present_455704_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_player_present_455704_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_player_present_455704_ endp

        public ow_hook_strnicmp_
ow_hook_strnicmp_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_strnicmp_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_strnicmp_ endp

        public ow_hook_snd_load_4d2f20_
ow_hook_snd_load_4d2f20_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_load_4d2f20_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_load_4d2f20_ endp

        public ow_hook_snd_free_4d31d4_
ow_hook_snd_free_4d31d4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_free_4d31d4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_free_4d31d4_ endp

        public ow_hook_snd_channel_done_4d32ac_
ow_hook_snd_channel_done_4d32ac_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_channel_done_4d32ac_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_channel_done_4d32ac_ endp

        public ow_hook_snd_free_callback_4d2ff8_
ow_hook_snd_free_callback_4d2ff8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+18h]  ; copy arg2 over the saves
        push    dword ptr [esp+18h]  ; arg1 (offsets stay 18h per push)
        push    dword ptr [esp+18h]  ; arg0
        call    ow_snd_free_callback_4d2ff8_win32 ; __stdcall pops the copies
        pop     edx
        pop     ecx
        pop     ebx
        ret     0ch                  ; and the real args, like the game
ow_hook_snd_free_callback_4d2ff8_ endp

        public ow_hook_snd_play_4d32e0_
ow_hook_snd_play_4d32e0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_play_4d32e0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_play_4d32e0_ endp

        public ow_hook_snd_stop_4d34f0_
ow_hook_snd_stop_4d34f0_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_snd_stop_4d34f0_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_snd_stop_4d34f0_ endp

        public ow_hook_sin_4c51c4_
ow_hook_sin_4c51c4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_sin_4c51c4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_sin_4c51c4_ endp

        public ow_hook_lightning_sweep_
ow_hook_lightning_sweep_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_lightning_sweep_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_lightning_sweep_ endp

        public ow_hook_player_records_base_472714_
ow_hook_player_records_base_472714_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_player_records_base_472714_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_player_records_base_472714_ endp

        public ow_hook_mission_post_ramps_setup_435668_
ow_hook_mission_post_ramps_setup_435668_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_mission_post_ramps_setup_435668_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_post_ramps_setup_435668_ endp

        public ow_hook_ddraw_init_
ow_hook_ddraw_init_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_ddraw_init_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_ddraw_init_ endp

        public ow_hook_surface_present_4f2bf4_
ow_hook_surface_present_4f2bf4_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_surface_present_4f2bf4_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_surface_present_4f2bf4_ endp

        public ow_hook_dd_enumerate_probe_4f2de8_
ow_hook_dd_enumerate_probe_4f2de8_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_dd_enumerate_probe_4f2de8_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_dd_enumerate_probe_4f2de8_ endp

        public ow_hook_dd_enum_probe_callback_4f2dfc_
ow_hook_dd_enum_probe_callback_4f2dfc_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+1ch]  ; copy arg3 over the saves
        push    dword ptr [esp+1ch]  ; arg2 (offsets stay 1ch per push)
        push    dword ptr [esp+1ch]  ; arg1
        push    dword ptr [esp+1ch]  ; arg0
        call    ow_dd_enum_probe_callback_4f2dfc_win32 ; __stdcall pops the copies
        pop     edx
        pop     ecx
        pop     ebx
        ret     10h                  ; and the real args, like the game
ow_hook_dd_enum_probe_callback_4f2dfc_ endp

        public ow_hook_dpc_tpc_load_named_
ow_hook_dpc_tpc_load_named_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_dpc_tpc_load_named_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_dpc_tpc_load_named_ endp

        public ow_hook_net_build_address_
ow_hook_net_build_address_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_build_address_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_build_address_ endp

        public ow_hook_texture_upload_507c34_
ow_hook_texture_upload_507c34_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_texture_upload_507c34_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_texture_upload_507c34_ endp

        public ow_hook_light_accumulate_
ow_hook_light_accumulate_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_light_accumulate_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_light_accumulate_ endp

        public ow_hook_net_probe_providers_
ow_hook_net_probe_providers_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_net_probe_providers_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_net_probe_providers_ endp

        public ow_hook_motion_read_bvh_
ow_hook_motion_read_bvh_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_motion_read_bvh_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_motion_read_bvh_ endp

        public ow_hook_textures_fit_memory_
ow_hook_textures_fit_memory_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_textures_fit_memory_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_textures_fit_memory_ endp

        public ow_hook_render_mesh_
ow_hook_render_mesh_ proc near
        jmp     ow_render_mesh_win32 ; stack arg must stay put: tail-jmp
ow_hook_render_mesh_ endp

        public ow_hook_render_hierarchy_
ow_hook_render_hierarchy_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_render_hierarchy_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_render_hierarchy_ endp

        public ow_hook_hierarchy_collide_
ow_hook_hierarchy_collide_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_hierarchy_collide_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_hierarchy_collide_ endp

        extern ow_mission_run_win32 : proc ; no args
        public ow_hook_mission_run_
ow_hook_mission_run_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_mission_run_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_run_ endp

        extern ow_main_menu_event_handler_win32 : proc ; __stdcall 4 stack args
        public ow_hook_main_menu_event_handler_
ow_hook_main_menu_event_handler_ proc near
        push    ebx
        push    ecx
        push    edx
        push    dword ptr [esp+1ch]  ; copy arg3 over the saves
        push    dword ptr [esp+1ch]  ; arg2 (offsets stay 1ch per push)
        push    dword ptr [esp+1ch]  ; arg1
        push    dword ptr [esp+1ch]  ; arg0
        call    ow_main_menu_event_handler_win32 ; __stdcall pops the copies
        pop     edx
        pop     ecx
        pop     ebx
        ret     10h                  ; and the real args, like the game
ow_hook_main_menu_event_handler_ endp

        extern ow_mission_loading_screen_win32 : proc ; EAX argc, EDX argv
        public ow_hook_mission_loading_screen_
ow_hook_mission_loading_screen_ proc near
        push    ebx
        push    ecx
        push    edx
        push    esi
        push    edi
        push    ebp
        call    ow_mission_loading_screen_win32
        pop     ebp
        pop     edi
        pop     esi
        pop     edx
        pop     ecx
        pop     ebx
        ret
ow_hook_mission_loading_screen_ endp

_TEXT   ends
        end
