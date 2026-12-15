/* dinput.dll proxy: the hook DLL's load slot.
 *
 * The GOG exe imports exactly one thing from DINPUT.dll
 * (DirectInputCreateA), and GOG's own wrappers occupy ddraw.dll and
 * _inmm.dll, so a proxy dinput.dll dropped beside the exe loads instead of
 * the system one (standard DLL search order), forwards the single import,
 * and installs function hooks on process attach.
 *
 * The proxy only forwards if the host PE checks fail (GOG 1.0
 * timestamp 0x35081BC4). Otherwise install_hooks checks each site
 * separately and skips any whose bytes differ. The log beside the exe,
 * owhook.log, records installation results and selected runtime events.
 * Set OW_CD_FINDER=gog to keep GOG's stub behaviour for
 * the CD finder (always drive A:) instead of the restored original walk.
 *
 * Minimal own Win32 declarations instead of <windows.h>: the file stays
 * auditable and the Watcom build needs no SDK headers beyond its own. */
#include "owhook.h"
#include "phase3_bridge.h"
#include "trace.h"
#include <string.h>

typedef void *ow_handle;
typedef int32_t ow_bool;
typedef uint32_t ow_dword;
typedef int32_t ow_long;

#define OW_STD __stdcall

extern ow_handle OW_STD GetModuleHandleA(const char *name);
extern ow_handle OW_STD LoadLibraryA(const char *name);
extern void *OW_STD GetProcAddress(ow_handle module, const char *name);
extern uint32_t OW_STD GetSystemDirectoryA(char *buf, uint32_t size);
extern uint32_t OW_STD GetModuleFileNameA(ow_handle module, char *buf, uint32_t size);
extern ow_handle OW_STD CreateFileA(const char *name, ow_dword access, ow_dword share,
                                    void *security, ow_dword creation, ow_dword flags,
                                    ow_handle template_file);
extern ow_bool OW_STD WriteFile(ow_handle file, const void *buf, ow_dword bytes,
                                ow_dword *written, void *overlapped);
extern ow_bool OW_STD CloseHandle(ow_handle handle);
extern ow_bool OW_STD VirtualProtect(void *addr, size_t size, ow_dword protect,
                                     ow_dword *old_protect);
extern void * OW_STD VirtualAlloc(void *addr, size_t size, ow_dword type, ow_dword protect);
extern void OW_STD OutputDebugStringA(const char *text);
extern uint32_t OW_STD GetEnvironmentVariableA(const char *name, char *buf, uint32_t size);
extern uint32_t OW_STD GetDriveTypeA(const char *root);
extern ow_dword OW_STD WaitForSingleObject(ow_handle handle, ow_dword ms);
extern int32_t OW_STD GetWindowLongA(ow_handle hwnd, int32_t index);
extern int32_t OW_STD SetWindowLongA(ow_handle hwnd, int32_t index, int32_t value);
extern int32_t OW_STD ShowCursor(int32_t show);
extern ow_bool OW_STD GetClientRect(ow_handle hwnd, void *rect);
extern ow_bool OW_STD ClientToScreen(ow_handle hwnd, void *point);
extern ow_handle OW_STD GetDC(ow_handle hwnd);
extern int32_t OW_STD GetSystemMetrics(int32_t index);
extern int32_t OW_STD GetDeviceCaps(ow_handle hdc, int32_t index);
extern int32_t OW_STD ReleaseDC(ow_handle hwnd, ow_handle hdc);
extern ow_bool OW_STD SetRect(void *rect, int32_t left, int32_t top,
                              int32_t right, int32_t bottom);
extern ow_bool OW_STD OffsetRect(void *rect, int32_t dx, int32_t dy);
extern ow_bool OW_STD IntersectRect(void *dst, const void *a,
                                    const void *b);
extern ow_bool OW_STD GetCursorPos(void *point);
extern ow_bool OW_STD ScreenToClient(ow_handle hwnd, void *point);
extern char * OW_STD lstrcpyA(char *dst, const char *src);
extern ow_bool OW_STD ReleaseMutex(ow_handle handle);
extern ow_bool OW_STD GetVolumeInformationA(const char *root, char *label, ow_dword label_len,
                                            ow_dword *serial, ow_dword *max_len,
                                            ow_dword *flags, char *fs_name, ow_dword fs_len);
extern int32_t OW_STD CompareStringA(ow_dword locale, ow_dword flags,
                                     const char *a, int32_t a_len,
                                     const char *b, int32_t b_len);
extern int32_t OW_STD LoadStringA(ow_handle instance, uint32_t id,
                                  char *buf, int32_t buf_len);
extern ow_handle OW_STD GetStockObject(int32_t what);
extern uint32_t OW_STD SetClassLongA(ow_handle hwnd, int32_t index,
                                     int32_t value);
extern uint32_t OW_STD FormatMessageA(ow_dword flags,
                                      const void *source,
                                      ow_dword msg_id,
                                      ow_dword lang_id, char *buf,
                                      ow_dword size, void *args);
extern int OW_STD wsprintfA(char *out, const char *fmt, ...);
extern ow_bool OW_STD UnmapViewOfFile(const void *view);
extern void *OW_STD LocalFree(void *mem);
extern void *OW_STD LocalAlloc(ow_dword flags, size_t bytes);
extern ow_handle OW_STD FindResourceA(ow_handle module, const char *name,
                                      const char *type);
extern ow_handle OW_STD LoadResource(ow_handle module, ow_handle resinfo);
extern void *OW_STD LockResource(ow_handle resdata);
extern ow_handle OW_STD CreateFileMappingA(ow_handle file, void *security,
                                           ow_dword protect, ow_dword size_high,
                                           ow_dword size_low, const char *name);
extern void *OW_STD MapViewOfFile(ow_handle mapping, ow_dword access,
                                  ow_dword off_high, ow_dword off_low,
                                  size_t bytes);
extern ow_bool OW_STD ReadFile(ow_handle file, void *buf, ow_dword bytes,
                               ow_dword *read_out, void *overlapped);
extern ow_dword OW_STD GetFileSize(ow_handle file, ow_dword *size_high);

#define OW_INVALID_HANDLE ((ow_handle)(intptr_t)-1)
#define OW_GENERIC_WRITE 0x40000000u
#define OW_OPEN_ALWAYS 4u
#define OW_FILE_APPEND 0x0004u
#define OW_PAGE_EXECUTE_READWRITE 0x40u

typedef ow_long (OW_STD *ow_directinputcreatea_fn)(ow_handle instance, ow_dword version,
                                                   void **out, void *outer);
static ow_directinputcreatea_fn real_direct_input_create_a;

/* ---- hook targets (GOG 1.0 virtual addresses; see symbols CSV) ---------- */
#define OW_EXE_TIMESTAMP 0x35081BC4u
#define OW_IMAGE_BASE 0x00400000u
#define OW_CD_FIND_VA 0x004CE89Cu
#define OW_GOG_STUB_VA 0x004CE8A9u /* mov ebx, 'A' */
#define OW_CD_CACHE_VA 0x00FA3478u /* g_cdDriveLetter */

extern void ow_hook_blend(const int16_t *cur, const int16_t *target, int16_t *out, int32_t bits);
extern void ow_hook_channel(int32_t *slot, const void *record, int32_t time, int32_t loop);
extern void ow_hook_root(const void *motion, int16_t *out, int32_t time, int32_t period);
extern int32_t ow_hook_atan2(int32_t y, int32_t x);
extern int32_t ow_hook_approach(int32_t cur, int32_t target,
                                int32_t rate);
extern int32_t ow_hook_approach_diff(int32_t diff, int32_t cur,
                                     int32_t target, int32_t rate);
extern int32_t ow_hook_rand(void);
extern void ow_hook_srand(uint32_t value);
extern int32_t ow_hook_depth_quantize(int32_t depth);
extern void ow_hook_textures_clear(void);
extern int32_t ow_hook_texture_bind(int32_t index);
extern void ow_hook_player_set_field(uint8_t *record,
                                     int32_t value, int32_t field);
extern void ow_hook_mission_end_queue(int32_t kind, int32_t value);
extern void ow_hook_mission_end_queue_clear(void);
extern uint32_t ow_hook_colour_lerp(float a, float b, float c,
                                    uint32_t colour1,
                                    uint32_t colour2);
extern void ow_hook_premul(const int32_t *m, int32_t *out);
extern void ow_hook_xform_f(const void *in, float *out);
extern void ow_hook_xform_f_off(const void *in, float *out);
extern void ow_hook_xform_f16(const void *in, float *out);
extern void ow_hook_project(float *v);
extern void ow_hook_wrap3_i32(void *a);
extern void ow_hook_wrap3_i16(void *a);
extern void ow_hook_wrap_i32(void *a);
extern void ow_hook_wrap_i16(void *a);
extern int32_t ow_hook_cd_find(const char *label); /* thunks.asm, __watcall */
extern int32_t *ow_hook_angles(const int16_t *angles, int32_t *out);
extern void ow_hook_mul_vec(const int32_t *m, const void *v, int32_t *out);
extern void ow_hook_mul_vec_t(const int32_t *m, const void *v, int32_t *out);
extern void ow_hook_mul_vec_i16(const int32_t *m, const void *v, int32_t *out);
extern void ow_hook_normalize(const int32_t *in, const void *out_v, int32_t *out_e);
extern int32_t ow_hook_distance(const int32_t *a, const int32_t *b);
extern void ow_hook_ff_init(ow_ff_archive *arc);
extern ow_ff_slot *ow_hook_ff_open_entry(ow_ff_archive *arc, const char *name);
extern uint32_t ow_hook_ff_read(ow_ff_archive *arc, ow_ff_slot *handle,
                                void *dst, int32_t size);
extern int32_t ow_hook_ff_seek(void *unused_eax, ow_ff_slot *handle,
                               int32_t offset, int32_t whence);
extern void ow_hook_ff_close(ow_ff_archive *arc);
extern ow_ff_archive *ow_hook_ff_close_wrap(ow_ff_archive *arc);
extern void ow_hook_render_set_clip_range(int32_t value);
extern void ow_hook_render_set_lod_divisor(int32_t value);
extern void ow_hook_nuke_set_position(uint8_t *nuke, const int32_t *pos);
extern void ow_hook_nuke_set_level(uint8_t *nuke, int32_t level);
extern int32_t ow_hook_d3d_is_enabled(void);
extern int32_t ow_hook_display_is_565(void);
extern int32_t ow_hook_render_mode_query(void);
extern void ow_hook_free_tracked_allocs(void);
extern int32_t ow_hook_convert_palette_alloc(const void *palette);
extern uint32_t ow_hook_pixel16_to_rgb(uint32_t texel);
extern int32_t ow_hook_ff_close_entry(void *unused_eax, ow_ff_slot *handle);
extern const uint8_t *ow_hook_ff_get_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                                         int32_t offset, int32_t size);
extern int32_t ow_hook_ff_release_ptr(ow_ff_archive *arc, ow_ff_slot *handle,
                                      int32_t offset, int32_t size);
extern int32_t ow_hook_ff_tell(void *unused_eax, ow_ff_slot *handle);
extern int32_t ow_hook_path_join(char *dst, uint32_t dst_size,
                                 const char *dir, const char *name);
extern int32_t ow_hook_ff_open(ow_ff_archive *arc, const char *path,
                               uint32_t max_slots);
extern void ow_hook_ff_set_current(ow_ff_archive *arc);
extern int32_t ow_hook_ff_open_shell(const char *path, uint32_t max_slots);
extern void ow_hook_ff_close_shell(void);
extern int32_t ow_hook_spt_keyword(const char *token);
extern int32_t ow_hook_spt_common(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_load_picture(const char *dir, const char *name, uint32_t *out_slot);
extern void ow_hook_spt_parse_pictures(uint8_t *picset, void *stream, char *namebuf);
extern int32_t ow_hook_spt_button_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_toggle_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_slider_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_listbox_attrs(uint8_t *control, int32_t keyword, void *stream);
extern void ow_hook_label_set_text(uint8_t *control, const char *text);
extern int32_t ow_hook_spt_parse_file(uint8_t *screen, const char *path);
extern int32_t ow_hook_shell_screen_load(uint8_t *screen, const char *path, const void *handler);
extern uint8_t *ow_hook_live_unit_at(int32_t index);
extern uint8_t *ow_hook_player_record(int32_t index);
extern uint8_t *ow_hook_world_get(void);
extern void *ow_hook_set_startup_callback(void *cb);
extern int32_t ow_hook_frame_dt_ms(void);
extern int32_t ow_hook_frame_scale_get(void);
extern void ow_hook_spt_zero8(uint8_t *record);
extern int32_t ow_hook_cd_detect_discs(void);
extern int32_t ow_hook_cd_get_drive(int32_t disc);
extern int32_t ow_hook_cd_require_disc(int32_t disc, int32_t flag);
extern void ow_hook_world_clear_ramps(uint8_t *world);
extern int32_t ow_hook_string_load(void **handle_slot, int32_t id, char *buf, int32_t bufsize);
extern int32_t ow_hook_string_load_args(void **handle_slot, int32_t id, char *buf, int32_t bufsize, const void *args);
extern int32_t ow_hook_ui_message_box_res(int32_t which);
extern void ow_hook_sound_set_fields(int32_t state, int32_t edx_val, int32_t ebx_val);
extern void ow_hook_sound_event_4b679c(int32_t state);
extern void ow_hook_sound_event_4b3544(int32_t state);
extern void ow_hook_listbox_refresh(uint8_t *record);
extern void ow_hook_listview_finish(uint8_t *record);
extern void ow_hook_scrollbar_rects_48b19c(uint8_t *record);
extern void ow_hook_scrollbar_colour_k0(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k1(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k2(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k3(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k4(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k5(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k6(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k7(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k8(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k9(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_colour_k10(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_scrollbar_store_170(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_store_24c(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_store_fc(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_store_10c(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_store_27c(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_store_174(uint8_t *record, int32_t value);
extern void ow_hook_scrollbar_pair_ec(uint8_t *record, int32_t v0, int32_t v1);
extern void ow_hook_scrollbar_pair_104(uint8_t *record, int32_t v0, int32_t v1);
extern void ow_hook_scrollbar_pair_140(uint8_t *record, int32_t v0, int32_t v1);
extern void ow_hook_scrollbar_gated_238(uint8_t *record, int32_t value);
extern void ow_hook_listbox_colour_k0(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k1(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k2(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k3(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k4(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k5(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k6(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k7(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k8(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_colour_k9(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k0(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k1(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k2(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k3(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k4(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k5(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k6(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k7(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k8(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listview_colour_k9(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_listbox_quad(uint8_t *record, int32_t v0, int32_t v1, int32_t v2, int32_t v3);
extern void ow_hook_listview_quad(uint8_t *record, int32_t v0, int32_t v1, int32_t v2, int32_t v3);
extern void ow_hook_listbox_set_gated(uint8_t *record, int32_t value);
extern void ow_hook_listview_set_gated(uint8_t *record, int32_t value);
extern void ow_hook_listbox_store(uint8_t *record, int32_t value);
extern void ow_hook_listview_store(uint8_t *record, int32_t value);
extern void ow_hook_sound_load_named(int32_t unused_eax, const char *name);
extern void ow_hook_textbox_quad(uint8_t *record, int32_t v0, int32_t v1, int32_t v2, int32_t v3);
extern void ow_hook_textbox_set_473c(uint8_t *record, int32_t value);
extern void ow_hook_textbox_set_4750(uint8_t *record, int32_t value);
extern void ow_hook_textbox_set_4758(uint8_t *record, int32_t value);
extern void ow_hook_textbox_colour_bg_normal(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_bg_hilight(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_bg_focus(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_bg_disabled(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_text(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_hilight(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_focus(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_disable(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_colour_cursor(uint8_t *record, int32_t v0, int32_t v1, int32_t v2);
extern void ow_hook_textbox_set_text_48c8(uint8_t *record, const char *text);
extern void ow_hook_textbox_get_text_48f8(uint8_t *record, char *out);
extern int32_t ow_hook_local_player(void);
extern int32_t ow_hook_net_leader_4367cc(int32_t player);
extern void ow_hook_game_reset_all(void);
extern void *ow_hook_display_obj_47adc0(void);
extern int32_t ow_hook_global_47adc8(void);
extern int32_t ow_hook_net_game_active(void);
extern int32_t ow_hook_net_cond_455584(int32_t id);
extern int32_t ow_hook_net_cond_4555a4(void);
extern int32_t ow_hook_net_global_4555bc(void);
extern int32_t ow_hook_net_field48_4555c4(void);
extern int32_t ow_hook_net_field8_4555d0(void);
extern int32_t ow_hook_net_find98_4555dc(int32_t id);
extern int32_t ow_hook_net_role_455630(int32_t id);
extern int32_t ow_hook_drive_is_cdrom(int32_t letter);
extern int32_t ow_hook_cd_next_cdrom_drive(int32_t first);
extern int32_t ow_hook_net_local_player(void);
extern void ow_hook_net_split_4f70e8(uint8_t *obj, int32_t value);
extern int32_t ow_hook_net_combine_4f7100(uint8_t *obj);
extern int32_t ow_hook_net_lock_4f714c(uint8_t *obj);
extern int32_t ow_hook_net_unlock_4f7164(uint8_t *obj);
extern uint8_t *ow_hook_net_find_slot_4f5b44(uint8_t *obj, int32_t id);
extern uint8_t *ow_hook_net_find_slot_4f5b78(uint8_t *obj, int32_t key);
extern uint8_t *ow_hook_net_find98_4f5ba0(uint8_t *obj, int32_t key);
extern uint8_t *ow_hook_net_find98_4f5bd4(uint8_t *obj, int32_t id);
extern uint8_t *ow_hook_net_find18_4f5c14(uint8_t *obj, int32_t key);
extern uint8_t *ow_hook_net_find18_4f5c48(uint8_t *obj, int32_t id);
extern int32_t ow_hook_net_find0_4f5c88(uint8_t *obj, int32_t id);
extern int32_t ow_hook_net_findc_4f5cc8(uint8_t *obj, int32_t key);
extern int32_t ow_hook_net_find10_4f5cfc(uint8_t *obj, int32_t id);
extern int32_t ow_hook_net_find10_4f5d3c(uint8_t *obj, int32_t key);
extern int32_t ow_hook_net_stride_get_4f5d70(uint8_t *obj, int32_t id, int32_t sel);
extern int32_t ow_hook_net_stride_get_4f5dec(uint8_t *obj, int32_t key, int32_t sel);
extern int32_t ow_hook_net_find8_4f5e5c(uint8_t *obj, int32_t id);
extern int32_t ow_hook_net_find8_4f5e9c(uint8_t *obj, int32_t key);
extern int32_t ow_hook_net_set8_4f5ed0(uint8_t *obj, int32_t key, int32_t value);
extern int32_t ow_hook_net_setc_4f5f00(uint8_t *obj, int32_t key, int32_t value);
extern int32_t ow_hook_net_set10_4f5f30(uint8_t *obj, int32_t id, int32_t value, int32_t flag);
extern int32_t ow_hook_net_set10_4f5f8c(uint8_t *obj, int32_t key, int32_t value, int32_t flag);
extern int32_t ow_hook_net_mod10_4f5fdc(uint8_t *obj, int32_t id, int32_t value, int32_t flag);
extern int32_t ow_hook_net_mod10_4f6040(uint8_t *obj, int32_t key, int32_t value, int32_t flag);
extern int32_t ow_hook_net_stride_set_4f6098(uint8_t *obj, int32_t id, int32_t sel, int32_t value);
extern int32_t ow_hook_net_stride_set_4f610c(uint8_t *obj, int32_t key, int32_t sel, int32_t value);
extern int32_t ow_hook_display_select_set_47add0(int32_t which);
extern int32_t ow_hook_display_select_test_47ade8(void);
extern int32_t ow_hook_display_select_test_ne_47adfc(void);
extern void *ow_hook_obj_47ae10(void);
extern void *ow_hook_obj_47ae18(void);
extern char *ow_hook_savegame_name_482590(char *dst);
extern int32_t ow_hook_net_local_id_4555f0(void);
extern char *ow_hook_net_set_e8_4f6184(uint8_t *obj, const char *src);
extern uint8_t *ow_hook_net_e8_4f6198(uint8_t *obj);
extern char *ow_hook_net_set_68_4f61a0(uint8_t *obj, const char *src);
extern int32_t ow_hook_net_start(void);
extern int32_t ow_hook_net_notify_455288(int32_t eax_in);
extern int32_t ow_hook_net_set_slot_4552a4(int32_t value);
extern int32_t ow_hook_net_close_455c84(int32_t a, int32_t d, int32_t b);
extern int32_t ow_hook_file_set_buffer(int32_t buffer, int32_t size);
extern int32_t ow_hook_snd_exists_4d2ee4(int32_t eax_in, int32_t id);
extern int32_t ow_hook_insert_disc_4d9980(int32_t eax_in);
extern uint8_t *ow_hook_nuke_create_4e7020(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0);
extern uint8_t *ow_hook_nuke_create_4e70a0(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0);
extern uint8_t *ow_hook_nuke_create_4e7138(const int32_t *pos_a, const int32_t *pos_b, int32_t ebx_in, int32_t ecx_in, int32_t stack0, int32_t stack1, int32_t stack2);
extern int32_t ow_hook_time_now_us(void);
extern int32_t ow_hook_d3d_set_texture_filter(uint8_t *obj, int32_t value);
extern int32_t ow_hook_d3d_release_device(uint8_t *obj);
extern int32_t ow_hook_ddraw_get_caps(uint8_t *obj, uint8_t *out);
extern int32_t ow_hook_ddraw_create_surface(uint8_t *obj, void *out_slot, int32_t width, int32_t height, int32_t caps, int32_t back_buffers);
extern int32_t ow_hook_ddraw_release_surface_4ef050(uint8_t *obj, int32_t *slot);
extern int32_t ow_hook_surface_attach_clipper(uint8_t *obj, int32_t outer, int32_t esi_in);
extern int32_t ow_hook_surface_detach_clipper_4ef3d4(uint8_t *obj, int32_t unused_edx, int32_t esi_in);
extern int32_t ow_hook_d3d_create_device(uint8_t *obj);
extern int32_t ow_hook_display_set_mode(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in);
extern int32_t ow_hook_display_create_flip_chain(uint8_t *obj);
extern int32_t ow_hook_display_set_fullscreen(uint8_t *obj);
extern int32_t ow_hook_display_set_windowed_4ef210(uint8_t *obj);
extern int32_t ow_hook_display_surface_pair_4ef2b8(uint8_t *obj);
extern int32_t ow_hook_display_set_cursor_4ef1f0(uint8_t *obj, int32_t value);
extern int32_t ow_hook_d3d_viewport_setup(uint8_t *obj);
extern int32_t ow_hook_d3d_set_background_colour_4f11a0(uint8_t *obj, int32_t red, int32_t green, int32_t blue);
extern int32_t ow_hook_d3d_query(uint8_t *obj);
extern int32_t ow_hook_d3d_release_all_4f06ac(uint8_t *obj);
extern int32_t ow_hook_d3d_get_device_caps_4f06ec(uint8_t *obj, uint8_t *dest);
extern int32_t ow_hook_net_session_update(uint8_t *obj);
extern int32_t ow_hook_net_host(uint8_t *obj);
extern int32_t ow_hook_net_host_4dacec(uint8_t *obj, int32_t f18, int32_t f1c, int32_t f20, int32_t f24);
extern int32_t ow_hook_net_init(uint8_t *obj, int32_t guid_ptr);
extern int32_t ow_hook_player_take_hit(uint8_t *unit, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t *view);
extern int32_t ow_hook_net_shutdown_4d9e08(uint8_t *obj);
extern char *ow_hook_net_set_name_4d9f08(uint8_t *obj, const char *src);
extern uint8_t *ow_hook_net_name_4d9f1c(uint8_t *obj);
extern uint32_t *ow_hook_rand_seed_ptr(void);
extern uint8_t *ow_hook_particle_spawn(const int32_t *pos, int32_t size, int32_t kind);
extern int32_t ow_hook_comet_spawn(void);
extern void ow_hook_mission_load_assets(uint8_t *world);
extern int32_t ow_hook_mission_run(void);
extern void ow_hook_main_menu_event_handler(int32_t a0, int32_t a1, int32_t a2, int32_t a3);
extern int32_t ow_hook_mission_loading_screen(int32_t argc, char **argv);
extern int32_t ow_hook_net_player_present_455704(int32_t index);
extern int32_t ow_hook_net_mode(void);
extern int32_t ow_hook_net_slot_status(int32_t value);
extern uint32_t ow_hook_net_rule_byte0(void);
extern uint32_t ow_hook_net_rule_minutes(void);
extern uint32_t ow_hook_net_rule_score(void);
extern uint32_t ow_hook_net_rule_bit27(void);
extern uint32_t ow_hook_net_rule_bit28(void);
extern uint32_t ow_hook_net_rule_bit29(void);
extern uint32_t ow_hook_net_rule_bit30(void);
extern uint32_t ow_hook_net_rule_bit31(void);
extern uint8_t * ow_hook_net_write_byte0(int32_t value);
extern uint8_t * ow_hook_net_write_minutes(int32_t value);
extern uint8_t * ow_hook_net_write_score(int32_t value);
extern uint8_t * ow_hook_net_write_bit27(int32_t value);
extern uint8_t * ow_hook_net_write_bit28(int32_t value);
extern uint8_t * ow_hook_net_write_bit29(int32_t value);
extern uint8_t * ow_hook_net_write_bit30(int32_t value);
extern uint8_t * ow_hook_net_write_bit31(int32_t value);
extern int32_t ow_hook_strnicmp(const char *a, const char *b, int32_t n);
extern int32_t ow_hook_snd_load_4d2f20(int32_t obj, const char *path, int32_t id);
extern void ow_hook_snd_free_4d31d4(int32_t unused_eax, int32_t slot);
extern int32_t ow_hook_snd_channel_done_4d32ac(void);
extern void ow_hook_snd_free_callback_4d2ff8(int32_t a1, int32_t a2, int32_t slot);
extern int32_t ow_hook_snd_play_4d32e0(int32_t obj, int32_t id);
extern void ow_hook_snd_stop_4d34f0(void);
extern int32_t ow_hook_sin_4c51c4(int32_t angle);
extern void ow_hook_lightning_sweep(uint8_t *recs, int32_t count);
extern uint8_t *ow_hook_player_records_base_472714(void);
extern void ow_hook_mission_post_ramps_setup_435668(int32_t eax_in, int32_t edx_in, int32_t ebx_in, int32_t ecx_in);
extern int32_t ow_hook_ddraw_init(uint8_t *obj, int32_t arg);
extern void ow_hook_surface_present_4f2bf4(uint8_t *obj, int32_t edi_in, int32_t ebx_in, int32_t ebp_in);
extern void ow_hook_dpc_tpc_load_named(const char *name);
extern int32_t ow_hook_net_build_address(uint8_t *obj, void **out_addr, int32_t *out_size, const uint8_t *record);
extern int32_t ow_hook_texture_upload_507c34(uint8_t *dest, int32_t index, const float *scale_bx, const float *scale_cx);
extern int32_t ow_hook_current_node(void);
extern void ow_hook_polygon_gradients(void);
extern int32_t ow_hook_packet_software(uint8_t *ctx);
extern int32_t ow_hook_project_corner(int32_t index);
extern int32_t ow_hook_packet_d3d(uint8_t *ctx);
extern int32_t ow_hook_rgb_to_pixel16(uint32_t rgb);
extern int32_t ow_hook_sprite_point(void);
extern int32_t ow_hook_sprite_segment(void);
extern int32_t ow_hook_uv_pair(void);
extern int32_t ow_hook_uv_waves(int32_t incoming);
extern int32_t ow_hook_sound_queue_init(void);
extern int32_t ow_hook_sound_first_empty(void);
extern int32_t ow_hook_sound_count_id(int32_t id);
extern int32_t ow_hook_sound_update(void);
extern int32_t ow_hook_sound_submit(int32_t incoming);
extern int32_t ow_hook_sound_stop_request(int32_t incoming);
extern int32_t ow_hook_sound_clear_slot(int32_t index);
extern int32_t ow_hook_sound_sweep(void);
extern int32_t ow_hook_sound_flush_slots(int32_t unused, int32_t channel);
extern int32_t ow_hook_sound_refresh(uint8_t *device);
extern int32_t ow_hook_dispatch_object(int32_t index, int32_t edx, int32_t unused, int32_t ecx);
extern int32_t ow_hook_dispatch_player(int32_t index);
extern int32_t ow_hook_dispatch_actor(uint8_t *obj);
extern int32_t ow_hook_view_transform(int32_t index);
extern int32_t ow_hook_dispatch_node(uint8_t *node, int32_t edx, int32_t ebx, int32_t ecx);
extern int32_t ow_hook_selector_reset(void);
extern int32_t ow_hook_selector_parent(int32_t row);
extern uint64_t ow_hook_selector_bind(int32_t row, int32_t parent);
extern int32_t ow_hook_selector_attach(int32_t row, int32_t slot, int32_t child);
extern uint64_t ow_hook_selector_child(int32_t row, int32_t slot);
extern uint64_t ow_hook_selector_set(int32_t row, int32_t slot, int32_t value);
extern int32_t ow_hook_view_offset(int32_t index);
extern int32_t ow_hook_view_basis(int32_t index);
extern uint64_t ow_hook_track_step(uint8_t *frame, int32_t delta);
extern int32_t ow_hook_track_update(uint8_t *state);
extern int32_t ow_hook_dispatch_object_frame(uint8_t *obj);
extern int32_t ow_hook_dispatch_object_track(uint8_t *obj);
extern int32_t ow_hook_object_frame_flag(uint8_t *obj, int32_t value);
extern int32_t ow_hook_mission_overlay_enabled(void);
extern int32_t ow_hook_overlay_set_104(uint8_t *obj, int32_t value);
extern int32_t ow_hook_mission_menu_active(void);
extern int32_t ow_hook_player_setup_enable(int32_t eax);
extern int32_t ow_hook_player_setup_disable(int32_t eax);
extern int32_t ow_hook_player_body(int32_t index);
extern int32_t ow_hook_triggers_pause(int32_t eax);
extern int32_t ow_hook_triggers_resume(void);
extern int32_t ow_hook_frame_count_get(void);
extern uint64_t ow_hook_session_exchange(uint8_t *session, int32_t value);
extern int32_t ow_hook_render_latch_frame(void);
extern int32_t ow_hook_render_set_range_pair(int32_t value);
extern int32_t ow_hook_render_force_visible_enable(int32_t eax);
extern int32_t ow_hook_render_switch_updates_disable(int32_t eax);
extern int32_t ow_hook_render_switch_updates_enable(int32_t eax);
extern int32_t ow_hook_view_rect(int32_t index, int32_t *rect);
extern int32_t ow_hook_fog_rgb(void);
extern int32_t ow_hook_display_fill_view(int32_t index);
extern int32_t ow_hook_render_shift_a(int32_t value);
extern int32_t ow_hook_display_fill_rect(const uint8_t *obj, const int32_t *rect);
extern int32_t ow_hook_input_pause_key(int32_t eax);
extern int32_t ow_hook_render_shift_b(int32_t value);
extern int32_t ow_hook_render_shift_c(int32_t value);
extern int32_t ow_hook_hud_set_triple(void);
extern int32_t ow_hook_hud_clear_field(void);
extern int32_t ow_hook_local_hud_refresh(void);
extern int32_t ow_hook_hud_prepare(void);
extern int32_t ow_hook_hud_finish(void);
extern int32_t ow_hook_hud_clear(void);
extern int32_t ow_hook_hud_draw(void);
extern int32_t ow_hook_hud_view_packets(void);
extern int32_t ow_hook_hud_update(void);
extern int32_t ow_hook_sound_frame(void);
extern int32_t ow_hook_sound_frame_38(void);
extern int32_t ow_hook_sound_frame_positions(void);
extern int32_t ow_hook_render_part_transform(void);
extern int32_t ow_hook_render_part_visible(void);
extern int32_t ow_hook_render_part_head(void);
extern int32_t ow_hook_render_scale_entry(void);
extern int32_t ow_hook_render_scale(void);
extern int32_t ow_hook_render_clip_integer(void);
extern int32_t ow_hook_sprite_bounds(void);
extern int32_t ow_hook_mesh_bounds(void);
extern int32_t ow_hook_sprite_submit(void);
extern int32_t ow_hook_render_option(void);
extern int32_t ow_hook_render_collect(void);
extern int32_t ow_hook_view_words(void);
extern int32_t ow_hook_view_setup(void);
extern int32_t ow_hook_part_effects(void);
extern int32_t ow_hook_prepare_lights(void);
extern int32_t ow_hook_surface_get_dc(void);
extern int32_t ow_hook_surface_release_dc(void);
extern int32_t ow_hook_solid_queue(void);
extern int32_t ow_hook_solid_fill_mmx(void);
extern int32_t ow_hook_solid_fill_scalar(void);
extern int32_t ow_hook_textured_queue(void);
extern int32_t ow_hook_sw_line(void);
extern int32_t ow_hook_sw_line_alt(void);
extern int32_t ow_hook_sw_perspective_lit(void);
extern int32_t ow_hook_sw_perspective_simple(void);
extern int32_t ow_hook_sw_perspective_mask(void);
extern int32_t ow_hook_sw_draw_mmx_mode(void);
extern int32_t ow_hook_sw_draw_mmx(void);
extern int32_t ow_hook_sw_draw_scalar_mode(void);
extern int32_t ow_hook_sw_draw_scalar(void);
extern int32_t ow_hook_sw_draw_lit(void);
extern int32_t ow_hook_sw_draw_overlap(void);
extern int32_t ow_hook_sw_draw_mask(void);
extern int32_t ow_hook_packet_submit_software(void);
extern uint8_t *ow_hook_edge_scan(void);
extern int32_t ow_hook_edge_ratio(void);
extern int32_t ow_hook_edge_prepare(void);
extern int32_t ow_hook_packet_submit_d3d(void);
extern int32_t ow_hook_d3d_set_blend(void);

extern int32_t ow_hook_impact_reset(void);
extern int32_t ow_hook_impact_first_free(void);
extern uint64_t ow_hook_impact_spawn(int32_t count, int32_t type, const uint8_t *xyz);
extern int32_t ow_hook_impact_step(int32_t eax);
extern uint64_t ow_hook_impact_draw(int32_t renderer);
extern int32_t ow_hook_node_cycle(uint8_t *node);
extern int32_t ow_hook_node_bounce(uint8_t *node);
extern int32_t ow_hook_node_random(uint8_t *node);
extern int32_t ow_hook_node_weighted(uint8_t *node);
extern uint64_t ow_hook_node_delay(uint8_t *node, int32_t active);
extern uint64_t ow_hook_node_command(uint8_t *node, int32_t command);
extern int32_t ow_hook_view_parameters(void);
extern int32_t ow_hook_view_slot_free(void);
extern int32_t ow_hook_surface_lock(void);
extern int32_t ow_hook_surface_unlock(void);
extern int32_t ow_hook_backbuffer_lock(void);
extern int32_t ow_hook_backbuffer_unlock(void);
extern int32_t ow_hook_buckets_device(uint8_t *heads, int32_t edi);
extern int32_t ow_hook_packet_device(uint8_t *packet);
extern uint64_t ow_hook_buckets_d3d(uint8_t *unused, uint8_t *heads, int32_t edi);
extern uint64_t ow_hook_buckets_begin(uint8_t *owner, int32_t count);
extern uint64_t ow_hook_buckets_begin_alt(uint8_t *owner, int32_t count);
extern uint64_t ow_hook_buckets_reverse(uint8_t *owner, int32_t count);
extern uint64_t ow_hook_buckets_forward(uint8_t *owner, int32_t count);
extern int32_t ow_hook_packet_draw(uint8_t *packet);
extern int32_t ow_hook_buckets_draw(uint8_t *heads, int32_t edi);
extern void ow_hook_light_accumulate(void);
extern void ow_hook_net_probe_providers(uint8_t *obj);
extern void ow_hook_motion_read_bvh(const char *name);
extern int32_t ow_hook_textures_fit_memory(void);
extern int32_t ow_hook_render_mesh(uint8_t *a0, const uint8_t *meshes, int32_t count, const uint8_t *tex_base, int32_t stack_arg);
extern int32_t ow_hook_render_hierarchy(uint8_t *obj, const uint8_t *root);
extern int32_t ow_hook_hierarchy_collide(uint8_t *obj, const int32_t *pos, uint8_t *movers, int32_t extra);
extern int32_t ow_hook_dd_enumerate_probe_4f2de8(void);
extern int32_t ow_hook_dd_enum_probe_callback_4f2dfc(const void *guid, const char *desc, const char *name, void *ctx);
extern int32_t ow_hook_net_join(uint8_t *obj, const uint8_t *src_desc);
extern int32_t ow_hook_net_player_reset_4f581c(uint8_t *player);
extern int32_t ow_hook_net_player_claim_4f5844(uint8_t *player);
extern int32_t ow_hook_net_player_bump_4f587c(uint8_t *player);
extern char *ow_hook_net_set_str_74_4f7074(uint8_t *obj, const char *src);
extern char *ow_hook_net_set_str_f4_4f7088(uint8_t *obj, const char *src);
extern uint8_t *ow_hook_net_str_f4_4f709c(uint8_t *obj);
extern char *ow_hook_net_set_str_174_4f70a4(uint8_t *obj, const char *src);
extern uint8_t *ow_hook_net_str_174_4f70b8(uint8_t *obj);
extern int32_t ow_hook_listbox_add_item(uint8_t *record, const char *text);
extern void ow_hook_listbox_layout(void);
extern void ow_hook_listbox_reset(void);
extern void ow_hook_listbox_select(void);
extern void ow_hook_listbox_previous(void);
extern void ow_hook_listbox_deselect(void);
extern void ow_hook_listbox_scroll_to(void);
extern void ow_hook_environment_name(void);
extern void ow_hook_font_slot(void);
extern void ow_hook_control_rect(void);
extern void ow_hook_input_set_keyboard_flag(void);
extern void ow_hook_sound_activate(void);
extern void ow_hook_sound_deactivate(void);
extern void ow_hook_control_pictures_dtor(void);
extern void ow_hook_textbox_dtor(void);
extern void ow_hook_live_object_release(void);
extern void ow_hook_music_stop(void);
extern void ow_hook_cd_music_stop(void);
extern void ow_hook_cd_audio_command(void);
extern void ow_hook_cd_has_audio_tracks(void);
extern void ow_hook_listbox_scrollbar_setup(void);
extern void ow_hook_listview_scrollbar_setup(void);
extern void ow_hook_display_mode_count(void);
extern void ow_hook_font_text_height(void);
extern void ow_hook_cd_music_available(void);
extern void ow_hook_mission_menu_init(void);
extern void ow_hook_file_size(void);
extern void ow_hook_qmix_open_wave_search(void);
extern void ow_hook_pickups_draw(void);
extern void ow_hook_nuke_clear(void);
extern void ow_hook_particles_step(void);
extern void ow_hook_countdown_draw(void);
extern void ow_hook_text_draw(void);
extern void ow_hook_hud_view_project_offset(void);
extern void ow_hook_hud_reticle(void);
extern void ow_hook_player_camera_update(void);
extern void ow_hook_view_scale_x(void);
extern void ow_hook_view_scale_y(void);
extern void ow_hook_view_dimensions(void);
extern void ow_hook_view_center(void);
extern void ow_hook_player_hud_message_push(void);
extern void ow_hook_hud_msg_set(void);
extern void ow_hook_player_hud_message_tick(void);
extern void ow_hook_hud_panel_bg_draw(void);
extern void ow_hook_hud_overlay_draw(void);
extern void ow_hook_binding_key_code(void);
extern void ow_hook_mission_hotkeys_poll(void);
extern void ow_hook_view_scale_set_4c576c(void);
extern void ow_hook_view_center_set_4c56b0(void);
extern void ow_hook_view_frustum_init_4e0d04(void);
extern void ow_hook_view_zoom_4e11b0(void);
extern void ow_hook_view_setup_4e1498(void);
extern void ow_hook_view_transform_4e1750(void);
extern void ow_hook_input_consume_key(void);
extern void ow_hook_mission_menu_draw(void);
extern void ow_hook_mission_menu_input(void);
extern void ow_hook_mission_menu_update(void);
extern void ow_hook_particles_draw(void);
extern void ow_hook_fx_draw_dispatch(void);
extern void ow_hook_fx_beams_draw(void);
extern void ow_hook_fx_flares_draw(void);
extern void ow_hook_fx_stream_spawn(void);
extern void ow_hook_fx_ribbons_draw(void);
extern void ow_hook_fx_lightning_draw(void);
extern void ow_hook_fx_trigger_lightning_draw(void);
extern void ow_hook_fx_debris_sync(void);
extern void ow_hook_health_bars_draw(void);
extern void ow_hook_clip_point_to_rect(void);
extern void ow_hook_beacon_reticle_draw(void);
extern void ow_hook_line_packet_draw_clipped(void);
extern void ow_hook_clip_rect_set(void);
extern void ow_hook_poly_backface_cull(void);
extern void ow_hook_sky_geometry_draw(void);
extern void ow_hook_cos_4c5230(void);
extern void ow_hook_fps_get_4cc524(void);
extern void ow_hook_hud_help_close(void);
extern void ow_hook_hud_set_redraw_5299d0(void);
extern void ow_hook_hud_icon_set_frames(void);
extern void ow_hook_hud_damage_level_set(void);
extern void ow_hook_text_set_fg_rgb(void);
extern void ow_hook_text_set_bg_rgb(void);
extern void ow_hook_text_measure_4ed820(void);
extern void ow_hook_text_style_ctor(void);
extern void ow_hook_text_style_dtor(void);
extern void ow_hook_hud_line_draw_clipped(void);
extern void ow_hook_hud_blip_shape_draw(void);
extern void ow_hook_clip_line_2d(void);
extern void ow_hook_hud_bitmap_draw(void);
extern void ow_hook_hud_weapon_icon_draw(void);
extern void ow_hook_hud_label_draw(void);
extern void ow_hook_hud_centered_label_draw(void);
extern void ow_hook_hud_damage_icon_draw(void);
extern void ow_hook_hud_bar_draw(void);
extern void ow_hook_hud_target_brackets_draw(void);
extern void ow_hook_hud_unit_names_draw(void);
extern void ow_hook_hud_radar_draw(void);
extern void ow_hook_hud_overlay_screen_draw(void);
extern void ow_hook_hud_finish_inner(void);
extern void ow_hook_hud_draw_inner(void);
extern void ow_hook_hud_prepare_inner(void);
extern void ow_hook_hud_stat_update(void);
extern void ow_hook_entity_slot_426958(void);
extern void ow_hook_sound_event_loop(void);
extern void ow_hook_sound_closest2_vec3(void);
extern void ow_hook_sound_mission7_emitter(void);
extern void ow_hook_music_cue_set(void);
extern void ow_hook_music_track_switch(void);
extern void ow_hook_ambient_sound_tick(void);
extern void ow_hook_music_state_transition(void);
extern void ow_hook_music_combat_check(void);
extern void ow_hook_music_mission_tick(void);
extern void ow_hook_cd_track_play_segment(void);
extern void ow_hook_time_mark_us(void);
extern void ow_hook_qmix_music_play(void);
extern void ow_hook_qmix_music_get_pos(void);
extern void ow_hook_qmix_music_set_vol(void);
extern void ow_hook_qmix_music_stop(void);
extern void ow_hook_qmix_ambient_play(void);
extern void ow_hook_qmix_ambient_set_vol(void);
extern void ow_hook_qmix_ambient_stop(void);
extern void ow_hook_cd_set_play_range(void);
extern void ow_hook_cd_status_pos(void);
extern void ow_hook_cd_status_mode(void);
extern void ow_hook_cd_music_play(void);
extern void ow_hook_cd_music_pause(void);
extern void ow_hook_cd_music_pos(void);
extern void ow_hook_mixer_set_cd_volume(void);
extern void ow_hook_mixer_apply_preset(void);
extern void ow_hook_mixer_set_line_volume(void);
extern void ow_hook_crt_strstr(void);
extern void ow_hook_door_anim_tick(void);
extern void ow_hook_blow_tower_tick(void);
extern void ow_hook_structure_collapse_reset(void);
extern void ow_hook_structure_collapse_tick(void);
extern void ow_hook_vec3_jitter_rand(void);
extern void ow_hook_patrol_mover_tick(void);
extern void ow_hook_particle_spawn_vel(void);
extern void ow_hook_collapse_marker_trigger(void);
extern void ow_hook_unit_slot_436740(void);
extern void ow_hook_target_overlay_tick(void);
extern void ow_hook_net_queue_event4(void);
extern void ow_hook_powerup_respawn_tick(void);
extern void ow_hook_player_health_pct(void);
extern void ow_hook_world_switch_set_state(void);
extern void ow_hook_vec3_look_angles(void);
extern void ow_hook_mission_voice_timer_tick(void);
extern void ow_hook_camera_tick(void);
extern void ow_hook_camera_wall_clip(void);
extern void ow_hook_sound_stop_current(void);
extern void ow_hook_sound_door_pos_get(void);
extern void ow_hook_sound_special_door_pos(void);
extern void ow_hook_sound_set_player_pos(void);
extern void ow_hook_sound_set_player_hp(void);
extern void ow_hook_sound_set_underwater(void);
extern void ow_hook_sound_set_splash_state(void);
extern void ow_hook_sound_emitter_set_pos(void);
extern void ow_hook_angle_approach_i16(void);
extern void ow_hook_world_raycast(void);
extern void ow_hook_frame_dt_sec(void);
extern void ow_hook_frame_dt_scaled_sec(void);
extern void ow_hook_anim_node_set_frame(void);
extern void ow_hook_shatter_collect_tris(void);
extern void ow_hook_camera_set_look_target(void);
extern void ow_hook_view_set_angles(void);
extern void ow_hook_view_set_pos(void);
extern void ow_hook_shatter_spawn(void);
extern void ow_hook_shatter_record_parts(void);
extern void ow_hook_unit_count_get(void);
extern void ow_hook_squad_waypoint_tick(void);
extern void ow_hook_squad_abstract_combat(void);
extern void ow_hook_squad_unmaterialized_order_tick(void);
extern void ow_hook_units_update_tick(void);
extern void ow_hook_squad_materialize(void);
extern void ow_hook_squad_abstract_move(void);
extern void ow_hook_units_lod_materialize(void);
extern void ow_hook_squad_acquire_target(void);
extern void ow_hook_formation_offset_local(void);
extern void ow_hook_formation_offset_world(void);
extern void ow_hook_actor_list_count(void);
extern void ow_hook_actor_list_base(void);
extern void ow_hook_live_unit_attach_visual(void);
extern void ow_hook_live_unit_arrived(void);
extern void ow_hook_actor_bind_node(void);
extern void ow_hook_actor_set_pos(void);
extern void ow_hook_actor_set_angles(void);
extern void ow_hook_nav_point_get(void);
extern void ow_hook_trigger_event_fire(void);
extern void ow_hook_mission_unit_find(void);
extern void ow_hook_proj_env_pool_tick(void);
extern void ow_hook_trail_ribbon_tick(void);
extern void ow_hook_homing_mover_tick(void);
extern void ow_hook_homing_steer_angles(void);
extern void ow_hook_ballistic_mover_tick(void);
extern void ow_hook_swarm_mover_tick(void);
extern void ow_hook_burn_pool_tick(void);
extern void ow_hook_burn_slot_step(void);
extern void ow_hook_proj_linear_step(void);
extern void ow_hook_proj_free(void);
extern void ow_hook_proj_loop_sound_id(void);
extern void ow_hook_ballistic_slot_free(void);
extern void ow_hook_homing_slot_free(void);
extern void ow_hook_swarm_slot_free(void);
extern void ow_hook_proj_collide_step(void);
extern void ow_hook_actor_segment_hit(void);
extern void ow_hook_ground_height_query(void);
extern void ow_hook_terrain_height_at(void);
extern void ow_hook_collide_push_vec(void);
extern void ow_hook_part_collide_world(void);
extern void ow_hook_voxel_grid_cell_empty(void);
extern void ow_hook_vec3_normalize_q12(void);
extern void ow_hook_proj_world_ray_hit(void);
extern void ow_hook_world_ray_segment(void);
extern void ow_hook_world_cell_ray(void);
extern void ow_hook_ballistic_ground_test(void);
extern void ow_hook_proj_detonate(void);
extern void ow_hook_explosion_particle_spawn(void);
extern void ow_hook_destructible_splash_loop(void);
extern void ow_hook_player_world_bounds_check(void);
extern void ow_hook_pickup_find_near(void);
extern void ow_hook_trigger_player_area_tick(void);
extern void ow_hook_player_hud_nav_markers(void);
extern void ow_hook_player_hud_trail_push(void);
extern void ow_hook_hud_marker_init(void);
extern void ow_hook_hud_marker_add(void);
extern void ow_hook_hud_compass_marker_push(void);
extern void ow_hook_player_aim_origin_set(void);
extern void ow_hook_auto_target_scan(void);
extern void ow_hook_target_slot_clear(void);
extern void ow_hook_target_validate(void);
extern void ow_hook_reticle_state_set(void);
extern void ow_hook_target_box_update(void);
extern void ow_hook_target_box_clear(void);
extern void ow_hook_weapon_cooldown_tick(void);
extern void ow_hook_hud_ammo_format(void);
extern void ow_hook_hud_player_pos_update(void);
extern void ow_hook_burn_zone_check(void);
extern void ow_hook_hud_flag_get(void);
extern void ow_hook_hud_flag_set(void);
extern void ow_hook_input_action_read(void);
extern void ow_hook_input_dev_any_pressed(void);
extern void ow_hook_input_any_move_pressed(void);
extern void ow_hook_kbd_turn_read(void);
extern void ow_hook_kbd_walk_read(void);
extern void ow_hook_kbd_pitch_read(void);
extern void ow_hook_kbd_airborne_read(void);
extern void ow_hook_player_angles_integrate(void);
extern void ow_hook_player_pos_integrate(void);
extern void ow_hook_player_physics_collide(void);
extern void ow_hook_world_point_query(void);
extern void ow_hook_world_query_scale_get(void);
extern void ow_hook_player_slide_response(void);
extern void ow_hook_player_anim_posture_step(void);
extern void ow_hook_action_cheat_dispatch(void);
extern void ow_hook_player_body_control_tick(void);
extern void ow_hook_mission_sim_tick(void);
extern void ow_hook_unit_stats_init_by_type(void);
extern void ow_hook_player_local_actions_tick(void);
extern void ow_hook_player_sim_tick(void);
extern int32_t ow_hook_listbox_load_file(uint8_t *record, const char *path);
extern void ow_hook_hud_broadcast_text(int32_t param);
extern void ow_hook_stat_add_436764(int32_t index, int32_t value);
extern void ow_hook_stat_add_436778(int32_t index, int32_t value);
extern void ow_hook_stat_add_43678c(int32_t a, int32_t b, int32_t value);
extern void ow_hook_stat_add_4367ac(int32_t a, int32_t b, int32_t value);
extern int32_t ow_hook_startup_callback(int32_t, int32_t, int32_t, int32_t);
extern int32_t ow_hook_input_device_status(int32_t source);
extern int32_t ow_hook_input_poll(void);
extern int32_t ow_hook_display_get_mode_state(void);
extern int32_t ow_hook_input_bank_mode(void);
extern int32_t ow_hook_input_reset_merged(void);
extern int32_t ow_hook_input_reset_banks(int32_t eax);
extern int32_t ow_hook_input_key_read(int32_t key);
extern int32_t ow_hook_input_key_set(int32_t key);
extern int32_t ow_hook_input_key_clear(int32_t key);
extern int32_t ow_hook_input_reset_events(int32_t eax);
extern int32_t ow_hook_input_clear_50(void);
extern int32_t ow_hook_input_clear_8(void);
extern int32_t ow_hook_display_present_frame(void);
extern int32_t ow_hook_render_begin_scene(void);
extern int32_t ow_hook_render_end_scene(void);
extern int32_t ow_hook_display_release_surfaces(uint8_t *obj);
extern int32_t ow_hook_display_restore(uint8_t *obj);
extern int32_t ow_hook_display_present(uint8_t *obj);
extern int32_t ow_hook_d3d_begin_scene(uint8_t *obj);
extern int32_t ow_hook_d3d_end_scene(uint8_t *obj);
extern int32_t ow_hook_sw_begin_scene(void);
extern int32_t ow_hook_input_keyboard_flag(int32_t eax);
extern int32_t ow_hook_input_merge_keys(int32_t eax);
extern int32_t ow_hook_input_joystick(void);
extern int32_t ow_hook_input_keyboard(int32_t eax);
extern int32_t ow_hook_input_pointer(int32_t eax, int32_t edx);
extern int32_t ow_hook_joystick_refresh(uint8_t *device);
extern int32_t ow_hook_joystick_button(const uint8_t *device, int32_t index);
extern int32_t ow_hook_joystick_x_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_x_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_y_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_y_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_z_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_z_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_rx_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_rx_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_ry_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_ry_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_rz_pos(const uint8_t *device);
extern int32_t ow_hook_joystick_rz_neg(const uint8_t *device);
extern int32_t ow_hook_joystick_pov(const uint8_t *device, int32_t index, int32_t angle);
extern int32_t ow_hook_joystick_caps(const uint8_t *device);
extern int32_t ow_hook_joystick_button_count(const uint8_t *device);
extern int32_t ow_hook_pointer_refresh(uint8_t *device);
extern int32_t ow_hook_pointer_x(const uint8_t *device);
extern int32_t ow_hook_pointer_y(const uint8_t *device);
extern int32_t ow_hook_pointer_button0(const uint8_t *device);
extern int32_t ow_hook_pointer_button2(const uint8_t *device);
extern int32_t ow_hook_pointer_button1(const uint8_t *device, int32_t edx);
extern int32_t ow_hook_input_sequence(int32_t eax);
extern int32_t ow_hook_input_read_keys(void);
extern int32_t ow_hook_input_read_events(void);
extern int32_t ow_hook_input_clear_merged_key(int32_t key);
extern int32_t ow_hook_input_first_key(void);
extern int32_t ow_hook_binding_first_joystick(void);
extern int32_t ow_hook_binding_joystick(int32_t binding);
extern int32_t ow_hook_binding_first_key(void);
extern int32_t ow_hook_binding_keyboard(int32_t binding);
extern int32_t ow_hook_binding_first_pointer(int32_t eax, int32_t edx);
extern int32_t ow_hook_binding_pointer(int32_t binding);
extern int32_t ow_hook_input_tree_init(void);
extern int32_t ow_hook_input_tree_build(const uint8_t *stream, int32_t length, uint32_t callback);
extern int32_t ow_hook_message_pump(void);
extern int32_t ow_hook_pump_mode_set(int32_t mode);
extern int32_t ow_hook_movie_close(void);
extern int32_t ow_hook_sw_tiles_begin(void);
extern int32_t ow_hook_sw_tiles_init(void);
extern int32_t ow_hook_sw_view_setup(uint32_t index, int32_t width, int32_t height, int32_t left, int32_t right, int32_t top, int32_t bottom);
extern int32_t ow_hook_sw_view_select(uint32_t index);
extern int32_t ow_hook_sw_tiles_pitch(int32_t pitch);
extern int32_t ow_hook_sw_target_set(int32_t target);
extern int32_t ow_hook_action_flags_reset(void);
extern int32_t ow_hook_action_flags_reset_extra(void);
extern int32_t ow_hook_action_flag_enable(int32_t index);
extern int32_t ow_hook_action_flag_set(int32_t index, int32_t value);
extern int32_t ow_hook_action_flag_get(int32_t index);
extern int32_t ow_hook_action_gate_set(int32_t value);
extern int32_t ow_hook_input_flush(void);
extern int32_t ow_hook_display_width(void);
extern int32_t ow_hook_display_height(void);
extern int32_t ow_hook_display_flip_gdi(void);
extern int32_t ow_hook_movie_scaling(int32_t scale);
extern int32_t ow_hook_movie_place(int32_t x, int32_t y, int32_t w, int32_t h);
extern int32_t ow_hook_movie_open(const char *path, int32_t x, int32_t y, int32_t w, int32_t h);
extern int32_t ow_hook_movie_start(int32_t mode);
extern int32_t ow_hook_movie_seek(int32_t edge);
extern int32_t ow_hook_movie_step(int32_t direction);
extern int32_t ow_hook_movie_stopped(void);
extern int32_t ow_hook_movie_play(const char *path, int32_t x, int32_t y, int32_t w, int32_t h, int32_t flags);
extern int32_t ow_hook_movie_playing(void);
extern int32_t ow_hook_movie_finished(int32_t eax);
extern int32_t ow_hook_movie_wait(int32_t allow_skip);
extern int32_t ow_hook_transform_basis(const int32_t *m);
extern int32_t ow_hook_transform_float_basis(const int32_t *m);
extern int32_t ow_hook_transform_offset(const int32_t *m);
extern int32_t ow_hook_transform_float_offset(const int32_t *v);
extern int32_t ow_hook_transform_transpose(const int32_t *m, int32_t *out);
extern void ow_hook_frame_clock_update(void);
extern int32_t ow_hook_frame_rate(uint32_t elapsed);
extern int32_t ow_hook_clip_plane(const uint8_t *src, uint8_t *dst, int32_t a, int32_t b, int32_t op);
extern int32_t ow_hook_display_change(int32_t mode);
extern int32_t ow_hook_main_window(void);
extern int32_t ow_hook_mesh_slot(int32_t index);
extern int32_t ow_hook_display_flip_set(int32_t value);
extern int32_t ow_hook_display_cursor(int32_t value);
extern int32_t ow_hook_sound_request_reset(void);
extern int32_t ow_hook_sound_device_state(void);
extern int32_t ow_hook_sound_channel_state(int32_t eax, int32_t index);
extern int32_t ow_hook_hierarchy_visible(const int32_t *center, int32_t radius, const int32_t *offset, const int32_t *first, const int32_t *second, int32_t shift);
extern int32_t ow_hook_input_state(int32_t binding, int32_t source);
extern int32_t ow_hook_dd_enum_modes_callback(const uint8_t *desc, uint32_t *ctx);
extern void ow_hook_sound_play(int32_t flag_al);
extern void ow_hook_sound_event(int32_t unused_eax, int32_t mode);
extern void ow_hook_force_field_tick(int32_t unused_eax, const int32_t *pos);
extern void ow_hook_nearest_track1(int32_t unused_eax, const int32_t *pos);
extern void ow_hook_nearest_track2(int32_t unused_eax, const int32_t *pos);
extern void ow_hook_player_spawn_finalize(void);
extern int32_t ow_hook_sound_play_named(int32_t unused_eax, const char *path, int32_t slot, int32_t flag_ecx);
extern void ow_hook_voice_play(int32_t voice_id, int32_t selector);
extern void ow_hook_lightning_bolt_spawn(uint8_t *slot_data, const int32_t *start, uint8_t *bolt, int32_t len_word, int32_t kind_arg);
extern void ow_hook_spt_pic_table_add(int32_t unused, const char *name);
extern int32_t ow_hook_spt_runanimation_body(uint8_t *screen, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_transrot_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_moveto_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_animation_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_object3d_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_object19_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_listview_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_container_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_container_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_listview_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_listbox_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_scrollbar_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_scrollbar_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_textbox_attrs(uint8_t *control, int32_t keyword, void *stream);
extern int32_t ow_hook_spt_textbox_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_button_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern int32_t ow_hook_spt_toggle_body(int32_t unused, uint8_t *control, char *namebuf, void *stream);
extern uint8_t *ow_hook_control_ctor(uint8_t *record);
extern uint8_t *ow_hook_label_ctor(uint8_t *record);
extern uint8_t *ow_hook_scrollbar_ctor(uint8_t *record);
extern uint8_t *ow_hook_hscrollbar_ctor(uint8_t *record);
extern uint8_t *ow_hook_vscrollbar_ctor(uint8_t *record);
extern uint8_t *ow_hook_animation_ctor(uint8_t *record);
extern uint8_t *ow_hook_textbox_ctor(uint8_t *record);
extern void ow_hook_scrollbar_set_224(uint8_t *scrollbar, int32_t value);
extern void ow_hook_scrollbar_set_228(uint8_t *scrollbar, int32_t value);
extern void ow_hook_scrollbar_set_15c(uint8_t *scrollbar, int32_t value);
extern void ow_hook_scrollbar_layout_a(uint8_t *record);
extern void ow_hook_scrollbar_layout_b(uint8_t *record);
extern void ow_hook_listview_item_init(uint8_t *record, int32_t index);
extern void ow_hook_scrollbar_thumb(uint8_t *record);
extern void ow_hook_scrollbar_finish(uint8_t *record);
extern void ow_hook_scrollbar_set_rect(uint8_t *record, int32_t x, int32_t y, int32_t w, int32_t h);
extern void ow_hook_textbox_finish(uint8_t *record);
extern int32_t ow_hook_control_dirty(const uint8_t *record);
extern void ow_hook_control_sync(uint8_t *record);
extern int32_t ow_hook_scrollbar_dirty(const uint8_t *record);
extern void ow_hook_scrollbar_sync(uint8_t *record);
extern uint8_t *ow_hook_container_ctor(uint8_t *record);
extern void ow_hook_container_finish(uint8_t *record);
extern int32_t ow_hook_container_add(uint8_t *record, int32_t item);
extern uint8_t *ow_hook_listbox_ctor(uint8_t *record);
extern uint8_t *ow_hook_listview_ctor(uint8_t *record);
extern int32_t ow_hook_spt_read_token(void *stream, char *buf);
extern int32_t ow_hook_atoi(const char *s);
extern int32_t ow_hook_strcmp(const char *a, const char *b);
extern const char *ow_hook_strrchr(const char *s, int32_t ch);
extern char *ow_hook_strncpy(char *dst, const char *src, uint32_t n);
extern int32_t ow_hook_tpc_load(const uint8_t *data, int32_t append);
extern int32_t ow_hook_file_read_into(void *buf, const char *path,
                                      int32_t prompt, int32_t allow_type5,
                                      int32_t stack_flag);
extern void ow_hook_world_load_ramps(void *world, const char *gpc_path,
                                     const char *rpc_path);
extern int32_t ow_hook_cell_ray(void);
extern void ow_hook_skeleton_add_node(uint8_t *table, uint8_t *node);
extern void ow_hook_skeleton_clear(uint8_t *table);
extern void ow_hook_actor_set_skeleton(uint8_t *actor,
                                       const uint8_t *table);
extern int32_t ow_hook_motion_read_named(const void *archive,
                                         const char *name,
                                         uint8_t *out);
extern void ow_hook_motion_load(void);
extern void ow_hook_motion_start(uint8_t *actor, uint8_t *record,
                                 int32_t delay);
extern void ow_hook_motion_set_start(uint8_t *actor, int32_t first,
                                     int32_t second);
extern void ow_hook_motion_advance(uint8_t *actor, int32_t dt);
extern int32_t ow_hook_motion_apply(uint8_t *actor);
extern int32_t ow_hook_motion_ended(const uint8_t *actor);
extern int32_t ow_hook_motion_ended_or_looping(const uint8_t *actor);
extern void ow_hook_motion_pool_reset(void);
extern int32_t ow_hook_motion_read_file(const char *name,
                                        uint8_t *out);
extern void ow_hook_skeleton_bind(uint8_t *record);
extern const uint8_t *ow_hook_skeleton_table_for(int32_t type);
extern void ow_hook_skeleton_bind_b(uint8_t *record, int32_t type);
extern int32_t ow_hook_unit_create(int32_t mis_index, int32_t type,
                                   int32_t squad_size,
                                   int32_t player_flag, int32_t side,
                                   int32_t formation,
                                   const int32_t *pos,
                                   const uint16_t *angles,
                                   int32_t ammo);
extern void ow_hook_blow_tower(void);
extern void ow_hook_destroy_all(void);
extern int32_t ow_hook_segment_sphere(const int32_t *center, int32_t radius,
                                      const int32_t *start, const int32_t *end);
extern int32_t ow_hook_clip_grid(int32_t *start, int32_t *end, int32_t xmin,
                                 int32_t xmax, int32_t ymin, int32_t ymax);
extern int32_t ow_hook_raycast(int32_t a0, int32_t unused_edx,
                               const int32_t *p_ebx,
                               const int32_t *p_ecx, int32_t st0,
                               int32_t st1, const uint8_t *node);
extern int32_t ow_hook_hf_point(const uint8_t *node, const int32_t *point,
                                int32_t shift, int16_t *out1, int16_t *out2);
extern int32_t ow_hook_group_at(const uint8_t *world, const int32_t *point);
extern int32_t ow_hook_ground_at(uint8_t *world, uint8_t *query);
extern uintptr_t ow_hook_file_open(const char *path, uint32_t *size_out,
                                   int32_t prompt, int32_t allow_type5,
                                   int32_t stack_flag);
extern void ow_hook_walk_named(const uint8_t *root, int32_t root_shift,
                               void *callback);
extern void ow_hook_dpc_fixup(uint32_t first_node, uint32_t file_base,
                              uint32_t texture_slot);
extern void ow_hook_mesh_relocate(uint8_t *mesh, uint32_t slot);
extern void ow_hook_model_setup(uint8_t *data, uint32_t texture_slot);
extern void ow_hook_set_shift(int32_t shift);
extern void ow_hook_env_setup(int32_t arg);
extern void ow_hook_env_cb(int32_t id, const uint8_t *node,
                           const int32_t *world_pos, const uint8_t *group);
extern void *ow_hook_part_alloc(void);
extern int32_t ow_hook_object_create(int32_t type, const int32_t *pos,
                                     const uint16_t *angles);
extern int32_t ow_hook_ctf_flag_create(int32_t index,
                                       const int32_t *pos,
                                       const uint16_t *angles);
extern int32_t ow_hook_cyball_create(const int32_t *pos,
                                     const uint16_t *angles);
extern void ow_hook_part_init(void *part);
extern void ow_hook_part_link(void *part);
extern void ow_hook_part_setnode(void *part, uint32_t node_addr);
extern void ow_hook_part_fieldc(void *part, uint32_t byte_value);
extern void ow_hook_part_register(void *part);
extern void ow_hook_part_table_add(const uint8_t *node);
extern int32_t ow_hook_mission_read(const char *name, int32_t is_net);
extern void ow_hook_mission_alloc(void);
extern void ow_hook_mission_free(void);
extern void ow_hook_mission_world(int32_t arg);
extern char *ow_hook_path_gpc(const char *name);
extern char *ow_hook_path_rpc(const char *name);
extern char *ow_hook_path_wf(const char *name);
extern char *ow_hook_path_bfg(const char *name);
extern char *ow_hook_path_dbfg(const char *name);
extern char *ow_hook_path_fbfg(const char *name);
extern int32_t ow_hook_mission_load(int32_t *squadmates, int32_t *suit,
                                    int32_t *weapons, int32_t *climate);
extern int32_t ow_hook_entities(void);
extern int32_t ow_hook_orders(int32_t unit_index, const uint8_t *data);
extern void ow_hook_mission_start(uint8_t *setup);
extern int32_t ow_hook_trigger_match(const uint8_t *trig,
                                     const uint8_t *event);
extern void ow_hook_trigger_fire(int32_t trigger_index);
extern void ow_hook_action_run(int32_t action_index);
extern void ow_hook_triggers_update(void);
extern uint8_t *ow_hook_unit_get(int32_t index);
extern void ow_hook_orders_on_trigger(int32_t trigger_index);
extern void ow_hook_unit_set_invulnerable(int32_t mis_index,
                                          int32_t value);
extern void ow_hook_unit_set_unarmed(int32_t mis_index, int32_t value);
extern void ow_hook_unit_set_wounded(int32_t mis_index);
extern void ow_hook_unit_join_player(int32_t mis_index);
extern void ow_hook_unit_release_link(int32_t index);
extern void ow_hook_unit_spawn_pos(int32_t parent_index,
                                   int32_t member_off, int32_t *out);
extern void ow_hook_unit_activate(int32_t mis_index);
extern void ow_hook_unit_kill(int32_t mis_index);
extern void ow_hook_unit_give_item(int32_t item, int32_t unit);
extern int32_t ow_hook_player_give_item(uint8_t *rec, int32_t item);
extern void ow_hook_units_load(int32_t flag, const char *name);
extern void ow_hook_fog_set_enabled(int32_t on);
extern void ow_hook_fog_set_colour(int32_t r, int32_t gg, int32_t b);
extern void ow_hook_fog_get_colour(uint8_t *r, uint8_t *gg,
                                   uint8_t *b);
extern uint32_t ow_hook_fog_get_colour_dword(void);
extern void ow_hook_fog_set_range(float range);
extern void ow_hook_fog_set_factors(float x, float y, float z);
extern void ow_hook_pickup_create(int32_t item,
                                  const int32_t *pos_scaled,
                                  int32_t visible_range,
                                  int32_t collision_range);
extern void ow_hook_countdown_display(int32_t minutes, int32_t seconds);
extern void ow_hook_mission_reset_state(void);
extern int32_t ow_hook_settings_load(void);
extern int32_t ow_hook_settings_save(void);
extern void ow_hook_detail_level_0(void);
extern void ow_hook_detail_level_1(void);
extern void ow_hook_detail_level_2(void);

static uint8_t *va(ow_handle base, uint32_t image_va)
{
    return (uint8_t *)((uintptr_t)base + (image_va - OW_IMAGE_BASE));
}

static void ow_log(const char *text)
{
    char path[260];
    char *slash;
    ow_handle file;
    ow_dword written;

    OutputDebugStringA(text);
    if (!GetModuleFileNameA(NULL, path, (uint32_t)sizeof path))
        return;
    slash = path;
    {
        char *p = path;
        while (*p) {
            if (*p == '\\' || *p == '/')
                slash = p;
            p++;
        }
    }
    strcpy(slash + 1, "owhook.log");
    /* FILE_APPEND_DATA alone: every write lands at end of file, so lines
     * from DllMain and from hook calls cannot overwrite each other. */
    file = CreateFileA(path, OW_FILE_APPEND, 1u, NULL,
                       OW_OPEN_ALWAYS, 0, NULL);
    if (file == OW_INVALID_HANDLE)
        return;
    {
        char line[400];
        size_t n = strlen(text);
        if (n > sizeof line - 3)
            n = sizeof line - 3;
        memcpy(line, text, n);
        line[n] = '\r';
        line[n + 1] = '\n';
        WriteFile(file, line, (ow_dword)(n + 2), &written, NULL);
    }
    CloseHandle(file);
}

/* ---- Win32 adapters for the cd_find core (trial argument shapes) -------- */
static uint32_t win_drive_type(int32_t letter)
{
    char root[4];
    wsprintfA(root, "%c:\\\\", (int)letter);
    return GetDriveTypeA(root);
}

static int32_t win_volume_label(int32_t letter, char *buf, uint32_t buf_len)
{
    char root[4];
    wsprintfA(root, "%c:", (int)letter);
    return GetVolumeInformationA(root, buf, buf_len, NULL, NULL, NULL, NULL, 0) ? 1 : 0;
}

static int32_t win_label_equal(const char *a, const char *b)
{
    return CompareStringA(0x800, 0x1, a, -1, b, -1) == 2;
}

/* The __watcall replacement body the thunk calls (EAX = wanted label).
 * The pragma pins the object-file symbol to the undecorated name the
 * assembly thunk references (Watcom otherwise mangles __watcall names
 * with argument-type codes, e.g. ow_cd_find_win32_Q). */
int32_t __watcall ow_cd_find_win32(const char *label);
#pragma aux ow_cd_find_win32 "*"
int32_t __watcall ow_cd_find_win32(const char *label)
{
    int32_t result = ow_cd_find_drive_by_label(
        label, win_drive_type, win_volume_label, win_label_equal,
        (int32_t *)OW_CD_CACHE_VA);
    {
        char line[320];
        wsprintfA(line, "owhook: cd_find_drive_by_label(\"%s\") -> %d",
                  label ? label : "(null)", (int)result);
        ow_log(line);
    }
    return result;
}

/* angles_to_matrix replacement with shadow comparison: compute ours,
 * run the original through a trampoline (the 5 patched-away pushes plus a
 * jump back), and count any 36-byte mismatch. The replacement's result is
 * what the game gets; the original only audits it. */
#define OW_ANGLES_VA 0x004C5DB0u
#define OW_SIN_TABLE_VA 0x01329B18u
typedef int32_t *(__watcall *ow_angles_fn)(const int16_t *angles, int32_t *out);
static ow_angles_fn ow_orig_angles;
static ow_handle ow_exe_base;
static ow_dword ow_angle_calls, ow_angle_mismatches;

int32_t *__watcall ow_angles_win32(const int16_t *angles, int32_t *out);
#pragma aux ow_angles_win32 "*"
int32_t *__watcall ow_angles_win32(const int16_t *angles, int32_t *out)
{
    const int32_t *table =
        (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA);
    int32_t *result = ow_angles_to_matrix(table, angles, out);

    ow_angle_calls++;
    if (ow_angle_calls == 1) {
        char line[200];
        wsprintfA(line,
                  "owhook: angles_to_matrix first call angles=(%d,%d,%d) out[0]=%d",
                  (int)angles[0], (int)angles[1], (int)angles[2], (int)out[0]);
        ow_log(line);
    }
    if (ow_orig_angles != NULL) {
        int32_t other[9];
        int i;
        ow_orig_angles(angles, other);
        for (i = 0; i < 9; i++) {
            if (other[i] != out[i]) {
                ow_angle_mismatches++;
                if (ow_angle_mismatches <= 3) {
                    char line[320];
                    wsprintfA(line,
                              "owhook: angles_to_matrix mismatch #%d "
                              "angles=(%d,%d,%d) ours[%d]=%d orig=%d",
                              (int)ow_angle_mismatches,
                              (int)angles[0], (int)angles[1], (int)angles[2],
                              i, (int)out[i], (int)other[i]);
                    ow_log(line);
                }
                break;
            }
        }
        if (ow_angle_calls == 1000 || ow_angle_calls == 100000) {
            char line[200];
            wsprintfA(line, "owhook: angles_to_matrix shadow check: %d calls, %d mismatches",
                      (int)ow_angle_calls, (int)ow_angle_mismatches);
            ow_log(line);
        }
    }
    return result;
}

/* mat3 replacements, shadow-checked like angles_to_matrix: ours runs
 * first and is what the game gets; the original (via trampoline) audits.
 * One counter pair is shared so the log stays readable; the first
 * mismatch names its function. */
typedef void (__watcall *ow_mul_vec_fn)(const int32_t *m, const void *v, int32_t *out);
typedef int32_t (__watcall *ow_distance_fn)(const int32_t *a, const int32_t *b);
static ow_mul_vec_fn ow_orig_mul_vec, ow_orig_mul_vec_t, ow_orig_mul_vec_i16;
static ow_mul_vec_fn ow_orig_mul_vec_clone; /* the byte-identical clone at 0x4C66F8 */
static ow_mul_vec_fn ow_orig_normalize;
static ow_distance_fn ow_orig_distance;
static ow_dword ow_mat3_calls, ow_mat3_mismatches;

static void ow_shadow_vec3(const char *what, const int32_t ours[3],
                           const int32_t orig[3])
{
    int i;
    ow_mat3_calls++;
    if (ow_mat3_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: mat3 shadow checking live (first: %s)", what);
        ow_log(line);
    }
    for (i = 0; i < 3; i++) {
        if (ours[i] != orig[i]) {
            ow_mat3_mismatches++;
            if (ow_mat3_mismatches <= 3) {
                char line[260];
                wsprintfA(line,
                          "owhook: %s mismatch #%d out[%d] ours=%d orig=%d",
                          what, (int)ow_mat3_mismatches, i,
                          (int)ours[i], (int)orig[i]);
                ow_log(line);
            }
            return;
        }
    }
    if (ow_mat3_calls == 100 || ow_mat3_calls == 10000 || ow_mat3_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: mat3 shadow check: %d calls, %d mismatches",
                  (int)ow_mat3_calls, (int)ow_mat3_mismatches);
        ow_log(line);
    }
}

/* approach pair, shadow-checked like mat3 (the scale global is
 * re-read per call, as the game does through 0x4CC544). */
typedef int32_t (__watcall *ow_approach_fn)(int32_t cur,
                                            int32_t target,
                                            int32_t rate);
typedef int32_t (__watcall *ow_approach_diff_fn)(int32_t diff,
                                                 int32_t cur,
                                                 int32_t target,
                                                 int32_t rate);
static ow_approach_fn ow_orig_approach;
static ow_approach_diff_fn ow_orig_approach_diff;
static ow_dword ow_approach_calls, ow_approach_mismatches;

static void ow_approach_note(const char *what, int32_t ours,
                             int32_t orig)
{
    ow_approach_calls++;
    if (ow_approach_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: approach shadow checking live (first: %s)",
                  what);
        ow_log(line);
    }
    if (ours != orig) {
        ow_approach_mismatches++;
        if (ow_approach_mismatches <= 3) {
            char line[260];
            wsprintfA(line, "owhook: %s mismatch #%d ours=%d orig=%d",
                      what, (int)ow_approach_mismatches, (int)ours,
                      (int)orig);
            ow_log(line);
        }
        return;
    }
    if (ow_approach_calls == 100 || ow_approach_calls == 10000
        || ow_approach_calls == 100000) {
        char line[200];
        wsprintfA(line,
                  "owhook: approach shadow check: %d calls, %d mismatches",
                  (int)ow_approach_calls,
                  (int)ow_approach_mismatches);
        ow_log(line);
    }
}

int32_t __watcall ow_approach_win32(int32_t cur, int32_t target,
                                    int32_t rate);
#pragma aux ow_approach_win32 "*"
int32_t __watcall ow_approach_win32(int32_t cur, int32_t target,
                                    int32_t rate)
{
    int32_t scale = *(int32_t *)va(ow_exe_base, 0x0052CEC4u);
    int32_t ours = ow_approach_i32(cur, target, rate, scale);
    if (ow_orig_approach != NULL)
        ow_approach_note("approach_i32", ours,
                         ow_orig_approach(cur, target, rate));
    return ours;
}

int32_t __watcall ow_approach_diff_win32(int32_t diff, int32_t cur,
                                         int32_t target,
                                         int32_t rate);
#pragma aux ow_approach_diff_win32 "*"
int32_t __watcall ow_approach_diff_win32(int32_t diff, int32_t cur,
                                         int32_t target,
                                         int32_t rate)
{
    int32_t scale = *(int32_t *)va(ow_exe_base, 0x0052CEC4u);
    int32_t ours =
        ow_approach_diff_i32(diff, cur, target, rate, scale);
    if (ow_orig_approach_diff != NULL)
        ow_approach_note("approach_diff_i32", ours,
                         ow_orig_approach_diff(diff, cur, target,
                                               rate));
    return ours;
}

/* rand/srand over the game's per-thread seed (0x4C65CF).
 * No shadow audit: any patch window includes the seed
 * getter's rel32 call, which the verbatim trampoline
 * cannot replay, and a second draw would advance the
 * shared seed. */
typedef uint32_t *(__watcall *ow_seed_fn)(void);

static uint32_t *ow_rand_seed(void)
{
    return ((ow_seed_fn)va(ow_exe_base, 0x004C65CFu))();
}

int32_t __watcall ow_rand_win32(void);
#pragma aux ow_rand_win32 "*"
int32_t __watcall ow_rand_win32(void)
{
    return ow_rand(ow_rand_seed());
}

/* The trace writer records the seed each tick starts from. */
static uint32_t ow_trace_read_rng(void)
{
    uint32_t *seed = ow_rand_seed();
    return seed != NULL ? *seed : 0u;
}

void __watcall ow_srand_win32(uint32_t value);
#pragma aux ow_srand_win32 "*"
void __watcall ow_srand_win32(uint32_t value)
{
    ow_srand(ow_rand_seed(), value);
}

/* depth_quantize + colour_lerp, shadow-checked. colour_lerp
 * is __stdcall in the original (ret 0x14); its thunk copies
 * the five stack args over its register saves, so this body
 * sees a conventional stdcall frame. */
typedef int32_t (__watcall *ow_depth_fn)(int32_t depth);
typedef uint32_t (__stdcall *ow_colour_fn)(float a, float b,
                                           float c,
                                           uint32_t colour1,
                                           uint32_t colour2);
static ow_depth_fn ow_orig_depth;
static ow_colour_fn ow_orig_colour;

int32_t __watcall ow_depth_quantize_win32(int32_t depth);
#pragma aux ow_depth_quantize_win32 "*"
int32_t __watcall ow_depth_quantize_win32(int32_t depth)
{
    ow_depth_globals g;
    int32_t ours;
    g.mode = (const int32_t *)va(ow_exe_base, 0x01291DA4u);
    g.bias = (const int32_t *)va(ow_exe_base, 0x01291DACu);
    g.flags = (const uint8_t *)va(ow_exe_base, 0x013FAE25u);
    ours = ow_depth_quantize(depth, &g);
    if (ow_orig_depth != NULL)
        ow_approach_note("depth_quantize", ours,
                         ow_orig_depth(depth));
    return ours;
}

uint32_t __stdcall ow_colour_lerp_win32(float a, float b, float c,
                                        uint32_t colour1,
                                        uint32_t colour2);
#pragma aux ow_colour_lerp_win32 "*"
uint32_t __stdcall ow_colour_lerp_win32(float a, float b, float c,
                                        uint32_t colour1,
                                        uint32_t colour2)
{
    uint32_t ours = ow_colour_lerp(a, b, c, colour1, colour2);
    if (ow_orig_colour != NULL)
        ow_approach_note("colour_lerp", (int32_t)ours,
                         (int32_t)ow_orig_colour(a, b, c, colour1,
                                                 colour2));
    return ours;
}

static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a);
static const ow_render_ops ow_game_render_ops = {
    game_tu_call_regs
};

void __watcall ow_textures_clear_win32(void);
#pragma aux ow_textures_clear_win32 "*"
void __watcall ow_textures_clear_win32(void)
{
    ow_tex_globals g;
    g.table = (uint8_t *)va(ow_exe_base, 0x012888F8u);
    ow_textures_clear(&g, &ow_game_render_ops);
}

int32_t __watcall ow_texture_bind_win32(int32_t index);
#pragma aux ow_texture_bind_win32 "*"
int32_t __watcall ow_texture_bind_win32(int32_t index)
{
    ow_tex_bind_globals g;
    g.slots = (const uint8_t *)va(ow_exe_base, 0x012888F8u);
    g.loaded = (const uint8_t *)va(ow_exe_base, 0x0128E908u);
    g.srcs = (const uint8_t *)va(ow_exe_base, 0x012858F8u);
    return ow_texture_bind(index, &g, &ow_game_render_ops);
}

int32_t __watcall ow_textures_fit_memory_win32(void);
#pragma aux ow_textures_fit_memory_win32 "*"
int32_t __watcall ow_textures_fit_memory_win32(void)
{
    ow_tex_fit_globals g;
    g.textures = (uint8_t *)va(ow_exe_base, 0x012888F8u);
    g.srcs = (uint8_t *)va(ow_exe_base, 0x012858F8u);
    g.loaded = (uint8_t *)va(ow_exe_base, 0x0128E908u);
    g.budget = (int32_t *)va(ow_exe_base, 0x012857ACu);
    g.bar_ctx = va(ow_exe_base, 0x012857B0u);
    g.last_w = (int32_t *)va(ow_exe_base, 0x0052D1A8u);
    g.last_h = (int32_t *)va(ow_exe_base, 0x0052D1ACu);
    g.max_w = (const int32_t *)va(ow_exe_base, 0x01355B0Cu);
    g.max_h = (const int32_t *)va(ow_exe_base, 0x01355B10u);
    g.shrink = (const float *)va(ow_exe_base, 0x00524858u);
    g.prog_scale = (const float *)va(ow_exe_base,
                                     0x0052485Cu);
    g.string_handle = va(ow_exe_base, 0x012B20F8u);
    g.fit_cmp = ow_texture_fit_compare;
    g.net_obj = va(ow_exe_base, 0x0071BED4u);
    return ow_textures_fit_memory(&g, &ow_game_render_ops);
}

static void bind_mesh_globals(ow_render_mesh_globals *g)
{
    g->state = (uint8_t *)va(ow_exe_base, 0x01291D20u);
    g->pool = (uint8_t *)va(ow_exe_base, 0x01291910u);
    g->textures = (const uint8_t *)va(ow_exe_base,
                                     0x012888F8u);
    g->ping = (uint8_t **)va(ow_exe_base, 0x0052D1B4u);
    g->pong = (uint8_t **)va(ow_exe_base, 0x0052D1B0u);
    g->flags = (uint32_t *)va(ow_exe_base, 0x013FAE24u);
    g->clip_range = (const float *)va(ow_exe_base,
                                     0x0052D1D8u);
    g->fog_colour = (const int32_t *)va(ow_exe_base,
                                       0x0052D2ACu);
    g->f_52d414 = (const float *)va(ow_exe_base,
                                   0x0052D414u);
    g->v_52d410 = (const int32_t *)va(ow_exe_base,
                                     0x0052D410u);
    g->v_52d1ec = (const int32_t *)va(ow_exe_base,
                                     0x0052D1ECu);
    g->v_52d1f0 = (const int32_t *)va(ow_exe_base,
                                     0x0052D1F0u);
    g->v_52d1d4 = (const int32_t *)va(ow_exe_base,
                                     0x0052D1D4u);
    g->v_52d1dc = (const int32_t *)va(ow_exe_base,
                                     0x0052D1DCu);
    g->f_52d1e0 = (const float *)va(ow_exe_base,
                                   0x0052D1E0u);
    g->v_52d2a0 = (const int32_t *)va(ow_exe_base,
                                     0x0052D2A0u);
    g->k868 = (const double *)va(ow_exe_base, 0x00524868u);
    g->k870 = (const double *)va(ow_exe_base, 0x00524870u);
    g->k878 = (const double *)va(ow_exe_base, 0x00524878u);
    g->k880 = (const double *)va(ow_exe_base, 0x00524880u);
}

/* Both the mesh and compact paths leave the renderer in EDX. */
uint64_t __watcall ow_render_mesh_win32(uint8_t *a0,
                                       const uint8_t *meshes,
                                       int32_t count,
                                       const uint8_t *tex_base,
                                       int32_t stack_arg);
#pragma aux ow_render_mesh_win32 "*"
uint64_t __watcall ow_render_mesh_win32(uint8_t *a0,
                                       const uint8_t *meshes,
                                       int32_t count,
                                       const uint8_t *tex_base,
                                       int32_t stack_arg)
{
    ow_render_mesh_globals g;
    bind_mesh_globals(&g);
    return ((uint64_t)(uintptr_t)a0 << 32)
         | (uint32_t)ow_render_mesh(a0, meshes, count, tex_base,
                                    stack_arg, &g, &ow_game_render_ops);
}

int32_t __watcall ow_render_hierarchy_win32(
    uint8_t *obj, const uint8_t *root);
#pragma aux ow_render_hierarchy_win32 "*"
int32_t __watcall ow_render_hierarchy_win32(
    uint8_t *obj, const uint8_t *root)
{
    ow_hierarchy_globals g;
    g.work = (uint8_t *)va(ow_exe_base, 0x012B3978u);
    g.draws = (uint8_t *)va(ow_exe_base, 0x012BA6D8u);
    g.depth_ptrs = (uint8_t *)va(ow_exe_base, 0x012D4FD8u);
    g.mat_a = (uint8_t *)va(ow_exe_base, 0x012C23D8u);
    g.mat_b = (uint8_t *)va(ow_exe_base, 0x012C6ED8u);
    g.mat_c = (uint8_t *)va(ow_exe_base, 0x012CB9D8u);
    g.mat_d = (uint8_t *)va(ow_exe_base, 0x012D04D8u);
    g.stack_n = (int32_t *)va(ow_exe_base, 0x012D6A18u);
    g.draw_n = (int32_t *)va(ow_exe_base, 0x012D6A1Cu);
    g.depth = (int32_t *)va(ow_exe_base, 0x012D6A20u);
    g.counter24 = (int32_t *)va(ow_exe_base, 0x012D6A24u);
    g.lod_shift = (const int32_t *)va(ow_exe_base,
                                      0x012D6A40u);
    g.mode48 = (const int32_t *)va(ow_exe_base,
                                   0x012D6A48u);
    g.mode50 = (const int32_t *)va(ow_exe_base,
                                   0x012D6A50u);
    g.render_shift = (const int32_t *)va(ow_exe_base,
                                         0x0052D218u);
    g.lod_divisor = (const int32_t *)va(ow_exe_base,
                                        0x0052D21Cu);
    g.byte220 = (const int32_t *)va(ow_exe_base,
                                    0x0052D220u);
    return ow_render_hierarchy(obj, root, &g,
                               &ow_game_render_ops);
}

static const ow_collide_ops ow_game_collide_ops = {
    game_tu_call_regs
};

int32_t __watcall ow_hierarchy_collide_win32(
    uint8_t *obj, const int32_t *pos, uint8_t *movers,
    int32_t extra);
#pragma aux ow_hierarchy_collide_win32 "*"
int32_t __watcall ow_hierarchy_collide_win32(
    uint8_t *obj, const int32_t *pos, uint8_t *movers,
    int32_t extra)
{
    ow_collide_globals g;
    g.stack_base = (uint8_t **)va(ow_exe_base, 0x0135304Cu);
    g.stack_n = (int32_t *)va(ow_exe_base, 0x01353050u);
    g.saved4 = (int32_t *)va(ow_exe_base, 0x01353054u);
    g.mat_ptrs = (uint8_t *)va(ow_exe_base, 0x01353058u);
    g.vec98 = (uint8_t **)va(ow_exe_base, 0x01353698u);
    g.v369c = (const int32_t *)va(ow_exe_base,
                                  0x0135369Cu);
    g.movers = (uint8_t **)va(ow_exe_base, 0x013536A0u);
    g.mover_vecs = (uint8_t *)va(ow_exe_base, 0x013536A4u);
    g.cstate = (uint8_t *)va(ow_exe_base, 0x01353734u);
    g.dedup = (int32_t *)va(ow_exe_base, 0x01353770u);
    g.base_shift = (const int32_t *)va(ow_exe_base,
                                       0x0052D2B8u);
    return ow_hierarchy_collide(obj, pos, movers, extra, &g,
                                &ow_game_collide_ops);
}

void __watcall ow_player_set_field_win32(uint8_t *record,
                                         int32_t value,
                                         int32_t field);
#pragma aux ow_player_set_field_win32 "*"
void __watcall ow_player_set_field_win32(uint8_t *record,
                                         int32_t value,
                                         int32_t field)
{
    ow_player_set_field(
        record, value, field,
        (const uint8_t *)va(ow_exe_base, 0x00529364u));
}

static void ow_end_queue_globals_fill(ow_end_queue_globals *g)
{
    g->entries = (uint8_t *)va(ow_exe_base, 0x009549F8u);
    g->count = (int32_t *)va(ow_exe_base, 0x00954A20u);
    g->flag = (uint8_t *)va(ow_exe_base, 0x00954A24u);
}

void __watcall ow_mission_end_queue_win32(int32_t kind,
                                          int32_t value);
#pragma aux ow_mission_end_queue_win32 "*"
void __watcall ow_mission_end_queue_win32(int32_t kind,
                                          int32_t value)
{
    ow_end_queue_globals g;
    ow_end_queue_globals_fill(&g);
    ow_mission_end_queue(kind, value, &g);
}

void __watcall ow_mission_end_queue_clear_win32(void);
#pragma aux ow_mission_end_queue_clear_win32 "*"
void __watcall ow_mission_end_queue_clear_win32(void)
{
    ow_end_queue_globals g;
    ow_end_queue_globals_fill(&g);
    ow_mission_end_queue_clear(&g);
}

void __watcall ow_mul_vec_win32(const int32_t *m, const void *v, int32_t *out);
#pragma aux ow_mul_vec_win32 "*"
void __watcall ow_mul_vec_win32(const int32_t *m, const void *v, int32_t *out)
{
    int32_t other[3];
    ow_mat3_mul_vec(m, (const int32_t *)v, out);
    if (ow_orig_mul_vec != NULL) {
        ow_orig_mul_vec(m, v, other);
        ow_shadow_vec3("mat3_mul_vec", out, other);
    }
}

void __watcall ow_mul_vec_t_win32(const int32_t *m, const void *v, int32_t *out);
#pragma aux ow_mul_vec_t_win32 "*"
void __watcall ow_mul_vec_t_win32(const int32_t *m, const void *v, int32_t *out)
{
    int32_t other[3];
    ow_mat3_mul_vec_t(m, (const int32_t *)v, out);
    if (ow_orig_mul_vec_t != NULL) {
        ow_orig_mul_vec_t(m, v, other);
        ow_shadow_vec3("mat3_mul_vec_t", out, other);
    }
}

void __watcall ow_mul_vec_i16_win32(const int32_t *m, const void *v, int32_t *out);
#pragma aux ow_mul_vec_i16_win32 "*"
void __watcall ow_mul_vec_i16_win32(const int32_t *m, const void *v, int32_t *out)
{
    int32_t other[3];
    ow_mat3_mul_vec_i16(m, (const int16_t *)v, out);
    if (ow_orig_mul_vec_i16 != NULL) {
        ow_orig_mul_vec_i16(m, v, other);
        ow_shadow_vec3("mat3_mul_vec_i16", out, other);
    }
}

void __watcall ow_normalize_win32(const int32_t *in, const void *out_v, int32_t *out_e);
#pragma aux ow_normalize_win32 "*"
void __watcall ow_normalize_win32(const int32_t *in, const void *out_v, int32_t *out_e)
{
    int32_t other[3], saved[3];
    int32_t *out = (int32_t *)out_v;
    (void)out_e;
    /* Callers such as 0x49F563 normalize in place. Compare the same input. */
    memcpy(saved, in, sizeof saved);
    ow_vec3_normalize(in, out);
    if (ow_orig_normalize != NULL) {
        ow_orig_normalize(saved, other, other);
        ow_shadow_vec3("vec3_normalize", out, other);
    }
}

int32_t __watcall ow_distance_win32(const int32_t *a, const int32_t *b);
#pragma aux ow_distance_win32 "*"
int32_t __watcall ow_distance_win32(const int32_t *a, const int32_t *b)
{
    int32_t ours = ow_vec3_distance(a, b);
    ow_mat3_calls++;
    if (ow_orig_distance != NULL) {
        int32_t orig = ow_orig_distance(a, b);
        if (orig != ours) {
            ow_mat3_mismatches++;
            if (ow_mat3_mismatches <= 3) {
                char line[260];
                wsprintfA(line, "owhook: vec3_distance mismatch #%d ours=%d orig=%d",
                          (int)ow_mat3_mismatches, (int)ours, (int)orig);
                ow_log(line);
            }
        }
    }
    return ours;
}

/* vec.c batch adapters, shadow-checked the same way. The view globals
 * (float matrix at 0xF8D310, then offsets, then centre/scale) and the
 * two tables (atan at 0x52D7A4, global matrix at 0xF8D2E0) are read from
 * the host process, so both sides see identical inputs. */
#define OW_ATAN_TABLE_VA 0x0052D7A4u
#define OW_GLOBAL_MAT_VA 0x00F8D2E0u
#define OW_VIEW_VA 0x00F8D310u
typedef int32_t (__watcall *ow_atan2_fn)(int32_t y, int32_t x);
typedef void (__watcall *ow_premul_fn)(const int32_t *m, int32_t *out);
typedef void (__watcall *ow_xform_fn)(const void *in, float *out);
typedef void (__watcall *ow_project_fn)(float *v);
typedef void (__watcall *ow_wrap_fn)(void *a);
static ow_atan2_fn ow_orig_atan2;
static ow_premul_fn ow_orig_premul;
static ow_xform_fn ow_orig_xform_f, ow_orig_xform_f_off, ow_orig_xform_f16;
static ow_project_fn ow_orig_project;
static ow_wrap_fn ow_orig_wrap3_i32, ow_orig_wrap3_i16, ow_orig_wrap_i32, ow_orig_wrap_i16;
static ow_dword ow_vec_calls, ow_vec_mismatches;

static void ow_shadow_note(const char *what, int mismatch)
{
    ow_vec_calls++;
    if (ow_vec_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: vec shadow checking live (first: %s)", what);
        ow_log(line);
    }
    if (mismatch) {
        ow_vec_mismatches++;
        if (ow_vec_mismatches <= 3) {
            char line[200];
            wsprintfA(line, "owhook: %s mismatch #%d", what, (int)ow_vec_mismatches);
            ow_log(line);
        }
    }
    if (ow_vec_calls == 100 || ow_vec_calls == 10000 || ow_vec_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: vec shadow check: %d calls, %d mismatches",
                  (int)ow_vec_calls, (int)ow_vec_mismatches);
        ow_log(line);
    }
}

static int f3_diff(const float a[3], const float b[3])
{
    return a[0] != b[0] || a[1] != b[1] || a[2] != b[2];
}

int32_t __watcall ow_atan2_win32(int32_t y, int32_t x);
#pragma aux ow_atan2_win32 "*"
int32_t __watcall ow_atan2_win32(int32_t y, int32_t x)
{
    int32_t ours = ow_atan2_fixed((const int16_t *)va(ow_exe_base, OW_ATAN_TABLE_VA), y, x);
    if (ow_orig_atan2 != NULL)
        ow_shadow_note("atan2_fixed", ow_orig_atan2(y, x) != ours);
    return ours;
}

void __watcall ow_premul_win32(const int32_t *m, int32_t *out);
#pragma aux ow_premul_win32 "*"
void __watcall ow_premul_win32(const int32_t *m, int32_t *out)
{
    int32_t other[9];
    ow_mat3_mul_global((const int32_t *)va(ow_exe_base, OW_GLOBAL_MAT_VA), m, out);
    if (ow_orig_premul != NULL) {
        int diff = 0, i;
        ow_orig_premul(m, other);
        for (i = 0; i < 9; i++)
            diff |= out[i] != other[i];
        ow_shadow_note("mat3_mul_global", diff);
    }
}

void __watcall ow_xform_f_win32(const void *in, float *out);
#pragma aux ow_xform_f_win32 "*"
void __watcall ow_xform_f_win32(const void *in, float *out)
{
    float other[3];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    if (ow_orig_xform_f != NULL)
        ow_orig_xform_f(in, other);
    ow_vec3_xform_f(view, (const int32_t *)in, out);
    if (ow_orig_xform_f != NULL)
        ow_shadow_note("vec3_xform_f", f3_diff(out, other));
}

void __watcall ow_xform_f_off_win32(const void *in, float *out);
#pragma aux ow_xform_f_off_win32 "*"
void __watcall ow_xform_f_off_win32(const void *in, float *out)
{
    float other[3];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    if (ow_orig_xform_f_off != NULL)
        ow_orig_xform_f_off(in, other);
    ow_vec3_xform_f_off(view, (const int32_t *)in, out);
    if (ow_orig_xform_f_off != NULL)
        ow_shadow_note("vec3_xform_f_off", f3_diff(out, other));
}

void __watcall ow_xform_f16_win32(const void *in, float *out);
#pragma aux ow_xform_f16_win32 "*"
void __watcall ow_xform_f16_win32(const void *in, float *out)
{
    float other[3];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    if (ow_orig_xform_f16 != NULL)
        ow_orig_xform_f16(in, other);
    ow_vec3_xform_f16(view, (const int16_t *)in, out);
    if (ow_orig_xform_f16 != NULL)
        ow_shadow_note("vec3_xform_f16", f3_diff(out, other));
}

void __watcall ow_project_win32(float *v);
#pragma aux ow_project_win32 "*"
void __watcall ow_project_win32(float *v)
{
    float copy[13];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    int i;
    for (i = 0; i < 13; i++)
        copy[i] = v[i];
    ow_vec3_project(view + 16, v);
    if (ow_orig_project != NULL) {
        ow_orig_project(copy);
        ow_shadow_note("vec3_project",
                       copy[5] != v[5] || copy[6] != v[6] || copy[12] != v[12] ||
                       copy[2] != v[2]);
    }
}

void __watcall ow_wrap3_i32_win32(void *a);
#pragma aux ow_wrap3_i32_win32 "*"
void __watcall ow_wrap3_i32_win32(void *a)
{
    int32_t other[3];
    int i, diff = 0;
    for (i = 0; i < 3; i++)
        other[i] = ((int32_t *)a)[i];
    ow_angles_wrap_i32((int32_t *)a);
    if (ow_orig_wrap3_i32 != NULL) {
        ow_orig_wrap3_i32(other);
        for (i = 0; i < 3; i++)
            diff |= ((int32_t *)a)[i] != other[i];
        ow_shadow_note("angles_wrap_i32", diff);
    }
}

void __watcall ow_wrap3_i16_win32(void *a);
#pragma aux ow_wrap3_i16_win32 "*"
void __watcall ow_wrap3_i16_win32(void *a)
{
    int16_t other[3];
    int i, diff = 0;
    for (i = 0; i < 3; i++)
        other[i] = ((int16_t *)a)[i];
    ow_angles_wrap_i16((int16_t *)a);
    if (ow_orig_wrap3_i16 != NULL) {
        ow_orig_wrap3_i16(other);
        for (i = 0; i < 3; i++)
            diff |= ((int16_t *)a)[i] != other[i];
        ow_shadow_note("angles_wrap_i16", diff);
    }
}

void __watcall ow_wrap_i32_win32(void *a);
#pragma aux ow_wrap_i32_win32 "*"
void __watcall ow_wrap_i32_win32(void *a)
{
    int32_t other = *(int32_t *)a;
    ow_angle_wrap_i32((int32_t *)a);
    if (ow_orig_wrap_i32 != NULL) {
        ow_orig_wrap_i32(&other);
        ow_shadow_note("angle_wrap_i32", *(int32_t *)a != other);
    }
}

void __watcall ow_wrap_i16_win32(void *a);
#pragma aux ow_wrap_i16_win32 "*"
void __watcall ow_wrap_i16_win32(void *a)
{
    int16_t other = *(int16_t *)a;
    ow_angle_wrap_i16((int16_t *)a);
    if (ow_orig_wrap_i16 != NULL) {
        ow_orig_wrap_i16(&other);
        ow_shadow_note("angle_wrap_i16", *(int16_t *)a != other);
    }
}

/* motion batch adapters. The blend factor arrives as float bits in ECX
 * (the thunk lifts it off the stack the original's ret 4 expects). */
extern int32_t __watcall ow_regs9_neutral(const void *fn,
                                          ow_cb_args *a);
typedef void (__watcall *ow_channel_fn)(int32_t *slot, const void *record,
                                        int32_t time, int32_t loop);
typedef void (__watcall *ow_root_fn)(const void *motion, int16_t *out,
                                     int32_t time, int32_t period);
static void *ow_orig_blend;
static ow_channel_fn ow_orig_channel;
static ow_root_fn ow_orig_root;
static ow_dword ow_motion_calls, ow_motion_mismatches;

static void ow_motion_note(const char *what, int mismatch)
{
    ow_motion_calls++;
    if (ow_motion_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: motion shadow checking live (first: %s)", what);
        ow_log(line);
    }
    if (mismatch) {
        ow_motion_mismatches++;
        if (ow_motion_mismatches <= 3) {
            char line[200];
            wsprintfA(line, "owhook: %s mismatch #%d", what, (int)ow_motion_mismatches);
            ow_log(line);
        }
    }
    if (ow_motion_calls == 100 || ow_motion_calls == 10000 ||
        ow_motion_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: motion shadow check: %d calls, %d mismatches",
                  (int)ow_motion_calls, (int)ow_motion_mismatches);
        ow_log(line);
    }
}

void __watcall ow_blend_win32(const int16_t *cur, const int16_t *target,
                              int16_t *out, int32_t factor_bits);
#pragma aux ow_blend_win32 "*"
void __watcall ow_blend_win32(const int16_t *cur, const int16_t *target,
                              int16_t *out, int32_t factor_bits)
{
    float factor;
    int16_t copy[3];
    int i, diff = 0;
    memcpy(&factor, &factor_bits, sizeof factor);
    for (i = 0; i < 3; i++)
        copy[i] = cur[i];
    ow_angles_blend_toward(cur, target, out, factor);
    if (ow_orig_blend != NULL) {
        /* The original reads the factor from the stack at 0x415090
         * and returns with ret 4. ECX is only for our C adapter. */
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = a.ebx = (int32_t)(uintptr_t)copy;
        a.edx = (int32_t)(uintptr_t)target;
        a.stack[0] = factor_bits;
        (void)ow_regs9_neutral(ow_orig_blend, &a);
        for (i = 0; i < 3; i++)
            diff |= out[i] != copy[i];
        ow_motion_note("angles_blend_toward", diff);
    }
}

void __watcall ow_channel_win32(int32_t *slot, const void *record,
                                int32_t time, int32_t loop);
#pragma aux ow_channel_win32 "*"
void __watcall ow_channel_win32(int32_t *slot, const void *record,
                                int32_t time, int32_t loop)
{
    int32_t copy[4];
    int i, diff = 0;
    for (i = 0; i < 4; i++)
        copy[i] = slot[i];
    ow_motion_sample_channel(slot, record, time, loop);
    if (ow_orig_channel != NULL) {
        ow_orig_channel(copy, record, time, loop);
        for (i = 0; i < 4; i++)
            diff |= slot[i] != copy[i];
        ow_motion_note("motion_channel_sample", diff);
    }
}

void __watcall ow_root_win32(const void *motion, int16_t *out,
                             int32_t time, int32_t period);
#pragma aux ow_root_win32 "*"
void __watcall ow_root_win32(const void *motion, int16_t *out,
                             int32_t time, int32_t period)
{
    int16_t copy[3];
    int i, diff = 0;
    for (i = 0; i < 3; i++)
        copy[i] = out[i];
    ow_motion_sample_root(motion, out, time, period);
    if (ow_orig_root != NULL) {
        ow_orig_root(motion, copy, time, period);
        for (i = 0; i < 3; i++)
            diff |= out[i] != copy[i];
        ow_motion_note("motion_root_sample", diff);
    }
}

/* ff batch adapters: the .ff archive layer's pure parts (ff.c).
 * ff_init, ff_open_entry and ff_seek shadow-check against a copy the way
 * the pure batches do. ff_read writes the caller's buffer, so its audit
 * is rollback-style: save the slot, run ours, hash the buffer, restore
 * the slot, run the original into the same buffer, compare return, slot
 * and hash, then restore and run ours once more so the replacement's
 * result is what stands. ff_close is destructive (it unmaps and frees),
 * so it runs ours only and logs that it is live; its OS calls are the
 * same kernel32 imports the original uses (UnmapViewOfFile, CloseHandle,
 * LocalFree - resolved from the exe's IAT, so the slots block, allocated
 * with LocalAlloc by the still-original ff_open, goes back to the right
 * heap). ff_seek's handle arrives in EDX, not EAX, hence the dummy first
 * argument on its adapter and trampoline types. */
typedef void (__watcall *ow_ff_init_fn)(ow_ff_archive *arc);
typedef ow_ff_slot *(__watcall *ow_ff_open_fn)(ow_ff_archive *arc, const char *name);
typedef uint32_t (__watcall *ow_ff_read_fn)(ow_ff_archive *arc, ow_ff_slot *handle,
                                            void *dst, int32_t size);
typedef int32_t (__watcall *ow_ff_seek_fn)(void *unused_eax, ow_ff_slot *handle,
                                           int32_t offset, int32_t whence);
static ow_ff_init_fn ow_orig_ff_init;
static ow_ff_open_fn ow_orig_ff_open;
static ow_ff_read_fn ow_orig_ff_read;
static ow_ff_seek_fn ow_orig_ff_seek;
typedef int32_t (__watcall *ow_ff_close_entry_fn)(void *unused_eax,
                                                  ow_ff_slot *handle);
typedef const uint8_t *(__watcall *ow_ff_get_ptr_fn)(ow_ff_archive *arc,
                                                     ow_ff_slot *handle,
                                                     int32_t offset, int32_t size);
typedef int32_t (__watcall *ow_ff_release_ptr_fn)(ow_ff_archive *arc,
                                                  ow_ff_slot *handle,
                                                  int32_t offset, int32_t size);
typedef int32_t (__watcall *ow_ff_tell_fn)(void *unused_eax, ow_ff_slot *handle);
static ow_ff_close_entry_fn ow_orig_ff_close_entry;
static ow_ff_get_ptr_fn ow_orig_ff_get_ptr;
static ow_ff_release_ptr_fn ow_orig_ff_release_ptr;
static ow_ff_tell_fn ow_orig_ff_tell;
static ow_dword ow_ff_calls, ow_ff_mismatches, ow_ff_close_calls;

static void ow_ff_note(const char *what, int mismatch)
{
    ow_ff_calls++;
    if (ow_ff_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: ff shadow checking live (first: %s)", what);
        ow_log(line);
    }
    if (mismatch) {
        ow_ff_mismatches++;
        if (ow_ff_mismatches <= 3) {
            char line[200];
            wsprintfA(line, "owhook: %s mismatch #%d", what, (int)ow_ff_mismatches);
            ow_log(line);
        }
    }
    if (ow_ff_calls == 100 || ow_ff_calls == 10000 || ow_ff_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: ff shadow check: %d calls, %d mismatches",
                  (int)ow_ff_calls, (int)ow_ff_mismatches);
        ow_log(line);
    }
}

static int slots_diff(const ow_ff_slot *a, const ow_ff_slot *b)
{
    return a->in_use != b->in_use || a->cursor != b->cursor ||
           a->size != b->size || a->entry != b->entry;
}

static uint32_t buf_hash(const uint8_t *p, uint32_t n)
{
    uint32_t h = 2166136261u;
    uint32_t i;
    for (i = 0; i < n; i++) {
        h ^= p[i];
        h *= 16777619u;
    }
    return h;
}

void __watcall ow_ff_init_win32(ow_ff_archive *arc);
#pragma aux ow_ff_init_win32 "*"
void __watcall ow_ff_init_win32(ow_ff_archive *arc)
{
    if (ow_orig_ff_init != NULL) {
        ow_ff_archive copy = *arc;
        int diff = 0, i;
        ow_ff_init(arc);
        ow_orig_ff_init(&copy);
        for (i = 0; i < 9; i++) {
            const uint32_t *ours = (const uint32_t *)((const uint8_t *)arc + 0x12C);
            const uint32_t *orig = (const uint32_t *)((const uint8_t *)&copy + 0x12C);
            diff |= ours[i] != orig[i];
        }
        ow_ff_note("ff_init", diff);
    } else {
        ow_ff_init(arc);
    }
}

ow_ff_slot *__watcall ow_ff_open_entry_win32(ow_ff_archive *arc, const char *name);
#pragma aux ow_ff_open_entry_win32 "*"
ow_ff_slot *__watcall ow_ff_open_entry_win32(ow_ff_archive *arc, const char *name)
{
    ow_ff_slot scratch[128];
    int audit = ow_orig_ff_open != NULL && arc->slots != NULL &&
                arc->max_slots >= 1 && arc->max_slots <= 128;
    uint32_t i;
    ow_ff_slot *ours;

    if (audit)
        for (i = 0; i < arc->max_slots; i++)
            scratch[i] = arc->slots[i];
    ours = ow_ff_open_entry(arc, name);
    if (audit) {
        ow_ff_archive copy = *arc;
        ow_ff_slot *orig;
        int diff = 0;
        copy.slots = scratch;
        orig = ow_orig_ff_open(&copy, name);
        diff |= (ours == NULL) != (orig == NULL);
        if (ours != NULL && orig != NULL)
            diff |= (ours - arc->slots) != (orig - scratch);
        for (i = 0; i < arc->max_slots; i++)
            diff |= slots_diff(&arc->slots[i], &scratch[i]);
        ow_ff_note("ff_open_entry", diff);
    }
    return ours;
}

uint32_t __watcall ow_ff_read_win32(ow_ff_archive *arc, ow_ff_slot *handle,
                                    void *dst, int32_t size);
#pragma aux ow_ff_read_win32 "*"
uint32_t __watcall ow_ff_read_win32(ow_ff_archive *arc, ow_ff_slot *handle,
                                    void *dst, int32_t size)
{
    uint32_t ours;
    if (ow_orig_ff_read == NULL || handle == NULL)
        return ow_ff_read(arc, handle, dst, size);
    {
        ow_ff_slot saved = *handle;
        ow_ff_slot ours_slot;
        uint32_t orig, ours_hash = 0;
        int diff;

        ours = ow_ff_read(arc, handle, dst, size);
        ours_slot = *handle;
        if (ours != 0 && dst != NULL)
            ours_hash = buf_hash((const uint8_t *)dst, ours);
        *handle = saved;
        orig = ow_orig_ff_read(arc, handle, dst, size);
        diff = orig != ours || slots_diff(handle, &ours_slot);
        if (!diff && orig != 0 && dst != NULL)
            diff = buf_hash((const uint8_t *)dst, orig) != ours_hash;
        ow_ff_note("ff_read", diff);
        /* re-run ours from the saved slot so the replacement stands */
        *handle = saved;
        ours = ow_ff_read(arc, handle, dst, size);
    }
    return ours;
}

int32_t __watcall ow_ff_seek_win32(void *unused_eax, ow_ff_slot *handle,
                                   int32_t offset, int32_t whence);
#pragma aux ow_ff_seek_win32 "*"
int32_t __watcall ow_ff_seek_win32(void *unused_eax, ow_ff_slot *handle,
                                   int32_t offset, int32_t whence)
{
    int audit = ow_orig_ff_seek != NULL && handle != NULL;
    ow_ff_slot copy;
    int32_t ours;
    (void)unused_eax;
    if (audit)
        copy = *handle;
    ours = ow_ff_seek(handle, offset, whence);
    if (audit) {
        int32_t orig = ow_orig_ff_seek(NULL, &copy, offset, whence);
        ow_ff_note("ff_seek", orig != ours || slots_diff(handle, &copy));
    }
    return ours;
}

static void win_unmap_view(const void *view) { UnmapViewOfFile(view); }
static void win_close_handle(uintptr_t h) { CloseHandle((ow_handle)(uintptr_t)h); }
static void win_local_free(void *p) { LocalFree(p); }
static const ow_ff_close_ops ow_ff_win32_close_ops = {
    win_unmap_view, win_close_handle, win_local_free
};

int32_t __watcall ow_ff_close_entry_win32(void *unused_eax, ow_ff_slot *handle);
#pragma aux ow_ff_close_entry_win32 "*"
int32_t __watcall ow_ff_close_entry_win32(void *unused_eax, ow_ff_slot *handle)
{
    int audit = ow_orig_ff_close_entry != NULL && handle != NULL;
    ow_ff_slot copy;
    int32_t ours;
    (void)unused_eax;
    if (audit)
        copy = *handle;
    ours = ow_ff_close_entry(handle);
    if (audit) {
        int32_t orig = ow_orig_ff_close_entry(NULL, &copy);
        ow_ff_note("ff_close_entry", orig != ours || slots_diff(handle, &copy));
    }
    return ours;
}

const uint8_t *__watcall ow_ff_get_ptr_win32(ow_ff_archive *arc,
                                             ow_ff_slot *handle,
                                             int32_t offset, int32_t size);
#pragma aux ow_ff_get_ptr_win32 "*"
const uint8_t *__watcall ow_ff_get_ptr_win32(ow_ff_archive *arc,
                                             ow_ff_slot *handle,
                                             int32_t offset, int32_t size)
{
    const uint8_t *ours;
    if (ow_orig_ff_get_ptr == NULL || arc == NULL || handle == NULL)
        return ow_ff_get_ptr(arc, handle, offset, size);
    {
        uint32_t pin_before = arc->pin_count;
        uint32_t pin_ours;
        const uint8_t *orig;
        ours = ow_ff_get_ptr(arc, handle, offset, size);
        pin_ours = arc->pin_count;
        arc->pin_count = pin_before;
        orig = ow_orig_ff_get_ptr(arc, handle, offset, size);
        ow_ff_note("ff_get_ptr",
                   orig != ours || arc->pin_count != pin_ours);
        arc->pin_count = pin_ours;
    }
    return ours;
}

int32_t __watcall ow_ff_release_ptr_win32(ow_ff_archive *arc,
                                          ow_ff_slot *handle,
                                          int32_t offset, int32_t size);
#pragma aux ow_ff_release_ptr_win32 "*"
int32_t __watcall ow_ff_release_ptr_win32(ow_ff_archive *arc,
                                          ow_ff_slot *handle,
                                          int32_t offset, int32_t size)
{
    int32_t ours;
    if (ow_orig_ff_release_ptr == NULL || arc == NULL || handle == NULL)
        return ow_ff_release_ptr(arc, handle, offset, size);
    {
        uint32_t pin_before = arc->pin_count;
        uint32_t pin_ours;
        int32_t orig;
        ours = ow_ff_release_ptr(arc, handle, offset, size);
        pin_ours = arc->pin_count;
        arc->pin_count = pin_before;
        orig = ow_orig_ff_release_ptr(arc, handle, offset, size);
        ow_ff_note("ff_release_ptr",
                   orig != ours || arc->pin_count != pin_ours);
        arc->pin_count = pin_ours;
    }
    return ours;
}

int32_t __watcall ow_ff_tell_win32(void *unused_eax, ow_ff_slot *handle);
#pragma aux ow_ff_tell_win32 "*"
int32_t __watcall ow_ff_tell_win32(void *unused_eax, ow_ff_slot *handle)
{
    int32_t ours = ow_ff_tell(handle);
    (void)unused_eax;
    if (ow_orig_ff_tell != NULL)
        ow_ff_note("ff_tell", ow_orig_ff_tell(NULL, handle) != ours);
    return ours;
}

/* path_join + ff_open adapters. path_join is pure over its dst buffer,
 * so it shadow-checks against a byte copy; ff_open opens files and
 * resources, so like ff_close it runs replacement-only, logging each
 * call's path and result as its evidence. */
typedef int32_t (__watcall *ow_path_join_fn)(char *dst, uint32_t dst_size,
                                             const char *dir, const char *name);
static ow_path_join_fn ow_orig_path_join;
#define OW_FF_SEARCH_VA 0x00FA2B6Cu

int32_t __watcall ow_path_join_win32(char *dst, uint32_t dst_size,
                                     const char *dir, const char *name);
#pragma aux ow_path_join_win32 "*"
int32_t __watcall ow_path_join_win32(char *dst, uint32_t dst_size,
                                     const char *dir, const char *name)
{
    char scratch[0x400];
    int audit = ow_orig_path_join != NULL && dst_size <= sizeof scratch;
    int32_t ours;
    uint32_t i;

    if (audit)
        for (i = 0; i < dst_size; i++)
            scratch[i] = dst[i];
    ours = ow_path_join(dst, dst_size, dir, name);
    if (audit) {
        int32_t orig = ow_orig_path_join(scratch, dst_size, dir, name);
        int diff = orig != ours;
        for (i = 0; i < dst_size; i++)
            diff |= scratch[i] != dst[i];
        ow_ff_note("path_join", diff);
    }
    return ours;
}

static const uint8_t *win_resource_view(const char *path, int32_t *found)
{
    ow_handle info = FindResourceA(NULL, path, (const char *)(uintptr_t)10);
    if (info == NULL) {
        *found = 0;
        return NULL;
    }
    *found = 1;
    return (const uint8_t *)LockResource(LoadResource(NULL, info));
}

static uintptr_t win_create_file(const char *path)
{
    char resolved[OW_PHASE3_PATH_CAP];
    if (ow_p3_vfs_active() &&
        ow_p3_vfs_resolve_path(path, resolved, (uint32_t)sizeof resolved))
        path = resolved;
    return (uintptr_t)CreateFileA(path, 0x80000000u, 1u, NULL, 3u,
                                   0x10000000u, NULL);
}

static uintptr_t win_create_mapping(uintptr_t file)
{
    return (uintptr_t)CreateFileMappingA((ow_handle)file, NULL, 2u, 0, 0, NULL);
}

static const uint8_t *win_map_view(uintptr_t mapping)
{
    return (const uint8_t *)MapViewOfFile((ow_handle)mapping, 4u, 0, 0, 0);
}

static ow_ff_slot *win_alloc_slots(uint32_t bytes)
{
    return (ow_ff_slot *)LocalAlloc(0x40u, bytes);
}

static void win_close_archive(ow_ff_archive *arc)
{
    ow_ff_close(arc, &ow_ff_win32_close_ops);
}

static const ow_ff_open_ops ow_ff_win32_open_ops = {
    win_resource_view, win_create_file, win_create_mapping,
    win_map_view, win_alloc_slots, win_close_archive
};

int32_t __watcall ow_ff_open_win32(ow_ff_archive *arc, const char *path,
                                   uint32_t max_slots);
#pragma aux ow_ff_open_win32 "*"
int32_t __watcall ow_ff_open_win32(ow_ff_archive *arc, const char *path,
                                   uint32_t max_slots)
{
    const ow_ff_search_dirs *search =
        (const ow_ff_search_dirs *)va(ow_exe_base, OW_FF_SEARCH_VA);
    int32_t result = ow_ff_open(arc, path, max_slots,
                                &ow_ff_win32_open_ops, search);
    {
        char line[360];
        wsprintfA(line, "owhook: ff_open(\"%s\", slots %d) -> %d",
                  path ? path : "(null)", (int)max_slots, (int)result);
        ow_log(line);
    }
    return result;
}

/* shell archive wrappers over the game globals. ff_set_current audits
 * by rolling the two globals back and replaying the original;
 * open/close are destructive (they close and reopen the shell
 * archive), so they log like ff_open does. */
#define OW_FF_CURRENT_VA 0x00FA347Cu
#define OW_FF_CURRENT_FLAG_VA 0x00FA3480u
#define OW_SHELL_ARCHIVE_VA 0x00FA3484u
typedef void (__watcall *ow_ff_set_current_fn)(ow_ff_archive *arc);
static ow_ff_set_current_fn ow_orig_ff_set_current;

static ow_ff_archive **ow_current_slot(void)
{
    return (ow_ff_archive **)va(ow_exe_base, OW_FF_CURRENT_VA);
}
static uint32_t *ow_current_flag(void)
{
    return (uint32_t *)va(ow_exe_base, OW_FF_CURRENT_FLAG_VA);
}
static ow_ff_archive *ow_shell_archive(void)
{
    return (ow_ff_archive *)va(ow_exe_base, OW_SHELL_ARCHIVE_VA);
}

void __watcall ow_ff_set_current_win32(ow_ff_archive *arc);
#pragma aux ow_ff_set_current_win32 "*"
void __watcall ow_ff_set_current_win32(ow_ff_archive *arc)
{
    ow_ff_archive **current = ow_current_slot();
    uint32_t *flag = ow_current_flag();
    ow_ff_archive *old_current = *current;
    uint32_t old_flag = *flag;
    ow_ff_archive *ours_current;
    uint32_t ours_flag;

    ow_ff_set_current(current, flag, arc);
    if (ow_orig_ff_set_current != NULL) {
        ours_current = *current;
        ours_flag = *flag;
        *current = old_current;
        *flag = old_flag;
        ow_orig_ff_set_current(arc);
        ow_ff_note("ff_set_current",
                   *current != ours_current || *flag != ours_flag);
        *current = ours_current;
        *flag = ours_flag;
    }
}

int32_t __watcall ow_ff_open_shell_win32(const char *path, uint32_t max_slots);
#pragma aux ow_ff_open_shell_win32 "*"
int32_t __watcall ow_ff_open_shell_win32(const char *path, uint32_t max_slots)
{
    const ow_ff_search_dirs *search =
        (const ow_ff_search_dirs *)va(ow_exe_base, OW_FF_SEARCH_VA);
    int32_t result = ow_ff_open_shell_archive(
        ow_shell_archive(), ow_current_slot(), ow_current_flag(),
        path, max_slots, &ow_ff_win32_open_ops, search);
    {
        char line[360];
        wsprintfA(line, "owhook: ff_open_shell_archive(\"%s\", slots %d) -> %d",
                  path ? path : "(null)", (int)max_slots, (int)result);
        ow_log(line);
    }
    return result;
}

/* control_ctor adapter, shadow-checked on a snapshot copy
 * (label_ctor is replacement-only: its patch window holds
 * the rel32 call to control_ctor, which the verbatim
 * trampoline cannot replay). */
typedef uint8_t *(__watcall *ow_ctor_fn)(uint8_t *record);
static ow_ctor_fn ow_orig_control_ctor;
static ow_dword ow_ctor_calls, ow_ctor_mismatches;

uint8_t *__watcall ow_control_ctor_win32(uint8_t *record);
#pragma aux ow_control_ctor_win32 "*"
uint8_t *__watcall ow_control_ctor_win32(uint8_t *record)
{
    uint8_t copy[0xDC];
    uint32_t vt =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FB0u);
    int i;
    for (i = 0; i < 0xDC; i++)
        copy[i] = record[i];
    ow_control_ctor(record, vt);
    ow_ctor_calls++;
    if (ow_ctor_calls == 1 && ow_orig_control_ctor != NULL)
        ow_log("owhook: ctor shadow checking live (first: control_ctor)");
    if (ow_orig_control_ctor != NULL) {
        int diff = 0;
        ow_orig_control_ctor(copy);
        for (i = 0; i < 0xDC; i++)
            if (copy[i] != record[i])
                diff = 1;
        if (diff) {
            ow_ctor_mismatches++;
            if (ow_ctor_mismatches <= 3)
                ow_log("owhook: control_ctor mismatch");
        }
        if (ow_ctor_calls == 100 || ow_ctor_calls == 10000) {
            char line[200];
            wsprintfA(line,
                      "owhook: ctor shadow check: %d calls, %d mismatches",
                      (int)ow_ctor_calls, (int)ow_ctor_mismatches);
            ow_log(line);
        }
    }
    return record;
}

uint8_t *__watcall ow_label_ctor_win32(uint8_t *record);
#pragma aux ow_label_ctor_win32 "*"
uint8_t *__watcall ow_label_ctor_win32(uint8_t *record)
{
    return ow_label_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FB0u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F7Cu));
}

typedef void (__stdcall *ow_textbox_init_fn)(void *dst,
                                             const void *src);

static int32_t game_textbox_indirect(ow_cb_args *a)
{
    ow_textbox_init_fn fn =
        *(ow_textbox_init_fn *)va(ow_exe_base, 0x014106DCu);
    if (fn != NULL)
        fn((void *)(uintptr_t)a->stack[0],
           (const void *)(uintptr_t)a->stack[1]);
    return 0;
}

static const ow_spt_ctor_ops ow_game_spt_ctor_ops = {
    game_tu_call_regs, game_textbox_indirect
};

#define OW_VT_CONTROL 0x00526FB0u
#define OW_VT_SCROLLBAR 0x00526E14u

uint8_t *__watcall ow_scrollbar_ctor_win32(uint8_t *record);
#pragma aux ow_scrollbar_ctor_win32 "*"
uint8_t *__watcall ow_scrollbar_ctor_win32(uint8_t *record)
{
    return ow_scrollbar_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR),
        &ow_game_spt_ctor_ops);
}

uint8_t *__watcall ow_hscrollbar_ctor_win32(uint8_t *record);
#pragma aux ow_hscrollbar_ctor_win32 "*"
uint8_t *__watcall ow_hscrollbar_ctor_win32(uint8_t *record)
{
    return ow_hscrollbar_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526DE0u),
        &ow_game_spt_ctor_ops);
}

uint8_t *__watcall ow_vscrollbar_ctor_win32(uint8_t *record);
#pragma aux ow_vscrollbar_ctor_win32 "*"
uint8_t *__watcall ow_vscrollbar_ctor_win32(uint8_t *record)
{
    return ow_vscrollbar_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526DACu),
        &ow_game_spt_ctor_ops);
}

uint8_t *__watcall ow_animation_ctor_win32(uint8_t *record);
#pragma aux ow_animation_ctor_win32 "*"
uint8_t *__watcall ow_animation_ctor_win32(uint8_t *record)
{
    return ow_animation_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F48u));
}


void __watcall ow_scrollbar_set_224_win32(uint8_t *scrollbar,
                                          int32_t value);
#pragma aux ow_scrollbar_set_224_win32 "*"
void __watcall ow_scrollbar_set_224_win32(uint8_t *scrollbar,
                                          int32_t value)
{
    ow_scrollbar_set_224(scrollbar, value);
}

void __watcall ow_scrollbar_set_228_win32(uint8_t *scrollbar,
                                          int32_t value);
#pragma aux ow_scrollbar_set_228_win32 "*"
void __watcall ow_scrollbar_set_228_win32(uint8_t *scrollbar,
                                          int32_t value)
{
    ow_scrollbar_set_228(scrollbar, value);
}

void __watcall ow_scrollbar_set_15c_win32(uint8_t *scrollbar,
                                          int32_t value);
#pragma aux ow_scrollbar_set_15c_win32 "*"
void __watcall ow_scrollbar_set_15c_win32(uint8_t *scrollbar,
                                          int32_t value)
{
    ow_scrollbar_set_15c(scrollbar, value);
}

void __watcall ow_scrollbar_layout_a_win32(uint8_t *record);
#pragma aux ow_scrollbar_layout_a_win32 "*"
void __watcall ow_scrollbar_layout_a_win32(uint8_t *record)
{
    ow_scrollbar_layout_a(record);
}

void __watcall ow_scrollbar_layout_b_win32(uint8_t *record);
#pragma aux ow_scrollbar_layout_b_win32 "*"
void __watcall ow_scrollbar_layout_b_win32(uint8_t *record)
{
    ow_scrollbar_layout_b(record);
}

void __watcall ow_listview_item_init_win32(uint8_t *record,
                                           int32_t index);
#pragma aux ow_listview_item_init_win32 "*"
void __watcall ow_listview_item_init_win32(uint8_t *record,
                                           int32_t index)
{
    ow_listview_item_init(
        record, index,
        (const void *)va(ow_exe_base, 0x005211F4u),
        &ow_game_spt_ctor_ops);
}

void __watcall ow_scrollbar_thumb_win32(uint8_t *record);
#pragma aux ow_scrollbar_thumb_win32 "*"
void __watcall ow_scrollbar_thumb_win32(uint8_t *record)
{
    ow_scrollbar_thumb(record);
}

void __watcall ow_scrollbar_finish_win32(uint8_t *record);
#pragma aux ow_scrollbar_finish_win32 "*"
void __watcall ow_scrollbar_finish_win32(uint8_t *record)
{
    ow_scrollbar_finish(record, &ow_game_spt_ctor_ops);
}

void __watcall ow_scrollbar_set_rect_win32(uint8_t *record,
                                           int32_t x, int32_t y,
                                           int32_t w, int32_t h);
#pragma aux ow_scrollbar_set_rect_win32 "*"
void __watcall ow_scrollbar_set_rect_win32(uint8_t *record,
                                           int32_t x, int32_t y,
                                           int32_t w, int32_t h)
{
    ow_scrollbar_set_rect(record, x, y, w, h,
                          &ow_game_spt_ctor_ops);
}

void __watcall ow_textbox_finish_win32(uint8_t *record);
#pragma aux ow_textbox_finish_win32 "*"
void __watcall ow_textbox_finish_win32(uint8_t *record)
{
    ow_textbox_finish(record);
}

typedef int32_t (__watcall *ow_dirty_fn)(const uint8_t *record);
static ow_dirty_fn ow_orig_control_dirty;
static ow_dirty_fn ow_orig_scrollbar_dirty;

int32_t __watcall ow_control_dirty_win32(const uint8_t *record);
#pragma aux ow_control_dirty_win32 "*"
int32_t __watcall ow_control_dirty_win32(const uint8_t *record)
{
    int32_t ours = ow_control_dirty(record);
    if (ow_orig_control_dirty != NULL)
        ow_approach_note("control_dirty", ours,
                         ow_orig_control_dirty(record));
    return ours;
}

void __watcall ow_control_sync_win32(uint8_t *record);
#pragma aux ow_control_sync_win32 "*"
void __watcall ow_control_sync_win32(uint8_t *record)
{
    ow_control_sync(record);
}

int32_t __watcall ow_scrollbar_dirty_win32(const uint8_t *record);
#pragma aux ow_scrollbar_dirty_win32 "*"
int32_t __watcall ow_scrollbar_dirty_win32(const uint8_t *record)
{
    int32_t ours = ow_scrollbar_dirty(record);
    if (ow_orig_scrollbar_dirty != NULL)
        ow_approach_note("scrollbar_dirty", ours,
                         ow_orig_scrollbar_dirty(record));
    return ours;
}

void __watcall ow_scrollbar_sync_win32(uint8_t *record);
#pragma aux ow_scrollbar_sync_win32 "*"
void __watcall ow_scrollbar_sync_win32(uint8_t *record)
{
    ow_scrollbar_sync(record);
}

uint8_t *__watcall ow_container_ctor_win32(uint8_t *record);
#pragma aux ow_container_ctor_win32 "*"
uint8_t *__watcall ow_container_ctor_win32(uint8_t *record)
{
    return ow_container_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005257E0u));
}

void __watcall ow_container_finish_win32(uint8_t *record);
#pragma aux ow_container_finish_win32 "*"
void __watcall ow_container_finish_win32(uint8_t *record)
{
    ow_container_finish(record);
}

int32_t __watcall ow_container_add_win32(uint8_t *record,
                                         int32_t item);
#pragma aux ow_container_add_win32 "*"
int32_t __watcall ow_container_add_win32(uint8_t *record,
                                         int32_t item)
{
    return ow_container_add(record, item);
}



/* spt_keyword_id adapter: pure over the game's keyword table. The
 * shadow compare uses AL only - on the miss path the original leaves
 * its last strcmp result in the upper bytes, which callers never read. */
#define OW_SPT_KEYWORDS_VA 0x0052A040u
typedef int32_t (__watcall *ow_spt_keyword_fn)(const char *token);
static ow_spt_keyword_fn ow_orig_spt_keyword;
static ow_dword ow_spt_calls, ow_spt_mismatches;

int32_t __watcall ow_spt_keyword_win32(const char *token);
#pragma aux ow_spt_keyword_win32 "*"
int32_t __watcall ow_spt_keyword_win32(const char *token)
{
    const uint8_t *table = (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA);
    int32_t ours = ow_spt_keyword_id(table, token);
    ow_spt_calls++;
    if (ow_spt_calls == 1 && ow_orig_spt_keyword != NULL)
        ow_log("owhook: spt shadow checking live (first: spt_keyword_id)");
    if (ow_orig_spt_keyword != NULL) {
        int32_t orig = ow_orig_spt_keyword(token);
        if ((orig & 0xFF) != ours) {
            ow_spt_mismatches++;
            if (ow_spt_mismatches <= 3) {
                char line[260];
                wsprintfA(line,
                          "owhook: spt_keyword_id mismatch #%d token=\"%s\" ours=%d orig=%d",
                          (int)ow_spt_mismatches, token ? token : "(null)",
                          (int)ours, (int)(orig & 0xFF));
                ow_log(line);
            }
        }
        if (ow_spt_calls == 100 || ow_spt_calls == 10000 ||
            ow_spt_calls == 100000) {
            char line[200];
            wsprintfA(line, "owhook: spt shadow check: %d calls, %d mismatches",
                      (int)ow_spt_calls, (int)ow_spt_mismatches);
            ow_log(line);
        }
    }
    return ours;
}

/* spt_read_token adapter: the stream stays the game's (its Watcom
 * fgetc/ungetc bound by address, text-mode translation included), so
 * the replacement cannot be shadow-run without rewinding the stream;
 * it counts calls as its live evidence instead. ungetc at 0x4CE02C
 * takes a POINTER to the byte in EAX and the FILE* in EDX. */
#define OW_SPT_CTYPE_VA 0x005273FCu
#define OW_FGETC_VA 0x004CDFECu
#define OW_UNGETC_VA 0x004CE02Cu
typedef int32_t (__watcall *ow_fgetc_fn)(void *stream);
typedef void (__watcall *ow_ungetc_fn)(const uint8_t *ch, void *stream);
static ow_dword ow_token_calls;

static int32_t game_getc(void *stream)
{
    ow_fgetc_fn fgetc_ = (ow_fgetc_fn)va(ow_exe_base, OW_FGETC_VA);
    return fgetc_(stream);
}

static void game_ungetc(void *stream, int32_t ch)
{
    ow_ungetc_fn ungetc_ = (ow_ungetc_fn)va(ow_exe_base, OW_UNGETC_VA);
    uint8_t byte = (uint8_t)ch;
    ungetc_(&byte, stream);
}

static const ow_spt_stream_ops ow_game_stream_ops = {
    game_getc, game_ungetc
};

int32_t __watcall ow_spt_read_token_win32(void *stream, char *buf);
#pragma aux ow_spt_read_token_win32 "*"
int32_t __watcall ow_spt_read_token_win32(void *stream, char *buf)
{
    const uint8_t *ctable = (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA);
    int32_t result = ow_spt_read_token(ctable, &ow_game_stream_ops,
                                       stream, buf);
    ow_token_calls++;
    if (ow_token_calls == 1) {
        char line[260];
        wsprintfA(line, "owhook: spt_read_token live (first token \"%s\")",
                  buf ? buf : "(null)");
        ow_log(line);
    }
    if (ow_token_calls == 1000 || ow_token_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: spt_read_token: %d calls (replacement only)",
                  (int)ow_token_calls);
        ow_log(line);
    }
    return result;
}

int32_t __watcall ow_spt_common_win32(uint8_t *control,
                                      int32_t keyword,
                                      void *stream);
#pragma aux ow_spt_common_win32 "*"
int32_t __watcall ow_spt_common_win32(uint8_t *control,
                                      int32_t keyword,
                                      void *stream)
{
    return ow_spt_parse_common_attrs(
        control, keyword,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream);
}

typedef int32_t (__watcall *ow_pic_vfunc_fn)(void *obj, const char *path,
                                             int32_t from_memory);

static int32_t game_pic_vfunc(void *obj, const char *path, int32_t from_memory)
{
    uint32_t vt = *(uint32_t *)((uint8_t *)obj + 0x34);
    ow_pic_vfunc_fn fn =
        *(ow_pic_vfunc_fn *)((uint8_t *)(uintptr_t)vt + 4);
    return fn(obj, path, from_memory);
}

static const ow_spt_pic_ops ow_game_spt_pic_ops = {
    game_tu_call_regs, game_pic_vfunc
};

#define OW_PIC_TABLE_VA 0x00F850B8u
#define OW_PIC_STR_VA 0x00523702u

int32_t __watcall ow_spt_load_picture_win32(const char *dir,
                                            const char *name,
                                            uint32_t *out_slot);
#pragma aux ow_spt_load_picture_win32 "*"
int32_t __watcall ow_spt_load_picture_win32(const char *dir,
                                            const char *name,
                                            uint32_t *out_slot)
{
    return ow_spt_load_picture(
        dir, name, out_slot,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u),
        &ow_game_spt_pic_ops);
}

void __watcall ow_spt_parse_pictures_win32(uint8_t *picset,
                                           void *stream,
                                           char *namebuf);
#pragma aux ow_spt_parse_pictures_win32 "*"
void __watcall ow_spt_parse_pictures_win32(uint8_t *picset,
                                           void *stream,
                                           char *namebuf)
{
    ow_spt_parse_pictures(
        picset, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_button_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream);
#pragma aux ow_spt_button_attrs_win32 "*"
int32_t __watcall ow_spt_button_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream)
{
    return ow_spt_parse_button_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, 0x0052370Au),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_toggle_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream);
#pragma aux ow_spt_toggle_attrs_win32 "*"
int32_t __watcall ow_spt_toggle_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream)
{
    return ow_spt_parse_toggle_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const char *)va(ow_exe_base, 0x0052370Cu),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_slider_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream);
#pragma aux ow_spt_slider_attrs_win32 "*"
int32_t __watcall ow_spt_slider_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream)
{
    return ow_spt_parse_slider_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_listbox_attrs_win32(uint8_t *control,
                                             int32_t keyword,
                                             void *stream);
#pragma aux ow_spt_listbox_attrs_win32 "*"
int32_t __watcall ow_spt_listbox_attrs_win32(uint8_t *control,
                                             int32_t keyword,
                                             void *stream)
{
    return ow_spt_parse_listbox_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

typedef int32_t (OW_STD *ow_measure_fn)(int32_t dc,
                                         const char *seg,
                                         int32_t len,
                                         int32_t *wh);
typedef int32_t (OW_STD *ow_select_fn)(int32_t dc, int32_t obj);

static int32_t game_text_begin(uint8_t *control, int32_t fields[5])
{
    ow_cb_args a;
    (void)control;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    a.edx = (int32_t)(uintptr_t)&fields[2];
    (void)game_tu_call_regs(0x4EFA68, &a);
    memset(&a, 0, sizeof a);
    a.eax = 1;
    fields[4] = game_tu_call_regs(0x48D85C, &a);
    if (fields[4] != 0) {
        /* 0x4918BB..CD: save the old font for this same DC. */
        ow_select_fn select_obj =
            *(ow_select_fn *)va(ow_exe_base, 0x0141022Cu);
        fields[3] = select_obj(fields[2],
                               *(const int32_t *)(uintptr_t)fields[4]);
    }
    return fields[4];
}

static int32_t game_text_seg(uint8_t *control, int32_t fields[5],
                             const char *seg, int32_t len)
{
    ow_measure_fn fn =
        *(ow_measure_fn *)va(ow_exe_base, 0x01410218u);
    (void)control;
    (void)fn(fields[2], seg, len, fields);
    return fields[0];
}

static void game_text_end(uint8_t *control, int32_t fields[5])
{
    ow_cb_args a;
    (void)control;
    if (fields[4] != 0) {
        ow_select_fn select_obj =
            *(ow_select_fn *)va(ow_exe_base, 0x0141022Cu);
        (void)select_obj(fields[2], fields[3]);
    }
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    a.edx = fields[2];
    (void)game_tu_call_regs(0x4EFA7C, &a);
}

static const ow_label_text_ops ow_game_label_text_ops = {
    game_text_begin, game_text_seg, game_text_end
};

void __watcall ow_label_set_text_win32(uint8_t *control,
                                       const char *text);
#pragma aux ow_label_set_text_win32 "*"
void __watcall ow_label_set_text_win32(uint8_t *control,
                                       const char *text)
{
    ow_label_set_text(control, text, &ow_game_label_text_ops);
}

void __watcall ow_spt_pic_table_add_win32(int32_t unused,
                                          const char *name);
#pragma aux ow_spt_pic_table_add_win32 "*"
void __watcall ow_spt_pic_table_add_win32(int32_t unused,
                                          const char *name)
{
    ow_pic_table_globals g;
    (void)unused;
    g.table = (uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA);
    g.count = (int32_t *)va(ow_exe_base, 0x00F850B4u);
    g.dir = (const char *)va(ow_exe_base, 0x0052372Au);
    ow_spt_pic_table_add(
        name, &g, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_runanimation_body_win32(uint8_t *screen,
                                                 uint8_t *control,
                                                 char *namebuf,
                                                 void *stream);
#pragma aux ow_spt_runanimation_body_win32 "*"
int32_t __watcall ow_spt_runanimation_body_win32(uint8_t *screen,
                                                 uint8_t *control,
                                                 char *namebuf,
                                                 void *stream)
{
    return ow_spt_parse_runanimation_body(
        screen, control, namebuf,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream);
}

int32_t __watcall ow_spt_transrot_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream);
#pragma aux ow_spt_transrot_attrs_win32 "*"
int32_t __watcall ow_spt_transrot_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream)
{
    return ow_spt_parse_transrot_attrs(
        control, keyword,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream);
}

int32_t __watcall ow_spt_moveto_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream);
#pragma aux ow_spt_moveto_attrs_win32 "*"
int32_t __watcall ow_spt_moveto_attrs_win32(uint8_t *control,
                                            int32_t keyword,
                                            void *stream)
{
    return ow_spt_parse_moveto_attrs(
        control, keyword,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream);
}

int32_t __watcall ow_spt_animation_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream);
#pragma aux ow_spt_animation_body_win32 "*"
int32_t __watcall ow_spt_animation_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream)
{
    (void)unused;
    return ow_spt_parse_animation_body(
        control, namebuf,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops);
}

int32_t __watcall ow_spt_object3d_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream);
#pragma aux ow_spt_object3d_attrs_win32 "*"
int32_t __watcall ow_spt_object3d_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream)
{
    return ow_spt_parse_object3d_attrs(
        control, keyword,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream);
}

int32_t __watcall ow_spt_object19_body_win32(int32_t unused,
                                             uint8_t *control,
                                             char *namebuf,
                                             void *stream);
#pragma aux ow_spt_object19_body_win32 "*"
int32_t __watcall ow_spt_object19_body_win32(int32_t unused,
                                             uint8_t *control,
                                             char *namebuf,
                                             void *stream)
{
    (void)unused;
    return ow_spt_parse_object19_body(
        control, namebuf,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream);
}

int32_t __watcall ow_spt_listview_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream);
#pragma aux ow_spt_listview_attrs_win32 "*"
int32_t __watcall ow_spt_listview_attrs_win32(uint8_t *control,
                                              int32_t keyword,
                                              void *stream)
{
    return ow_spt_parse_listview_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_container_attrs_win32(uint8_t *control,
                                               int32_t keyword,
                                               void *stream);
#pragma aux ow_spt_container_attrs_win32 "*"
int32_t __watcall ow_spt_container_attrs_win32(uint8_t *control,
                                               int32_t keyword,
                                               void *stream)
{
    return ow_spt_parse_container_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_container_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream);
#pragma aux ow_spt_container_body_win32 "*"
int32_t __watcall ow_spt_container_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream)
{
    ow_spt_vtables vt;
    (void)unused;
    vt.control =
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL);
    vt.label =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F7Cu);
    vt.button =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005270F8u);
    vt.toggle =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005270C4u);
    vt.scrollbar =
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR);
    vt.listbox =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525AD4u);
    vt.listview =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525B1Cu);
    vt.textbox =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527184u);
    vt.pcx =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u);
    vt.tim =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u);
    vt.button_dir =
        (const char *)va(ow_exe_base, 0x0052370Au);
    vt.textbox_dir =
        (const char *)va(ow_exe_base, 0x00523722u);
    vt.textbox_empty =
        (const char *)va(ow_exe_base, 0x0052396Cu);
    vt.listbox_fn_table =
        (const void *)va(ow_exe_base, 0x005211F0u);
    return ow_spt_parse_container_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        &vt, &ow_game_spt_ctor_ops);
}

typedef void *(__watcall *ow_fopen_fn)(const char *path,
                                        const char *mode);
typedef void (__watcall *ow_fclose_fn)(void *stream);
typedef int32_t (__watcall *ow_time_fn)(void);
typedef int32_t (__stdcall *ow_stack2_fn)(void *dst,
                                          const void *src);
typedef void (__watcall *ow_bg_vfn8)(void *pic, const void *vt,
                                     void *pic2, void *bg);
typedef void (__watcall *ow_bg_vfn0)(void *pic, int32_t two,
                                     const void *vt, void *bg);

static void *game_pf_fopen(const char *path, const char *mode)
{
    ow_fopen_fn fn = (ow_fopen_fn)va(ow_exe_base, 0x004CF513u);
    return fn(path, mode);
}

static void game_pf_fclose(void *stream)
{
    ow_fclose_fn fn = (ow_fclose_fn)va(ow_exe_base, 0x004CF7E5u);
    fn(stream);
}

static int32_t game_pf_time_now(void)
{
    ow_time_fn fn = (ow_time_fn)va(ow_exe_base, 0x004CC318u);
    return fn();
}

static int32_t game_pf_call_stack2(uint32_t slot_va, void *dst,
                                   const void *src)
{
    ow_stack2_fn fn =
        *(ow_stack2_fn *)va(ow_exe_base, slot_va);
    if (fn == NULL)
        return 0;
    return fn(dst, src);
}

/* the bg picture release pair at 0x49AAE9-0x49AB09:
 * [[pic+0x34]+8](EAX pic, EDX vtable, EBX pic, ECX bg),
 * re-read the slot, [[pic+0x34]+0](EAX pic, EDX 2,
 * EBX vtable, ECX bg) */
static void game_pf_bg_release(uint8_t *bg)
{
    uint8_t *pic = *(uint8_t **)bg;
    uint32_t vt;
    if (pic != NULL) {
        ow_bg_vfn8 fn;
        vt = *(uint32_t *)(pic + 0x34);
        fn = *(ow_bg_vfn8 *)((uint8_t *)(uintptr_t)vt + 8);
        fn(pic, (const void *)(uintptr_t)vt, pic, bg);
    }
    pic = *(uint8_t **)bg;
    if (pic != NULL) {
        ow_bg_vfn0 fn;
        vt = *(uint32_t *)(pic + 0x34);
        fn = *(ow_bg_vfn0 *)(uintptr_t)vt;
        fn(pic, 2, (const void *)(uintptr_t)vt, bg);
    }
}

static const ow_spt_file_ops ow_game_spt_file_ops = {
    game_pf_fopen, game_pf_fclose, game_pf_time_now,
    game_pf_call_stack2, game_pf_bg_release
};

static ow_dword ow_parse_file_calls;

static void game_spt_parse_bundle(ow_spt_vtables *vt,
                                  ow_pic_table_globals *pic,
                                  ow_spt_file_globals *g)
{
    vt->control =
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL);
    vt->label =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F7Cu);
    vt->button =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005270F8u);
    vt->toggle =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005270C4u);
    vt->scrollbar =
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR);
    vt->listbox =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525AD4u);
    vt->listview =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525B1Cu);
    vt->textbox =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527184u);
    vt->pcx =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u);
    vt->tim =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u);
    vt->button_dir =
        (const char *)va(ow_exe_base, 0x0052370Au);
    vt->textbox_dir =
        (const char *)va(ow_exe_base, 0x00523722u);
    vt->textbox_empty =
        (const char *)va(ow_exe_base, 0x0052396Cu);
    vt->listbox_fn_table =
        (const void *)va(ow_exe_base, 0x005211F0u);
    pic->table = (uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA);
    pic->count = (int32_t *)va(ow_exe_base, 0x00F850B4u);
    pic->dir = (const char *)va(ow_exe_base, 0x0052372Au);
    g->search = (const ow_ff_search_dirs *)va(ow_exe_base,
                                              0x00FA2B6Cu);
    g->mode_first = (const char *)va(ow_exe_base, 0x0052372Cu);
    g->mode_search = (const char *)va(ow_exe_base, 0x0052372Eu);
    g->db_dir = (const char *)va(ow_exe_base, 0x00523730u);
    g->bg_dir = (const char *)va(ow_exe_base, 0x00523732u);
    g->empty_str = (const char *)va(ow_exe_base, 0x005236DCu);
    g->load_str_base = (const char *)va(ow_exe_base,
                                       OW_PIC_STR_VA);
    g->button_load_str = (const char *)va(ow_exe_base,
                                         0x0052370Au);
    g->toggle_focus_dir = (const char *)va(ow_exe_base,
                                          0x0052370Cu);
    g->scrollbar_focus_dir = (const char *)va(ow_exe_base,
                                             0x00523724u);
    g->pic = pic;
    g->textdisplay_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x0052712Cu);
    g->slider_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527090u);
    g->movie_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x0052705Cu);
    g->object3d_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527028u);
    g->object19_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FF4u);
    g->anim_base_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F44u);
    g->transrot_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FF0u);
    g->moveto_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FECu);
    g->playmovie_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FE8u);
    g->runanim_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526FE4u);
    g->animation_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526F48u);
    g->container_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x005257E0u);
    g->hscrollbar_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526DE0u);
    g->vscrollbar_vtable =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526DACu);
}

int32_t __watcall ow_spt_parse_file_win32(uint8_t *screen,
                                          const char *path);
#pragma aux ow_spt_parse_file_win32 "*"
int32_t __watcall ow_spt_parse_file_win32(uint8_t *screen,
                                          const char *path)
{
    ow_spt_vtables vt;
    ow_pic_table_globals pic;
    ow_spt_file_globals g;
    game_spt_parse_bundle(&vt, &pic, &g);
    ow_parse_file_calls++;
    if (ow_parse_file_calls == 1) {
        char line[260];
        wsprintfA(line, "owhook: spt_parse_file live (%s)",
                  path ? path : "(null)");
        ow_log(line);
    }
    return ow_spt_parse_file(
        screen, path,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, &ow_game_spt_pic_ops,
        &ow_game_spt_ctor_ops, &vt, &ow_game_label_text_ops,
        &ow_game_spt_file_ops, &g);
}

/* shell_screen_load setup calls with exactly-matched
 * __watcall shapes (callees clean their own stack
 * words, so the shared 5-word regs9 caller must not
 * be used for the plain-ret / ret-4 setup fns). */
typedef int32_t (__watcall *ow_regs4_fn)(int32_t, int32_t,
                                         int32_t, int32_t);
typedef int32_t (__watcall *ow_regs5_fn)(int32_t, int32_t,
                                         int32_t, int32_t,
                                         int32_t);
typedef int32_t (__watcall *ow_regs10_fn)(int32_t, int32_t,
                                          int32_t, int32_t,
                                          int32_t, int32_t,
                                          int32_t, int32_t,
                                          int32_t, int32_t);

static int32_t game_sl_call_regs4(uint32_t addr, ow_cb_args *a)
{
    return ((ow_regs4_fn)va(ow_exe_base, addr))(
        a->eax, a->edx, a->ebx, a->ecx);
}

static int32_t game_sl_call_regs4_s1(uint32_t addr, ow_cb_args *a)
{
    return ((ow_regs5_fn)va(ow_exe_base, addr))(
        a->eax, a->edx, a->ebx, a->ecx, a->stack[0]);
}

static int32_t game_sl_call_eax_stack6(uint32_t addr,
                                       int32_t eax_val,
                                       const int32_t vals[6])
{
    return ((ow_regs10_fn)va(ow_exe_base, addr))(
        eax_val, 0, 0, 0, vals[0], vals[1], vals[2], vals[3],
        vals[4], vals[5]);
}

static const ow_screen_load_ops ow_game_screen_load_ops = {
    game_sl_call_regs4, game_sl_call_regs4_s1,
    game_sl_call_eax_stack6
};

static ow_dword ow_screen_load_calls;

int32_t __watcall ow_shell_screen_load_win32(uint8_t *screen,
                                             const char *path,
                                             const void *handler);
#pragma aux ow_shell_screen_load_win32 "*"
int32_t __watcall ow_shell_screen_load_win32(uint8_t *screen,
                                             const char *path,
                                             const void *handler)
{
    ow_spt_vtables vt;
    ow_pic_table_globals pic;
    ow_spt_file_globals g;
    ow_screen_load_globals sg;
    game_spt_parse_bundle(&vt, &pic, &g);
    sg.unknown_f8524c =
        (uint32_t *)va(ow_exe_base, 0x00F8524Cu);
    sg.display_ptr =
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00748534u);
    ow_screen_load_calls++;
    if (ow_screen_load_calls == 1) {
        char line[260];
        wsprintfA(line, "owhook: shell_screen_load live (%s)",
                  path ? path : "(null)");
        ow_log(line);
    }
    return ow_shell_screen_load(
        screen, path, handler,
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, &ow_game_spt_pic_ops,
        &ow_game_spt_ctor_ops, &vt, &ow_game_label_text_ops,
        &ow_game_spt_file_ops, &g, &ow_game_screen_load_ops,
        &sg);
}

uint8_t *__watcall ow_textbox_ctor_win32(uint8_t *record);
#pragma aux ow_textbox_ctor_win32 "*"
uint8_t *__watcall ow_textbox_ctor_win32(uint8_t *record)
{
    return ow_textbox_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527184u),
        (const char *)va(ow_exe_base, 0x0052396Cu),
        &ow_game_spt_ctor_ops);
}

uint32_t __watcall ow_listbox_layout_win32(uint8_t *record);
#pragma aux ow_listbox_layout_win32 "*"
uint32_t __watcall ow_listbox_layout_win32(uint8_t *record)
{
    return ow_listbox_layout(record);
}

uint8_t * __watcall ow_listbox_reset_win32(uint8_t *record);
#pragma aux ow_listbox_reset_win32 "*"
uint8_t * __watcall ow_listbox_reset_win32(uint8_t *record)
{
    return ow_listbox_reset(record, (const void *)va(ow_exe_base, 0x005211F0u),
                            &ow_game_spt_ctor_ops);
}

uint64_t __watcall ow_listbox_select_win32(uint8_t *record, int32_t index);
#pragma aux ow_listbox_select_win32 "*"
uint64_t __watcall ow_listbox_select_win32(uint8_t *record, int32_t index)
{
    return ow_listbox_select(record, index);
}

int32_t __watcall ow_listbox_previous_win32(uint8_t *record);
#pragma aux ow_listbox_previous_win32 "*"
int32_t __watcall ow_listbox_previous_win32(uint8_t *record)
{
    return ow_listbox_previous(record);
}

int32_t __watcall ow_listbox_deselect_win32(uint8_t *record);
#pragma aux ow_listbox_deselect_win32 "*"
int32_t __watcall ow_listbox_deselect_win32(uint8_t *record)
{
    return ow_listbox_deselect(record);
}

int32_t __watcall ow_listbox_scroll_to_win32(uint8_t *record, int32_t index);
#pragma aux ow_listbox_scroll_to_win32 "*"
int32_t __watcall ow_listbox_scroll_to_win32(uint8_t *record, int32_t index)
{
    return ow_listbox_scroll_to(record, index);
}

int32_t __watcall ow_environment_name_win32(char *out);
#pragma aux ow_environment_name_win32 "*"
int32_t __watcall ow_environment_name_win32(char *out)
{
    return ow_environment_name(out, (const char *)va(ow_exe_base, 0x009FF620u));
}

int32_t * __watcall ow_font_slot_win32(int32_t eax);
#pragma aux ow_font_slot_win32 "*"
int32_t * __watcall ow_font_slot_win32(int32_t eax)
{
    return ow_font_slot(eax, (int32_t *)va(ow_exe_base, 0x00A04720u));
}

void __watcall ow_control_rect_win32(uint8_t *record, int32_t x,
                                    int32_t y, int32_t width, int32_t height);
#pragma aux ow_control_rect_win32 "*"
void __watcall ow_control_rect_win32(uint8_t *record, int32_t x,
                                    int32_t y, int32_t width, int32_t height)
{
    ow_control_rect(record, x, y, width, height);
}

int32_t __watcall ow_input_set_keyboard_flag_win32(int32_t eax);
#pragma aux ow_input_set_keyboard_flag_win32 "*"
int32_t __watcall ow_input_set_keyboard_flag_win32(int32_t eax)
{
    return ow_input_set_keyboard_flag(eax, (uint8_t *)va(ow_exe_base, 0x00FA2B58u));
}

uint8_t *__watcall ow_listbox_ctor_win32(uint8_t *record);
#pragma aux ow_listbox_ctor_win32 "*"
uint8_t *__watcall ow_listbox_ctor_win32(uint8_t *record)
{
    return ow_listbox_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525AD4u),
        (const void *)va(ow_exe_base, 0x005211F0u),
        &ow_game_spt_ctor_ops);
}

uint8_t *__watcall ow_listview_ctor_win32(uint8_t *record);
#pragma aux ow_listview_ctor_win32 "*"
uint8_t *__watcall ow_listview_ctor_win32(uint8_t *record)
{
    return ow_listview_ctor(
        record, (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_CONTROL),
        (uint32_t)(uintptr_t)va(ow_exe_base, OW_VT_SCROLLBAR),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00525B1Cu),
        (const void *)va(ow_exe_base, 0x005211F0u),
        &ow_game_spt_ctor_ops);
}

int32_t __watcall ow_spt_listview_body_win32(int32_t unused,
                                             uint8_t *control,
                                             char *namebuf,
                                             void *stream);
#pragma aux ow_spt_listview_body_win32 "*"
int32_t __watcall ow_spt_listview_body_win32(int32_t unused,
                                             uint8_t *control,
                                             char *namebuf,
                                             void *stream)
{
    (void)unused;
    return ow_spt_parse_listview_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u),
        &ow_game_spt_ctor_ops);
}

int32_t __watcall ow_spt_listbox_body_win32(int32_t unused,
                                            uint8_t *control,
                                            char *namebuf,
                                            void *stream);
#pragma aux ow_spt_listbox_body_win32 "*"
int32_t __watcall ow_spt_listbox_body_win32(int32_t unused,
                                            uint8_t *control,
                                            char *namebuf,
                                            void *stream)
{
    (void)unused;
    return ow_spt_parse_listbox_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u),
        &ow_game_spt_ctor_ops);
}

int32_t __watcall ow_spt_scrollbar_attrs_win32(uint8_t *control,
                                               int32_t keyword,
                                               void *stream);
#pragma aux ow_spt_scrollbar_attrs_win32 "*"
int32_t __watcall ow_spt_scrollbar_attrs_win32(uint8_t *control,
                                               int32_t keyword,
                                               void *stream)
{
    return ow_spt_parse_scrollbar_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const char *)va(ow_exe_base, 0x00523724u),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_scrollbar_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream);
#pragma aux ow_spt_scrollbar_body_win32 "*"
int32_t __watcall ow_spt_scrollbar_body_win32(int32_t unused,
                                              uint8_t *control,
                                              char *namebuf,
                                              void *stream)
{
    (void)unused;
    return ow_spt_parse_scrollbar_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const char *)va(ow_exe_base, 0x00523724u),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u),
        &ow_game_spt_ctor_ops);
}

int32_t __watcall ow_spt_textbox_attrs_win32(uint8_t *control,
                                             int32_t keyword,
                                             void *stream);
#pragma aux ow_spt_textbox_attrs_win32 "*"
int32_t __watcall ow_spt_textbox_attrs_win32(uint8_t *control,
                                             int32_t keyword,
                                             void *stream)
{
    return ow_spt_parse_textbox_attrs(
        control, keyword,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, 0x00523722u),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_textbox_body_win32(int32_t unused,
                                            uint8_t *control,
                                            char *namebuf,
                                            void *stream);
#pragma aux ow_spt_textbox_body_win32 "*"
int32_t __watcall ow_spt_textbox_body_win32(int32_t unused,
                                            uint8_t *control,
                                            char *namebuf,
                                            void *stream)
{
    (void)unused;
    return ow_spt_parse_textbox_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, 0x00523722u),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_button_body_win32(int32_t unused,
                                           uint8_t *control,
                                           char *namebuf,
                                           void *stream);
#pragma aux ow_spt_button_body_win32 "*"
int32_t __watcall ow_spt_button_body_win32(int32_t unused,
                                           uint8_t *control,
                                           char *namebuf,
                                           void *stream)
{
    (void)unused;
    return ow_spt_parse_button_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const char *)va(ow_exe_base, 0x0052370Au),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

int32_t __watcall ow_spt_toggle_body_win32(int32_t unused,
                                           uint8_t *control,
                                           char *namebuf,
                                           void *stream);
#pragma aux ow_spt_toggle_body_win32 "*"
int32_t __watcall ow_spt_toggle_body_win32(int32_t unused,
                                           uint8_t *control,
                                           char *namebuf,
                                           void *stream)
{
    (void)unused;
    return ow_spt_parse_toggle_body(
        control, namebuf,
        (const uint32_t *)va(ow_exe_base, OW_PIC_TABLE_VA),
        (const char *)va(ow_exe_base, OW_PIC_STR_VA),
        (const char *)va(ow_exe_base, 0x0052370Cu),
        (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA),
        (const uint8_t *)va(ow_exe_base, OW_SPT_KEYWORDS_VA),
        &ow_game_stream_ops, stream, &ow_game_spt_pic_ops,
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526778u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527160u));
}

/* atoi adapter: pure over the string and the game's ctype table. */
typedef int32_t (__watcall *ow_atoi_fn)(const char *s);
static ow_atoi_fn ow_orig_atoi;
static ow_dword ow_atoi_calls, ow_atoi_mismatches;

int32_t __watcall ow_atoi_win32(const char *s);
#pragma aux ow_atoi_win32 "*"
int32_t __watcall ow_atoi_win32(const char *s)
{
    const uint8_t *ctable = (const uint8_t *)va(ow_exe_base, OW_SPT_CTYPE_VA);
    int32_t ours = ow_atoi(ctable, s);
    ow_atoi_calls++;
    if (ow_atoi_calls == 1 && ow_orig_atoi != NULL)
        ow_log("owhook: atoi shadow checking live");
    if (ow_orig_atoi != NULL) {
        int32_t orig = ow_orig_atoi(s);
        if (orig != ours) {
            ow_atoi_mismatches++;
            if (ow_atoi_mismatches <= 3) {
                char line[260];
                wsprintfA(line,
                          "owhook: atoi mismatch #%d \"%s\" ours=%d orig=%d",
                          (int)ow_atoi_mismatches, s ? s : "(null)",
                          (int)ours, (int)orig);
                ow_log(line);
            }
        }
        if (ow_atoi_calls == 100 || ow_atoi_calls == 10000 ||
            ow_atoi_calls == 100000) {
            char line[200];
            wsprintfA(line, "owhook: atoi shadow check: %d calls, %d mismatches",
                      (int)ow_atoi_calls, (int)ow_atoi_mismatches);
            ow_log(line);
        }
    }
    return ours;
}

/* CRT string adapters, shadow-checked on their exact results. */
typedef int32_t (__watcall *ow_strcmp_fn)(const char *a, const char *b);
typedef const char *(__watcall *ow_strrchr_fn)(const char *s, int32_t ch);
typedef char *(__watcall *ow_strncpy_fn)(char *dst, const char *src,
                                         uint32_t n);
static ow_strcmp_fn ow_orig_strcmp;
static ow_strrchr_fn ow_orig_strrchr;
static ow_strncpy_fn ow_orig_strncpy;
static ow_dword ow_crt_calls, ow_crt_mismatches;

static void ow_crt_note(const char *what, int mismatch)
{
    ow_crt_calls++;
    if (ow_crt_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: crt shadow checking live (first: %s)", what);
        ow_log(line);
    }
    if (mismatch) {
        ow_crt_mismatches++;
        if (ow_crt_mismatches <= 3) {
            char line[200];
            wsprintfA(line, "owhook: %s mismatch #%d", what,
                      (int)ow_crt_mismatches);
            ow_log(line);
        }
    }
    if (ow_crt_calls == 100 || ow_crt_calls == 10000 ||
        ow_crt_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: crt shadow check: %d calls, %d mismatches",
                  (int)ow_crt_calls, (int)ow_crt_mismatches);
        ow_log(line);
    }
}

int32_t __watcall ow_strcmp_win32(const char *a, const char *b);
#pragma aux ow_strcmp_win32 "*"
int32_t __watcall ow_strcmp_win32(const char *a, const char *b)
{
    int32_t ours = ow_strcmp(a, b);
    if (ow_orig_strcmp != NULL)
        ow_crt_note("strcmp", ow_orig_strcmp(a, b) != ours);
    return ours;
}

const char *__watcall ow_strrchr_win32(const char *s, int32_t ch);
#pragma aux ow_strrchr_win32 "*"
const char *__watcall ow_strrchr_win32(const char *s, int32_t ch)
{
    const char *ours = ow_strrchr(s, ch);
    if (ow_orig_strrchr != NULL)
        ow_crt_note("strrchr", ow_orig_strrchr(s, ch) != ours);
    return ours;
}

char *__watcall ow_strncpy_win32(char *dst, const char *src, uint32_t n);
#pragma aux ow_strncpy_win32 "*"
char *__watcall ow_strncpy_win32(char *dst, const char *src, uint32_t n)
{
    char scratch[0x400];
    char *ours = ow_strncpy(dst, src, n);
    if (ow_orig_strncpy != NULL && n <= sizeof scratch) {
        char *orig = ow_orig_strncpy(scratch, src, n);
        int diff = (orig - scratch) != (ours - dst);
        uint32_t i;
        for (i = 0; i < n; i++)
            diff |= scratch[i] != dst[i];
        ow_crt_note("strncpy", diff);
    }
    return ours;
}

/* tpc_load adapter: the table and counters are the game's globals,
 * the renderer queries and palette allocator its own functions bound
 * by address. It rewrites table entries and palettes, so like ff_open
 * it runs replacement-only and logs each call. */
#define OW_TEXTURES_VA 0x012888F8u
#define OW_TEX_COUNT_VA 0x0128E8F8u
#define OW_TEX_FLAG20_VA 0x0128E8FCu
#define OW_TEX_CONVERTED_VA 0x0128E900u
#define OW_TEX_NEXT_VA 0x0128E904u
typedef void (__watcall *ow_free_tracked_fn)(void);
typedef int32_t (__watcall *ow_query_fn)(void);
typedef void *(__watcall *ow_convert_palette_fn)(void *palette);

static void game_free_tracked(void)
{
    ((ow_free_tracked_fn)va(ow_exe_base, 0x004FEE5Cu))();
}

static int32_t game_d3d_enabled(void)
{
    return ((ow_query_fn)va(ow_exe_base, 0x004E729Cu))() & 0xFF;
}

static int32_t game_display_565(void)
{
    return ((ow_query_fn)va(ow_exe_base, 0x004E7C28u))() & 0xFF;
}

static void *game_convert_palette(void *palette)
{
    return ((ow_convert_palette_fn)va(ow_exe_base, 0x004FEE24u))(palette);
}

static const ow_tpc_ops ow_game_tpc_ops = {
    game_free_tracked, game_d3d_enabled, game_display_565,
    game_convert_palette
};

int32_t __watcall ow_tpc_load_win32(const uint8_t *data, int32_t append);
#pragma aux ow_tpc_load_win32 "*"
int32_t __watcall ow_tpc_load_win32(const uint8_t *data, int32_t append)
{
    int32_t result = ow_tpc_load(
        (ow_texture *)va(ow_exe_base, OW_TEXTURES_VA),
        (int32_t *)va(ow_exe_base, OW_TEX_COUNT_VA),
        (int32_t *)va(ow_exe_base, OW_TEX_FLAG20_VA),
        (int32_t *)va(ow_exe_base, OW_TEX_CONVERTED_VA),
        (int32_t *)va(ow_exe_base, OW_TEX_NEXT_VA),
        data, append, &ow_game_tpc_ops);
    {
        char line[200];
        wsprintfA(line,
                  "owhook: tpc_load(append %d) -> %d (textures now %d, next slot %d)",
                  (int)append, (int)result,
                  (int)*(int32_t *)va(ow_exe_base, OW_TEX_COUNT_VA),
                  (int)*(int32_t *)va(ow_exe_base, OW_TEX_NEXT_VA));
        ow_log(line);
    }
    if (result != -1 && ow_p3_ren_active()) {
        ow_p3_ren_mirror_tpc(
            (const ow_texture *)va(ow_exe_base, OW_TEXTURES_VA),
            append ? result : 0,
            *(const int32_t *)va(ow_exe_base, OW_TEX_COUNT_VA),
            append);
    }
    return result;
}

/* file_read_into + world_load_ramps adapters. The unified open at
 * 0x4CE158 stays original for now (archive-first lookup, search
 * dirs, insert-disc prompts); everything around it is replacement.
 * Both run replacement-only and log, like ff_open. */
typedef int32_t (__cdecl *ow_prompt_fn)(int32_t which, ...);
typedef void (__cdecl *ow_err_print_fn)(const char *msg);
typedef void (__watcall *ow_exit_fn)(int32_t code);
typedef void (__watcall *ow_void_fn)(void);
#define OW_SEARCH_TYPES_VA 0x00FA2BD4u
#define OW_FILE_BUFFER_VA 0x00FA3470u
#define OW_G_WORLD_VA 0x00656B48u
static ow_dword ow_read_calls, ow_open_calls;

static uintptr_t game_create_file(const char *path)
{
    char resolved[OW_PHASE3_PATH_CAP];
    if (ow_p3_vfs_active() &&
        ow_p3_vfs_resolve_path(path, resolved, (uint32_t)sizeof resolved))
        path = resolved;
    return (uintptr_t)CreateFileA(path, 0x80000000u, 0, NULL, 3u,
                                   0x10000080u, NULL);
}

static uint32_t game_file_size(uintptr_t handle)
{
    return GetFileSize((ow_handle)handle, NULL);
}

static int32_t game_prompt_missing(int32_t which, const char *path)
{
    ow_prompt_fn prompt = (ow_prompt_fn)va(ow_exe_base, 0x005023B0u);
    if (which == 0x13)
        return prompt(which);
    return prompt(which, path);
}

static void game_insert_disc(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x004D9980u))();
}

static const ow_open_ops ow_game_open_ops = {
    game_create_file, game_file_size, game_prompt_missing,
    game_insert_disc
};

static uintptr_t game_open_file(const char *path, uint32_t *size_out,
                                int32_t prompt, int32_t allow_type5,
                                int32_t stack_flag)
{
    return ow_file_open(
        path, size_out, prompt, allow_type5, stack_flag,
        &ow_game_open_ops, *ow_current_slot(), ow_current_flag(),
        (const ow_ff_search_dirs *)va(ow_exe_base, OW_FF_SEARCH_VA),
        (const int32_t *)va(ow_exe_base, OW_SEARCH_TYPES_VA));
}

static uint32_t game_read_file(uintptr_t handle, void *buf, uint32_t size)
{
    ow_dword read_out = 0;
    ReadFile((ow_handle)handle, buf, size, &read_out, NULL);
    return read_out;
}

static void game_close_file(uintptr_t handle)
{
    CloseHandle((ow_handle)handle);
}

static const ow_file_ops ow_game_file_ops = {
    game_open_file, game_read_file, game_close_file
};

uintptr_t __watcall ow_file_open_win32(const char *path,
                                       uint32_t *size_out, int32_t prompt,
                                       int32_t allow_type5,
                                       int32_t stack_flag);
#pragma aux ow_file_open_win32 "*"
uintptr_t __watcall ow_file_open_win32(const char *path,
                                       uint32_t *size_out, int32_t prompt,
                                       int32_t allow_type5,
                                       int32_t stack_flag)
{
    uintptr_t result = game_open_file(path, size_out, prompt,
                                      allow_type5, stack_flag);
    ow_open_calls++;
    if (ow_open_calls == 1) {
        char line[300];
        wsprintfA(line, "owhook: file_open live (first \"%s\")",
                  path ? path : "(null)");
        ow_log(line);
    }
    return result;
}

int32_t __watcall ow_file_read_into_win32(void *buf, const char *path,
                                          int32_t prompt, int32_t allow_type5,
                                          int32_t stack_flag);
#pragma aux ow_file_read_into_win32 "*"
int32_t __watcall ow_file_read_into_win32(void *buf, const char *path,
                                          int32_t prompt, int32_t allow_type5,
                                          int32_t stack_flag)
{
    int32_t result = ow_file_read_into(
        buf, path, prompt, allow_type5, stack_flag, &ow_game_file_ops,
        ow_current_slot(), ow_current_flag());
    ow_read_calls++;
    if (ow_read_calls == 1) {
        char line[300];
        wsprintfA(line,
                  "owhook: file_read_into live (first \"%s\" -> %d bytes)",
                  path ? path : "(null)", (int)result);
        ow_log(line);
    }
    if (ow_read_calls == 1000 || ow_read_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: file_read_into: %d calls (replacement only)",
                  (int)ow_read_calls);
        ow_log(line);
    }
    return result;
}

static int32_t ramps_read_into(void *buf, const char *path)
{
    return ow_file_read_into_win32(buf, path, 1, 1, 1);
}

static void ramps_fatal(int32_t which)
{
    static const uint32_t msgs[6] = {
        0x00524AACu, 0x00524AD6u, 0x00524B04u,
        0x00524B2Cu, 0x00524B55u, 0x00524B82u
    };
    if (which < 0 || which >= 6)
        which = 0;
    ((ow_err_print_fn)va(ow_exe_base, 0x0050F053u))(
        (const char *)va(ow_exe_base, msgs[which]));
    ((ow_exit_fn)va(ow_exe_base, 0x00500B3Du))(-1);
}

static const ow_world_ops ow_game_world_ops = {
    ramps_read_into, ramps_fatal
};

void __watcall ow_world_load_ramps_win32(void *world, const char *gpc_path,
                                         const char *rpc_path);
#pragma aux ow_world_load_ramps_win32 "*"
void __watcall ow_world_load_ramps_win32(void *world, const char *gpc_path,
                                         const char *rpc_path)
{
    uint8_t *world_data = *(uint8_t **)va(ow_exe_base, OW_G_WORLD_VA);
    const uint8_t *file_buffer =
        *(const uint8_t **)va(ow_exe_base, OW_FILE_BUFFER_VA);
    ow_world_load_ramps((uint8_t *)world, world_data, gpc_path, rpc_path,
                        file_buffer, &ow_game_world_ops);
    {
        char line[320];
        wsprintfA(line,
                  "owhook: world_load_ramps(\"%s\", \"%s\") -> %d ramps, %d groups",
                  gpc_path ? gpc_path : "(null)",
                  rpc_path ? rpc_path : "(null)",
                  (int)*(int32_t *)((uint8_t *)world + 0xB540),
                  (int)*(int32_t *)((uint8_t *)world + 0xB548));
        ow_log(line);
    }
}

static void game_ms_call0(uint32_t addr);
static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a);
static int32_t game_rand15(void);
static int32_t game_net_active(void);

/* fog adapters. */
typedef int32_t (__watcall *ow_fog_mode_fn)(void);
static int32_t game_render_mode(void)
{
    return ((ow_fog_mode_fn)va(ow_exe_base, 0x004F0A24u))();
}
static int32_t game_fog_call_regs(uint32_t addr, ow_cb_args *a)
{
    return game_tu_call_regs(addr, a);
}
static const ow_fog_ops ow_game_fog_ops = {
    game_render_mode, game_fog_call_regs
};
static void game_fog_globals(ow_fog_globals *g)
{
    g->fog_colour = (uint8_t *)va(ow_exe_base, 0x0052D2A8u);
    g->fog_mean = (float *)va(ow_exe_base, 0x0052D2B4u);
    g->fog_range = (float *)va(ow_exe_base, 0x01353048u);
    g->display = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
}

static float g_p3_fog_factors[3];
static int g_p3_fog_factors_valid = 0;

static void p3_sync_atmo_from_globals(void)
{
    const float *factors = g_p3_fog_factors_valid
        ? g_p3_fog_factors
        : (const float *)va(ow_exe_base, 0x0052D41Cu);
    uint32_t fog_on = (*(const uint32_t *)va(ow_exe_base, 0x0052D410u) != 0u)
        ? 1u : 0u;
    ow_p3_ren_sync_atmosphere(
        fog_on,
        (const uint8_t *)va(ow_exe_base, 0x0052D2A8u),
        *(const float *)va(ow_exe_base, 0x0052D2B4u),
        *(const float *)va(ow_exe_base, 0x01353048u),
        factors);
}

void __watcall ow_fog_set_enabled_win32(int32_t on);
#pragma aux ow_fog_set_enabled_win32 "*"
void __watcall ow_fog_set_enabled_win32(int32_t on)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_enabled(on, &g, &ow_game_fog_ops);
    if (ow_p3_ren_active()) {
        p3_sync_atmo_from_globals();
    }
}

void __watcall ow_fog_set_colour_win32(int32_t r, int32_t gg, int32_t b);
#pragma aux ow_fog_set_colour_win32 "*"
void __watcall ow_fog_set_colour_win32(int32_t r, int32_t gg, int32_t b)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_colour(r, gg, b, &g, &ow_game_fog_ops);
    if (ow_p3_ren_active()) {
        p3_sync_atmo_from_globals();
    }
}

void __watcall ow_fog_get_colour_win32(uint8_t *r, uint8_t *gg,
                                       uint8_t *b);
#pragma aux ow_fog_get_colour_win32 "*"
void __watcall ow_fog_get_colour_win32(uint8_t *r, uint8_t *gg,
                                       uint8_t *b)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_get_colour(r, gg, b, &g);
}

uint32_t __watcall ow_fog_get_colour_dword_win32(void);
#pragma aux ow_fog_get_colour_dword_win32 "*"
uint32_t __watcall ow_fog_get_colour_dword_win32(void)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    return ow_fog_get_colour_dword(&g);
}

void __watcall ow_fog_set_range_win32(float range);
#pragma aux ow_fog_set_range_win32 "*"
void __watcall ow_fog_set_range_win32(float range)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_range(range, &g, &ow_game_fog_ops);
    if (ow_p3_ren_active()) {
        p3_sync_atmo_from_globals();
    }
}

void __watcall ow_fog_set_factors_win32(float x, float y, float z);
#pragma aux ow_fog_set_factors_win32 "*"
void __watcall ow_fog_set_factors_win32(float x, float y, float z)
{
    ow_fog_globals g;
    g_p3_fog_factors[0] = x;
    g_p3_fog_factors[1] = y;
    g_p3_fog_factors[2] = z;
    g_p3_fog_factors_valid = 1;
    game_fog_globals(&g);
    ow_fog_set_factors(x, y, z, &g, &ow_game_fog_ops);
    if (ow_p3_ren_active()) {
        p3_sync_atmo_from_globals();
    }
}

/* settings adapters. */
static uint8_t ow_reg_key_scratch[64];
static void game_reg_init_key(void *key)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    (void)game_tu_call_regs(0x004F7620u, &a);
}
static int32_t game_reg_open_hklm(void *key)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    a.edx = (int32_t)0x80000002u;
    return game_tu_call_regs(0x004F76A0u, &a);
}
static int32_t game_reg_read(void *key, const char *name, int32_t *out)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    a.edx = (int32_t)(uintptr_t)name;
    a.ebx = (int32_t)(uintptr_t)out;
    return game_tu_call_regs(0x004F7848u, &a);
}
static void game_reg_write_dword(void *key, const char *name,
                                 int32_t value)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    a.edx = (int32_t)(uintptr_t)name;
    a.ebx = value;
    (void)game_tu_call_regs(0x004F78A0u, &a);
}
static void game_reg_write_menu(void *key, const void *data,
                                int32_t size)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    a.edx = (int32_t)(uintptr_t)va(ow_exe_base, 0x0052856Cu);
    a.ebx = (int32_t)(uintptr_t)data;
    a.ecx = size;
    (void)game_tu_call_regs(0x004F78E8u, &a);
}
static void game_reg_close(void *key)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)key;
    (void)game_tu_call_regs(0x004F781Cu, &a);
}
static void game_set_fog_enabled(int32_t on)
{
    ow_fog_set_enabled_win32(on);
}
static void game_set_fog_range(float range)
{
    ow_fog_set_range_win32(range);
}
static const ow_settings_ops ow_game_settings_ops = {
    game_ms_call0, game_tu_call_regs, game_reg_init_key,
    game_reg_open_hklm, game_reg_read, game_reg_write_dword,
    game_reg_write_menu, game_reg_close, game_set_fog_enabled,
    game_set_fog_range
};
static void game_settings_globals(ow_settings_globals *g)
{
    g->world = (uint8_t *)va(ow_exe_base, 0x009FF620u);
    g->delta_side = (int32_t *)va(ow_exe_base, 0x007207E4u);
    g->detail_level = (int32_t *)va(ow_exe_base, 0x007207E8u);
    g->fog_enabled = (int32_t *)va(ow_exe_base, 0x007207ECu);
    g->display = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    g->display_first = (int32_t *)va(ow_exe_base, 0x01353B38u);
    g->reg_key = ow_reg_key_scratch;
}

int32_t __watcall ow_settings_load_win32(void);
#pragma aux ow_settings_load_win32 "*"
int32_t __watcall ow_settings_load_win32(void)
{
    ow_settings_globals g;
    game_settings_globals(&g);
    return ow_settings_load(&g, &ow_game_settings_ops);
}

int32_t __watcall ow_settings_save_win32(void);
#pragma aux ow_settings_save_win32 "*"
int32_t __watcall ow_settings_save_win32(void)
{
    ow_settings_globals g;
    if (ow_trace_enabled())
        return 0;
    game_settings_globals(&g);
    return ow_settings_save(&g, &ow_game_settings_ops);
}

void __watcall ow_detail_level_0_win32(void);
#pragma aux ow_detail_level_0_win32 "*"
void __watcall ow_detail_level_0_win32(void)
{
    ow_settings_globals g;
    game_settings_globals(&g);
    ow_detail_level_0(&g, &ow_game_settings_ops);
}

void __watcall ow_detail_level_1_win32(void);
#pragma aux ow_detail_level_1_win32 "*"
void __watcall ow_detail_level_1_win32(void)
{
    ow_settings_globals g;
    game_settings_globals(&g);
    ow_detail_level_1(&g, &ow_game_settings_ops);
}

void __watcall ow_detail_level_2_win32(void);
#pragma aux ow_detail_level_2_win32 "*"
void __watcall ow_detail_level_2_win32(void)
{
    ow_settings_globals g;
    game_settings_globals(&g);
    ow_detail_level_2(&g, &ow_game_settings_ops);
}

/* pickup/countdown/reset adapters. */
void __watcall ow_pickup_create_win32(int32_t item,
                                      const int32_t *pos_scaled,
                                      int32_t visible_range,
                                      int32_t collision_range);
#pragma aux ow_pickup_create_win32 "*"
void __watcall ow_pickup_create_win32(int32_t item,
                                      const int32_t *pos_scaled,
                                      int32_t visible_range,
                                      int32_t collision_range)
{
    ow_pickup_globals g;
    g.records = (uint8_t *)va(ow_exe_base, 0x00721158u);
    g.count_word = (int32_t *)va(ow_exe_base, 0x007210D0u);
    g.cat_table = (const uint8_t *)va(ow_exe_base, 0x007210D6u);
    ow_pickup_create(item, pos_scaled, visible_range,
                     collision_range, &g);
}

void __watcall ow_countdown_display_win32(int32_t minutes,
                                          int32_t seconds);
#pragma aux ow_countdown_display_win32 "*"
void __watcall ow_countdown_display_win32(int32_t minutes,
                                          int32_t seconds)
{
    ow_countdown_display(minutes, seconds,
                         (int32_t *)va(ow_exe_base, 0x00657164u));
}

static const ow_reset_ops ow_game_reset_ops = { game_tu_call_regs };

static void game_entities_globals(ow_entities_globals *g);

void __watcall ow_mission_reset_state_win32(void);
#pragma aux ow_mission_reset_state_win32 "*"
void __watcall ow_mission_reset_state_win32(void)
{
    ow_entities_globals g;
    game_entities_globals(&g);
    ow_mission_reset_state(&g, (uint8_t *)va(ow_exe_base, 0x00A03800u),
                           (uint8_t *)va(ow_exe_base, 0x00A02690u),
                           &ow_game_reset_ops);
}

/* blow_tower / destroy_all_structures adapters. */
static const ow_fx_ops ow_game_fx_ops = {
    game_tu_call_regs, game_rand15, game_net_active
};
static void game_fx_globals(ow_fx_globals *g)
{
    g->fx = (uint8_t *)va(ow_exe_base, 0x00647904u);
    g->fx_word = (uint16_t *)va(ow_exe_base, 0x006482B0u);
    g->tower_pos = (int32_t)(uintptr_t)va(ow_exe_base, 0x00648390u);
    g->snd_id = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g->records = (uint8_t *)va(ow_exe_base, 0x00647920u);
    g->record_count = (int32_t *)va(ow_exe_base, 0x0064791Cu);
    g->ptrs = (uint8_t **)va(ow_exe_base, 0x006483A0u);
    g->ptr_count = (int32_t *)va(ow_exe_base, 0x0064839Cu);
}

void __watcall ow_blow_tower_win32(void);
#pragma aux ow_blow_tower_win32 "*"
void __watcall ow_blow_tower_win32(void)
{
    ow_fx_globals g;
    game_fx_globals(&g);
    ow_blow_tower(&g, &ow_game_fx_ops);
}

void __watcall ow_destroy_all_win32(void);
#pragma aux ow_destroy_all_win32 "*"
void __watcall ow_destroy_all_win32(void)
{
    ow_fx_globals g;
    game_fx_globals(&g);
    ow_destroy_all_structures(&g, &ow_game_fx_ops);
}

/* unit_create adapter. */
typedef void (__watcall *ow_vcall14_fn)(const uint8_t *, int32_t,
                                         int32_t, const uint8_t *);
static void game_vcall14(const uint8_t *live, int32_t parent_idx,
                         int32_t member)
{
    const uint8_t *vt;
    memcpy(&vt, live + 0x3C, sizeof vt);
    ((ow_vcall14_fn)(void *)((const void *const *)vt)[0x14 / 4])(
        live, parent_idx, member, live);
}
static const ow_create_ops ow_game_create_ops = {
    game_tu_call_regs, game_rand15, game_vcall14
};

int32_t __watcall ow_unit_create_win32(int32_t mis_index,
                                       int32_t type,
                                       int32_t squad_size,
                                       int32_t player_flag,
                                       int32_t side,
                                       int32_t formation,
                                       const int32_t *pos,
                                       const uint16_t *angles,
                                       int32_t ammo);
#pragma aux ow_unit_create_win32 "*"
int32_t __watcall ow_unit_create_win32(int32_t mis_index,
                                       int32_t type,
                                       int32_t squad_size,
                                       int32_t player_flag,
                                       int32_t side,
                                       int32_t formation,
                                       const int32_t *pos,
                                       const uint16_t *angles,
                                       int32_t ammo)
{
    ow_create_globals g;
    g.live_units = (uint8_t *)va(ow_exe_base, 0x00530014u);
    g.live_unit_count = (int32_t *)va(ow_exe_base, 0x00530010u);
    g.live_table = (uint8_t **)va(ow_exe_base, 0x0071B878u);
    g.live_table_count = (int32_t *)va(ow_exe_base, 0x0071BC60u);
    g.type_table = (const uint8_t *)va(ow_exe_base, 0x00A04634u);
    return ow_unit_create(mis_index, squad_size, player_flag, type,
                          side, formation, pos, angles, ammo, &g,
                          &ow_game_create_ops);
}

static const ow_motion_ops ow_game_motion_ops = {
    game_tu_call_regs
};

/* motion read/bind adapters. */
int32_t __watcall ow_motion_read_named_win32(const void *archive,
                                             const char *name,
                                             uint8_t *out);
#pragma aux ow_motion_read_named_win32 "*"
int32_t __watcall ow_motion_read_named_win32(const void *archive,
                                             const char *name,
                                             uint8_t *out)
{
    ow_motion_read_globals g;
    g.pool_cursor = (uint8_t *)va(ow_exe_base, 0x0064325Cu);
    g.named_base = (uint8_t *)va(ow_exe_base, 0x0053985Cu);
    return ow_motion_read_named(archive, name, out, &g,
                                &ow_game_motion_ops);
}

void __watcall ow_skeleton_bind_win32(uint8_t *record);
#pragma aux ow_skeleton_bind_win32 "*"
void __watcall ow_skeleton_bind_win32(uint8_t *record)
{
    ow_skeleton_bind(record,
                     (const uint8_t *)va(ow_exe_base, 0x005395FCu),
                     &ow_game_motion_ops);
}

const uint8_t *__watcall ow_skeleton_table_for_win32(int32_t type);
#pragma aux ow_skeleton_table_for_win32 "*"
const uint8_t *__watcall ow_skeleton_table_for_win32(int32_t type)
{
    return ow_skeleton_table_for(
        type, (const uint8_t *)va(ow_exe_base, 0x005395FCu));
}

void __watcall ow_skeleton_bind_b_win32(uint8_t *record,
                                        int32_t type);
#pragma aux ow_skeleton_bind_b_win32 "*"
void __watcall ow_skeleton_bind_b_win32(uint8_t *record,
                                        int32_t type)
{
    ow_skeleton_bind_b(record, type,
                       (const uint8_t *)va(ow_exe_base, 0x005395FCu),
                       &ow_game_motion_ops);
}

/* skeleton node adapters. */
void __watcall ow_skeleton_add_node_win32(uint8_t *table,
                                          uint8_t *node);
#pragma aux ow_skeleton_add_node_win32 "*"
void __watcall ow_skeleton_add_node_win32(uint8_t *table,
                                          uint8_t *node)
{
    ow_skeleton_add_node(table, node);
}

void __watcall ow_skeleton_clear_win32(uint8_t *table);
#pragma aux ow_skeleton_clear_win32 "*"
void __watcall ow_skeleton_clear_win32(uint8_t *table)
{
    ow_skeleton_clear(table);
}

void __watcall ow_actor_set_skeleton_win32(uint8_t *actor,
                                           const uint8_t *table);
#pragma aux ow_actor_set_skeleton_win32 "*"
void __watcall ow_actor_set_skeleton_win32(uint8_t *actor,
                                           const uint8_t *table)
{
    ow_actor_set_skeleton(actor, table);
}

/* motion playback adapters. */
void __watcall ow_motion_load_win32(void);
#pragma aux ow_motion_load_win32 "*"
void __watcall ow_motion_load_win32(void)
{
    uint8_t archive[0x150];
    ow_motion_read_globals rg;
    rg.pool_cursor = (uint8_t *)va(ow_exe_base, 0x0064325Cu);
    rg.named_base = (uint8_t *)va(ow_exe_base, 0x0053985Cu);
    ow_motion_load(archive,
                   (const char *)va(ow_exe_base, 0x00520004u),
                   (uint8_t *)va(ow_exe_base, 0x00533B0Cu),
                   (const char *const *)va(ow_exe_base, 0x005278E0u),
                   (const char *const *)va(ow_exe_base, 0x00527958u),
                   &rg, &ow_game_motion_ops);
}

void __watcall ow_motion_start_win32(uint8_t *actor, uint8_t *record,
                                     int32_t delay);
#pragma aux ow_motion_start_win32 "*"
void __watcall ow_motion_start_win32(uint8_t *actor, uint8_t *record,
                                     int32_t delay)
{
    ow_motion_start(actor, record, delay);
}

void __watcall ow_motion_set_start_win32(uint8_t *actor,
                                         int32_t first,
                                         int32_t second);
#pragma aux ow_motion_set_start_win32 "*"
void __watcall ow_motion_set_start_win32(uint8_t *actor,
                                         int32_t first,
                                         int32_t second)
{
    ow_motion_play_globals g;
    g.motion_slots = (uint8_t *)va(ow_exe_base, 0x00533B0Cu);
    g.delays = (const int8_t *)va(ow_exe_base, 0x005277D0u);
    g.cycle_counter = (int32_t *)va(ow_exe_base, 0x00533B04u);
    g.cycle_flag = (int32_t *)va(ow_exe_base, 0x00533B08u);
    ow_motion_set_start(actor, first, second, &g,
                        &ow_game_motion_ops);
}

void __watcall ow_motion_advance_win32(uint8_t *actor, int32_t dt);
#pragma aux ow_motion_advance_win32 "*"
void __watcall ow_motion_advance_win32(uint8_t *actor, int32_t dt)
{
    ow_motion_advance(actor, dt);
}

int32_t __watcall ow_motion_apply_win32(uint8_t *actor);
#pragma aux ow_motion_apply_win32 "*"
int32_t __watcall ow_motion_apply_win32(uint8_t *actor)
{
    return ow_motion_apply(actor,
                           (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA),
                           &ow_game_motion_ops);
}

int32_t __watcall ow_motion_ended_win32(const uint8_t *actor);
#pragma aux ow_motion_ended_win32 "*"
int32_t __watcall ow_motion_ended_win32(const uint8_t *actor)
{
    return ow_motion_ended(actor);
}

int32_t __watcall ow_motion_ended_or_looping_win32(
    const uint8_t *actor);
#pragma aux ow_motion_ended_or_looping_win32 "*"
int32_t __watcall ow_motion_ended_or_looping_win32(
    const uint8_t *actor)
{
    return ow_motion_ended_or_looping(actor);
}

void __watcall ow_motion_pool_reset_win32(void);
#pragma aux ow_motion_pool_reset_win32 "*"
void __watcall ow_motion_pool_reset_win32(void)
{
    ow_motion_read_globals g;
    g.pool_cursor = (uint8_t *)va(ow_exe_base, 0x0064325Cu);
    g.named_base = (uint8_t *)va(ow_exe_base, 0x0053985Cu);
    ow_motion_pool_reset(&g);
}

int32_t __watcall ow_motion_read_file_win32(const char *name,
                                            uint8_t *out);
#pragma aux ow_motion_read_file_win32 "*"
int32_t __watcall ow_motion_read_file_win32(const char *name,
                                            uint8_t *out)
{
    ow_motion_read_globals g;
    g.pool_cursor = (uint8_t *)va(ow_exe_base, 0x0064325Cu);
    g.named_base = (uint8_t *)va(ow_exe_base, 0x0053985Cu);
    return ow_motion_read_file(name, out, &g, &ow_game_motion_ops);
}

/* heightfield_point_test adapter: read-only over the node, so it
 * shadow-checks with sentinel-filled out planes. */
typedef int32_t (__watcall *ow_hf_point_fn)(const uint8_t *node,
                                            const int32_t *point,
                                            int32_t shift, int16_t *out1,
                                            int16_t *out2);
static ow_hf_point_fn ow_orig_hf_point;
static ow_dword ow_hf_calls, ow_hf_mismatches;

int32_t __watcall ow_hf_point_win32(const uint8_t *node,
                                    const int32_t *point, int32_t shift,
                                    int16_t *out1, int16_t *out2);
#pragma aux ow_hf_point_win32 "*"
int32_t __watcall ow_hf_point_win32(const uint8_t *node,
                                    const int32_t *point, int32_t shift,
                                    int16_t *out1, int16_t *out2)
{
    int i;
    int32_t ours;
    if (ow_orig_hf_point != NULL)
        for (i = 0; i < 4; i++)
            out1[i] = out2[i] = (int16_t)0xEE11;
    ours = ow_heightfield_point_test(node, point, shift, out1, out2);
    ow_hf_calls++;
    if (ow_hf_calls == 1 && ow_orig_hf_point != NULL)
        ow_log("owhook: heightfield shadow checking live");
    if (ow_orig_hf_point != NULL) {
        int16_t ours1[4], ours2[4];
        int32_t orig;
        for (i = 0; i < 4; i++) {
            ours1[i] = out1[i];
            ours2[i] = out2[i];
            out1[i] = out2[i] = (int16_t)0xEE11;
        }
        orig = ow_orig_hf_point(node, point, shift, out1, out2);
        {
            int diff = orig != ours;
            for (i = 0; i < 4; i++)
                diff |= out1[i] != ours1[i] || out2[i] != ours2[i];
            if (diff) {
                ow_hf_mismatches++;
                if (ow_hf_mismatches <= 3) {
                    char line[260];
                    wsprintfA(line,
                              "owhook: heightfield_point_test mismatch #%d p=(%d,%d) ours=%d orig=%d",
                              (int)ow_hf_mismatches, (int)point[0],
                              (int)point[1], (int)ours, (int)orig);
                    ow_log(line);
                }
            }
        }
        for (i = 0; i < 4; i++) {
            out1[i] = ours1[i];
            out2[i] = ours2[i];
        }
        if (ow_hf_calls == 100 || ow_hf_calls == 10000 ||
            ow_hf_calls == 100000) {
            char line[200];
            wsprintfA(line,
                      "owhook: heightfield shadow check: %d calls, %d mismatches",
                      (int)ow_hf_calls, (int)ow_hf_mismatches);
            ow_log(line);
        }
    }
    return ours;
}

/* heightfield_cell_ray_test adapter: no arguments; the ray
 * scratch block at 0xF8FF94 is copied for ours, then the
 * original runs on the real block and the three outputs
 * (plane A at +0, t at +0x18, hit cell at +0x1C) compare. */
typedef int32_t (__watcall *ow_cell_ray_fn)(void);
static ow_cell_ray_fn ow_orig_cell_ray;
static ow_dword ow_cell_calls, ow_cell_mismatches;

int32_t __watcall ow_cell_ray_win32(void);
#pragma aux ow_cell_ray_win32 "*"
int32_t __watcall ow_cell_ray_win32(void)
{
    uint8_t *real = (uint8_t *)va(ow_exe_base, 0x00F8FF94u);
    uint8_t copy[0x58];
    int32_t ours, orig = 0;
    memcpy(copy, real, sizeof copy);
    ours = ow_heightfield_cell_ray_test(copy);
    ow_cell_calls++;
    if (ow_cell_calls == 1 && ow_orig_cell_ray != NULL)
        ow_log("owhook: cell ray shadow checking live");
    if (ow_orig_cell_ray != NULL) {
        orig = ow_orig_cell_ray();
        if (orig != ours || memcmp(copy, real, 4) != 0
            || memcmp(copy + 0x18, real + 0x18, 8) != 0) {
            ow_cell_mismatches++;
            if (ow_cell_mismatches <= 3) {
                char line[220];
                wsprintfA(line,
                          "owhook: cell_ray mismatch #%d ours=%d orig=%d",
                          (int)ow_cell_mismatches, (int)ours,
                          (int)orig);
                ow_log(line);
            }
        }
        memcpy(real, copy, 4);
        memcpy(real + 0x18, copy + 0x18, 8);
        if (ow_cell_calls == 100 || ow_cell_calls == 10000
            || ow_cell_calls == 100000) {
            char line[220];
            wsprintfA(line,
                      "owhook: cell ray shadow check: %d calls, %d mismatches",
                      (int)ow_cell_calls, (int)ow_cell_mismatches);
            ow_log(line);
        }
    } else {
        memcpy(real, copy, 4);
        memcpy(real + 0x18, copy + 0x18, 8);
    }
    return ours;
}

/* The margin is held in the final word of the global result block.
 * These entry points also serve callers outside hierarchy_raycast. */
int32_t __watcall ow_segment_sphere_win32(const int32_t *center, int32_t radius,
                                          const int32_t *start, const int32_t *end);
#pragma aux ow_segment_sphere_win32 "*"
int32_t __watcall ow_segment_sphere_win32(const int32_t *center, int32_t radius,
                                          const int32_t *start, const int32_t *end)
{
    int32_t padding = *(const int32_t *)va(ow_exe_base, 0x00F8D390u);
    return ow_segment_sphere_test(center, radius, start, end, padding);
}

int32_t __watcall ow_clip_grid_win32(int32_t *start, int32_t *end, int32_t xmin,
                                     int32_t xmax, int32_t ymin, int32_t ymax);
#pragma aux ow_clip_grid_win32 "*"
int32_t __watcall ow_clip_grid_win32(int32_t *start, int32_t *end, int32_t xmin,
                                     int32_t xmax, int32_t ymin, int32_t ymax)
{
    return ow_clip_grid_segment(start, end, xmin, xmax, ymin, ymax);
}

/* hierarchy_raycast adapter. */
static const ow_raycast_ops ow_game_ray_ops = {
    game_ms_call0, game_tu_call_regs
};

int32_t __watcall ow_raycast_win32(int32_t a0, int32_t unused_edx,
                                   const int32_t *p_ebx,
                                   const int32_t *p_ecx, int32_t st0,
                                   int32_t st1, const uint8_t *node);
#pragma aux ow_raycast_win32 "*"
int32_t __watcall ow_raycast_win32(int32_t a0, int32_t unused_edx,
                                   const int32_t *p_ebx,
                                   const int32_t *p_ecx, int32_t st0,
                                   int32_t st1, const uint8_t *node)
{
    ow_raycast_globals g;
    (void)unused_edx;
    g.result = (uint8_t *)va(ow_exe_base, 0x00F8D360u);
    g.scratch = (uint8_t *)va(ow_exe_base, 0x00F8F944u);
    g.node_cur_a = (const uint8_t **)va(ow_exe_base, 0x00F90018u);
    g.node_cur_b = (const uint8_t **)va(ow_exe_base, 0x00F90014u);
    g.scale_52d218 = (int32_t *)va(ow_exe_base, 0x0052D218u);
    return ow_hierarchy_raycast(a0, p_ebx, p_ecx, node, st0, st1,
                                &g, &ow_game_ray_ops);
}

/* world_group_at / world_ground_at adapters: read-only over the
 * world; ground_at audits against a copy of the 0x30-byte query
 * record (the original's inner calls then run its own code). */
typedef int32_t (__watcall *ow_group_fn)(const uint8_t *world,
                                         const int32_t *point);
typedef int32_t (__watcall *ow_ground_fn)(uint8_t *world, uint8_t *query);
static ow_group_fn ow_orig_group_at;
static ow_ground_fn ow_orig_ground_at;
static ow_dword ow_ground_calls, ow_ground_mismatches;

static void ow_ground_note(const char *what, int mismatch)
{
    ow_ground_calls++;
    if (ow_ground_calls == 1) {
        char line[200];
        wsprintfA(line, "owhook: ground shadow checking live (first: %s)", what);
        ow_log(line);
    }
    if (mismatch) {
        ow_ground_mismatches++;
        if (ow_ground_mismatches <= 3) {
            char line[200];
            wsprintfA(line, "owhook: %s mismatch #%d", what,
                      (int)ow_ground_mismatches);
            ow_log(line);
        }
    }
    if (ow_ground_calls == 100 || ow_ground_calls == 10000 ||
        ow_ground_calls == 100000) {
        char line[200];
        wsprintfA(line, "owhook: ground shadow check: %d calls, %d mismatches",
                  (int)ow_ground_calls, (int)ow_ground_mismatches);
        ow_log(line);
    }
}

int32_t __watcall ow_group_at_win32(const uint8_t *world,
                                    const int32_t *point);
#pragma aux ow_group_at_win32 "*"
int32_t __watcall ow_group_at_win32(const uint8_t *world,
                                    const int32_t *point)
{
    int32_t ours = ow_world_group_at(world, point);
    if (ow_orig_group_at != NULL)
        ow_ground_note("world_group_at", ow_orig_group_at(world, point) != ours);
    return ours;
}

int32_t __watcall ow_ground_at_win32(uint8_t *world, uint8_t *query);
#pragma aux ow_ground_at_win32 "*"
int32_t __watcall ow_ground_at_win32(uint8_t *world, uint8_t *query)
{
    uint8_t copy[0x30];
    int32_t ours;
    int i;
    const int16_t *atan_table =
        (const int16_t *)va(ow_exe_base, OW_ATAN_TABLE_VA);
    for (i = 0; i < 0x30; i++)
        copy[i] = query[i];
    ours = ow_world_ground_at(world, query, atan_table);
    if (ow_orig_ground_at != NULL) {
        int32_t orig = ow_orig_ground_at(world, copy);
        int diff = orig != ours;
        for (i = 0; i < 0x30; i++)
            diff |= copy[i] != query[i];
        ow_ground_note("world_ground_at", diff);
    }
    return ours;
}

/* hierarchy_walk_named adapter: binds the game's walker globals
 * and helper functions; the game's EBX callback is forwarded through
 * a static (the walker is single-threaded game logic). It mutates
 * the global stacks and mesh words, so replacement-only. */
typedef void (__watcall *ow_game_walk_cb)(int32_t id, const uint8_t *node,
                                          const int32_t *world_pos,
                                          const uint8_t *group_ctx);
typedef void (__watcall *ow_node_fn)(const uint8_t *node);
typedef void (__watcall *ow_set_global_fn)(const int32_t *m);
static ow_game_walk_cb ow_game_callback;
static ow_dword ow_walk_calls;

static void walk_cb_forward(int32_t id, const uint8_t *node,
                            const int32_t world_pos[3],
                            const uint8_t *group_ctx)
{
    ow_game_callback(id, node, world_pos, group_ctx);
}

static void game_mesh_fixup(const uint8_t *node)
{
    ((ow_node_fn)va(ow_exe_base, 0x004E59C8u))(node);
}

static void game_register_ptr(const uint8_t *node)
{
    ((ow_node_fn)va(ow_exe_base, 0x004DF970u))(node);
}

static void game_set_global(const int32_t *m)
{
    ((ow_set_global_fn)va(ow_exe_base, 0x004C5500u))(m);
}

void __watcall ow_walk_named_win32(const uint8_t *root, int32_t root_shift,
                                   void *callback);
#pragma aux ow_walk_named_win32 "*"
void __watcall ow_walk_named_win32(const uint8_t *root, int32_t root_shift,
                                   void *callback)
{
    ow_walk_state st;
    st.stack = *(ow_walk_frame **)va(ow_exe_base, 0x012D6C74u);
    st.depth = (int32_t *)va(ow_exe_base, 0x012D6C78u);
    st.matrix_stack = *(int32_t **)va(ow_exe_base, 0x012D6C7Cu);
    st.root_matrix = (const int32_t *)va(ow_exe_base, 0x012D6C80u);
    st.identity = (const int32_t *)va(ow_exe_base, 0x0052D224u);
    st.global_matrix = (const int32_t *)va(ow_exe_base, OW_GLOBAL_MAT_VA);
    st.mesh_fixup = game_mesh_fixup;
    st.register_ptr = game_register_ptr;
    st.set_global_matrix = game_set_global;
    ow_game_callback = (ow_game_walk_cb)callback;
    ow_walk_calls++;
    if (ow_walk_calls == 1)
        ow_log("owhook: hierarchy_walk_named live (replacement only)");
    ow_hierarchy_walk_named(root, root_shift, walk_cb_forward, &st);
}

/* dpc_fixup adapters: mutate the loaded file in place, so
 * replacement-only (a shadow run would double-fix pointers). */
static ow_dword ow_fixup_calls;

void __watcall ow_dpc_fixup_win32(uint32_t first_node, uint32_t file_base,
                                  uint32_t texture_slot);
#pragma aux ow_dpc_fixup_win32 "*"
void __watcall ow_dpc_fixup_win32(uint32_t first_node, uint32_t file_base,
                                  uint32_t texture_slot)
{
    uint32_t load_base =
        *(uint32_t *)va(ow_exe_base, 0x012B3970u);
    uint32_t *queue = (uint32_t *)va(ow_exe_base, 0x012B2840u);
    ow_fixup_calls++;
    if (ow_fixup_calls == 1)
        ow_log("owhook: dpc_fixup live (replacement only)");
    ow_dpc_fixup(first_node, file_base, load_base,
                 (uint16_t)texture_slot, queue);
}

void __watcall ow_mesh_relocate_win32(uint8_t *mesh, uint32_t slot);
#pragma aux ow_mesh_relocate_win32 "*"
void __watcall ow_mesh_relocate_win32(uint8_t *mesh, uint32_t slot)
{
    ow_mesh_relocate_textures(mesh, slot);
}

/* model_dpc_setup + render_set_shift adapters: part helpers and
 * notifiers stay the game's (bound by address); fixup and walk go
 * through the entry-19/20 replacements. Both mutate the loaded
 * file and unit tables, so replacement-only with call logs. */
typedef void *(__watcall *ow_part_alloc_fn)(void);
typedef void (__watcall *ow_part_fn)(void *part);
typedef void (__watcall *ow_part_set_fn)(void *part, uint32_t node_addr);
typedef void (__watcall *ow_shift_notify_fn)(int32_t shift);
static ow_dword ow_model_calls;

static void game_bad_file(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x004D9980u))();
}

static void shift_notify_a(int32_t shift)
{
    ((ow_shift_notify_fn)va(ow_exe_base, 0x004EB5DCu))(shift);
}
static void shift_notify_b(int32_t shift)
{
    ((ow_shift_notify_fn)va(ow_exe_base, 0x00505608u))(shift);
}
static void shift_notify_c(int32_t shift)
{
    ((ow_shift_notify_fn)va(ow_exe_base, 0x0050EDBCu))(shift);
}
static const ow_shift_ops ow_game_shift_ops = {
    shift_notify_a, shift_notify_b, shift_notify_c
};

void __watcall ow_set_shift_win32(int32_t shift);
#pragma aux ow_set_shift_win32 "*"
void __watcall ow_set_shift_win32(int32_t shift)
{
    ow_render_set_shift((int32_t *)va(ow_exe_base, 0x0052D218u), shift,
                        &ow_game_shift_ops);
}

static void game_set_shift_op(int32_t shift)
{
    ow_set_shift_win32(shift);
}

static void game_part_state(ow_part_state *st)
{
    st->pool = (uint8_t *)va(ow_exe_base, 0x00F90024u);
    st->pool_count = (int32_t *)va(ow_exe_base, 0x00FA1CF4u);
    st->part_template = (const int32_t *)va(ow_exe_base, 0x0052CED0u);
    st->list_global = (const uint32_t *)va(ow_exe_base, 0x00F90018u);
    st->state_slot_base = (uint32_t)(uintptr_t)va(ow_exe_base, 0x01353964u);
    st->list_head = (void **)va(ow_exe_base, 0x00F90014u);
    st->unit_list = (void **)va(ow_exe_base, 0x0064AC38u);
    st->unit_count_dword = (uint32_t *)va(ow_exe_base, 0x0064AC32u);
    st->part_table = (void **)va(ow_exe_base, 0x00A0387Cu);
    st->part_table_count = (uint8_t *)va(ow_exe_base, 0x00A038FCu);
}

void *__watcall ow_part_alloc_win32(void);
#pragma aux ow_part_alloc_win32 "*"
void *__watcall ow_part_alloc_win32(void)
{
    ow_part_state st;
    game_part_state(&st);
    return ow_part_alloc(&st);
}

void __watcall ow_part_init_win32(void *part);
#pragma aux ow_part_init_win32 "*"
void __watcall ow_part_init_win32(void *part)
{
    ow_part_state st;
    game_part_state(&st);
    ow_part_init((uint8_t *)part, st.part_template, *st.list_global,
                 st.state_slot_base);
}

/* object spawn adapters. */
static void *game_obj_part_alloc(void)
{
    return ow_part_alloc_win32();
}
void __watcall ow_part_link_win32(void *part);
#pragma aux ow_part_link_win32 "*"
static void game_obj_part_link(void *part)
{
    ow_part_link_win32(part);
}
static const ow_obj_ops ow_game_obj_ops = {
    game_obj_part_alloc, game_obj_part_link, game_tu_call_regs
};
static void game_obj_globals(ow_obj_globals *g)
{
    g->records = (uint8_t *)va(ow_exe_base, 0x00647578u);
    g->count = (int32_t *)va(ow_exe_base, 0x006476F8u);
    g->flag_block = (uint8_t *)va(ow_exe_base, 0x006476FCu);
    g->cyball_block = (uint8_t *)va(ow_exe_base, 0x0064772Cu);
}

int32_t __watcall ow_object_create_win32(int32_t type,
                                         const int32_t *pos,
                                         const uint16_t *angles);
#pragma aux ow_object_create_win32 "*"
int32_t __watcall ow_object_create_win32(int32_t type,
                                         const int32_t *pos,
                                         const uint16_t *angles)
{
    ow_obj_globals g;
    game_obj_globals(&g);
    return ow_object_create(type, pos, angles, &g, &ow_game_obj_ops);
}

int32_t __watcall ow_ctf_flag_create_win32(int32_t index,
                                           const int32_t *pos,
                                           const uint16_t *angles);
#pragma aux ow_ctf_flag_create_win32 "*"
int32_t __watcall ow_ctf_flag_create_win32(int32_t index,
                                           const int32_t *pos,
                                           const uint16_t *angles)
{
    ow_obj_globals g;
    game_obj_globals(&g);
    return ow_ctf_flag_create(index, pos, angles, &g,
                              &ow_game_obj_ops);
}

int32_t __watcall ow_cyball_create_win32(const int32_t *pos,
                                         const uint16_t *angles);
#pragma aux ow_cyball_create_win32 "*"
int32_t __watcall ow_cyball_create_win32(const int32_t *pos,
                                         const uint16_t *angles)
{
    ow_obj_globals g;
    game_obj_globals(&g);
    return ow_cyball_create(pos, angles, &g, &ow_game_obj_ops);
}

void __watcall ow_part_link_win32(void *part)
{
    ow_part_state st;
    game_part_state(&st);
    ow_part_link_head(&st, part);
}

void __watcall ow_part_setnode_win32(void *part, uint32_t node_addr);
#pragma aux ow_part_setnode_win32 "*"
void __watcall ow_part_setnode_win32(void *part, uint32_t node_addr)
{
    ow_part_set_node(part, node_addr);
}

void __watcall ow_part_fieldc_win32(void *part, uint32_t byte_value);
#pragma aux ow_part_fieldc_win32 "*"
void __watcall ow_part_fieldc_win32(void *part, uint32_t byte_value)
{
    ow_part_set_field_c(part, byte_value);
}

void __watcall ow_part_register_win32(void *part);
#pragma aux ow_part_register_win32 "*"
void __watcall ow_part_register_win32(void *part)
{
    ow_part_state st;
    game_part_state(&st);
    ow_part_register(&st, part);
}

void __watcall ow_part_table_add_win32(const uint8_t *node);
#pragma aux ow_part_table_add_win32 "*"
void __watcall ow_part_table_add_win32(const uint8_t *node)
{
    ow_part_state st;
    game_part_state(&st);
    ow_part_table_add(&st, node);
}

static void *game_part_alloc(void)
{
    return ow_part_alloc_win32();
}
static void game_part_link(void *part)
{
    ow_part_link_win32(part);
}
static void game_part_register(void *part)
{
    ow_part_register_win32(part);
}
static void game_part_set_node(void *part, uint32_t node_addr)
{
    ow_part_setnode_win32(part, node_addr);
}
static void game_model_fixup(uint8_t *root, uint32_t file_base,
                             uint16_t slot)
{
    ow_dpc_fixup_win32((uint32_t)(uintptr_t)root, file_base, slot);
}
static void game_model_walk(uint8_t *root, int32_t shift)
{
    ow_walk_named_win32(root, shift, va(ow_exe_base, 0x00420B00u));
}

static const ow_model_ops ow_game_model_ops = {
    game_bad_file, game_set_shift_op, game_part_alloc, game_part_link,
    game_part_register, game_part_set_node, game_model_fixup,
    game_model_walk
};

void __watcall ow_model_setup_win32(uint8_t *data, uint32_t texture_slot);
#pragma aux ow_model_setup_win32 "*"
void __watcall ow_model_setup_win32(uint8_t *data, uint32_t texture_slot)
{
    ow_model_calls++;
    if (ow_model_calls == 1)
        ow_log("owhook: model_dpc_setup live (replacement only)");
    ow_model_dpc_setup(data, texture_slot, &ow_game_model_ops);
}

/* environment_dpc_setup adapter: the four subsystem resets, the
 * env loader and the extra setup stay the game's, bound by
 * address; the walk callback is the game's per-id dispatch at
 * 0x420B00 (not yet replaced). */
typedef uint8_t *(__watcall *ow_load_env_fn)(void);
typedef void (__watcall *ow_extra_fn)(uint8_t *extra);

static void game_pre_setup(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x00431DECu))();
    ((ow_void_fn)va(ow_exe_base, 0x00431C58u))();
    ((ow_void_fn)va(ow_exe_base, 0x00416E70u))();
    ((ow_void_fn)va(ow_exe_base, 0x0041D6E0u))();
}

static uint8_t *game_load_env(void)
{
    return ((ow_load_env_fn)va(ow_exe_base, 0x004DD428u))();
}

static void game_extra_setup(uint8_t *extra)
{
    ((ow_extra_fn)va(ow_exe_base, 0x004DFA10u))(extra);
}

static const ow_env_ops ow_game_env_ops = {
    game_pre_setup, game_load_env, game_extra_setup, game_set_shift_op,
    game_part_alloc, game_part_link, game_part_register,
    game_part_set_node, game_model_fixup, game_model_walk
};

void __watcall ow_env_setup_win32(int32_t arg);
#pragma aux ow_env_setup_win32 "*"
void __watcall ow_env_setup_win32(int32_t arg)
{
    ow_model_calls++;
    if (ow_model_calls == 1)
        ow_log("owhook: environment_dpc_setup live (replacement only)");
    ow_environment_dpc_setup(
        arg, (uint8_t **)va(ow_exe_base, 0x0064752Cu),
        (uint32_t *)va(ow_exe_base, 0x00647530u), &ow_game_env_ops);
}

/* environment callback adapter: one call op trampolining each
 * game callee by address with its true watcall arity. */
typedef int32_t (__watcall *ow_cb2_fn)(int32_t, int32_t);
typedef int32_t (__watcall *ow_cb4_fn)(int32_t, int32_t, int32_t, int32_t);
typedef int32_t (__watcall *ow_cb5_fn)(int32_t, int32_t, int32_t, int32_t,
                                       int32_t);
typedef int32_t (__watcall *ow_cb6_fn)(int32_t, int32_t, int32_t, int32_t,
                                       int32_t, int32_t);
static ow_dword ow_cb_calls;

static int32_t game_cb_call(uint32_t addr, ow_cb_args *a)
{
    void *fn = va(ow_exe_base, addr);
    switch (addr) {
    case 0x4CC988:
        return (int32_t)(uintptr_t)ow_part_alloc_win32();
    case 0x4CC83C:
        ow_part_link_win32((void *)(uintptr_t)a->eax);
        return a->eax;
    case 0x4CC9D0:
        ow_part_setnode_win32((void *)(uintptr_t)a->eax,
                              (uint32_t)a->edx);
        return a->eax;
    case 0x42671C:
        return ((ow_cb6_fn)fn)(a->eax, a->edx, a->ebx, a->ecx,
                               a->stack[0], a->stack[1]);
    case 0x42693C:
    case 0x431D58:
        return ((ow_cb5_fn)fn)(a->eax, a->edx, a->ebx, a->ecx,
                               a->stack[0]);
    case 0x431DA0:
    case 0x42327C:
    case 0x4B6A28:
        return ((ow_cb4_fn)fn)(a->eax, a->edx, a->ebx, a->ecx);
    default:
        return ((ow_cb2_fn)fn)(a->eax, a->edx);
    }
}

static const ow_envcb_ops ow_game_cb_ops = {
    game_cb_call, NULL, NULL
};

void __watcall ow_env_cb_win32(int32_t id, const uint8_t *node,
                               const int32_t *world_pos,
                               const uint8_t *group_ctx);
#pragma aux ow_env_cb_win32 "*"
void __watcall ow_env_cb_win32(int32_t id, const uint8_t *node,
                               const int32_t *world_pos,
                               const uint8_t *group_ctx)
{
    ow_envcb_ops ops = ow_game_cb_ops;
    (void)group_ctx;
    ops.env_loaded_flag = (uint32_t *)va(ow_exe_base, 0x00647528u);
    ops.mission_global = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    ow_cb_calls++;
    if (ow_cb_calls == 1)
        ow_log("owhook: env callback live (replacement only)");
    ow_env_callback(id, node, world_pos, &ops);
}

/* mission loader adapters. */
typedef void *(__watcall *ow_malloc_fn)(uint32_t size);
typedef void (__watcall *ow_free_fn)(void *p);
typedef uint32_t (__watcall *ow_ctx_fn)(void);
typedef uint32_t (__watcall *ow_mpgdi_a_fn)(uint32_t ctx, uint32_t arg);
typedef void (__watcall *ow_mpgdi_c_fn)(uint32_t handle, int32_t flag);
#define OW_MISSION_FILE_VA 0x009FF618u
#define OW_MISSION_SIZE_VA 0x009FF61Cu

static uint8_t *game_alloc(uint32_t size)
{
    return (uint8_t *)((ow_malloc_fn)va(ow_exe_base, 0x004F4AC0u))(size);
}
static void game_free_mem(void *p)
{
    ((ow_free_fn)va(ow_exe_base, 0x004F4BAFu))(p);
}
static int32_t game_mission_read_into(void *buf, const char *path)
{
    return ow_file_read_into_win32(buf, path, 1, 1, 1);
}
static int32_t game_net_active(void)
{
    typedef int32_t (__watcall *net_fn)(void);
    return ((net_fn)va(ow_exe_base, 0x00455578u))() & 0xFF;
}
static const ow_mission_ops ow_game_mission_ops = {
    game_alloc, game_free_mem, game_mission_read_into, game_net_active
};

static uint8_t **mission_file_slot(void)
{
    return (uint8_t **)va(ow_exe_base, OW_MISSION_FILE_VA);
}

int32_t __watcall ow_mission_read_win32(const char *name, int32_t is_net);
#pragma aux ow_mission_read_win32 "*"
int32_t __watcall ow_mission_read_win32(const char *name, int32_t is_net)
{
    return ow_mission_read_file(
        name, is_net & 0xFF, mission_file_slot(),
        (int32_t *)va(ow_exe_base, OW_MISSION_SIZE_VA),
        &ow_game_mission_ops);
}

void __watcall ow_mission_alloc_win32(void);
#pragma aux ow_mission_alloc_win32 "*"
void __watcall ow_mission_alloc_win32(void)
{
    ow_mission_alloc_buffer(mission_file_slot(), &ow_game_mission_ops);
}

void __watcall ow_mission_free_win32(void);
#pragma aux ow_mission_free_win32 "*"
void __watcall ow_mission_free_win32(void)
{
    ow_mission_free_buffer(mission_file_slot(), &ow_game_mission_ops);
}

static uint32_t game_get_context(void)
{
    return ((ow_ctx_fn)va(ow_exe_base, 0x004D99A0u))();
}
static uint32_t game_mpgdi_a(uint32_t ctx, uint32_t arg)
{
    typedef uint32_t (__stdcall *a_fn)(uint32_t, uint32_t);
    return ((a_fn)va(ow_exe_base, 0x0051D89Au))(ctx, arg);
}
static uint32_t game_mpgdi_b(uint32_t ctx)
{
    typedef uint32_t (__stdcall *b_fn)(uint32_t);
    return ((b_fn)va(ow_exe_base, 0x0051D894u))(ctx);
}
static void game_mpgdi_c(uint32_t handle, int32_t flag)
{
    typedef void (__stdcall *c_fn)(uint32_t, int32_t);
    ((c_fn)va(ow_exe_base, 0x0051D88Eu))(handle, flag);
}
static void game_mpgdi_d(uint32_t ctx, uint32_t handle)
{
    typedef void (__stdcall *d_fn)(uint32_t, uint32_t);
    ((d_fn)va(ow_exe_base, 0x0051D888u))(ctx, handle);
}
static const ow_mission_world_ops ow_game_mworld_ops = {
    game_get_context, game_mpgdi_a, game_mpgdi_b, game_mpgdi_c,
    game_mpgdi_d
};

void __watcall ow_mission_world_win32(int32_t arg);
#pragma aux ow_mission_world_win32 "*"
void __watcall ow_mission_world_win32(int32_t arg)
{
    ow_mission_load_world(arg,
                          (uint32_t *)va(ow_exe_base, 0x00F8472Cu),
                          &ow_game_mworld_ops);
}

char *__watcall ow_path_gpc_win32(const char *name);
#pragma aux ow_path_gpc_win32 "*"
char *__watcall ow_path_gpc_win32(const char *name)
{
    return ow_mission_path_gpc((char *)va(ow_exe_base, 0x00A040A0u), name);
}

char *__watcall ow_path_rpc_win32(const char *name);
#pragma aux ow_path_rpc_win32 "*"
char *__watcall ow_path_rpc_win32(const char *name)
{
    return ow_mission_path_rpc((char *)va(ow_exe_base, 0x00A04120u), name);
}

char *__watcall ow_path_wf_win32(const char *name);
#pragma aux ow_path_wf_win32 "*"
char *__watcall ow_path_wf_win32(const char *name)
{
    return ow_mission_path_wf((char *)va(ow_exe_base, 0x00A041A0u), name, &ow_game_mission_ops);
}

char *__watcall ow_path_bfg_win32(const char *name);
#pragma aux ow_path_bfg_win32 "*"
char *__watcall ow_path_bfg_win32(const char *name)
{
    return ow_mission_path_bfg((char *)va(ow_exe_base, 0x00A04220u), name, &ow_game_mission_ops);
}

char *__watcall ow_path_dbfg_win32(const char *name);
#pragma aux ow_path_dbfg_win32 "*"
char *__watcall ow_path_dbfg_win32(const char *name)
{
    return ow_mission_path_dbfg((char *)va(ow_exe_base, 0x00A042A0u), name, &ow_game_mission_ops);
}

char *__watcall ow_path_fbfg_win32(const char *name);
#pragma aux ow_path_fbfg_win32 "*"
char *__watcall ow_path_fbfg_win32(const char *name)
{
    return ow_mission_path_fbfg((char *)va(ow_exe_base, 0x00A04320u), name, &ow_game_mission_ops);
}

/* mission_load adapter. */
typedef void (__cdecl *ow_load_string_fn)(uint32_t res, uint32_t id,
                                          char *buf, int32_t size);
typedef int32_t (__stdcall *ow_msgbox_fn)(void *hwnd, const char *text,
                                          const char *caption, uint32_t type,
                                          uint16_t lang);
extern int32_t OW_STD MessageBoxExA(void *hwnd, const char *text,
                                    const char *caption, uint32_t type,
                                    uint16_t lang);

static void game_reset_state(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x00482B54u))();
}
static void game_load_string(uint32_t id, char *buf, int32_t size)
{
    ((ow_load_string_fn)va(ow_exe_base, 0x004D9BB4u))(
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x012B20F8u), id, buf, size);
}
static void game_message_box(const char *text)
{
    MessageBoxExA(NULL, text, NULL, 0, 0);
}
static const ow_mission_load_ops ow_game_load_ops = {
    game_reset_state, game_load_string, game_message_box
};

int32_t __watcall ow_mission_load_win32(int32_t *squadmates,
                                        int32_t *suit_out,
                                        int32_t *weapons,
                                        int32_t *climate_out);
#pragma aux ow_mission_load_win32 "*"
int32_t __watcall ow_mission_load_win32(int32_t *squadmates,
                                        int32_t *suit_out,
                                        int32_t *weapons,
                                        int32_t *climate_out)
{
    ow_mission_load_globals g;
    g.title = (char *)va(ow_exe_base, 0x00A01988u);
    g.multiplayer = (int32_t *)va(ow_exe_base, 0x00A01904u);
    g.default_codename = (char *)va(ow_exe_base, 0x00A01908u);
    g.max_players = (int32_t *)va(ow_exe_base, 0x00A01A08u);
    g.game_type = (int32_t *)va(ow_exe_base, 0x00A01A0Cu);
    g.game_options = (uint8_t *)va(ow_exe_base, 0x00A01A10u);
    g.tech_level = (int32_t *)va(ow_exe_base, 0x00A01A14u);
    g.environment_file = (char *)va(ow_exe_base, 0x009FF620u);
    g.model_file_count = (int32_t *)va(ow_exe_base, 0x009FF75Cu);
    g.model_names = (char *)va(ow_exe_base, 0x009FF764u);
    g.unit_file_count = (int32_t *)va(ow_exe_base, 0x009FF760u);
    g.unit_names = (char *)va(ow_exe_base, 0x00A000C4u);
    g.time_limit = (int32_t *)va(ow_exe_base, 0x00A03904u);
    g.time_zero = (int32_t *)va(ow_exe_base, 0x00A03900u);
    g.time_flag = (uint8_t *)va(ow_exe_base, 0x00A03908u);
    g.mission_start = (uint8_t *)va(ow_exe_base, 0x00A026D4u);
    g.bound_values = (int32_t *)va(ow_exe_base, 0x00A031ACu);
    g.bound_types = (uint8_t *)va(ow_exe_base, 0x00A031C4u);
    g.atmosphere = (uint8_t *)va(ow_exe_base, 0x00A031C4u);
    g.map_files[0] = (char *)va(ow_exe_base, 0x00A031F8u);
    g.map_files[1] = (char *)va(ow_exe_base, 0x00A03324u);
    g.map_files[2] = (char *)va(ow_exe_base, 0x00A03450u);
    g.map_files[3] = (char *)va(ow_exe_base, 0x00A0357Cu);
    g.map_z = (int32_t *)va(ow_exe_base, 0x00A036A8u);
    g.map_dimensions = (int32_t *)va(ow_exe_base, 0x00A036C8u);
    g.map_offset = (int32_t *)va(ow_exe_base, 0x00A036D0u);
    g.panorama_file = (char *)va(ow_exe_base, 0x00A036D8u);
    return ow_mission_load(
        *(const uint8_t **)va(ow_exe_base, OW_MISSION_FILE_VA),
        squadmates, suit_out, weapons, climate_out, &g,
        &ow_game_load_ops);
}

/* mission_load_entities + unit_orders_parse adapters. */
typedef uint8_t *(__watcall *ow_unit_get_fn)(int32_t index);
typedef void (__watcall *ow_side_op_fn)(int32_t, int32_t);
typedef void (__watcall *ow_special_fn)(int32_t, const void *, const void *);
typedef void (__watcall *ow_pickup_fn)(int32_t, const int32_t *,
                                       int32_t, int32_t);

static void game_mission_globals(ow_mission_load_globals *g)
{
    g->title = (char *)va(ow_exe_base, 0x00A01988u);
    g->multiplayer = (int32_t *)va(ow_exe_base, 0x00A01904u);
    g->default_codename = (char *)va(ow_exe_base, 0x00A01908u);
    g->max_players = (int32_t *)va(ow_exe_base, 0x00A01A08u);
    g->game_type = (int32_t *)va(ow_exe_base, 0x00A01A0Cu);
    g->game_options = (uint8_t *)va(ow_exe_base, 0x00A01A10u);
    g->tech_level = (int32_t *)va(ow_exe_base, 0x00A01A14u);
    g->environment_file = (char *)va(ow_exe_base, 0x009FF620u);
    g->model_file_count = (int32_t *)va(ow_exe_base, 0x009FF75Cu);
    g->model_names = (char *)va(ow_exe_base, 0x009FF764u);
    g->unit_file_count = (int32_t *)va(ow_exe_base, 0x009FF760u);
    g->unit_names = (char *)va(ow_exe_base, 0x00A000C4u);
    g->time_limit = (int32_t *)va(ow_exe_base, 0x00A03904u);
    g->time_zero = (int32_t *)va(ow_exe_base, 0x00A03900u);
    g->time_flag = (uint8_t *)va(ow_exe_base, 0x00A03908u);
    g->mission_start = (uint8_t *)va(ow_exe_base, 0x00A026D4u);
    g->bound_values = (int32_t *)va(ow_exe_base, 0x00A031ACu);
    g->bound_types = (uint8_t *)va(ow_exe_base, 0x00A031C4u);
    g->atmosphere = (uint8_t *)va(ow_exe_base, 0x00A031C4u);
    g->map_files[0] = (char *)va(ow_exe_base, 0x00A031F8u);
    g->map_files[1] = (char *)va(ow_exe_base, 0x00A03324u);
    g->map_files[2] = (char *)va(ow_exe_base, 0x00A03450u);
    g->map_files[3] = (char *)va(ow_exe_base, 0x00A0357Cu);
    g->map_z = (int32_t *)va(ow_exe_base, 0x00A036A8u);
    g->map_dimensions = (int32_t *)va(ow_exe_base, 0x00A036C8u);
    g->map_offset = (int32_t *)va(ow_exe_base, 0x00A036D0u);
    g->panorama_file = (char *)va(ow_exe_base, 0x00A036D8u);
}

static uint8_t *game_unit_get(int32_t index)
{
    return ((ow_unit_get_fn)va(ow_exe_base, 0x004117F0u))(index);
}
static int32_t game_unit_create(ow_cb_args *a)
{
    return game_tu_call_regs(0x00412CC0u, a);
}
static void game_unit_side_op(uint32_t addr, int32_t unit_index)
{
    if (addr == 0x414774)
        ((ow_side_op_fn)va(ow_exe_base, addr))(unit_index, 0);
    else
        ((ow_side_op_fn)va(ow_exe_base, addr))(unit_index, 1);
}
static void game_object_special(uint32_t addr, int32_t eax,
                                const void *edx_ptr, const void *ebx_ptr)
{
    typedef void (__watcall *sp_fn)(int32_t, const void *, const void *);
    ((sp_fn)va(ow_exe_base, addr))(eax, edx_ptr, ebx_ptr);
}
static void game_pickup_create(int32_t item, const int32_t *pos,
                               int32_t visible_range,
                               int32_t collision_range)
{
    ((ow_pickup_fn)va(ow_exe_base, 0x0046DDA8u))(
        item, pos, visible_range, collision_range);
}
static int32_t game_net_mode(void)
{
    typedef int32_t (__watcall *mode_fn)(void);
    return ((mode_fn)va(ow_exe_base, 0x004556F8u))();
}
static void game_per_unit_finalize(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x00482940u))();
}

static const ow_entities_ops ow_game_entities_ops = {
    game_reset_state, game_load_string, game_message_box,
    game_net_active, game_net_mode, game_unit_get, game_unit_create,
    game_unit_side_op, game_object_special, game_pickup_create,
    game_per_unit_finalize
};

static void game_entities_globals(ow_entities_globals *g)
{
    g->text_lines = (char *)va(ow_exe_base, 0x00A015DCu);
    g->flag_count = (int32_t *)va(ow_exe_base, 0x00A01A38u);
    g->flag_values = (uint8_t *)va(ow_exe_base, 0x00A01A18u);
    g->counter_count = (int32_t *)va(ow_exe_base, 0x00A01ABCu);
    g->counter_values = (int32_t *)va(ow_exe_base, 0x00A01A3Cu);
    g->trigger_count = (int32_t *)va(ow_exe_base, 0x00A026ECu);
    g->triggers = (uint8_t *)va(ow_exe_base, 0x00A026F0u);
    g->action_count = (int32_t *)va(ow_exe_base, 0x00A02AD8u);
    g->actions = (uint8_t *)va(ow_exe_base, 0x00A02ADCu);
    g->kind6_count = (uint8_t *)va(ow_exe_base, 0x00A03877u);
    g->nav_count = (int32_t *)va(ow_exe_base, 0x00A02420u);
    g->nav_points = (uint8_t *)va(ow_exe_base, 0x00A01AC0u);
    g->climate = (int32_t *)va(ow_exe_base, 0x009FF758u);
    g->unit_count_word = (uint8_t *)va(ow_exe_base, 0x00A026D2u);
    g->player_count = (uint8_t *)va(ow_exe_base, 0x00A02424u);
    g->player_pos = (int32_t *)va(ow_exe_base, 0x00A02428u);
    g->player_angles = (uint16_t *)va(ow_exe_base, 0x00A02590u);
    g->side_lists[0] = (uint8_t *)va(ow_exe_base, 0x00A02680u);
    g->side_lists[1] = (uint8_t *)va(ow_exe_base, 0x00A0268Au);
    g->side_lists[2] = (uint8_t *)va(ow_exe_base, 0x00A02694u);
    g->side_counts[0] = (uint8_t *)va(ow_exe_base, 0x00A0269Eu);
    g->side_counts[1] = (uint8_t *)va(ow_exe_base, 0x00A0269Fu);
    g->side_counts[2] = (uint8_t *)va(ow_exe_base, 0x00A026A0u);
    g->objective = (uint8_t *)va(ow_exe_base, 0x00A0319Cu);
    g->side_flags = (uint8_t *)va(ow_exe_base, 0x00A026DCu);
    g->net_bytes = (const uint8_t *)va(ow_exe_base, 0x00A04629u);
    g->scratch_orders = (uint8_t *)va(ow_exe_base, 0x00A03918u);
    g->side_byte_a03804 = (uint8_t *)va(ow_exe_base, 0x00A03804u);
    g->object_pos = (int32_t *)va(ow_exe_base, 0x00A01864u);
    g->player_start_pos = (int32_t *)va(ow_exe_base, 0x00A03808u);
    g->player_start_flag = (uint8_t *)va(ow_exe_base, 0x00A03875u);
}

int32_t __watcall ow_entities_win32(void);
#pragma aux ow_entities_win32 "*"
int32_t __watcall ow_entities_win32(void)
{
    ow_mission_load_globals hg;
    ow_entities_globals g;
    int32_t ret;
    /* The trace notes the rand() state on both sides of the load, so
     * that a port of the load can be checked draw for draw. */
    if (ow_trace_enabled())
        ow_trace_note_load_rng(0);
    if (ow_trace_original_sim()) {
        /* observer mode: the original load runs untouched (it takes no
         * register arguments; EAX is its return value) */
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        ret = ow_regs9_neutral(ow_trace_orig_load_entities(), &a);
    } else {
        game_mission_globals(&hg);
        game_entities_globals(&g);
        ret = ow_mission_load_entities(
            *(const uint8_t **)va(ow_exe_base, OW_MISSION_FILE_VA),
            &hg, &g, &ow_game_entities_ops);
    }
    if (ow_trace_enabled())
        ow_trace_note_load_rng(1);
    return ret;
}

int32_t __watcall ow_orders_win32(int32_t unit_index, const uint8_t *data);
#pragma aux ow_orders_win32 "*"
int32_t __watcall ow_orders_win32(int32_t unit_index, const uint8_t *data)
{
    return ow_unit_orders_parse(
        unit_index, data,
        unit_index >= 0 ? game_unit_get(unit_index) : NULL,
        (uint8_t *)va(ow_exe_base, 0x00A03918u));
}

/* mission_start adapter. */
typedef int32_t (__watcall *ow_regs4_fn)(int32_t, int32_t, int32_t,
                                         int32_t);
typedef void (__watcall *ow_fog1_fn)(float);
typedef void (__watcall *ow_fog3_fn)(float, float, float);
typedef void (__watcall *ow_readfile_fn)(const char *, int32_t);
typedef void (__watcall *ow_ramps_fn)(const void *, const char *,
                                      const char *);
typedef int32_t (__watcall *ow_ret_fn)(void);

static void game_ms_call0(uint32_t addr)
{
    ((ow_void_fn)va(ow_exe_base, addr))();
}
static int32_t game_ms_call_regs(uint32_t addr, ow_cb_args *a)
{
    return ((ow_regs4_fn)va(ow_exe_base, addr))(
        a->eax, a->edx, a->ebx, a->ecx);
}
static void game_ms_alloc_buffer(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x0048288Cu))();
}
static void game_ms_read_file(const char *path, int32_t net)
{
    ((ow_readfile_fn)va(ow_exe_base, 0x00482810u))(path, net);
}
static void game_ms_load_entities(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x00483258u))();
}
static void game_ms_free_buffer(void)
{
    ((ow_void_fn)va(ow_exe_base, 0x0048289Cu))();
}
static void game_ms_fog_enabled(int32_t on)
{
    ((ow_regs4_fn)va(ow_exe_base, 0x004E7DB4u))(on, 0, 0, 0);
}
static void game_ms_fog_colour(int32_t r, int32_t g, int32_t b)
{
    ((ow_regs4_fn)va(ow_exe_base, 0x004E7DF0u))(r, g, b, 0);
}
static void game_ms_fog_range(float range)
{
    ((ow_fog1_fn)va(ow_exe_base, 0x004E7EA8u))(range);
}
static void game_ms_fog_factors(float x, float y, float z)
{
    ((ow_fog3_fn)va(ow_exe_base, 0x004E7F2Cu))(x, y, z);
}
static void game_ms_load_assets(const uint8_t *world)
{
    typedef void (__watcall *assets_fn)(const uint8_t *, const char *);
    ((assets_fn)va(ow_exe_base, 0x0048CFB0u))(
        world, (const char *)va(ow_exe_base, 0x005232F9u));
}
static void game_ms_units_load(void)
{
    typedef void (__watcall *units_fn)(int32_t, const char *);
    ((units_fn)va(ow_exe_base, 0x0048C6A8u))(
        0, (const char *)va(ow_exe_base, 0x005232F9u));
}
static void game_ms_ramps(const void *world_struct, const char *gpc_path,
                          const char *rpc_path)
{
    ((ow_ramps_fn)va(ow_exe_base, 0x004EC994u))(
        world_struct, gpc_path, rpc_path);
}
static int32_t game_ms_run(void)
{
    return ((ow_ret_fn)va(ow_exe_base, 0x0047916Cu))();
}

static const ow_mission_start_ops ow_game_ms_ops = {
    game_ms_call0, game_ms_call_regs, game_net_active,
    game_ms_alloc_buffer, game_ms_read_file, game_ms_load_entities,
    game_ms_free_buffer, game_ms_fog_enabled, game_ms_fog_colour,
    game_ms_fog_range, game_ms_fog_factors, game_ms_load_assets,
    game_ms_units_load, game_ms_ramps, game_ms_run
};

void __watcall ow_mission_start_win32(uint8_t *setup);
#pragma aux ow_mission_start_win32 "*"
void __watcall ow_mission_start_win32(uint8_t *setup)
{
    ow_mission_start_globals g;
    g.world = (uint8_t *)va(ow_exe_base, 0x009FF620u);
    g.world_struct = (uint8_t *)va(ow_exe_base, 0x0064B5FCu);
    g.g_world = (uint8_t **)va(ow_exe_base, 0x00656B48u);
    g.startup_ptr = va(ow_exe_base, 0x0044425Cu);
    g.display = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    g.sound_state = (int32_t *)va(ow_exe_base, 0x00A045A4u);
    g.net_state = (int32_t *)va(ow_exe_base, 0x0071EAA8u);
    g.net_struct = (int32_t)(uintptr_t)va(ow_exe_base, 0x0071BED4u);
    g.byte_f8c2d0 = (uint8_t *)va(ow_exe_base, 0x00F8C2D0u);
    g.rpc_path = (char *)va(ow_exe_base, 0x00A04120u);
    g.gpc_path = (char *)va(ow_exe_base, 0x00A040A0u);
    ow_mission_start(setup, &g, &ow_game_ms_ops);
    ow_log("owhook: mission_start ran");
}

/* trigger/action engine adapters. */
static int32_t game_net_local_player(void)
{
    return ((ow_ret_fn)va(ow_exe_base, 0x00455610u))();
}
static void game_hud_broadcast_text(const char *text, int32_t edx)
{
    typedef void (__watcall *hud_fn)(const char *, int32_t);
    ((hud_fn)va(ow_exe_base, 0x00471C2Cu))(text, edx);
}

static const ow_action_ops ow_game_action_ops = {
    game_ms_call0, game_ms_call_regs, game_net_active, game_net_mode,
    game_net_local_player, game_load_string, game_hud_broadcast_text
};

static void game_action_globals(ow_action_globals *g)
{
    static const uint32_t wav_vas[8] = {
        0x00522597u, 0x005225B3u, 0x005225CDu, 0x005225E9u,
        0x00522604u, 0x00522620u, 0x0052263Au, 0x00522656u
    };
    int i;
    g->state = (uint8_t *)va(ow_exe_base, 0x00A03800u);
    g->flag_values = (uint8_t *)va(ow_exe_base, 0x00A01A18u);
    g->counter_values = (int32_t *)va(ow_exe_base, 0x00A01A3Cu);
    g->trigger_count = (int32_t *)va(ow_exe_base, 0x00A026ECu);
    g->triggers = (uint8_t *)va(ow_exe_base, 0x00A026F0u);
    g->action_count = (int32_t *)va(ow_exe_base, 0x00A02AD8u);
    g->actions = (uint8_t *)va(ow_exe_base, 0x00A02ADCu);
    g->text_lines = (char *)va(ow_exe_base, 0x00A015DCu);
    g->format_values = (int32_t *)va(ow_exe_base, 0x00A0197Cu);
    g->sound_state = (int32_t *)va(ow_exe_base, 0x00A045A4u);
    g->player_records = (uint8_t *)va(ow_exe_base, 0x0072365Cu);
    g->snd_id = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g->snd_id2 = (int32_t *)va(ow_exe_base, 0x00FA2660u);
    g->snd_pos_slot = (void **)va(ow_exe_base, 0x00FA2684u);
    g->snd_pos = (uint8_t *)va(ow_exe_base, 0x00FA2730u);
    g->snd_pos_a = (const uint8_t *)va(ow_exe_base, 0x005299E4u);
    g->snd_pos_b = (const uint8_t *)va(ow_exe_base, 0x005299F0u);
    g->snd_flag_ca = (uint8_t *)va(ow_exe_base, 0x00F8C1CAu);
    g->snd_flag_cb = (uint8_t *)va(ow_exe_base, 0x00F8C1CBu);
    g->live_units = (uint8_t *)va(ow_exe_base, 0x00530014u);
    g->live_unit_count = (int32_t *)va(ow_exe_base, 0x00530010u);
    g->live_table = (uint8_t **)va(ow_exe_base, 0x0071B878u);
    g->live_table_count = (int32_t *)va(ow_exe_base, 0x0071BC60u);
    g->join_flag = (uint8_t *)va(ow_exe_base, 0x00A04650u);
    for (i = 0; i < 8; i++)
        g->end_wavs[i] = (const char *)va(ow_exe_base, wav_vas[i]);
}

int32_t __watcall ow_trigger_match_win32(const uint8_t *trig,
                                         const uint8_t *event);
#pragma aux ow_trigger_match_win32 "*"
int32_t __watcall ow_trigger_match_win32(const uint8_t *trig,
                                         const uint8_t *event)
{
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        int32_t ret;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)trig;
        a.edx = (int32_t)(uintptr_t)event;
        ret = ow_regs9_neutral(ow_trace_orig_trigger_match(), &a);
        if (ret != 0)
            ow_trace_note_trigger_ptr((uint8_t *)ow_exe_base, trig);
        return ret;
    }
    {
        int32_t ret = ow_trigger_match(trig, event);
        if (ow_trace_enabled() && ret != 0)
            ow_trace_note_trigger_ptr((uint8_t *)ow_exe_base, trig);
        return ret;
    }
}

void __watcall ow_trigger_fire_win32(int32_t trigger_index);
#pragma aux ow_trigger_fire_win32 "*"
void __watcall ow_trigger_fire_win32(int32_t trigger_index)
{
    ow_action_globals g;
    if (ow_trace_enabled())
        ow_trace_note_trigger(trigger_index);
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = trigger_index;
        (void)ow_regs9_neutral(ow_trace_orig_trigger_fire(), &a);
        return;
    }
    game_action_globals(&g);
    ow_trigger_fire(trigger_index, &g, &ow_game_action_ops);
}

void __watcall ow_action_run_win32(int32_t action_index);
#pragma aux ow_action_run_win32 "*"
void __watcall ow_action_run_win32(int32_t action_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_action_run(action_index, &g, &ow_game_action_ops);
}

/* triggers_update adapter. */
/* Stack-neutral regs9 caller (thunks.asm): pushes the
 * 5 stack words, calls, then restores ESP from EBP so
 * the callee's ret N (any N, incl. plain ret) cannot
 * unbalance the stack. Replaces the direct 9-arg
 * __watcall typedef calls, which assumed every callee
 * cleans exactly 20 bytes (ledger #81 census: of 109
 * regs9-reachable VAs essentially none does). */
static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)
{
    if (addr == 0x4D1EC8u && ow_p3_audio_active() && a != NULL && a->eax != 0)
        (void)ow_p3_audio_load_bank(1u, (const char *)(uintptr_t)a->eax);
    return ow_regs9_neutral(va(ow_exe_base, addr), a);
}
static int32_t game_time_now(void)
{
    return ((ow_ret_fn)va(ow_exe_base, 0x004CC318u))();
}
static int32_t game_frame_dt(void)
{
    return (int32_t)(int16_t)((ow_ret_fn)va(ow_exe_base, 0x004CC53Cu))();
}
static int32_t game_rand15(void)
{
    return ((ow_ret_fn)va(ow_exe_base, 0x004C65D9u))();
}
static void game_player_vcall8(const uint8_t *player, int32_t kind)
{
    typedef void (__watcall *vfn)(const uint8_t *, int32_t, int32_t,
                                  int32_t, int32_t);
    const uint8_t *vt;
    memcpy(&vt, player + 0x3C, sizeof vt);
    ((vfn)(void *)((const void *const *)vt)[2])(player, 0, kind, kind, 0);
}

static const ow_trigupd_ops ow_game_trigupd_ops = {
    game_ms_call0, game_tu_call_regs, game_time_now, game_frame_dt,
    game_rand15, game_player_vcall8
};

void __watcall ow_triggers_update_win32(void);
#pragma aux ow_triggers_update_win32 "*"
void __watcall ow_triggers_update_win32(void)
{
    ow_action_globals g;
    game_action_globals(&g);
    g.objective = (uint8_t *)va(ow_exe_base, 0x00A0319Cu);
    g.current_player = (int32_t *)va(ow_exe_base, 0x00527C44u);
    g.points_a = (const int32_t *)va(ow_exe_base, 0x005299FCu);
    g.points_b = (const int32_t *)va(ow_exe_base, 0x00529A74u);
    g.heights = (const int32_t *)va(ow_exe_base, 0x00529A9Cu);
    g.snd_pos_xy = (int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    ow_triggers_update(&g, &ow_game_action_ops, &ow_game_trigupd_ops);
}

/* unit order/flag helper adapters. */
uint8_t *__watcall ow_unit_get_win32(int32_t index);
#pragma aux ow_unit_get_win32 "*"
uint8_t *__watcall ow_unit_get_win32(int32_t index)
{
    ow_action_globals g;
    game_action_globals(&g);
    return ow_unit_get(index, &g);
}

void __watcall ow_orders_on_trigger_win32(int32_t trigger_index);
#pragma aux ow_orders_on_trigger_win32 "*"
void __watcall ow_orders_on_trigger_win32(int32_t trigger_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_orders_on_trigger(trigger_index, &g);
}

void __watcall ow_unit_set_invulnerable_win32(int32_t mis_index,
                                              int32_t value);
#pragma aux ow_unit_set_invulnerable_win32 "*"
void __watcall ow_unit_set_invulnerable_win32(int32_t mis_index,
                                              int32_t value)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_set_invulnerable(mis_index, value, &g);
}

void __watcall ow_unit_set_unarmed_win32(int32_t mis_index,
                                         int32_t value);
#pragma aux ow_unit_set_unarmed_win32 "*"
void __watcall ow_unit_set_unarmed_win32(int32_t mis_index,
                                         int32_t value)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_set_unarmed(mis_index, value, &g);
}

void __watcall ow_unit_set_wounded_win32(int32_t mis_index);
#pragma aux ow_unit_set_wounded_win32 "*"
void __watcall ow_unit_set_wounded_win32(int32_t mis_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_set_wounded(mis_index, &g);
}

void __watcall ow_unit_join_player_win32(int32_t mis_index);
#pragma aux ow_unit_join_player_win32 "*"
void __watcall ow_unit_join_player_win32(int32_t mis_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_join_player(mis_index, &g);
}

/* unit activate/kill/give adapters. */
typedef int32_t (__watcall *ow_vcall_fn)(const uint8_t *, int32_t,
                                         int32_t, const uint8_t *);
static void game_vcall_activate(const uint8_t *live)
{
    const uint8_t *vt;
    memcpy(&vt, live + 0x3C, sizeof vt);
    ((ow_vcall_fn)(void *)((const void *const *)vt)[0x34 / 4])(
        live, 1, (int32_t)(uintptr_t)vt, live);
}
static void game_vcall_kill(const uint8_t *live, int32_t member,
                            const uint8_t *unit)
{
    const uint8_t *vt;
    memcpy(&vt, live + 0x3C, sizeof vt);
    ((ow_vcall_fn)(void *)((const void *const *)vt)[0x30 / 4])(
        live, member, (int32_t)(uintptr_t)unit, vt);
}

static const ow_unit_ops ow_game_unit_ops = {
    game_ms_call0, game_tu_call_regs, game_vcall_activate,
    game_vcall_kill
};

static void game_unit_globals_tail(ow_action_globals *g)
{
    g->objective = (uint8_t *)va(ow_exe_base, 0x00A0319Cu);
    g->current_player = (int32_t *)va(ow_exe_base, 0x00527C44u);
    g->points_a = (const int32_t *)va(ow_exe_base, 0x005299FCu);
    g->points_b = (const int32_t *)va(ow_exe_base, 0x00529A74u);
    g->heights = (const int32_t *)va(ow_exe_base, 0x00529A9Cu);
    g->snd_pos_xy = (int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    g->slot_owners = (uint8_t *)va(ow_exe_base, 0x00533AD4u);
    {
        static const uint32_t buf_vas[8] = {
            0x0074807Cu, 0x007480FCu, 0x0074817Cu, 0x007481FCu,
            0x0074827Cu, 0x007482FCu, 0x0074837Cu, 0x0074847Cu
        };
        int i;
        for (i = 0; i < 8; i++)
            g->item_bufs[i] = (uint8_t *)va(ow_exe_base, buf_vas[i]);
    }
}

void __watcall ow_unit_release_link_win32(int32_t index);
#pragma aux ow_unit_release_link_win32 "*"
void __watcall ow_unit_release_link_win32(int32_t index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_release_link(index, &g);
}

void __watcall ow_unit_spawn_pos_win32(int32_t parent_index,
                                       int32_t member_off, int32_t *out);
#pragma aux ow_unit_spawn_pos_win32 "*"
void __watcall ow_unit_spawn_pos_win32(int32_t parent_index,
                                       int32_t member_off, int32_t *out)
{
    ow_action_globals g;
    struct ow_create_ops cops;
    game_action_globals(&g);
    game_unit_globals_tail(&g);
    cops.call_regs = game_tu_call_regs;
    cops.rand15 = game_rand15;
    cops.vcall14 = game_vcall14;
    ow_unit_spawn_pos(parent_index, member_off, out, g.live_units,
                      &cops);
}

void __watcall ow_unit_activate_win32(int32_t mis_index);
#pragma aux ow_unit_activate_win32 "*"
void __watcall ow_unit_activate_win32(int32_t mis_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    game_unit_globals_tail(&g);
    ow_unit_activate(mis_index, &g, &ow_game_unit_ops);
}

void __watcall ow_unit_kill_win32(int32_t mis_index);
#pragma aux ow_unit_kill_win32 "*"
void __watcall ow_unit_kill_win32(int32_t mis_index)
{
    ow_action_globals g;
    game_action_globals(&g);
    ow_unit_kill(mis_index, &g, &ow_game_unit_ops);
}

void __watcall ow_unit_give_item_win32(int32_t item, int32_t unit);
#pragma aux ow_unit_give_item_win32 "*"
void __watcall ow_unit_give_item_win32(int32_t item, int32_t unit)
{
    ow_action_globals g;
    (void)unit; /* the original ignores EDX here */
    game_action_globals(&g);
    ow_unit_give_item(item, &g, &ow_game_unit_ops);
}

int32_t __watcall ow_player_give_item_win32(uint8_t *rec, int32_t item);
#pragma aux ow_player_give_item_win32 "*"
int32_t __watcall ow_player_give_item_win32(uint8_t *rec, int32_t item)
{
    ow_action_globals g;
    game_action_globals(&g);
    game_unit_globals_tail(&g);
    return ow_player_give_item(rec, item, &g, &ow_game_unit_ops);
}

/* units_load adapter. */
static ow_ff_archive ow_units_ff_scratch;
static void game_ul_file_probe(const char *path)
{
    typedef int32_t (__watcall *probe_fn)(const char *, const char *,
                                          int32_t, int32_t);
    (void)((probe_fn)va(ow_exe_base, 0x004CE674u))(path, path, 0, 1);
}
static int32_t game_ul_read_into(void *buf, const char *path)
{
    return ow_file_read_into_win32(buf, path, 1, 1, 1);
}
static int32_t game_ul_tpc_load(const uint8_t *data, int32_t append)
{
    return ow_tpc_load_win32(data, append);
}
static const ow_units_load_ops ow_game_units_ops = {
    game_ms_call0, game_tu_call_regs, game_ul_file_probe,
    game_ul_read_into, game_ul_tpc_load, game_sl_call_eax_stack6
};

void __watcall ow_units_load_win32(int32_t flag, const char *name);
#pragma aux ow_units_load_win32 "*"
void __watcall ow_units_load_win32(int32_t flag, const char *name)
{
    ow_units_load_globals g;
    g.world = (uint8_t *)va(ow_exe_base, 0x009FF620u);
    g.arch_a = (uint8_t *)va(ow_exe_base, 0x00A0472Cu);
    g.arch_b = (uint8_t *)va(ow_exe_base, 0x00B8472Cu);
    g.current_data = (uint8_t **)va(ow_exe_base, 0x012B3970u);
    g.ff_scratch = &ow_units_ff_scratch;
    g.empty_str = (const char *)va(ow_exe_base, 0x005233F3u);
    g.tail_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x00657714u);
    ow_units_load(flag, name, &g, &ow_game_units_ops);
    ow_log("owhook: units_load ran");
}

void __watcall ow_ff_close_shell_win32(void);
#pragma aux ow_ff_close_shell_win32 "*"
void __watcall ow_ff_close_shell_win32(void)
{
    ow_ff_close_shell_archive(ow_shell_archive(), ow_current_slot(),
                              ow_current_flag(), &ow_ff_win32_close_ops);
}

ow_ff_archive *__watcall ow_ff_close_wrap_win32(ow_ff_archive *arc);
#pragma aux ow_ff_close_wrap_win32 "*"
ow_ff_archive *__watcall ow_ff_close_wrap_win32(ow_ff_archive *arc)
{
    return ow_ff_close_wrap(arc, &ow_ff_win32_close_ops);
}

void __watcall ow_render_set_clip_range_win32(int32_t value);
#pragma aux ow_render_set_clip_range_win32 "*"
void __watcall ow_render_set_clip_range_win32(int32_t value)
{
    ow_render_set_clip_range(
        (float *)va(ow_exe_base, 0x0052D1D8u), value);
}

void __watcall ow_render_set_lod_divisor_win32(int32_t value);
#pragma aux ow_render_set_lod_divisor_win32 "*"
void __watcall ow_render_set_lod_divisor_win32(int32_t value)
{
    ow_render_set_lod_divisor(
        (int32_t *)va(ow_exe_base, 0x0052D21Cu), value);
}


void __watcall ow_nuke_set_position_win32(uint8_t *nuke,
                                          const int32_t *pos);
#pragma aux ow_nuke_set_position_win32 "*"
void __watcall ow_nuke_set_position_win32(uint8_t *nuke,
                                          const int32_t *pos)
{
    ow_nuke_set_position(nuke, pos);
}

void __watcall ow_nuke_set_level_win32(uint8_t *nuke,
                                       int32_t level);
#pragma aux ow_nuke_set_level_win32 "*"
void __watcall ow_nuke_set_level_win32(uint8_t *nuke,
                                       int32_t level)
{
    ow_nuke_set_level(
        nuke, level,
        (const double *)va(ow_exe_base, 0x00524A88u));
}

typedef int32_t (__watcall *ow_query_fn)(void);
static ow_query_fn ow_orig_display_565;

int32_t __watcall ow_d3d_is_enabled_win32(void);
#pragma aux ow_d3d_is_enabled_win32 "*"
int32_t __watcall ow_d3d_is_enabled_win32(void)
{
    return ow_d3d_is_enabled(&ow_game_render_ops);
}

int32_t __watcall ow_display_is_565_win32(void);
#pragma aux ow_display_is_565_win32 "*"
int32_t __watcall ow_display_is_565_win32(void)
{
    int32_t ours = ow_display_is_565(
        (const uint8_t *)va(ow_exe_base, 0x01353045u));
    if (ow_orig_display_565 != NULL)
        ow_approach_note("display_is_565", ours,
                         ow_orig_display_565() & 0xFF);
    return ours;
}

typedef uint32_t (__watcall *ow_pixel_fn)(uint32_t texel);
static ow_query_fn ow_orig_mode_query;
static ow_pixel_fn ow_orig_pixel16;

int32_t __watcall ow_render_mode_query_win32(void);
#pragma aux ow_render_mode_query_win32 "*"
int32_t __watcall ow_render_mode_query_win32(void)
{
    int32_t ours = ow_render_mode_query(
        (const int32_t *)va(ow_exe_base, 0x01355BB4u));
    if (ow_orig_mode_query != NULL)
        ow_approach_note("render_mode_query", ours,
                         ow_orig_mode_query());
    return ours;
}

void __watcall ow_free_tracked_allocs_win32(void);
#pragma aux ow_free_tracked_allocs_win32 "*"
void __watcall ow_free_tracked_allocs_win32(void)
{
    ow_tracked_globals g;
    g.list = (uint8_t **)va(ow_exe_base, 0x01356AB0u);
    g.count = (int32_t *)va(ow_exe_base, 0x0052D3F0u);
    ow_free_tracked_allocs(&g, &ow_game_render_ops);
}

int32_t __watcall ow_convert_palette_alloc_win32(
    const void *palette);
#pragma aux ow_convert_palette_alloc_win32 "*"
int32_t __watcall ow_convert_palette_alloc_win32(
    const void *palette)
{
    ow_palette_globals g;
    g.field_2ac = (const int32_t *)va(ow_exe_base, 0x0052D2ACu);
    g.field_41c = (const int32_t *)va(ow_exe_base, 0x0052D41Cu);
    g.field_420 = (const int32_t *)va(ow_exe_base, 0x0052D420u);
    g.field_424 = (const int32_t *)va(ow_exe_base, 0x0052D424u);
    g.field_428 = (const int32_t *)va(ow_exe_base, 0x0052D428u);
    return ow_convert_palette_alloc(palette, &g,
                                    &ow_game_render_ops);
}

uint32_t __watcall ow_pixel16_to_rgb_win32(uint32_t texel);
#pragma aux ow_pixel16_to_rgb_win32 "*"
uint32_t __watcall ow_pixel16_to_rgb_win32(uint32_t texel)
{
    uint32_t ours = ow_pixel16_to_rgb(
        texel, (const uint8_t *)va(ow_exe_base, 0x01353045u));
    if (ow_orig_pixel16 != NULL)
        ow_approach_note("pixel16_to_rgb", (int32_t)ours,
                         (int32_t)ow_orig_pixel16(texel));
    return ours;
}

/* The disc helpers call the find through its game
 * entry so the OW_CD_FINDER mode (restored walk vs
 * GOG stub) applies exactly as it does to the game's
 * own calls. */
typedef int32_t (__watcall *ow_cd_find_entry_fn)(const char *label);

static int32_t game_cd_find_entry(const char *label)
{
    return ((ow_cd_find_entry_fn)va(ow_exe_base,
                                    OW_CD_FIND_VA))(label);
}

int32_t __watcall ow_cd_detect_discs_win32(void);
#pragma aux ow_cd_detect_discs_win32 "*"
int32_t __watcall ow_cd_detect_discs_win32(void)
{
    return ow_cd_detect_discs(
        (const char *)va(ow_exe_base, 0x005247E7u),
        (const char *)va(ow_exe_base, 0x005247F3u),
        game_cd_find_entry);
}

int32_t __watcall ow_cd_get_drive_win32(int32_t disc);
#pragma aux ow_cd_get_drive_win32 "*"
int32_t __watcall ow_cd_get_drive_win32(int32_t disc)
{
    return ow_cd_get_drive(
        disc,
        (const char *)va(ow_exe_base, 0x005247FFu),
        (const char *)va(ow_exe_base, 0x0052480Bu),
        (const char *)va(ow_exe_base, 0x00524817u),
        game_cd_find_entry);
}

typedef int32_t (__cdecl *ow_cd_prompt_fn)(int32_t which, ...);
typedef void (__watcall *ow_cd_void_fn)(void);

static int32_t game_cd_message_res(int32_t id, int32_t arg)
{
    ow_cd_prompt_fn prompt =
        (ow_cd_prompt_fn)va(ow_exe_base, 0x005023B0u);
    return prompt(id, arg);
}

static void game_cd_exit(void)
{
    ((ow_cd_void_fn)va(ow_exe_base, 0x004D9980u))();
}

static const ow_cd_require_ops ow_game_cd_require_ops = {
    game_cd_message_res, game_cd_exit
};

int32_t __watcall ow_cd_require_disc_win32(int32_t disc,
                                           int32_t flag);
#pragma aux ow_cd_require_disc_win32 "*"
int32_t __watcall ow_cd_require_disc_win32(int32_t disc,
                                           int32_t flag)
{
    return ow_cd_require_disc(
        disc, flag,
        (const char *)va(ow_exe_base, 0x00524817u),
        game_cd_find_entry, &ow_game_cd_require_ops);
}

void __watcall ow_world_clear_ramps_win32(uint8_t *world);
#pragma aux ow_world_clear_ramps_win32 "*"
void __watcall ow_world_clear_ramps_win32(uint8_t *world)
{
    ow_world_clear_ramps(world);
}
/* Small pure getters/setters, shadow-checked through
 * ow_approach_note where re-running the original is
 * side-effect free (set_startup_callback stores the
 * same value twice). */
typedef int32_t (__watcall *ow_i32_i32_fn)(int32_t);
typedef int32_t (__watcall *ow_i32_void_fn)(void);
static ow_i32_i32_fn ow_orig_live_unit_at;
static ow_i32_i32_fn ow_orig_player_record;
static ow_i32_void_fn ow_orig_world_get;
static ow_i32_i32_fn ow_orig_set_startup_callback;
static ow_i32_void_fn ow_orig_frame_dt_ms;
static ow_i32_void_fn ow_orig_frame_scale_get;

uint8_t *__watcall ow_live_unit_at_win32(int32_t index);
#pragma aux ow_live_unit_at_win32 "*"
uint8_t *__watcall ow_live_unit_at_win32(int32_t index)
{
    ow_action_globals g;
    uint8_t *ours;
    game_action_globals(&g);
    ours = ow_live_unit_at(index, &g);
    if (ow_orig_live_unit_at != NULL)
        ow_approach_note("live_unit_at",
                         (int32_t)(uintptr_t)ours,
                         ow_orig_live_unit_at(index));
    return ours;
}

uint8_t *__watcall ow_player_record_win32(int32_t index);
#pragma aux ow_player_record_win32 "*"
uint8_t *__watcall ow_player_record_win32(int32_t index)
{
    uint8_t *ours = ow_player_record(
        index, (uint8_t *)va(ow_exe_base, 0x0072365Cu));
    if (ow_orig_player_record != NULL)
        ow_approach_note("player_record",
                         (int32_t)(uintptr_t)ours,
                         ow_orig_player_record(index));
    return ours;
}

uint8_t *__watcall ow_world_get_win32(void);
#pragma aux ow_world_get_win32 "*"
uint8_t *__watcall ow_world_get_win32(void)
{
    uint8_t *ours = ow_world_get(
        (uint8_t *)va(ow_exe_base, 0x009FF620u));
    if (ow_orig_world_get != NULL)
        ow_approach_note("world_get",
                         (int32_t)(uintptr_t)ours,
                         ow_orig_world_get());
    return ours;
}

void *__watcall ow_set_startup_callback_win32(void *cb);
#pragma aux ow_set_startup_callback_win32 "*"
void *__watcall ow_set_startup_callback_win32(void *cb)
{
    void *ours = ow_set_startup_callback(
        cb, (void **)va(ow_exe_base, 0x00FA1CF8u));
    if (ow_orig_set_startup_callback != NULL)
        ow_approach_note("set_startup_callback",
                         (int32_t)(uintptr_t)ours,
                         ow_orig_set_startup_callback(
                             (int32_t)(uintptr_t)cb));
    return ours;
}

int32_t __watcall ow_frame_dt_ms_win32(void);
#pragma aux ow_frame_dt_ms_win32 "*"
int32_t __watcall ow_frame_dt_ms_win32(void)
{
    int32_t ours = ow_frame_dt_ms(
        (const int16_t *)va(ow_exe_base, 0x0052CEC0u));
    if (ow_orig_frame_dt_ms != NULL)
        ow_approach_note("frame_dt_ms", ours,
                         (int32_t)(int16_t)ow_orig_frame_dt_ms());
    return ours;
}

int32_t __watcall ow_frame_scale_get_win32(void);
#pragma aux ow_frame_scale_get_win32 "*"
int32_t __watcall ow_frame_scale_get_win32(void)
{
    int32_t ours = ow_frame_scale_get(
        (const int32_t *)va(ow_exe_base, 0x0052CEC4u));
    if (ow_orig_frame_scale_get != NULL)
        ow_approach_note("frame_scale_get", ours,
                         ow_orig_frame_scale_get());
    return ours;
}

void __watcall ow_spt_zero8_win32(uint8_t *record);
#pragma aux ow_spt_zero8_win32 "*"
void __watcall ow_spt_zero8_win32(uint8_t *record)
{
    ow_spt_zero8(record);
}
static const ow_sound_ops ow_game_sound_ops = {
    game_tu_call_regs
};

static void game_sound_globals(ow_sound_globals *g)
{
    g->snd_obj = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g->flag_f8c1c8 = (uint8_t *)va(ow_exe_base, 0x00F8C1C8u);
    g->fallback_wav = (const char *)va(ow_exe_base, 0x00523EB2u);
}

int32_t __watcall ow_sound_play_named_win32(int32_t unused_eax,
                                            const char *path,
                                            int32_t slot,
                                            int32_t flag_ecx);
#pragma aux ow_sound_play_named_win32 "*"
int32_t __watcall ow_sound_play_named_win32(int32_t unused_eax,
                                            const char *path,
                                            int32_t slot,
                                            int32_t flag_ecx)
{
    ow_sound_globals g;
    (void)unused_eax;
    game_sound_globals(&g);
    return ow_sound_play_named(path, slot, flag_ecx, &g,
                               &ow_game_sound_ops);
}

typedef int32_t (__watcall *ow_local_player_fn)(void);

static int32_t game_local_player(void)
{
    return ((ow_local_player_fn)va(ow_exe_base, 0x00435AF0u))();
}

static const ow_voice_ops ow_game_voice_ops = {
    game_local_player
};

void __watcall ow_voice_play_win32(int32_t voice_id,
                                   int32_t selector);
#pragma aux ow_voice_play_win32 "*"
void __watcall ow_voice_play_win32(int32_t voice_id,
                                   int32_t selector)
{
    ow_sound_globals sg;
    ow_voice_globals g;
    game_sound_globals(&sg);
    g.names_a = (const uint8_t *)va(ow_exe_base, 0x00529B68u);
    g.names_b = (const uint8_t *)va(ow_exe_base, 0x00529AB4u);
    g.names_hi = (const uint8_t *)va(ow_exe_base, 0x00529B54u);
    g.fmt_local_b = (const char *)va(ow_exe_base, 0x005226CCu);
    g.fmt_local_a = (const char *)va(ow_exe_base, 0x005226D6u);
    g.fmt_sel0 = (const char *)va(ow_exe_base, 0x005226E0u);
    g.fmt_sel_other = (const char *)va(ow_exe_base, 0x005226EAu);
    g.fmt_hi = (const char *)va(ow_exe_base, 0x005226F4u);
    g.player_records = (uint8_t *)va(ow_exe_base, 0x0072365Cu);
    ow_voice_play(voice_id, selector, &g, &ow_game_voice_ops,
                  &sg, &ow_game_sound_ops);
}

static int32_t game_win_load_string(void *handle, int32_t id, char *buf,
                                int32_t buf_len)
{
    return LoadStringA((ow_handle)handle, (uint32_t)id, buf,
                       buf_len);
}

static int32_t game_format_message(const char *format, char *buf,
                                   int32_t buf_len,
                                   const void *args)
{
    return (int32_t)FormatMessageA(0x400u /* FROM_STRING */,
                                   format, 0, 0, buf,
                                   (ow_dword)buf_len,
                                   (void *)args);
}

static const ow_string_load_ops ow_game_string_load_ops = {
    game_win_load_string, game_format_message
};

void __watcall ow_textbox_quad_win32(uint8_t *record, int32_t v0,
                                     int32_t v1, int32_t v2,
                                     int32_t v3);
#pragma aux ow_textbox_quad_win32 "*"
void __watcall ow_textbox_quad_win32(uint8_t *record, int32_t v0,
                                     int32_t v1, int32_t v2,
                                     int32_t v3)
{
    ow_textbox_quad(record, v0, v1, v2, v3);
}

void __watcall ow_textbox_set_473c_win32(uint8_t *record, int32_t value);
#pragma aux ow_textbox_set_473c_win32 "*"
void __watcall ow_textbox_set_473c_win32(uint8_t *record, int32_t value)
{
    ow_textbox_set_473c(record, value);
}

void __watcall ow_textbox_set_4750_win32(uint8_t *record, int32_t value);
#pragma aux ow_textbox_set_4750_win32 "*"
void __watcall ow_textbox_set_4750_win32(uint8_t *record, int32_t value)
{
    ow_textbox_set_4750(record, value);
}

void __watcall ow_textbox_set_4758_win32(uint8_t *record, int32_t value);
#pragma aux ow_textbox_set_4758_win32 "*"
void __watcall ow_textbox_set_4758_win32(uint8_t *record, int32_t value)
{
    ow_textbox_set_4758(record, value);
}

void __watcall ow_textbox_colour_bg_normal_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_bg_normal_win32 "*"
void __watcall ow_textbox_colour_bg_normal_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_bg_normal(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_bg_hilight_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_bg_hilight_win32 "*"
void __watcall ow_textbox_colour_bg_hilight_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_bg_hilight(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_bg_focus_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_bg_focus_win32 "*"
void __watcall ow_textbox_colour_bg_focus_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_bg_focus(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_bg_disabled_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_bg_disabled_win32 "*"
void __watcall ow_textbox_colour_bg_disabled_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_bg_disabled(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_text_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_text_win32 "*"
void __watcall ow_textbox_colour_text_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_text(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_hilight_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_hilight_win32 "*"
void __watcall ow_textbox_colour_hilight_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_hilight(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_focus_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_focus_win32 "*"
void __watcall ow_textbox_colour_focus_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_focus(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_disable_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_disable_win32 "*"
void __watcall ow_textbox_colour_disable_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_disable(record, v0, v1, v2);
}

void __watcall ow_textbox_colour_cursor_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2);
#pragma aux ow_textbox_colour_cursor_win32 "*"
void __watcall ow_textbox_colour_cursor_win32(uint8_t *record,
                                          int32_t v0,
                                          int32_t v1,
                                          int32_t v2)
{
    ow_textbox_colour_cursor(record, v0, v1, v2);
}

typedef void (__stdcall *ow_tb_assign_fn)(void *dst,
                                          const void *src);
typedef int32_t (__stdcall *ow_tb_measure_fn)(void *text_obj);

static void game_tb_assign(void *dst, const void *src)
{
    ow_tb_assign_fn fn =
        *(ow_tb_assign_fn *)va(ow_exe_base, 0x014106DCu);
    if (fn != NULL)
        fn(dst, src);
}

static int32_t game_tb_measure(void *text_obj)
{
    ow_tb_measure_fn fn =
        *(ow_tb_measure_fn *)va(ow_exe_base, 0x014106E4u);
    return fn(text_obj);
}

static const ow_textbox_text_ops ow_game_textbox_text_ops = {
    game_tb_assign, game_tb_measure
};

void __watcall ow_textbox_set_text_48c8_win32(uint8_t *record,
                                              const char *text);
#pragma aux ow_textbox_set_text_48c8_win32 "*"
void __watcall ow_textbox_set_text_48c8_win32(uint8_t *record,
                                              const char *text)
{
    ow_textbox_set_text_48c8(record, text,
                             &ow_game_textbox_text_ops);
}

void __watcall ow_textbox_get_text_48f8_win32(uint8_t *record,
                                              char *out);
#pragma aux ow_textbox_get_text_48f8_win32 "*"
void __watcall ow_textbox_get_text_48f8_win32(uint8_t *record,
                                              char *out)
{
    ow_textbox_get_text_48f8(record, out,
                             &ow_game_textbox_text_ops);
}

typedef int32_t (__watcall *ow_local_player_fn)(void);
static ow_local_player_fn ow_orig_local_player;

int32_t __watcall ow_local_player_win32(void);
#pragma aux ow_local_player_win32 "*"
int32_t __watcall ow_local_player_win32(void)
{
    int32_t ours = ow_local_player(
        (const int32_t *)va(ow_exe_base, 0x00527C44u));
    if (ow_orig_local_player != NULL)
        ow_approach_note("local_player", ours,
                         ow_orig_local_player());
    return ours;
}

void __watcall ow_listbox_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k0_win32 "*"
void __watcall ow_listbox_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 0, v0, v1, v2);
}

void __watcall ow_listbox_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k1_win32 "*"
void __watcall ow_listbox_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 1, v0, v1, v2);
}

void __watcall ow_listbox_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k2_win32 "*"
void __watcall ow_listbox_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 2, v0, v1, v2);
}

void __watcall ow_listbox_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k3_win32 "*"
void __watcall ow_listbox_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 3, v0, v1, v2);
}

void __watcall ow_listbox_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k4_win32 "*"
void __watcall ow_listbox_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 4, v0, v1, v2);
}

void __watcall ow_listbox_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k5_win32 "*"
void __watcall ow_listbox_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 5, v0, v1, v2);
}

void __watcall ow_listbox_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k6_win32 "*"
void __watcall ow_listbox_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 6, v0, v1, v2);
}

void __watcall ow_listbox_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k7_win32 "*"
void __watcall ow_listbox_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 7, v0, v1, v2);
}

void __watcall ow_listbox_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k8_win32 "*"
void __watcall ow_listbox_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 8, v0, v1, v2);
}

void __watcall ow_listbox_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listbox_colour_k9_win32 "*"
void __watcall ow_listbox_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listbox_colour(record, 9, v0, v1, v2);
}

void __watcall ow_listview_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k0_win32 "*"
void __watcall ow_listview_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 0, v0, v1, v2);
}

void __watcall ow_listview_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k1_win32 "*"
void __watcall ow_listview_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 1, v0, v1, v2);
}

void __watcall ow_listview_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k2_win32 "*"
void __watcall ow_listview_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 2, v0, v1, v2);
}

void __watcall ow_listview_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k3_win32 "*"
void __watcall ow_listview_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 3, v0, v1, v2);
}

void __watcall ow_listview_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k4_win32 "*"
void __watcall ow_listview_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 4, v0, v1, v2);
}

void __watcall ow_listview_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k5_win32 "*"
void __watcall ow_listview_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 5, v0, v1, v2);
}

void __watcall ow_listview_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k6_win32 "*"
void __watcall ow_listview_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 6, v0, v1, v2);
}

void __watcall ow_listview_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k7_win32 "*"
void __watcall ow_listview_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 7, v0, v1, v2);
}

void __watcall ow_listview_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k8_win32 "*"
void __watcall ow_listview_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 8, v0, v1, v2);
}

void __watcall ow_listview_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_listview_colour_k9_win32 "*"
void __watcall ow_listview_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_listview_colour(record, 9, v0, v1, v2);
}

void __watcall ow_listbox_quad_win32(uint8_t *record, int32_t v0,
                                     int32_t v1, int32_t v2,
                                     int32_t v3);
#pragma aux ow_listbox_quad_win32 "*"
void __watcall ow_listbox_quad_win32(uint8_t *record, int32_t v0,
                                     int32_t v1, int32_t v2,
                                     int32_t v3)
{
    ow_spt_quad_at(record, 0x14264, v0, v1, v2, v3);
}

void __watcall ow_listview_quad_win32(uint8_t *record, int32_t v0,
                                      int32_t v1, int32_t v2,
                                      int32_t v3);
#pragma aux ow_listview_quad_win32 "*"
void __watcall ow_listview_quad_win32(uint8_t *record, int32_t v0,
                                      int32_t v1, int32_t v2,
                                      int32_t v3)
{
    ow_spt_quad_at(record, 0xC4430, v0, v1, v2, v3);
}

void __watcall ow_listbox_set_gated_win32(uint8_t *record,
                                          int32_t value);
#pragma aux ow_listbox_set_gated_win32 "*"
void __watcall ow_listbox_set_gated_win32(uint8_t *record,
                                          int32_t value)
{
    ow_spt_set_gated_at(record, 0x14260, value);
}

void __watcall ow_listview_set_gated_win32(uint8_t *record,
                                           int32_t value);
#pragma aux ow_listview_set_gated_win32 "*"
void __watcall ow_listview_set_gated_win32(uint8_t *record,
                                           int32_t value)
{
    ow_spt_set_gated_at(record, 0xC442C, value);
}

void __watcall ow_listbox_store_win32(uint8_t *record,
                                      int32_t value);
#pragma aux ow_listbox_store_win32 "*"
void __watcall ow_listbox_store_win32(uint8_t *record,
                                      int32_t value)
{
    ow_spt_store_at(record, 0x14230, value);
}

void __watcall ow_listview_store_win32(uint8_t *record,
                                       int32_t value);
#pragma aux ow_listview_store_win32 "*"
void __watcall ow_listview_store_win32(uint8_t *record,
                                       int32_t value)
{
    ow_spt_store_at(record, 0xC43FC, value);
}

void __watcall ow_scrollbar_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k0_win32 "*"
void __watcall ow_scrollbar_colour_k0_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 0, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k1_win32 "*"
void __watcall ow_scrollbar_colour_k1_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 1, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k2_win32 "*"
void __watcall ow_scrollbar_colour_k2_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 2, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k3_win32 "*"
void __watcall ow_scrollbar_colour_k3_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 3, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k4_win32 "*"
void __watcall ow_scrollbar_colour_k4_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 4, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k5_win32 "*"
void __watcall ow_scrollbar_colour_k5_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 5, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k6_win32 "*"
void __watcall ow_scrollbar_colour_k6_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 6, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k7_win32 "*"
void __watcall ow_scrollbar_colour_k7_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 7, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k8_win32 "*"
void __watcall ow_scrollbar_colour_k8_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 8, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k9_win32 "*"
void __watcall ow_scrollbar_colour_k9_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 9, v0, v1, v2);
}

void __watcall ow_scrollbar_colour_k10_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2);
#pragma aux ow_scrollbar_colour_k10_win32 "*"
void __watcall ow_scrollbar_colour_k10_win32(uint8_t *record, int32_t v0,
                        int32_t v1, int32_t v2)
{
    ow_scrollbar_colour(record, 10, v0, v1, v2);
}

void __watcall ow_scrollbar_store_170_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_170_win32 "*"
void __watcall ow_scrollbar_store_170_win32(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x170, value);
}

void __watcall ow_scrollbar_store_24c_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_24c_win32 "*"
void __watcall ow_scrollbar_store_24c_win32(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x24C, value);
}

void __watcall ow_scrollbar_store_fc_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_fc_win32 "*"
void __watcall ow_scrollbar_store_fc_win32(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0xFC, value);
}

void __watcall ow_scrollbar_store_10c_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_10c_win32 "*"
void __watcall ow_scrollbar_store_10c_win32(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x10C, value);
}

void __watcall ow_scrollbar_store_27c_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_27c_win32 "*"
void __watcall ow_scrollbar_store_27c_win32(uint8_t *record, int32_t value)
{
    ow_scrollbar_set_27c(record, value);
}

void __watcall ow_scrollbar_store_174_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_store_174_win32 "*"
void __watcall ow_scrollbar_store_174_win32(uint8_t *record, int32_t value)
{
    ow_spt_store_at(record, 0x174, value);
}

void __watcall ow_scrollbar_pair_ec_win32(uint8_t *record, int32_t v0,
                        int32_t v1);
#pragma aux ow_scrollbar_pair_ec_win32 "*"
void __watcall ow_scrollbar_pair_ec_win32(uint8_t *record, int32_t v0,
                        int32_t v1)
{
    ow_spt_pair_at(record, 0xEC, v0, v1);
}

void __watcall ow_scrollbar_pair_104_win32(uint8_t *record, int32_t v0,
                        int32_t v1);
#pragma aux ow_scrollbar_pair_104_win32 "*"
void __watcall ow_scrollbar_pair_104_win32(uint8_t *record, int32_t v0,
                        int32_t v1)
{
    ow_spt_pair_at(record, 0x104, v0, v1);
}

void __watcall ow_scrollbar_pair_140_win32(uint8_t *record, int32_t v0,
                        int32_t v1);
#pragma aux ow_scrollbar_pair_140_win32 "*"
void __watcall ow_scrollbar_pair_140_win32(uint8_t *record, int32_t v0,
                        int32_t v1)
{
    ow_spt_pair_at(record, 0x140, v0, v1);
}

void __watcall ow_scrollbar_gated_238_win32(uint8_t *record, int32_t value);
#pragma aux ow_scrollbar_gated_238_win32 "*"
void __watcall ow_scrollbar_gated_238_win32(uint8_t *record, int32_t value)
{
    ow_spt_set_gated012_at(record, 0x238, value);
}

void __watcall ow_scrollbar_rects_48b19c_win32(uint8_t *record);
#pragma aux ow_scrollbar_rects_48b19c_win32 "*"
void __watcall ow_scrollbar_rects_48b19c_win32(uint8_t *record)
{
    ow_scrollbar_rects_48b19c(record);
}

typedef int32_t (OW_STD *ow_font_release_fn)(int32_t dc, int32_t object);
typedef int32_t (OW_STD *ow_font_metrics_fn)(int32_t dc, void *metrics);
typedef int32_t (OW_STD *ow_font_fill_fn)(int32_t dc, int32_t size,
                                           uint8_t *buf);

static int32_t game_font_begin(void)
{
    ow_cb_args a;
    int32_t dc = 0;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    a.edx = (int32_t)(uintptr_t)&dc;
    (void)game_tu_call_regs(0x4EFA68, &a);
    return dc;
}

static void *game_font_select(int32_t index)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = index;
    return (void *)(uintptr_t)game_tu_call_regs(0x48D85C, &a);
}

static int32_t game_font_release(int32_t first, int32_t second)
{
    ow_font_release_fn fn =
        *(ow_font_release_fn *)va(ow_exe_base, 0x0141022Cu);
    return fn(first, second);
}

static int32_t game_font_height(int32_t dc)
{
    /* 0x44A8D3..0x44A8E0 reserves 0x38 bytes for TEXTMETRICA
     * between the face buffer and HDC. Only tmHeight is consumed. */
    int32_t metrics[0x38 / sizeof(int32_t)];
    ow_font_metrics_fn fn =
        *(ow_font_metrics_fn *)va(ow_exe_base, 0x01410220u);
    return fn(dc, metrics) ? metrics[0] : 0;
}

static void game_font_fill(int32_t field2, int32_t size,
                           uint8_t *buf)
{
    ow_font_fill_fn fn =
        *(ow_font_fill_fn *)va(ow_exe_base, 0x0141021Cu);
    fn(field2, size, buf);
}

static void game_font_end(int32_t field2)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    a.edx = field2;
    (void)game_tu_call_regs(0x4EFA7C, &a);
}

static const ow_font_ops ow_game_font_ops = {
    game_font_begin, game_font_select, game_font_release,
    game_font_height, game_font_fill, game_font_end,
    game_tu_call_regs
};

void __watcall ow_listbox_refresh_win32(uint8_t *record);
#pragma aux ow_listbox_refresh_win32 "*"
void __watcall ow_listbox_refresh_win32(uint8_t *record)
{
    ow_listbox_refresh(record, &ow_game_font_ops);
}

void __watcall ow_listview_finish_win32(uint8_t *record);
#pragma aux ow_listview_finish_win32 "*"
void __watcall ow_listview_finish_win32(uint8_t *record)
{
    ow_listview_finish(record, &ow_game_font_ops);
}

int32_t __watcall ow_net_leader_4367cc_win32(int32_t player);
#pragma aux ow_net_leader_4367cc_win32 "*"
int32_t __watcall ow_net_leader_4367cc_win32(int32_t player)
{
    return ow_net_leader_4367cc(player, &ow_game_sound_ops);
}

void __watcall ow_hud_broadcast_text_win32(int32_t param);
#pragma aux ow_hud_broadcast_text_win32 "*"
void __watcall ow_hud_broadcast_text_win32(int32_t param)
{
    ow_hud_broadcast_text(
        param, (uint8_t *)va(ow_exe_base, 0x0072365Cu),
        &ow_game_sound_ops);
}

int32_t __watcall ow_listbox_add_item_win32(uint8_t *record,
                                            const char *text);
#pragma aux ow_listbox_add_item_win32 "*"
int32_t __watcall ow_listbox_add_item_win32(uint8_t *record,
                                            const char *text)
{
    return ow_listbox_add_item(record, text,
                               &ow_game_textbox_text_ops,
                               &ow_game_sound_ops);
}

void __watcall ow_game_reset_all_win32(void);
#pragma aux ow_game_reset_all_win32 "*"
void __watcall ow_game_reset_all_win32(void)
{
    ow_reset_all_globals g;
    ow_end_queue_globals q;
    static const uint32_t no_inserts = 0;
    g.zero_b5e4 = (int32_t *)va(ow_exe_base, 0x0064B5E4u);
    g.zero_b5e8 = (int32_t *)va(ow_exe_base, 0x0064B5E8u);
    g.zero_af40 = (int32_t *)va(ow_exe_base, 0x0064AF40u);
    g.zero_af3c = (int32_t *)va(ow_exe_base, 0x0064AF3Cu);
    g.handle_slot =
        (const int32_t *)va(ow_exe_base, 0x012B20F8u);
    g.string_block = (char *)va(ow_exe_base, 0x00656DB0u);
    g.word_ac34 = (uint16_t *)va(ow_exe_base, 0x0064AC34u);
    g.block_b1d8 = (int32_t *)va(ow_exe_base, 0x0064B1D8u);
    g.stat_a = (int32_t *)va(ow_exe_base, 0x00656D4Cu);
    g.stat_b = (int32_t *)va(ow_exe_base, 0x00656D6Cu);
    g.matrix_a = (int32_t *)va(ow_exe_base, 0x00656B48u);
    g.matrix_b = (int32_t *)va(ow_exe_base, 0x00656C48u);
    ow_end_queue_globals_fill(&q);
    ow_game_reset_all(&g, &ow_game_sound_ops,
                      &ow_game_string_load_ops, &q,
                      &no_inserts);
}

/* batch 104: small getters and net forwarders */
static void ow_net_fwd_fill(ow_net_fwd_globals *g)
{
    g->g_net = (const uint8_t *)va(ow_exe_base, 0x0071BED4u);
    g->net_obj = (const uint8_t *)(uintptr_t)(uint32_t)
        *(const int32_t *)va(ow_exe_base, 0x0071EAFCu);
    g->dword_71eaa0 =
        (const int32_t *)va(ow_exe_base, 0x0071EAA0u);
}

void * __watcall ow_display_obj_47adc0_win32(void);
#pragma aux ow_display_obj_47adc0_win32 "*"
void * __watcall ow_display_obj_47adc0_win32(void)
{
    return ow_display_obj_47adc0(
        (void *)va(ow_exe_base, 0x00748534u));
}

int32_t __watcall ow_global_47adc8_win32(void);
#pragma aux ow_global_47adc8_win32 "*"
int32_t __watcall ow_global_47adc8_win32(void)
{
    return ow_global_47adc8(
        (const int32_t *)va(ow_exe_base, 0x005299C4u));
}

int32_t __watcall ow_net_game_active_win32(void);
#pragma aux ow_net_game_active_win32 "*"
int32_t __watcall ow_net_game_active_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_game_active(&g);
}

int32_t __watcall ow_net_cond_455584_win32(int32_t id);
#pragma aux ow_net_cond_455584_win32 "*"
int32_t __watcall ow_net_cond_455584_win32(int32_t id)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_cond_455584(id, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_net_cond_4555a4_win32(void);
#pragma aux ow_net_cond_4555a4_win32 "*"
int32_t __watcall ow_net_cond_4555a4_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_cond_4555a4(&g);
}

int32_t __watcall ow_net_global_4555bc_win32(void);
#pragma aux ow_net_global_4555bc_win32 "*"
int32_t __watcall ow_net_global_4555bc_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_global_4555bc(&g);
}

int32_t __watcall ow_net_field48_4555c4_win32(void);
#pragma aux ow_net_field48_4555c4_win32 "*"
int32_t __watcall ow_net_field48_4555c4_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_field48_4555c4(&g);
}

int32_t __watcall ow_net_field8_4555d0_win32(void);
#pragma aux ow_net_field8_4555d0_win32 "*"
int32_t __watcall ow_net_field8_4555d0_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_field8_4555d0(&g);
}

int32_t __watcall ow_net_find98_4555dc_win32(int32_t id);
#pragma aux ow_net_find98_4555dc_win32 "*"
int32_t __watcall ow_net_find98_4555dc_win32(int32_t id)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_find98_4555dc(id, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_net_local_player_win32(void);
#pragma aux ow_net_local_player_win32 "*"
int32_t __watcall ow_net_local_player_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_local_player(&g, &ow_game_sound_ops);
}

int32_t __watcall ow_net_role_455630_win32(int32_t id);
#pragma aux ow_net_role_455630_win32 "*"
int32_t __watcall ow_net_role_455630_win32(int32_t id)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_role_455630(id, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_drive_is_cdrom_win32(int32_t letter);
#pragma aux ow_drive_is_cdrom_win32 "*"
int32_t __watcall ow_drive_is_cdrom_win32(int32_t letter)
{
    return ow_drive_is_cdrom(letter, win_drive_type);
}

int32_t __watcall ow_cd_next_cdrom_drive_win32(int32_t first);
#pragma aux ow_cd_next_cdrom_drive_win32 "*"
int32_t __watcall ow_cd_next_cdrom_drive_win32(int32_t first)
{
    return ow_cd_next_cdrom_drive(first, win_drive_type);
}

void __watcall ow_net_split_4f70e8_win32(uint8_t *obj,
                                         int32_t value);
#pragma aux ow_net_split_4f70e8_win32 "*"
void __watcall ow_net_split_4f70e8_win32(uint8_t *obj,
                                         int32_t value)
{
    ow_net_split_4f70e8(obj, value);
}

int32_t __watcall ow_net_combine_4f7100_win32(uint8_t *obj);
#pragma aux ow_net_combine_4f7100_win32 "*"
int32_t __watcall ow_net_combine_4f7100_win32(uint8_t *obj)
{
    return ow_net_combine_4f7100(obj);
}

static int32_t win_wait_single(void *handle, int32_t ms)
{
    return (int32_t)WaitForSingleObject(handle, (ow_dword)ms);
}

static int32_t win_release_mutex(void *handle)
{
    return (int32_t)ReleaseMutex(handle);
}

static const ow_net_lock_ops ow_game_net_lock_ops = {
    win_wait_single, win_release_mutex
};

int32_t __watcall ow_net_lock_4f714c_win32(uint8_t *obj);
#pragma aux ow_net_lock_4f714c_win32 "*"
int32_t __watcall ow_net_lock_4f714c_win32(uint8_t *obj)
{
    return ow_net_lock_4f714c(obj, &ow_game_net_lock_ops);
}

int32_t __watcall ow_net_unlock_4f7164_win32(uint8_t *obj);
#pragma aux ow_net_unlock_4f7164_win32 "*"
int32_t __watcall ow_net_unlock_4f7164_win32(uint8_t *obj)
{
    return ow_net_unlock_4f7164(obj, &ow_game_net_lock_ops);
}

/* batch 105: the session slot finders/setters */
uint8_t * __watcall ow_net_find_slot_4f5b44_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find_slot_4f5b44_win32 "*"
uint8_t * __watcall ow_net_find_slot_4f5b44_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find_slot_4f5b44(obj, id);
}

uint8_t * __watcall ow_net_find_slot_4f5b78_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_find_slot_4f5b78_win32 "*"
uint8_t * __watcall ow_net_find_slot_4f5b78_win32(uint8_t *obj, int32_t key)
{
    return ow_net_find_slot_4f5b78(obj, key);
}

uint8_t * __watcall ow_net_find98_4f5ba0_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_find98_4f5ba0_win32 "*"
uint8_t * __watcall ow_net_find98_4f5ba0_win32(uint8_t *obj, int32_t key)
{
    return ow_net_find98_4f5ba0(obj, key);
}

uint8_t * __watcall ow_net_find98_4f5bd4_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find98_4f5bd4_win32 "*"
uint8_t * __watcall ow_net_find98_4f5bd4_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find98_4f5bd4(obj, id);
}

uint8_t * __watcall ow_net_find18_4f5c14_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_find18_4f5c14_win32 "*"
uint8_t * __watcall ow_net_find18_4f5c14_win32(uint8_t *obj, int32_t key)
{
    return ow_net_find18_4f5c14(obj, key);
}

uint8_t * __watcall ow_net_find18_4f5c48_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find18_4f5c48_win32 "*"
uint8_t * __watcall ow_net_find18_4f5c48_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find18_4f5c48(obj, id);
}

int32_t __watcall ow_net_find0_4f5c88_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find0_4f5c88_win32 "*"
int32_t __watcall ow_net_find0_4f5c88_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find0_4f5c88(obj, id);
}

int32_t __watcall ow_net_findc_4f5cc8_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_findc_4f5cc8_win32 "*"
int32_t __watcall ow_net_findc_4f5cc8_win32(uint8_t *obj, int32_t key)
{
    return ow_net_findc_4f5cc8(obj, key);
}

int32_t __watcall ow_net_find10_4f5cfc_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find10_4f5cfc_win32 "*"
int32_t __watcall ow_net_find10_4f5cfc_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find10_4f5cfc(obj, id);
}

int32_t __watcall ow_net_find10_4f5d3c_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_find10_4f5d3c_win32 "*"
int32_t __watcall ow_net_find10_4f5d3c_win32(uint8_t *obj, int32_t key)
{
    return ow_net_find10_4f5d3c(obj, key);
}

int32_t __watcall ow_net_stride_get_4f5d70_win32(uint8_t *obj, int32_t id, int32_t sel);
#pragma aux ow_net_stride_get_4f5d70_win32 "*"
int32_t __watcall ow_net_stride_get_4f5d70_win32(uint8_t *obj, int32_t id, int32_t sel)
{
    return ow_net_stride_get_4f5d70(obj, id, sel);
}

int32_t __watcall ow_net_stride_get_4f5dec_win32(uint8_t *obj, int32_t key, int32_t sel);
#pragma aux ow_net_stride_get_4f5dec_win32 "*"
int32_t __watcall ow_net_stride_get_4f5dec_win32(uint8_t *obj, int32_t key, int32_t sel)
{
    return ow_net_stride_get_4f5dec(obj, key, sel);
}

int32_t __watcall ow_net_find8_4f5e5c_win32(uint8_t *obj, int32_t id);
#pragma aux ow_net_find8_4f5e5c_win32 "*"
int32_t __watcall ow_net_find8_4f5e5c_win32(uint8_t *obj, int32_t id)
{
    return ow_net_find8_4f5e5c(obj, id);
}

int32_t __watcall ow_net_find8_4f5e9c_win32(uint8_t *obj, int32_t key);
#pragma aux ow_net_find8_4f5e9c_win32 "*"
int32_t __watcall ow_net_find8_4f5e9c_win32(uint8_t *obj, int32_t key)
{
    return ow_net_find8_4f5e9c(obj, key);
}

int32_t __watcall ow_net_set8_4f5ed0_win32(uint8_t *obj, int32_t key, int32_t value);
#pragma aux ow_net_set8_4f5ed0_win32 "*"
int32_t __watcall ow_net_set8_4f5ed0_win32(uint8_t *obj, int32_t key, int32_t value)
{
    return ow_net_set8_4f5ed0(obj, key, value);
}

int32_t __watcall ow_net_setc_4f5f00_win32(uint8_t *obj, int32_t key, int32_t value);
#pragma aux ow_net_setc_4f5f00_win32 "*"
int32_t __watcall ow_net_setc_4f5f00_win32(uint8_t *obj, int32_t key, int32_t value)
{
    return ow_net_setc_4f5f00(obj, key, value);
}

int32_t __watcall ow_net_set10_4f5f30_win32(uint8_t *obj, int32_t id, int32_t value, int32_t flag);
#pragma aux ow_net_set10_4f5f30_win32 "*"
int32_t __watcall ow_net_set10_4f5f30_win32(uint8_t *obj, int32_t id, int32_t value, int32_t flag)
{
    return ow_net_set10_4f5f30(obj, id, value, flag);
}

int32_t __watcall ow_net_set10_4f5f8c_win32(uint8_t *obj, int32_t key, int32_t value, int32_t flag);
#pragma aux ow_net_set10_4f5f8c_win32 "*"
int32_t __watcall ow_net_set10_4f5f8c_win32(uint8_t *obj, int32_t key, int32_t value, int32_t flag)
{
    return ow_net_set10_4f5f8c(obj, key, value, flag);
}

int32_t __watcall ow_net_mod10_4f5fdc_win32(uint8_t *obj, int32_t id, int32_t value, int32_t flag);
#pragma aux ow_net_mod10_4f5fdc_win32 "*"
int32_t __watcall ow_net_mod10_4f5fdc_win32(uint8_t *obj, int32_t id, int32_t value, int32_t flag)
{
    return ow_net_mod10_4f5fdc(obj, id, value, flag);
}

int32_t __watcall ow_net_mod10_4f6040_win32(uint8_t *obj, int32_t key, int32_t value, int32_t flag);
#pragma aux ow_net_mod10_4f6040_win32 "*"
int32_t __watcall ow_net_mod10_4f6040_win32(uint8_t *obj, int32_t key, int32_t value, int32_t flag)
{
    return ow_net_mod10_4f6040(obj, key, value, flag);
}

int32_t __watcall ow_net_stride_set_4f6098_win32(uint8_t *obj, int32_t id, int32_t sel, int32_t value);
#pragma aux ow_net_stride_set_4f6098_win32 "*"
int32_t __watcall ow_net_stride_set_4f6098_win32(uint8_t *obj, int32_t id, int32_t sel, int32_t value)
{
    return ow_net_stride_set_4f6098(obj, id, sel, value);
}

int32_t __watcall ow_net_stride_set_4f610c_win32(uint8_t *obj, int32_t key, int32_t sel, int32_t value);
#pragma aux ow_net_stride_set_4f610c_win32 "*"
int32_t __watcall ow_net_stride_set_4f610c_win32(uint8_t *obj, int32_t key, int32_t sel, int32_t value)
{
    return ow_net_stride_set_4f610c(obj, key, sel, value);
}

/* batch 106: display selector, savegame name, net bits */
static char *win_lstrcpy(char *dst, const char *src)
{
    return lstrcpyA(dst, src);
}

static const ow_lstrcpy_ops ow_game_lstrcpy_ops = { win_lstrcpy };

int32_t __watcall ow_display_select_set_47add0_win32(int32_t which);
#pragma aux ow_display_select_set_47add0_win32 "*"
int32_t __watcall ow_display_select_set_47add0_win32(int32_t which)
{
    return ow_display_select_set_47add0(
        which, (int32_t *)va(ow_exe_base, 0x005299C4u),
        (int32_t)(uintptr_t)va(ow_exe_base, 0x00750544u),
        (int32_t)(uintptr_t)va(ow_exe_base, 0x00748534u));
}

int32_t __watcall ow_display_select_test_47ade8_win32(void);
#pragma aux ow_display_select_test_47ade8_win32 "*"
int32_t __watcall ow_display_select_test_47ade8_win32(void)
{
    return ow_display_select_test_47ade8(
        (const int32_t *)va(ow_exe_base, 0x005299C4u),
        (int32_t)(uintptr_t)va(ow_exe_base, 0x00748534u));
}

int32_t __watcall ow_display_select_test_ne_47adfc_win32(void);
#pragma aux ow_display_select_test_ne_47adfc_win32 "*"
int32_t __watcall ow_display_select_test_ne_47adfc_win32(void)
{
    return ow_display_select_test_ne_47adfc(
        (const int32_t *)va(ow_exe_base, 0x005299C4u),
        (int32_t)(uintptr_t)va(ow_exe_base, 0x00748534u));
}

void * __watcall ow_obj_47ae10_win32(void);
#pragma aux ow_obj_47ae10_win32 "*"
void * __watcall ow_obj_47ae10_win32(void)
{
    return ow_display_obj_47adc0(
        (void *)va(ow_exe_base, 0x00768580u));
}

void * __watcall ow_obj_47ae18_win32(void);
#pragma aux ow_obj_47ae18_win32 "*"
void * __watcall ow_obj_47ae18_win32(void)
{
    return ow_display_obj_47adc0(
        (void *)va(ow_exe_base, 0x00950A00u));
}

char * __watcall ow_savegame_name_482590_win32(char *dst);
#pragma aux ow_savegame_name_482590_win32 "*"
char * __watcall ow_savegame_name_482590_win32(char *dst)
{
    return ow_savegame_name_482590(
        dst, (const char *)va(ow_exe_base, 0x00522508u));
}

int32_t __watcall ow_net_local_id_4555f0_win32(void);
#pragma aux ow_net_local_id_4555f0_win32 "*"
int32_t __watcall ow_net_local_id_4555f0_win32(void)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_local_id_4555f0(&g);
}

char * __watcall ow_net_set_e8_4f6184_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_e8_4f6184_win32 "*"
char * __watcall ow_net_set_e8_4f6184_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_e8_4f6184(obj, src, &ow_game_lstrcpy_ops);
}

uint8_t * __watcall ow_net_e8_4f6198_win32(uint8_t *obj);
#pragma aux ow_net_e8_4f6198_win32 "*"
uint8_t * __watcall ow_net_e8_4f6198_win32(uint8_t *obj)
{
    return ow_net_e8_4f6198(obj);
}

char * __watcall ow_net_set_68_4f61a0_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_68_4f61a0_win32 "*"
char * __watcall ow_net_set_68_4f61a0_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_68_4f61a0(obj, src, &ow_game_lstrcpy_ops);
}

int32_t __watcall ow_net_start_win32(void);
#pragma aux ow_net_start_win32 "*"
int32_t __watcall ow_net_start_win32(void)
{
    ow_net_start_globals g;
    g.init_arg = (const void *)va(ow_exe_base, 0x00527E64u);
    g.g_net = (const uint8_t *)va(ow_exe_base, 0x0071BED4u);
    g.app_guid = (const void *)va(ow_exe_base, 0x00526734u);
    g.started = (int32_t *)va(ow_exe_base, 0x00527E6Cu);
    return ow_net_start(&g, &ow_game_sound_ops);
}

int32_t __watcall ow_net_notify_455288_win32(int32_t eax_in);
#pragma aux ow_net_notify_455288_win32 "*"
int32_t __watcall ow_net_notify_455288_win32(int32_t eax_in)
{
    return ow_net_notify_455288(
        eax_in, (const int32_t *)va(ow_exe_base, 0x0071EC54u),
        &ow_game_sound_ops);
}

int32_t __watcall ow_net_set_slot_4552a4_win32(int32_t value);
#pragma aux ow_net_set_slot_4552a4_win32 "*"
int32_t __watcall ow_net_set_slot_4552a4_win32(int32_t value)
{
    return ow_net_set_slot_4552a4(
        value, (int32_t *)va(ow_exe_base, 0x0071EC54u));
}

int32_t __watcall ow_net_close_455c84_win32(int32_t a, int32_t d, int32_t b);
#pragma aux ow_net_close_455c84_win32 "*"
int32_t __watcall ow_net_close_455c84_win32(int32_t a, int32_t d, int32_t b)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_close_455c84(a, d, b, &g, &ow_game_sound_ops);
}

/* batch 107: tiny utility entries */
int32_t __watcall ow_file_set_buffer_win32(int32_t buffer, int32_t size);
#pragma aux ow_file_set_buffer_win32 "*"
int32_t __watcall ow_file_set_buffer_win32(int32_t buffer, int32_t size)
{
    ow_file_buffer_globals g;
    g.buffer_slot = (int32_t *)va(ow_exe_base, 0x00FA3470u);
    g.size_slot = (int32_t *)va(ow_exe_base, 0x00FA3474u);
    return ow_file_set_buffer(buffer, size, &g);
}

int32_t __watcall ow_snd_exists_4d2ee4_win32(int32_t eax_in, int32_t id);
#pragma aux ow_snd_exists_4d2ee4_win32 "*"
int32_t __watcall ow_snd_exists_4d2ee4_win32(int32_t eax_in, int32_t id)
{
    ow_snd_exists_globals g;
    g.muted_flag = (const uint8_t *)va(ow_exe_base, 0x01285594u);
    g.sound_on = (const int32_t *)va(ow_exe_base, 0x00FA38C8u);
    g.records = (const int32_t *)va(ow_exe_base, 0x012855B8u);
    return ow_snd_exists_4d2ee4(eax_in, id, &g);
}

int32_t __watcall ow_insert_disc_4d9980_win32(int32_t eax_in);
#pragma aux ow_insert_disc_4d9980_win32 "*"
int32_t __watcall ow_insert_disc_4d9980_win32(int32_t eax_in)
{
    ow_insert_disc_globals g;
    g.armed = (const int32_t *)va(ow_exe_base, 0x012B20ECu);
    g.jmp_buf = (const void *)va(ow_exe_base, 0x012B20B8u);
    return ow_insert_disc_4d9980(eax_in, &g, &ow_game_sound_ops);
}

/* batch 108: effect constructors + time_now_us */
static void ow_nuke_globals_fill(ow_nuke_globals *g)
{
    g->scale_a = (const double *)va(ow_exe_base, 0x00524A68u);
    g->pos_scale = (const double *)va(ow_exe_base, 0x00524A70u);
    g->scale_b = (const double *)va(ow_exe_base, 0x00524A78u);
    g->scale_c = (const double *)va(ow_exe_base, 0x00524A80u);
}

uint8_t * __watcall ow_nuke_create_4e7020_win32(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0);
#pragma aux ow_nuke_create_4e7020_win32 "*"
uint8_t * __watcall ow_nuke_create_4e7020_win32(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0)
{
    ow_nuke_globals g;
    ow_nuke_globals_fill(&g);
    return ow_nuke_create_4e7020(pos, edx_in, ebx_in, ecx_in,
                                 stack0, &g, &ow_game_sound_ops);
}

uint8_t * __watcall ow_nuke_create_4e70a0_win32(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0);
#pragma aux ow_nuke_create_4e70a0_win32 "*"
uint8_t * __watcall ow_nuke_create_4e70a0_win32(const int32_t *pos, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t stack0)
{
    ow_nuke_globals g;
    ow_nuke_globals_fill(&g);
    return ow_nuke_create_4e70a0(pos, edx_in, ebx_in, ecx_in,
                                 stack0, &g, &ow_game_sound_ops);
}

uint8_t * __watcall ow_nuke_create_4e7138_win32(const int32_t *pos_a, const int32_t *pos_b, int32_t ebx_in, int32_t ecx_in, int32_t stack0, int32_t stack1, int32_t stack2);
#pragma aux ow_nuke_create_4e7138_win32 "*"
uint8_t * __watcall ow_nuke_create_4e7138_win32(const int32_t *pos_a, const int32_t *pos_b, int32_t ebx_in, int32_t ecx_in, int32_t stack0, int32_t stack1, int32_t stack2)
{
    ow_nuke_globals g;
    ow_nuke_globals_fill(&g);
    return ow_nuke_create_4e7138(pos_a, pos_b, ebx_in, ecx_in,
                                 stack0, stack1, stack2, &g,
                                 &ow_game_sound_ops);
}

typedef ow_bool (OW_STD *ow_qpc_fn)(int64_t *count);
typedef uint32_t (OW_STD *ow_time_get_time_fn)(void);

static int32_t win_query_counter(int32_t *lo, int32_t *hi)
{
    int64_t count = 0;
    /* the game's own KERNEL32 QueryPerformanceCounter import slot */
    int32_t ok = (int32_t)(*(ow_qpc_fn *)va(ow_exe_base,
                                            0x014106A8u))(&count);
    *lo = (int32_t)(uint32_t)count;
    *hi = (int32_t)(uint32_t)((uint64_t)count >> 32);
    return ok;
}

static int32_t win_time_get_time(void)
{
    /* the game's own _INMM import slot, wrapper included */
    return (int32_t)(*(ow_time_get_time_fn *)va(ow_exe_base,
                                                0x0141056Cu))();
}

static const ow_time_ops ow_game_time_ops = {
    win_query_counter, win_time_get_time
};

void __watcall ow_frame_clock_update_win32(void);
#pragma aux ow_frame_clock_update_win32 "*"
void __watcall ow_frame_clock_update_win32(void)
{
    ow_frame_clock_globals g;
    g.time.qpc_flag = (int32_t *)va(ow_exe_base, 0x00F9000Cu);
    g.time.qpc_scale = (const double *)va(ow_exe_base, 0x00F90004u);
    g.cap = (const uint32_t *)va(ow_exe_base, 0x00F90000u);
    g.baseline_us = (uint32_t *)va(ow_exe_base, 0x00F8FFF8u);
    g.sample_us = (uint32_t *)va(ow_exe_base, 0x00F8FFFCu);
    g.ticks = (uint32_t *)va(ow_exe_base, 0x0052CEC0u);
    g.scale = (uint32_t *)va(ow_exe_base, 0x0052CEC4u);
    g.previous_scale = (uint32_t *)va(ow_exe_base, 0x0052CEC8u);
    g.fps = (uint32_t *)va(ow_exe_base, 0x0052CECCu);
    g.frames_60hz = (float *)va(ow_exe_base, 0x00F8FFE8u);
    g.seconds = (float *)va(ow_exe_base, 0x00F8FFECu);
    g.frame_count = (uint32_t *)va(ow_exe_base, 0x00F8FFF0u);
    g.elapsed_us = (uint32_t *)va(ow_exe_base, 0x00F8FFF4u);
    ow_frame_clock_update(&g, &ow_game_time_ops);
}

int32_t __watcall ow_time_now_us_win32(void);
#pragma aux ow_time_now_us_win32 "*"
int32_t __watcall ow_time_now_us_win32(void)
{
    ow_time_globals g;
    g.qpc_flag = (int32_t *)va(ow_exe_base, 0x00F9000Cu);
    g.qpc_scale = (const double *)va(ow_exe_base, 0x00F90004u);
    return ow_time_now_us(&g, &ow_game_time_ops);
}

/* batch 109: COM vtable wrappers (stdcall this-first) */
typedef int32_t (OW_STD *ow_com_release_fn)(void *com);
typedef int32_t (OW_STD *ow_com_setrs_fn)(void *dev, int32_t state,
                                          int32_t value);
typedef int32_t (OW_STD *ow_com_delvp_fn)(void *dev, void *vp);
typedef int32_t (OW_STD *ow_com_getcaps_fn)(void *dd, void *c1,
                                            void *c2);

static int32_t win_com_set_render_state(void *dev, int32_t state,
                                        int32_t value)
{
    void **vt = *(void ***)dev;
    return ((ow_com_setrs_fn)vt[0x5C / 4])(dev, state, value);
}

static int32_t win_com_release(void *com)
{
    void **vt = *(void ***)com;
    return ((ow_com_release_fn)vt[8 / 4])(com);
}

/* batch 131: texture_upload COM wrappers */
static int32_t win_com_addref(void *com)
{
    void **vt = *(void ***)com;
    return ((ow_com_release_fn)vt[4 / 4])(com);
}
typedef int32_t (OW_STD *ow_com_out_fn)(void *com, void *out);
static int32_t win_dev_get_target_40(void *dev, void *out_slot)
{
    void **vt = *(void ***)dev;
    return ((ow_com_out_fn)vt[0x40 / 4])(dev, out_slot);
}
static int32_t win_surf_get_dd_90(void *surf, void *out_slot)
{
    void **vt = *(void ***)surf;
    return ((ow_com_out_fn)vt[0x90 / 4])(surf, out_slot);
}
typedef int32_t (OW_STD *ow_com_crpal_fn)(void *dd,
    int32_t flags, const void *entries, void *out_slot,
    void *outer);
static int32_t win_create_palette(void *dd, int32_t flags,
                                  const void *entries,
                                  void *out_slot)
{
    void **vt = *(void ***)dd;
    return ((ow_com_crpal_fn)vt[0x14 / 4])(dd, flags, entries,
                                           out_slot, NULL);
}
typedef int32_t (OW_STD *ow_com_setpal_fn)(void *surf,
                                           void *pal);
static int32_t win_surf_set_palette(void *surf, void *pal)
{
    void **vt = *(void ***)surf;
    return ((ow_com_setpal_fn)vt[0x7C / 4])(surf, pal);
}
typedef int32_t (OW_STD *ow_com_setck_fn)(void *surf,
    int32_t flags, const void *key);
static int32_t win_surf_set_colorkey(void *surf, int32_t flags,
                                     const void *key)
{
    void **vt = *(void ***)surf;
    return ((ow_com_setck_fn)vt[0x74 / 4])(surf, flags, key);
}
typedef int32_t (OW_STD *ow_com_gethandle_fn)(void *tex,
    void *dev, void *out);
static int32_t win_tex_get_handle_c(void *tex, void *dev,
                                    void *out)
{
    void **vt = *(void ***)tex;
    return ((ow_com_gethandle_fn)vt[0xC / 4])(tex, dev, out);
}
typedef int32_t (OW_STD *ow_com_load_fn)(void *tex, void *src);
static int32_t win_tex_load_14(void *tex, void *src)
{
    void **vt = *(void ***)tex;
    return ((ow_com_load_fn)vt[0x14 / 4])(tex, src);
}
extern int32_t __watcall ow_regs14_neutral(const void *fn,
                                           struct ow_cb_args10 *a);
static int32_t game_tu_call_regs10(uint32_t addr,
                                   struct ow_cb_args10 *a)
{
    return ow_regs14_neutral(va(ow_exe_base, addr), a);
}

static int32_t win_com_delete_viewport(void *dev, void *vp)
{
    void **vt = *(void ***)dev;
    return ((ow_com_delvp_fn)vt[0x1C / 4])(dev, vp);
}

static int32_t win_com_get_caps(void *dd, void *c1, void *c2)
{
    void **vt = *(void ***)dd;
    return ((ow_com_getcaps_fn)vt[0x2C / 4])(dd, c1, c2);
}

typedef int32_t (OW_STD *ow_com_createsurf_fn)(void *dd,
    const void *desc, void *out_slot, void *outer);
typedef int32_t (OW_STD *ow_com_createclip_fn)(void *dd,
    int32_t flags, void *out_slot, int32_t outer);
typedef int32_t (OW_STD *ow_com_sethwnd_fn)(void *clip,
    int32_t flags, void *hwnd);
typedef int32_t (OW_STD *ow_com_setclip_fn)(void *surf,
    void *clip);
typedef int32_t (OW_STD *ow_com_getclip_fn)(void *surf,
    void *out_slot);
typedef int32_t (OW_STD *ow_com_createdev_fn)(void *d3d,
    const void *guid, void *surf, void *out_slot);
typedef int32_t (OW_STD *ow_com_createvp_fn)(void *d3d,
    void *out_slot, int32_t unk);
typedef int32_t (OW_STD *ow_com_addvp_fn)(void *dev, void *vp);
typedef int32_t (OW_STD *ow_com_setvp2_fn)(void *vp,
    const void *data);
typedef int32_t (OW_STD *ow_com_setcurvp_fn)(void *dev,
    void *vp);

static int32_t win_com_create_surface(void *dd, const void *desc,
                                      void *out_slot)
{
    void **vt = *(void ***)dd;
    return ((ow_com_createsurf_fn)vt[0x18 / 4])(dd, desc,
                                                out_slot, NULL);
}

static int32_t win_com_create_clipper(void *dd, void *out_slot,
                                      int32_t outer)
{
    void **vt = *(void ***)dd;
    return ((ow_com_createclip_fn)vt[0x10 / 4])(dd, 0, out_slot,
                                                outer);
}

static int32_t win_com_clipper_set_hwnd(void *clip, void *hwnd)
{
    void **vt = *(void ***)clip;
    return ((ow_com_sethwnd_fn)vt[0x20 / 4])(clip, 0, hwnd);
}

static int32_t win_com_surface_set_clipper(void *surf, void *clip)
{
    void **vt = *(void ***)surf;
    return ((ow_com_setclip_fn)vt[0x70 / 4])(surf, clip);
}

static int32_t win_com_surface_get_clipper(void *surf,
                                           void *out_slot)
{
    void **vt = *(void ***)surf;
    return ((ow_com_getclip_fn)vt[0x3C / 4])(surf, out_slot);
}

static int32_t win_com_create_device(void *d3d, const void *guid,
                                     void *surf, void *out_slot)
{
    void **vt = *(void ***)d3d;
    return ((ow_com_createdev_fn)vt[0x20 / 4])(d3d, guid, surf,
                                               out_slot);
}

static int32_t win_com_create_viewport(void *d3d, void *out_slot)
{
    void **vt = *(void ***)d3d;
    return ((ow_com_createvp_fn)vt[0x18 / 4])(d3d, out_slot, 0);
}

static int32_t win_com_add_viewport(void *dev, void *vp)
{
    void **vt = *(void ***)dev;
    return ((ow_com_addvp_fn)vt[0x18 / 4])(dev, vp);
}

static int32_t win_com_set_viewport2(void *vp, const void *data)
{
    void **vt = *(void ***)vp;
    return ((ow_com_setvp2_fn)vt[0x44 / 4])(vp, data);
}

static int32_t win_com_set_current_viewport(void *dev, void *vp)
{
    void **vt = *(void ***)dev;
    return ((ow_com_setcurvp_fn)vt[0x34 / 4])(dev, vp);
}

typedef int32_t (OW_STD *ow_com_setcoop_fn)(void *dd,
    void *hwnd, int32_t flags);
typedef int32_t (OW_STD *ow_com_restore_fn)(void *dd);

static int32_t win_com_set_cooperative_level(void *dd, void *hwnd,
                                             int32_t flags)
{
    void **vt = *(void ***)dd;
    return ((ow_com_setcoop_fn)vt[0x50 / 4])(dd, hwnd, flags);
}

static int32_t win_com_restore_display_mode(void *dd)
{
    void **vt = *(void ***)dd;
    return ((ow_com_restore_fn)vt[0x4C / 4])(dd);
}

static int32_t win_get_window_long(void *hwnd, int32_t index)
{
    return GetWindowLongA(hwnd, index);
}

static int32_t win_set_window_long(void *hwnd, int32_t index,
                                   int32_t value)
{
    return SetWindowLongA(hwnd, index, value);
}

static int32_t win_show_cursor(int32_t show)
{
    return ShowCursor(show);
}

typedef int32_t (OW_STD *ow_com_setmode_fn)(void *dd, int32_t w,
    int32_t h, int32_t bpp, int32_t refresh, int32_t flags);
typedef int32_t (OW_STD *ow_com_getattached_fn)(void *surf,
    const void *caps, void *out_slot);
typedef int32_t (OW_STD *ow_com_getdesc_fn)(void *surf,
    void *desc);

static int32_t win_com_set_display_mode(void *dd, int32_t w,
                                        int32_t h, int32_t bpp)
{
    void **vt = *(void ***)dd;
    return ((ow_com_setmode_fn)vt[0x54 / 4])(dd, w, h, bpp, 0, 0);
}

static int32_t win_com_get_attached(void *surf, const void *caps,
                                    void *out_slot)
{
    void **vt = *(void ***)surf;
    return ((ow_com_getattached_fn)vt[0x30 / 4])(surf, caps,
                                                 out_slot);
}

static int32_t win_com_get_surface_desc(void *surf, void *desc)
{
    void **vt = *(void ***)surf;
    return ((ow_com_getdesc_fn)vt[0x38 / 4])(surf, desc);
}

static int32_t win_message_res3(int32_t which, int32_t a,
                                int32_t b, int32_t c)
{
    ow_cd_prompt_fn prompt =
        (ow_cd_prompt_fn)va(ow_exe_base, 0x005023B0u);
    return prompt(which, a, b, c);
}

typedef int32_t (OW_STD *ow_com_createmat_fn)(void *d3d,
    void *out_slot, int32_t unk);
typedef int32_t (OW_STD *ow_com_gethandle_fn)(void *mat,
    void *dev, void *out_slot);
typedef int32_t (OW_STD *ow_com_setmat_fn)(void *mat,
    const void *data);
typedef int32_t (OW_STD *ow_com_setbg_fn)(void *vp,
    int32_t handle);

static int32_t win_com_create_material(void *d3d, void *out_slot)
{
    void **vt = *(void ***)d3d;
    return ((ow_com_createmat_fn)vt[0x14 / 4])(d3d, out_slot, 0);
}

static int32_t win_com_material_get_handle(void *mat, void *dev,
                                           void *out_slot)
{
    void **vt = *(void ***)mat;
    return ((ow_com_gethandle_fn)vt[0x14 / 4])(mat, dev, out_slot);
}

static int32_t win_com_material_set(void *mat, const void *data)
{
    void **vt = *(void ***)mat;
    return ((ow_com_setmat_fn)vt[0x0C / 4])(mat, data);
}

static int32_t win_com_viewport_set_background(void *vp,
                                               int32_t handle)
{
    void **vt = *(void ***)vp;
    return ((ow_com_setbg_fn)vt[0x20 / 4])(vp, handle);
}

typedef int32_t (OW_STD *ow_com_setdesc_fn)(void *dp,
    const void *desc, int32_t flags);

static int32_t win_com_set_session_desc(void *dp,
                                        const void *desc)
{
    void **vt = *(void ***)dp;
    return ((ow_com_setdesc_fn)vt[0x7C / 4])(dp, desc, 0);
}

typedef int32_t (OW_STD *ow_com_dpopen_fn)(void *dp,
    const void *desc, int32_t flags);
typedef int32_t (OW_STD *ow_com_dpclose_fn)(void *dp);
typedef int32_t (OW_STD *ow_com_getsdesc_fn)(void *dp,
    void *buf, int32_t *size);

static int32_t win_com_dp_open(void *dp, const void *desc,
                               int32_t flags)
{
    void **vt = *(void ***)dp;
    return ((ow_com_dpopen_fn)vt[0x60 / 4])(dp, desc, flags);
}

static int32_t win_com_dp_close(void *dp)
{
    void **vt = *(void ***)dp;
    return ((ow_com_dpclose_fn)vt[0x10 / 4])(dp);
}

typedef int32_t (OW_STD *ow_com_dpcaps_fn)(void *dp, void *caps,
                                         int32_t flags);
static int32_t win_com_dp_get_caps(void *dp, void *caps, int32_t flags)
{
    void **vt = *(void ***)dp;
    return ((ow_com_dpcaps_fn)vt[0x38 / 4])(dp, caps, flags);
}

static int32_t win_com_get_session_desc(void *dp, void *buf,
                                        int32_t *size)
{
    void **vt = *(void ***)dp;
    return ((ow_com_getsdesc_fn)vt[0x58 / 4])(dp, buf, size);
}

typedef int32_t (OW_STD *ow_com_qi_fn)(void *com,
    const void *iid, void *out_slot);
typedef int32_t (OW_STD *ow_com_getdevcaps_fn)(void *dev,
    void *caps_a, void *caps_b);

static int32_t win_com_query_interface(void *com,
                                       const void *iid,
                                       void *out_slot)
{
    void **vt = *(void ***)com;
    return ((ow_com_qi_fn)vt[0])(com, iid, out_slot);
}

static int32_t win_com_get_device_caps(void *dev, void *pair)
{
    void **vt = *(void ***)dev;
    return ((ow_com_getdevcaps_fn)vt[0x0C / 4])(
        dev, pair, (uint8_t *)pair + 0xCC);
}

/* batch 127: ddraw_init Win32/DDraw seam */
static int32_t win_get_client_rect(void *hwnd, void *rect)
{
    return GetClientRect(hwnd, rect);
}
static int32_t win_client_to_screen(void *hwnd, void *point)
{
    return ClientToScreen(hwnd, point);
}
static void *win_get_dc(void *hwnd)
{
    return GetDC(hwnd);
}
static int32_t win_get_system_metrics(int32_t index)
{
    return GetSystemMetrics(index);
}
static int32_t win_get_device_caps_gdi(void *hdc, int32_t index)
{
    return GetDeviceCaps(hdc, index);
}
static int32_t win_release_dc(void *hwnd, void *hdc)
{
    return ReleaseDC(hwnd, hdc);
}

typedef int32_t (OW_STD *ow_dd_enum_fn)(void *callback,
                                        void *ctx);
typedef int32_t (OW_STD *ow_dd_create_fn)(const void *guid,
                                          void *out_slot,
                                          void *outer);
typedef int32_t (OW_STD *ow_com_enummodes_fn)(void *dd,
    int32_t flags, void *desc, void *ctx, void *callback);

static int32_t win_dd_enumerate(void *callback, void *ctx)
{
    ow_dd_enum_fn fn = (ow_dd_enum_fn)va(ow_exe_base, 0x0051D870u);
    return fn(callback, ctx);
}
static int32_t win_dd_create(const void *guid, void *out_slot,
                             void *outer)
{
    ow_dd_create_fn fn =
        (ow_dd_create_fn)va(ow_exe_base, 0x0051D86Au);
    return fn(guid, out_slot, outer);
}
static int32_t win_com_enum_modes(void *dd, int32_t flags,
                                  void *desc, void *ctx,
                                  void *callback)
{
    void **vt = *(void ***)dd;
    return ((ow_com_enummodes_fn)vt[0x20 / 4])(dd, flags, desc,
                                              ctx, callback);
}

/* batch 128: present/blit + probe seam */
typedef int32_t (OW_STD *ow_com_blt_fn)(void *dst,
    const void *dst_rect, void *src, const void *src_rect,
    int32_t flags, const void *fx);
typedef int32_t (OW_STD *ow_com_finddev_fn)(void *d3d,
    void *search, void *out_desc);

static int32_t win_com_surface_blt(void *dst,
                                   const void *dst_rect,
                                   void *src,
                                   const void *src_rect,
                                   int32_t flags, const void *fx)
{
    void **vt = *(void ***)dst;
    return ((ow_com_blt_fn)vt[0x14 / 4])(dst, dst_rect, src,
                                         src_rect, flags, fx);
}
static int32_t win_set_rect(void *rect, int32_t left, int32_t top,
                            int32_t right, int32_t bottom)
{
    return SetRect(rect, left, top, right, bottom);
}
static int32_t win_offset_rect(void *rect, int32_t dx, int32_t dy)
{
    return OffsetRect(rect, dx, dy);
}
static int32_t win_intersect_rect(void *dst, const void *a,
                                  const void *b)
{
    return IntersectRect(dst, a, b);
}
static int32_t win_get_cursor_pos(void *point)
{
    return GetCursorPos(point);
}
static int32_t win_screen_to_client(void *hwnd, void *point)
{
    return ScreenToClient(hwnd, point);
}
static int32_t win_com_find_device(void *d3d, void *search,
                                   void *out_desc)
{
    void **vt = *(void ***)d3d;
    return ((ow_com_finddev_fn)vt[0x1C / 4])(d3d, search,
                                            out_desc);
}

typedef int32_t (OW_STD *ow_flip_fn)(void *, void *, int32_t);

static int32_t win_surface_flip(void *surf, void *override, int32_t flags)
{
    void **vt = *(void ***)surf;
    return ((ow_flip_fn)vt[0x2C / 4])(surf, override, flags);
}

static int32_t win_surface_is_lost(void *surf)
{
    void **vt = *(void ***)surf;
    return ((ow_com_release_fn)vt[0x60 / 4])(surf);
}

static int32_t win_surface_restore(void *surf)
{
    void **vt = *(void ***)surf;
    return ((ow_com_release_fn)vt[0x6C / 4])(surf);
}

static const ow_d3d_ops ow_game_d3d_ops = {
    win_com_set_render_state, win_com_release,
    win_com_delete_viewport, win_com_get_caps,
    win_com_create_surface, win_com_create_clipper,
    win_com_clipper_set_hwnd, win_com_surface_set_clipper,
    win_com_surface_get_clipper, win_com_create_device,
    win_com_create_viewport, win_com_add_viewport,
    win_com_set_viewport2, win_com_set_current_viewport,
    win_com_set_cooperative_level, win_com_restore_display_mode,
    win_get_window_long, win_set_window_long, win_show_cursor,
    win_com_set_display_mode, win_com_get_attached,
    win_com_get_surface_desc, win_com_create_material,
    win_com_material_get_handle, win_com_material_set,
    win_com_viewport_set_background, win_com_set_session_desc,
    win_com_dp_open, win_com_dp_close, win_com_dp_get_caps,
    win_com_get_session_desc,
    win_com_query_interface, win_com_get_device_caps,
    game_cd_message_res, win_message_res3,
    game_tu_call_regs,
    win_get_client_rect, win_client_to_screen, win_get_dc,
    win_get_system_metrics, win_get_device_caps_gdi,
    win_release_dc, win_dd_enumerate, win_dd_create,
    win_com_enum_modes,
    win_com_surface_blt, win_set_rect, win_offset_rect,
    win_intersect_rect, win_get_cursor_pos,
    win_screen_to_client, win_com_find_device,
    win_com_addref, win_dev_get_target_40, win_surf_get_dd_90,
    win_create_palette, win_surf_set_palette,
    win_surf_set_colorkey, win_tex_get_handle_c,
    win_tex_load_14, game_tu_call_regs10,
    win_surface_is_lost, win_surface_restore, win_surface_flip
};

int32_t __watcall ow_display_release_surfaces_win32(uint8_t *obj,
                                    int32_t edx_in, int32_t esi_in);
#pragma aux ow_display_release_surfaces_win32 "*"
int32_t __watcall ow_display_release_surfaces_win32(uint8_t *obj,
                                    int32_t edx_in, int32_t esi_in)
{
    return ow_display_release_surfaces(obj, edx_in, esi_in,
            (uint32_t *)va(ow_exe_base, 0x01355BB0u), &ow_game_d3d_ops);
}

int32_t __watcall ow_display_restore_win32(uint8_t *obj, int32_t edx_in);
#pragma aux ow_display_restore_win32 "*"
int32_t __watcall ow_display_restore_win32(uint8_t *obj, int32_t edx_in)
{
    return ow_display_restore(obj, edx_in,
            (const int32_t *)va(ow_exe_base, 0x01355BB4u), &ow_game_d3d_ops);
}

int32_t __watcall ow_display_present_win32(uint8_t *obj, int32_t esi_in);
#pragma aux ow_display_present_win32 "*"
int32_t __watcall ow_display_present_win32(uint8_t *obj, int32_t esi_in)
{
    int32_t r = ow_display_present(obj, esi_in,
            (const int32_t *)va(ow_exe_base, 0x01355BB4u), &ow_game_d3d_ops);
    if (ow_p3_ren_active())
        ow_p3_ren_present();
    return r;
}

int32_t __watcall ow_display_present_frame_win32(int32_t esi_in);
#pragma aux ow_display_present_frame_win32 "*"
int32_t __watcall ow_display_present_frame_win32(int32_t esi_in)
{
    return ow_display_present_win32(
            (uint8_t *)va(ow_exe_base, 0x01353B38u), esi_in);
}

/* IDirect3DDevice2 uses the same stdcall signatures as the
 * render-state and single-argument COM adapters above. */
static int32_t win_com_set_light_state(void *dev, int32_t state,
                                       int32_t value)
{
    void **vt = *(void ***)dev;
    return ((ow_com_setrs_fn)vt[0x64 / 4])(dev, state, value);
}

static int32_t win_com_begin_scene(void *dev)
{
    void **vt = *(void ***)dev;
    return ((ow_com_release_fn)vt[0x28 / 4])(dev);
}

static int32_t win_com_end_scene(void *dev)
{
    void **vt = *(void ***)dev;
    return ((ow_com_release_fn)vt[0x2C / 4])(dev);
}

static const ow_scene_ops ow_game_scene_ops = {
    win_com_set_light_state, win_com_begin_scene, win_com_end_scene
};

int32_t __watcall ow_render_begin_scene_win32(void);
#pragma aux ow_render_begin_scene_win32 "*"
int32_t __watcall ow_render_begin_scene_win32(void)
{
    return ow_render_begin_scene(
        (const uint8_t *)va(ow_exe_base, 0x01353B38u),
        &ow_game_render_ops);
}

int32_t __watcall ow_render_end_scene_win32(void);
#pragma aux ow_render_end_scene_win32 "*"
int32_t __watcall ow_render_end_scene_win32(void)
{
    return ow_render_end_scene(
        (const uint8_t *)va(ow_exe_base, 0x01353B38u),
        &ow_game_render_ops);
}

int32_t __watcall ow_d3d_begin_scene_win32(uint8_t *obj);
#pragma aux ow_d3d_begin_scene_win32 "*"
int32_t __watcall ow_d3d_begin_scene_win32(uint8_t *obj)
{
    if (ow_p3_ren_active()) {
        p3_sync_atmo_from_globals();
        ow_p3_ren_begin_scene();
    }
    return ow_d3d_begin_scene(obj, &ow_game_scene_ops);
}

int32_t __watcall ow_d3d_end_scene_win32(uint8_t *obj);
#pragma aux ow_d3d_end_scene_win32 "*"
int32_t __watcall ow_d3d_end_scene_win32(uint8_t *obj)
{
    return ow_d3d_end_scene(obj, &ow_game_scene_ops);
}

static int32_t win_flip_gdi(void *dd)
{
    void **vt = *(void ***)dd;
    return ((ow_com_restore_fn)vt[0x28 / 4])(dd);
}

int32_t __watcall ow_transform_basis_win32(const int32_t *m);
#pragma aux ow_transform_basis_win32 "*"
int32_t __watcall ow_transform_basis_win32(const int32_t *m)
{
    return ow_transform_basis(m, (int32_t *)va(ow_exe_base, OW_GLOBAL_MAT_VA));
}

int32_t __watcall ow_transform_offset_win32(const int32_t *m);
#pragma aux ow_transform_offset_win32 "*"
int32_t __watcall ow_transform_offset_win32(const int32_t *m)
{
    return ow_transform_offset(m, (int32_t *)va(ow_exe_base, 0x00F8D304u));
}

int32_t __watcall ow_transform_transpose_win32(const int32_t *m, int32_t *out);
#pragma aux ow_transform_transpose_win32 "*"
int32_t __watcall ow_transform_transpose_win32(const int32_t *m, int32_t *out)
{
    return ow_transform_transpose(m, out);
}

int32_t __watcall ow_transform_float_basis_win32(const int32_t *m);
#pragma aux ow_transform_float_basis_win32 "*"
int32_t __watcall ow_transform_float_basis_win32(const int32_t *m)
{
    return ow_transform_float_basis(m, (float *)va(ow_exe_base, 0x00F8D310u));
}

int32_t __watcall ow_transform_float_offset_win32(const int32_t *v);
#pragma aux ow_transform_float_offset_win32 "*"
int32_t __watcall ow_transform_float_offset_win32(const int32_t *v)
{
    return ow_transform_float_offset(v, (float *)va(ow_exe_base, 0x00F8D334u));
}

int32_t __watcall ow_mesh_slot_win32(int32_t index);
#pragma aux ow_mesh_slot_win32 "*"
int32_t __watcall ow_mesh_slot_win32(int32_t index)
{
    return ow_mesh_slot(index, (const int32_t *)va(ow_exe_base, 0x012D6CC8u));
}

int32_t __watcall ow_display_flip_set_win32(int32_t value);
#pragma aux ow_display_flip_set_win32 "*"
int32_t __watcall ow_display_flip_set_win32(int32_t value)
{
    return ow_display_flip_set(value, va(ow_exe_base, 0x01353B38u));
}

int32_t __watcall ow_display_cursor_win32(int32_t value);
#pragma aux ow_display_cursor_win32 "*"
int32_t __watcall ow_display_cursor_win32(int32_t value)
{
    return ow_display_set_cursor_4ef1f0(va(ow_exe_base, 0x01353B38u),
                                        value, &ow_game_d3d_ops);
}

int32_t __watcall ow_display_change_win32(int32_t mode);
#pragma aux ow_display_change_win32 "*"
int32_t __watcall ow_display_change_win32(int32_t mode)
{
    return ow_display_change(mode, (int32_t *)va(ow_exe_base, 0x012B20B4u),
                             va(ow_exe_base, 0x01353B38u),
                             &ow_game_d3d_ops, win_flip_gdi);
}

int32_t __watcall ow_main_window_win32(void);
#pragma aux ow_main_window_win32 "*"
int32_t __watcall ow_main_window_win32(void)
{
    return ow_window_handle(va(ow_exe_base, 0x01356430u));
}

int32_t __watcall ow_frame_rate_win32(uint32_t elapsed);
#pragma aux ow_frame_rate_win32 "*"
int32_t __watcall ow_frame_rate_win32(uint32_t elapsed)
{
    return ow_frame_rate(elapsed, *(const int32_t *)va(ow_exe_base, 0x00F90000u));
}

int32_t __watcall ow_hierarchy_visible_win32(const int32_t *center, int32_t radius,
    const int32_t *offset, const int32_t *first, const int32_t *second, int32_t shift);
#pragma aux ow_hierarchy_visible_win32 "*"
int32_t __watcall ow_hierarchy_visible_win32(const int32_t *center, int32_t radius,
    const int32_t *offset, const int32_t *first, const int32_t *second, int32_t shift)
{
    return ow_hierarchy_visible(center, radius, offset, first, second, shift,
                                *(const int32_t *)va(ow_exe_base, 0x012D6A4Cu),
                                *(const int32_t *)va(ow_exe_base, 0x0052D210u));
}

int32_t __watcall ow_sound_device_state_win32(void);
#pragma aux ow_sound_device_state_win32 "*"
int32_t __watcall ow_sound_device_state_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x01285598u);
}

int32_t __watcall ow_sound_request_reset_win32(void);
#pragma aux ow_sound_request_reset_win32 "*"
int32_t __watcall ow_sound_request_reset_win32(void)
{
    return ow_sound_request_reset(va(ow_exe_base, 0x00FA265Cu));
}

int32_t __watcall ow_sound_channel_state_win32(int32_t eax, int32_t index);
#pragma aux ow_sound_channel_state_win32 "*"
int32_t __watcall ow_sound_channel_state_win32(int32_t eax, int32_t index)
{
    return ow_sound_channel_state(eax, index,
        *va(ow_exe_base, 0x01285594u),
        *(const int32_t *)va(ow_exe_base, 0x00FA38C8u),
        va(ow_exe_base, 0x00FA3728u));
}

int32_t __watcall ow_clip_plane_win32(const uint8_t *src, uint8_t *dst,
                                       int32_t a, int32_t b, int32_t op);
#pragma aux ow_clip_plane_win32 "*"
int32_t __watcall ow_clip_plane_win32(const uint8_t *src, uint8_t *dst,
                                       int32_t a, int32_t b, int32_t op)
{
    return ow_clip_plane(src, dst, a, b, op,
                         (uint8_t *)va(ow_exe_base, 0x01291D20u),
                         (const float *)va(ow_exe_base, 0x0052D1D8u));
}

int32_t __watcall ow_display_flip_gdi_win32(void);
#pragma aux ow_display_flip_gdi_win32 "*"
int32_t __watcall ow_display_flip_gdi_win32(void)
{
    return ow_display_flip_gdi(va(ow_exe_base, 0x01353B38u), win_flip_gdi);
}

int32_t __watcall ow_display_width_win32(void);
#pragma aux ow_display_width_win32 "*"
int32_t __watcall ow_display_width_win32(void)
{
    return ow_display_width(va(ow_exe_base, 0x01353B38u));
}

int32_t __watcall ow_display_height_win32(void);
#pragma aux ow_display_height_win32 "*"
int32_t __watcall ow_display_height_win32(void)
{
    return ow_display_height(va(ow_exe_base, 0x01353B38u));
}

int32_t __watcall ow_sw_tiles_begin_win32(void);
#pragma aux ow_sw_tiles_begin_win32 "*"
int32_t __watcall ow_sw_tiles_begin_win32(void)
{
    return ow_sw_tiles_begin(va(ow_exe_base, 0x013A5470u),
                             va(ow_exe_base, 0x013A6DC8u));
}

int32_t __watcall ow_sw_tiles_init_win32(void);
#pragma aux ow_sw_tiles_init_win32 "*"
int32_t __watcall ow_sw_tiles_init_win32(void)
{
    return ow_sw_tiles_init(va(ow_exe_base, 0x013A6DC8u));
}

int32_t __watcall ow_sw_view_setup_win32(uint32_t index, int32_t width,
    int32_t height, int32_t left, int32_t right, int32_t top, int32_t bottom);
#pragma aux ow_sw_view_setup_win32 "*"
int32_t __watcall ow_sw_view_setup_win32(uint32_t index, int32_t width,
    int32_t height, int32_t left, int32_t right, int32_t top, int32_t bottom)
{
    return ow_sw_view_setup(va(ow_exe_base, 0x013A21C0u), index,
                            width, height, left, right, top, bottom);
}

int32_t __watcall ow_sw_view_select_win32(uint32_t index);
#pragma aux ow_sw_view_select_win32 "*"
int32_t __watcall ow_sw_view_select_win32(uint32_t index)
{
    return ow_sw_view_select(index,
                             (uint32_t)(uintptr_t)va(ow_exe_base, 0x013A21C0u),
                             (uint32_t *)va(ow_exe_base, 0x013FAF58u),
                             (uint32_t *)va(ow_exe_base, 0x013FAE2Cu));
}

int32_t __watcall ow_sw_tiles_pitch_win32(int32_t pitch);
#pragma aux ow_sw_tiles_pitch_win32 "*"
int32_t __watcall ow_sw_tiles_pitch_win32(int32_t pitch)
{
    return ow_sw_tiles_pitch(pitch, va(ow_exe_base, 0x013A6DC8u),
                             va(ow_exe_base, 0x013FADE8u));
}

int32_t __watcall ow_sw_target_set_win32(int32_t target);
#pragma aux ow_sw_target_set_win32 "*"
int32_t __watcall ow_sw_target_set_win32(int32_t target)
{
    return ow_sw_target_set(target, (int32_t *)va(ow_exe_base, 0x01329B14u));
}

int32_t __watcall ow_sw_begin_scene_win32(void);
#pragma aux ow_sw_begin_scene_win32 "*"
int32_t __watcall ow_sw_begin_scene_win32(void)
{
    return ow_sw_begin_scene(
        (uint16_t *)va(ow_exe_base, 0x013FAF6Cu),
        (uint32_t *)va(ow_exe_base, 0x0052D404u),
        &ow_game_render_ops);
}

int32_t __watcall ow_texture_upload_507c34_win32(uint8_t *dest,
    int32_t index, const float *scale_bx, const float *scale_cx);
#pragma aux ow_texture_upload_507c34_win32 "*"
int32_t __watcall ow_texture_upload_507c34_win32(uint8_t *dest,
    int32_t index, const float *scale_bx, const float *scale_cx)
{
    ow_tex_upload_globals g;
    int32_t r;
    g.textures = (uint8_t *)va(ow_exe_base, 0x012888F8u);
    g.display = (uint8_t *)va(ow_exe_base, 0x01353B38u);
    g.surf_iid = (const void *)va(ow_exe_base, 0x005265E4u);
    g.tex_iid = (const void *)va(ow_exe_base, 0x005266C4u);
    g.desc_template = (const void *)va(ow_exe_base, 0x013FB2B8u);
    r = ow_texture_upload_507c34(dest, index, scale_bx,
                                 scale_cx, &g,
                                 &ow_game_d3d_ops);
    if (ow_p3_ren_active())
        ow_p3_ren_mirror_slot((const ow_texture *)g.textures, index);
    return r;
}

static const uint8_t *current_node(void)
{
    return *(const uint8_t **)va(ow_exe_base, 0x00F90018u);
}

static void packet_globals(ow_packet_globals *g)
{
    g->state = (uint8_t *)va(ow_exe_base, 0x01291D20u);
    g->pool = (uint8_t *)va(ow_exe_base, 0x01291910u);
    g->ping = *(const uint8_t **)va(ow_exe_base, 0x0052D1B4u);
    g->flags = (const uint32_t *)va(ow_exe_base, 0x013FAE24u);
    g->lights = (const uint8_t *)va(ow_exe_base, 0x01329050u);
    g->view = (const float *)va(ow_exe_base, 0x00F8D310u);
    g->textures = (const uint8_t *)va(ow_exe_base, 0x012888F8u);
    g->bucket_owner = *(uint8_t **)va(ow_exe_base, 0x01355BC0u);
    g->device = *(int32_t *)va(ow_exe_base, 0x01355BB4u);
    g->blend = *(int32_t *)va(ow_exe_base, 0x01355BA8u);
    g->pixel_layout = *va(ow_exe_base, 0x01353045u);
}

int32_t __watcall ow_current_node_win32(void);
#pragma aux ow_current_node_win32 "*"
int32_t __watcall ow_current_node_win32(void)
{
    return (int32_t)(uintptr_t)current_node();
}

void __watcall ow_polygon_gradients_win32(void);
#pragma aux ow_polygon_gradients_win32 "*"
void __watcall ow_polygon_gradients_win32(void)
{
    ow_packet_globals g;
    packet_globals(&g);
    ow_polygon_gradients(&g);
}

int32_t __watcall ow_packet_software_win32(uint8_t *ctx);
#pragma aux ow_packet_software_win32 "*"
int32_t __watcall ow_packet_software_win32(uint8_t *ctx)
{
    ow_packet_globals g;
    packet_globals(&g);
    return ow_packet_software(ctx, &g);
}

int32_t __watcall ow_project_corner_win32(int32_t index);
#pragma aux ow_project_corner_win32 "*"
int32_t __watcall ow_project_corner_win32(int32_t index)
{
    return ow_project_corner(index, va(ow_exe_base, 0x01291D20u),
                             current_node(),
                             (const float *)va(ow_exe_base, 0x00F8D310u));
}

int32_t __watcall ow_packet_d3d_win32(uint8_t *ctx);
#pragma aux ow_packet_d3d_win32 "*"
int32_t __watcall ow_packet_d3d_win32(uint8_t *ctx)
{
    ow_packet_globals g;
    packet_globals(&g);
    return ow_packet_d3d(ctx, &g);
}

int32_t __watcall ow_rgb_to_pixel16_win32(uint32_t rgb);
#pragma aux ow_rgb_to_pixel16_win32 "*"
int32_t __watcall ow_rgb_to_pixel16_win32(uint32_t rgb)
{
    return (int32_t)ow_rgb_to_pixel16(rgb, *va(ow_exe_base, 0x01353045u));
}

int32_t __watcall ow_sprite_point_win32(void);
#pragma aux ow_sprite_point_win32 "*"
int32_t __watcall ow_sprite_point_win32(void)
{
    return ow_sprite_point(va(ow_exe_base, 0x01291D20u),
                           (uint32_t *)va(ow_exe_base, 0x013FAE24u));
}

int32_t __watcall ow_sprite_segment_win32(void);
#pragma aux ow_sprite_segment_win32 "*"
int32_t __watcall ow_sprite_segment_win32(void)
{
    return ow_sprite_segment(va(ow_exe_base, 0x01291D20u),
                             va(ow_exe_base, 0x01291910u),
                             (uint32_t *)va(ow_exe_base, 0x013FAE24u));
}

int32_t __watcall ow_uv_pair_win32(void);
#pragma aux ow_uv_pair_win32 "*"
int32_t __watcall ow_uv_pair_win32(void)
{
    return ow_uv_pair(va(ow_exe_base, 0x01291D20u),
                      (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA));
}

int32_t __watcall ow_uv_waves_win32(int32_t incoming);
#pragma aux ow_uv_waves_win32 "*"
int32_t __watcall ow_uv_waves_win32(int32_t incoming)
{
    return ow_uv_waves(va(ow_exe_base, 0x01291D20u),
                       (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA),
                       incoming);
}

/* batch 132: light_accumulate */
void __watcall ow_light_accumulate_win32(void);
#pragma aux ow_light_accumulate_win32 "*"
void __watcall ow_light_accumulate_win32(void)
{
    ow_light_globals g;
    g.lights = (const uint8_t *)va(ow_exe_base, 0x01329050u);
    g.sin_table = (const int32_t *)va(ow_exe_base,
                                      OW_SIN_TABLE_VA);
    g.acc0 = (float *)va(ow_exe_base, 0x01291DC4u);
    g.acc1 = (float *)va(ow_exe_base, 0x01291DC8u);
    g.acc2 = (float *)va(ow_exe_base, 0x01291DD0u);
    g.chosen = (int32_t *)va(ow_exe_base, 0x01291D2Cu);
    g.render_flags = (int32_t *)va(ow_exe_base, 0x013FAE24u);
    g.mode_dcc = (const int32_t *)va(ow_exe_base, 0x01291DCCu);
    g.poly_78 = (const int32_t *)va(ow_exe_base, 0x01291D78u);
    g.obj_88 = (const uint8_t *const *)va(ow_exe_base,
                                          0x01291D88u);
    g.normals = *(const uint8_t *const *)va(ow_exe_base,
                                            0x01291D24u);
    g.off_5c = (const int32_t *)va(ow_exe_base, 0x01291D5Cu);
    g.off_60 = (const int32_t *)va(ow_exe_base, 0x01291D60u);
    g.f_918 = (const float *)va(ow_exe_base, 0x01291918u);
    g.f_94c = (const float *)va(ow_exe_base, 0x0129194Cu);
    g.f_980 = (const float *)va(ow_exe_base, 0x01291980u);
    g.f_d80 = (const float *)va(ow_exe_base, 0x01291D80u);
    g.cursor = (const int16_t **)va(ow_exe_base, 0x01291DC0u);
    g.normals2 = *(const uint8_t *const *)va(ow_exe_base,
                                             0x01291D9Cu);
    g.vlist = *(const uint8_t *const *)va(ow_exe_base,
                                          0x0052D1B4u);
    g.f_const_a8 = (const float *)va(ow_exe_base, 0x005248A8u);
    g.d_const_a0 = (const double *)va(ow_exe_base, 0x005248A0u);
    ow_light_accumulate(&g);
}

/* batch 133: net_probe_providers */
static int32_t win_dp_close_10(void *com)
{
    void **vt = *(void ***)com;
    return ((ow_com_release_fn)vt[0x10 / 4])(com);
}
static const ow_net_probe_ops ow_game_net_probe_ops = {
    win_dp_close_10, win_com_release, game_tu_call_regs
};
void __watcall ow_net_probe_providers_win32(uint8_t *obj);
#pragma aux ow_net_probe_providers_win32 "*"
void __watcall ow_net_probe_providers_win32(uint8_t *obj)
{
    ow_net_probe_providers(obj, &ow_game_net_probe_ops);
}

/* batch 134: motion_read_bvh */
static const ow_bvh_ops ow_game_bvh_ops = { game_tu_call_regs };
void __watcall ow_motion_read_bvh_win32(const char *name);
#pragma aux ow_motion_read_bvh_win32 "*"
void __watcall ow_motion_read_bvh_win32(const char *name)
{
    ow_bvh_globals g;
    g.ext_bvh = (const char *)va(ow_exe_base, 0x00520698u);
    g.tok_frames = (const char *)va(ow_exe_base, 0x0052069Du);
    g.tok_time = (const char *)va(ow_exe_base, 0x005206A5u);
    g.tok_channels = (const char *)va(ow_exe_base, 0x005206ABu);
    g.ext_prn = (const char *)va(ow_exe_base, 0x005206B4u);
    g.mode_wb = (const char *)va(ow_exe_base, 0x005206B9u);
    g.stand_names[0] = (const char *)va(ow_exe_base, 0x005206BCu);
    g.stand_names[1] = (const char *)va(ow_exe_base, 0x005206D7u);
    g.stand_names[2] = (const char *)va(ow_exe_base, 0x005206F2u);
    g.stand_names[3] = (const char *)va(ow_exe_base, 0x0052070Du);
    g.open_mode = (const int32_t *)va(ow_exe_base, 0x005271F4u);
    g.k_794 = (const double *)va(ow_exe_base, 0x00520794u);
    g.k_79c = (const double *)va(ow_exe_base, 0x0052079Cu);
    g.k_7a4 = (const double *)va(ow_exe_base, 0x005207A4u);
    g.k_7ac = (const double *)va(ow_exe_base, 0x005207ACu);
    g.k_7b4 = (const double *)va(ow_exe_base, 0x005207B4u);
    ow_motion_read_bvh(name, &g, &ow_game_bvh_ops);
}

int32_t __watcall ow_d3d_set_texture_filter_win32(uint8_t *obj, int32_t value);
#pragma aux ow_d3d_set_texture_filter_win32 "*"
int32_t __watcall ow_d3d_set_texture_filter_win32(uint8_t *obj, int32_t value)
{
    return ow_d3d_set_texture_filter(
        obj, value, (int32_t *)va(ow_exe_base, 0x01355B34u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_release_device_win32(uint8_t *obj);
#pragma aux ow_d3d_release_device_win32 "*"
int32_t __watcall ow_d3d_release_device_win32(uint8_t *obj)
{
    return ow_d3d_release_device(obj, &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_create_device_win32(uint8_t *obj);
#pragma aux ow_d3d_create_device_win32 "*"
int32_t __watcall ow_d3d_create_device_win32(uint8_t *obj)
{
    ow_d3d_create_globals g;
    g.helper_arg = (const void *)va(ow_exe_base, 0x01355958u);
    return ow_d3d_create_device(obj, &g, &ow_game_d3d_ops);
}

int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in);
#pragma aux ow_display_set_mode_win32 "*"
int32_t __watcall ow_display_set_mode_win32(uint8_t *obj, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)
{
    ow_set_mode_globals g;
    ow_d3d_create_globals cg;
    if (ow_trace_enabled())
        ow_trace_prepare_display_mode((uint8_t *)ow_exe_base, obj);
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = (int32_t)(uintptr_t)obj;
        a.edx = edx_in;
        a.ebx = ebx_in;
        a.ecx = ecx_in;
        return ow_regs9_neutral(ow_trace_orig_display_set_mode(), &a);
    }
    cg.helper_arg = (const void *)va(ow_exe_base, 0x01355958u);
    g.mode_count = (const int32_t *)va(ow_exe_base, 0x01353BD8u);
    g.mode_table = (const int32_t *)va(ow_exe_base, 0x01353BDCu);
    g.d3d_flag = (const int32_t *)va(ow_exe_base, 0x01355BB4u);
    g.coop_cache = (int32_t *)va(ow_exe_base, 0x0052D2C8u);
    g.disc_armed = (const int32_t *)va(ow_exe_base, 0x012B20ECu);
    g.disc_jmp = (const void *)va(ow_exe_base, 0x012B20B8u);
    g.create_g = &cg;
    g.surf_counter = (int32_t *)va(ow_exe_base, 0x01355BB0u);
    return ow_display_set_mode(obj, edx_in, ebx_in, ecx_in, &g,
                               &ow_game_d3d_ops);
}

static void ow_display_globals_fill(ow_display_globals *g)
{
    g->d3d_flag = (const int32_t *)va(ow_exe_base, 0x01355BB4u);
    g->coop_cache = (int32_t *)va(ow_exe_base, 0x0052D2C8u);
    g->surf_counter = (int32_t *)va(ow_exe_base, 0x01355BB0u);
    g->flag_1354028 = (const int32_t *)va(ow_exe_base, 0x01354028u);
    g->flag_1355ba4 = (const int32_t *)va(ow_exe_base, 0x01355BA4u);
    g->flag_1354020 = (const int32_t *)va(ow_exe_base, 0x01354020u);
    g->disc_armed = (const int32_t *)va(ow_exe_base, 0x012B20ECu);
    g->disc_jmp = (const void *)va(ow_exe_base, 0x012B20B8u);
}

int32_t __watcall ow_display_create_flip_chain_win32(uint8_t *obj);
#pragma aux ow_display_create_flip_chain_win32 "*"
int32_t __watcall ow_display_create_flip_chain_win32(uint8_t *obj)
{
    ow_display_globals g;
    ow_display_globals_fill(&g);
    return ow_display_create_flip_chain(obj, &g, &ow_game_d3d_ops);
}

int32_t __watcall ow_display_set_fullscreen_win32(uint8_t *obj);
#pragma aux ow_display_set_fullscreen_win32 "*"
int32_t __watcall ow_display_set_fullscreen_win32(uint8_t *obj)
{
    ow_display_globals g;
    ow_display_globals_fill(&g);
    return ow_display_set_fullscreen(obj, &g, &ow_game_d3d_ops);
}

int32_t __watcall ow_display_set_windowed_4ef210_win32(uint8_t *obj);
#pragma aux ow_display_set_windowed_4ef210_win32 "*"
int32_t __watcall ow_display_set_windowed_4ef210_win32(uint8_t *obj)
{
    ow_display_globals g;
    ow_display_globals_fill(&g);
    return ow_display_set_windowed_4ef210(obj, &g,
                                          &ow_game_d3d_ops);
}

int32_t __watcall ow_display_surface_pair_4ef2b8_win32(uint8_t *obj);
#pragma aux ow_display_surface_pair_4ef2b8_win32 "*"
int32_t __watcall ow_display_surface_pair_4ef2b8_win32(uint8_t *obj)
{
    ow_display_globals g;
    ow_display_globals_fill(&g);
    return ow_display_surface_pair_4ef2b8(obj, &g,
                                          &ow_game_d3d_ops);
}

int32_t __watcall ow_display_set_cursor_4ef1f0_win32(uint8_t *obj, int32_t value);
#pragma aux ow_display_set_cursor_4ef1f0_win32 "*"
int32_t __watcall ow_display_set_cursor_4ef1f0_win32(uint8_t *obj, int32_t value)
{
    return ow_display_set_cursor_4ef1f0(obj, value,
                                        &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_viewport_setup_win32(uint8_t *obj);
#pragma aux ow_d3d_viewport_setup_win32 "*"
int32_t __watcall ow_d3d_viewport_setup_win32(uint8_t *obj)
{
    return ow_d3d_viewport_setup(
        obj, (const double *)va(ow_exe_base, 0x00524BE1u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_set_background_colour_4f11a0_win32(uint8_t *obj, int32_t red, int32_t green, int32_t blue);
#pragma aux ow_d3d_set_background_colour_4f11a0_win32 "*"
int32_t __watcall ow_d3d_set_background_colour_4f11a0_win32(uint8_t *obj, int32_t red, int32_t green, int32_t blue)
{
    return ow_d3d_set_background_colour_4f11a0(
        obj, red, green, blue,
        (const double *)va(ow_exe_base, 0x00524BE1u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_query_win32(uint8_t *obj);
#pragma aux ow_d3d_query_win32 "*"
int32_t __watcall ow_d3d_query_win32(uint8_t *obj)
{
    return ow_d3d_query(
        obj, (uint8_t *)va(ow_exe_base, 0x01355B30u),
        (const void *)va(ow_exe_base, 0x00526644u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_release_all_4f06ac_win32(uint8_t *obj);
#pragma aux ow_d3d_release_all_4f06ac_win32 "*"
int32_t __watcall ow_d3d_release_all_4f06ac_win32(uint8_t *obj)
{
    return ow_d3d_release_all_4f06ac(obj, &ow_game_d3d_ops);
}

int32_t __watcall ow_d3d_get_device_caps_4f06ec_win32(uint8_t *obj, uint8_t *dest);
#pragma aux ow_d3d_get_device_caps_4f06ec_win32 "*"
int32_t __watcall ow_d3d_get_device_caps_4f06ec_win32(uint8_t *obj, uint8_t *dest)
{
    return ow_d3d_get_device_caps_4f06ec(
        obj, dest, (uint8_t *)va(ow_exe_base, 0x01355B30u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_net_session_update_win32(uint8_t *obj);
#pragma aux ow_net_session_update_win32 "*"
int32_t __watcall ow_net_session_update_win32(uint8_t *obj)
{
    return ow_net_session_update(obj, &ow_game_d3d_ops);
}

char * __watcall ow_net_set_str_f4_4f7088_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_str_f4_4f7088_win32 "*"
char * __watcall ow_net_set_str_f4_4f7088_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_str_f4_4f7088(obj, src, &ow_game_lstrcpy_ops);
}

uint8_t * __watcall ow_net_str_f4_4f709c_win32(uint8_t *obj);
#pragma aux ow_net_str_f4_4f709c_win32 "*"
uint8_t * __watcall ow_net_str_f4_4f709c_win32(uint8_t *obj)
{
    return ow_net_str_f4_4f709c(obj);
}

char * __watcall ow_net_set_str_174_4f70a4_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_str_174_4f70a4_win32 "*"
char * __watcall ow_net_set_str_174_4f70a4_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_str_174_4f70a4(obj, src,
                                     &ow_game_lstrcpy_ops);
}

uint8_t * __watcall ow_net_str_174_4f70b8_win32(uint8_t *obj);
#pragma aux ow_net_str_174_4f70b8_win32 "*"
uint8_t * __watcall ow_net_str_174_4f70b8_win32(uint8_t *obj)
{
    return ow_net_str_174_4f70b8(obj);
}

static void p3_attach_dp3_if_active(uint8_t *obj, int set_net_active)
{
    if (ow_p3_net_active() && obj != NULL && *(int32_t *)(obj + 0x2BC4) == 0) {
        void *dp3 = ow_p3_net_get_dp3();
        if (dp3 != NULL) {
            *(int32_t *)(obj + 0x2BC4) = (int32_t)(uintptr_t)dp3;
        }
    }
    if (set_net_active && ow_p3_net_active() && obj != NULL &&
        *(int32_t *)(obj + 0x2BC4) != 0) {
        *(int32_t *)(obj + 0x14) = 1;
    }
}

/* batch 116: net host/join + player helpers */
int32_t __watcall ow_net_host_win32(uint8_t *obj);
#pragma aux ow_net_host_win32 "*"
int32_t __watcall ow_net_host_win32(uint8_t *obj)
{
    p3_attach_dp3_if_active(obj, 1);
    return ow_net_host(
        obj, (const char *)va(ow_exe_base, 0x00524A12u),
        &ow_game_lstrcpy_ops, &ow_game_d3d_ops);
}

int32_t __watcall ow_net_join_win32(uint8_t *obj, const uint8_t *src_desc);
#pragma aux ow_net_join_win32 "*"
int32_t __watcall ow_net_join_win32(uint8_t *obj, const uint8_t *src_desc)
{
    p3_attach_dp3_if_active(obj, 1);
    return ow_net_join(obj, src_desc, &ow_game_lstrcpy_ops,
                       &ow_game_d3d_ops);
}

int32_t __watcall ow_net_host_4dacec_win32(uint8_t *obj, int32_t f18, int32_t f1c, int32_t f20, int32_t f24);
#pragma aux ow_net_host_4dacec_win32 "*"
int32_t __watcall ow_net_host_4dacec_win32(uint8_t *obj, int32_t f18, int32_t f1c, int32_t f20, int32_t f24)
{
    p3_attach_dp3_if_active(obj, 1);
    return ow_net_host_4dacec(
        obj, f18, f1c, f20, f24,
        (const char *)va(ow_exe_base, 0x00524A13u),
        (const char *)va(ow_exe_base, 0x00524A14u),
        &ow_game_lstrcpy_ops, &ow_game_d3d_ops);
}

int32_t __watcall ow_player_take_hit_win32(uint8_t *unit, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t *view);
#pragma aux ow_player_take_hit_win32 "*"
int32_t __watcall ow_player_take_hit_win32(uint8_t *unit, int32_t edx_in, int32_t ebx_in, int32_t ecx_in, int32_t *view)
{
    ow_hit_globals g;
    ow_particle_globals pg;
    pg.pool = (uint8_t *)va(ow_exe_base, 0x006488F8u);
    pg.kinds = (const uint8_t *)va(ow_exe_base, 0x00649BB8u);
    g.scale = (const double *)va(ow_exe_base, 0x0052208Cu);
    g.atan2_table = (const int16_t *)va(ow_exe_base, 0x0052D7A4u);
    g.particles = &pg;
    g.g_fa265c = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g.g_fa2684 = (int32_t *)va(ow_exe_base, 0x00FA2684u);
    g.g_fa2730 = (uint8_t *)va(ow_exe_base, 0x00FA2730u);
    g.g_748510 = (int32_t *)va(ow_exe_base, 0x00748510u);
    return ow_player_take_hit(unit, edx_in, ebx_in, ecx_in, view,
                            &g, &ow_game_sound_ops);
}

int32_t __watcall ow_net_init_win32(uint8_t *obj, int32_t guid_ptr);
#pragma aux ow_net_init_win32 "*"
int32_t __watcall ow_net_init_win32(uint8_t *obj, int32_t guid_ptr)
{
    ow_net_init_globals g;
    int32_t r;
    g.name = (const char *)va(ow_exe_base, 0x00524A10u);
    g.tables = (int32_t *)va(ow_exe_base, 0x012B210Cu);
    r = ow_net_init(obj, guid_ptr, &g, &ow_game_lstrcpy_ops,
                    &ow_game_d3d_ops);
    p3_attach_dp3_if_active(obj, 0);
    return r;
}

int32_t __watcall ow_net_shutdown_4d9e08_win32(uint8_t *obj);
#pragma aux ow_net_shutdown_4d9e08_win32 "*"
int32_t __watcall ow_net_shutdown_4d9e08_win32(uint8_t *obj)
{
    return ow_net_shutdown_4d9e08(obj, &ow_game_d3d_ops);
}

char * __watcall ow_net_set_name_4d9f08_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_name_4d9f08_win32 "*"
char * __watcall ow_net_set_name_4d9f08_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_name_4d9f08(obj, src,
                                  &ow_game_lstrcpy_ops);
}

uint8_t * __watcall ow_net_name_4d9f1c_win32(uint8_t *obj);
#pragma aux ow_net_name_4d9f1c_win32 "*"
uint8_t * __watcall ow_net_name_4d9f1c_win32(uint8_t *obj)
{
    return ow_net_name_4d9f1c(obj);
}

/* batch 120: rand seed pointer + spawns */
typedef void *(__watcall *ow_thread_base_fn)(void);

uint32_t * __watcall ow_rand_seed_ptr_win32(void);
#pragma aux ow_rand_seed_ptr_win32 "*"
uint32_t * __watcall ow_rand_seed_ptr_win32(void)
{
    void *base = (*(ow_thread_base_fn *)va(ow_exe_base,
                                            0x0052DBACu))();
    return ow_rand_seed_ptr(base);
}

uint8_t * __watcall ow_particle_spawn_win32(const int32_t *pos, int32_t size, int32_t kind);
#pragma aux ow_particle_spawn_win32 "*"
uint8_t * __watcall ow_particle_spawn_win32(const int32_t *pos, int32_t size, int32_t kind)
{
    ow_particle_globals g;
    g.pool = (uint8_t *)va(ow_exe_base, 0x006488F8u);
    g.kinds = (const uint8_t *)va(ow_exe_base, 0x00649BB8u);
    return ow_particle_spawn(pos, size, kind, &g);
}

int32_t __watcall ow_comet_spawn_win32(void);
#pragma aux ow_comet_spawn_win32 "*"
int32_t __watcall ow_comet_spawn_win32(void)
{
    return ow_comet_spawn(
        (const int32_t *)va(ow_exe_base, 0x00A045A4u),
        &ow_game_sound_ops);
}

/* batch 122: mission_load_assets + present check + strnicmp */
void __watcall ow_mission_load_assets_win32(uint8_t *world);
#pragma aux ow_mission_load_assets_win32 "*"
void __watcall ow_mission_load_assets_win32(uint8_t *world)
{
    ow_load_assets_globals g;
    ow_net_fwd_globals net;
    g.table_ma = (const char *const *)va(ow_exe_base, 0x00529D60u);
    g.table_mj = (const char *const *)va(ow_exe_base, 0x00529D88u);
    g.table_md = (const char *const *)va(ow_exe_base, 0x00529DB0u);
    g.setup_records = (uint8_t *)va(ow_exe_base, 0x00A04630u);
    g.setup_count = (const int32_t *)va(ow_exe_base, 0x00A0462Cu);
    g.clear_class = (const uint8_t *)va(ow_exe_base, 0x00A045C4u);
    ow_net_fwd_fill(&net);
    ow_mission_load_assets(world, &g, &net);
}

typedef int32_t (__stdcall *ow_tick_fn)(void);

static int32_t game_load_text_tick(void)
{
    ow_tick_fn fn =
        *(ow_tick_fn *)va(ow_exe_base, 0x0141056Cu);
    return fn != NULL ? fn() : 0;
}

static const ow_mission_run_ops ow_game_run_ops = {
    game_tu_call_regs, game_sl_call_eax_stack6,
    game_load_text_tick
};

int32_t __watcall ow_mission_run_win32(void);
#pragma aux ow_mission_run_win32 "*"
int32_t __watcall ow_mission_run_win32(void)
{
    static const uint32_t snd_va[18] = {
        0x0052227Du, 0x00522298u, 0x005222B8u, 0x005222D4u,
        0x005222F4u, 0x00522311u, 0x00522330u, 0x0052234Bu,
        0x00522369u, 0x00522385u, 0x005223A2u, 0x005223B8u,
        0x005223CFu, 0x005223E9u, 0x00522405u, 0x00522421u,
        0x0052243Au, 0x00522456u
    };
    ow_mission_run_globals g;
    int i;
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        int32_t ret;
        ow_trace_on_mission_begin((uint8_t *)ow_exe_base);
        memset(&a, 0, sizeof a);
        ret = ow_regs9_neutral(ow_trace_orig_mission_run(), &a);
        ow_trace_on_mission_end((uint8_t *)ow_exe_base, ret);
        return ret;
    }
    g.lb = (uint8_t *)va(ow_exe_base, 0x00954B74u);
    g.queue = (uint8_t *)va(ow_exe_base, 0x009549F0u);
    g.st29 = (uint8_t *)va(ow_exe_base, 0x005299C4u);
    g.st76 = (uint8_t *)va(ow_exe_base, 0x00768574u);
    g.frame_ctr = (int32_t *)va(ow_exe_base, 0x00748530u);
    g.string_handle_slot = (void *const *)va(ow_exe_base, 0x012B20F8u);
    g.fmt_misn = (const char *)va(ow_exe_base, 0x00522260u);
    g.fmt_undef = (const char *)va(ow_exe_base,
                                    0x0052226Du);
    g.mission_name = (const char *)va(ow_exe_base,
                                      0x00A04608u);
    g.blank = (const char *)va(ow_exe_base, 0x005222B4u);
    g.sound_state = (const int32_t *)va(ow_exe_base,
                                        0x00A045A4u);
    g.net_obj = (int32_t)(uintptr_t)va(ow_exe_base,
                                       0x0071BED4u);
    g.net_eaa8 = (const int32_t *)va(ow_exe_base,
                                     0x0071EAA8u);
    g.net_eafc = (uint8_t **)va(ow_exe_base, 0x0071EAFCu);
    g.world_748534 = va(ow_exe_base, 0x00748534u);
    g.world_758554 = va(ow_exe_base, 0x00758554u);
    g.world_657714 = (int32_t)(uintptr_t)va(ow_exe_base,
                                            0x00657714u);
    g.display_flag = (const int32_t *)va(ow_exe_base,
                                         0x01354028u);
    g.display_dev = (int32_t)(uintptr_t)va(ow_exe_base,
                                           0x01353B38u);
    g.window = va(ow_exe_base, 0x01356430u);
    g.state_135638c = (const int32_t *)va(ow_exe_base,
                                          0x0135638Cu);
    g.chat_prompt = (const char *)va(ow_exe_base,
                                     0x005223A1u);
    g.chat_clear = (const char *)va(ow_exe_base,
                                    0x00522471u);
    for (i = 0; i < 18; i++)
        g.snd[i] = (const char *)va(ow_exe_base, snd_va[i]);
    if (ow_trace_enabled()) {
        int32_t ret;
        ow_trace_on_mission_begin((uint8_t *)ow_exe_base);
        ret = ow_mission_run(&g, &ow_game_run_ops,
                             &ow_game_string_load_ops);
        ow_trace_on_mission_end((uint8_t *)ow_exe_base, ret);
        return ret;
    }
    return ow_mission_run(&g, &ow_game_run_ops,
                                &ow_game_string_load_ops);
}

int32_t __watcall ow_net_player_present_455704_win32(int32_t index);
#pragma aux ow_net_player_present_455704_win32 "*"
int32_t __watcall ow_net_player_present_455704_win32(int32_t index)
{
    ow_net_fwd_globals g;
    ow_net_fwd_fill(&g);
    return ow_net_player_present_455704(index, &g);
}

static uint8_t *net_settings(void)
{
    return *(uint8_t **)va(ow_exe_base, 0x0071EAA8u);
}

int32_t __watcall ow_net_mode_win32(void);
#pragma aux ow_net_mode_win32 "*"
int32_t __watcall ow_net_mode_win32(void)
{
    return ow_net_mode(net_settings());
}

int32_t __watcall ow_net_slot_status_win32(int32_t id);
#pragma aux ow_net_slot_status_win32 "*"
int32_t __watcall ow_net_slot_status_win32(int32_t id)
{
    if (id < 0 || id >= 8)
        return 0;
    return ow_net_slot_status(id, *(uint8_t **)va(ow_exe_base, 0x0071EAFCu));
}

uint32_t __watcall ow_net_rule_read_win32(ow_net_rule field);
#pragma aux ow_net_rule_read_win32 "*"
uint32_t __watcall ow_net_rule_read_win32(ow_net_rule field)
{
    return ow_net_rule_read(net_settings(), field);
}

uint8_t * __watcall ow_net_rule_write_win32(int32_t value, ow_net_rule field);
#pragma aux ow_net_rule_write_win32 "*"
uint8_t * __watcall ow_net_rule_write_win32(int32_t value, ow_net_rule field)
{
    return ow_net_rule_write(net_settings(), field, value);
}

int32_t __watcall ow_strnicmp_win32(const char *a, const char *b, int32_t n);
#pragma aux ow_strnicmp_win32 "*"
int32_t __watcall ow_strnicmp_win32(const char *a, const char *b, int32_t n)
{
    return ow_strnicmp(a, b, n);
}

/* batch 123: QMIXER imports by IAT slot + snd family */
typedef int32_t (__stdcall *ow_qmix_i4_fn)(int32_t, int32_t,
                                           int32_t, int32_t);
typedef int32_t (__stdcall *ow_qmix_i2_fn)(int32_t, int32_t);
typedef int32_t (__stdcall *ow_qmix_text_fn)(int32_t, char *,
                                             int32_t);
typedef int32_t (__stdcall *ow_qmix_i0_fn)(void);
typedef int32_t (__stdcall *ow_qmix_polar_fn)(int32_t, int32_t,
                                              int32_t,
                                              const int32_t *);

static int32_t game_qmix_enable(int32_t s, int32_t c, int32_t a3,
                                int32_t a4)
{
    return (*(ow_qmix_i4_fn *)va(ow_exe_base, 0x01410918u))(
        s, c, a3, a4);
}
static int32_t game_qmix_free_wave(int32_t s, int32_t w)
{
    return (*(ow_qmix_i2_fn *)va(ow_exe_base, 0x01410920u))(s, w);
}
static int32_t game_qmix_error_text(int32_t err, char *buf,
                                    int32_t size)
{
    return (*(ow_qmix_text_fn *)va(ow_exe_base, 0x01410928u))(
        err, buf, size);
}
static int32_t game_qmix_last_error(void)
{
    return (*(ow_qmix_i0_fn *)va(ow_exe_base, 0x0141092Cu))();
}
static int32_t game_qmix_is_done(int32_t s, int32_t c)
{
    return (*(ow_qmix_i2_fn *)va(ow_exe_base, 0x0141093Cu))(s, c);
}
static int32_t game_qmix_set_polar(int32_t s, int32_t c, int32_t a3,
                                   const int32_t *pos)
{
    return (*(ow_qmix_polar_fn *)va(ow_exe_base, 0x01410960u))(
        s, c, a3, pos);
}

typedef int32_t (__stdcall *ow_qmix_pos_fn)(int32_t, int32_t,
                                            int32_t *, int32_t *,
                                            int32_t);
typedef int32_t (__stdcall *ow_qmix_play_fn)(int32_t, int32_t,
                                             int32_t, int32_t,
                                             int32_t,
                                             const int32_t *);
typedef int32_t (__stdcall *ow_qmix_i3_fn)(int32_t, int32_t,
                                           int32_t);

static int32_t game_qmix_get_pos(int32_t s, int32_t a1,
                                 int32_t *out_b, int32_t *out_a,
                                 int32_t flag)
{
    return (*(ow_qmix_pos_fn *)va(ow_exe_base, 0x01410930u))(
        s, a1, out_b, out_a, flag);
}
static int32_t game_qmix_set_volume(int32_t s, int32_t c,
                                    int32_t a3, int32_t volume)
{
    return (*(ow_qmix_i4_fn *)va(ow_exe_base, 0x01410970u))(
        s, c, a3, volume);
}
static int32_t game_qmix_play_ex(int32_t s, int32_t c, int32_t a3,
                                 int32_t wave, int32_t a5,
                                 const int32_t *params)
{
    return (*(ow_qmix_play_fn *)va(ow_exe_base, 0x01410948u))(
        s, c, a3, wave, a5, params);
}
static int32_t game_qmix_flush(int32_t s, int32_t c, int32_t a3)
{
    return (*(ow_qmix_i3_fn *)va(ow_exe_base, 0x0141091Cu))(
        s, c, a3);
}
static int32_t game_qmix_stop(int32_t s, int32_t c, int32_t flags)
{
    return (*(ow_qmix_i3_fn *)va(ow_exe_base, 0x01410978u))(
        s, c, flags);
}

static const ow_qmixer_ops ow_game_qmixer_ops = {
    game_qmix_enable, game_qmix_free_wave, game_qmix_error_text,
    game_qmix_last_error, game_qmix_is_done, game_qmix_set_polar,
    game_qmix_get_pos, game_qmix_set_volume, game_qmix_play_ex,
    game_qmix_flush, game_qmix_stop
};

/* 0x4D0BAC, 0x4D1448 and 0x4D1870 pop 0x34 bytes. Occupy the
 * four Watcom register positions before the by-value packet. */
typedef int32_t (__watcall *ow_packet_fn)(int32_t, int32_t, int32_t,
                                          int32_t, ow_sound_packet);

static int32_t game_send_packet(uint32_t addr, int32_t device,
                                const uint8_t *request)
{
    ow_sound_packet packet;
    if (ow_p3_audio_active()) {
        if (addr == 0x4D0BACu)
            return ow_p3_audio_send_packet(OW_P3_SND_START, request);
        if (addr == 0x4D1448u)
            return ow_p3_audio_send_packet(OW_P3_SND_UPDATE, request);
        if (addr == 0x4D1870u)
            return ow_p3_audio_send_packet(OW_P3_SND_STOP, request);
    }
    memcpy(&packet, request, sizeof packet);
    return ((ow_packet_fn)va(ow_exe_base, addr))(device, 0, 0, 0, packet);
}

static void game_sound_queue(ow_sound_queue *q)
{
    q->request = va(ow_exe_base, 0x00FA265Cu);
    q->slots = (int32_t (*)[2])va(ow_exe_base, 0x00FA2690u);
    q->device = (const int32_t *)va(ow_exe_base, 0x0135638Cu);
    q->ops = &ow_game_sound_ops;
    q->send_packet = game_send_packet;
}

int32_t __watcall ow_sound_queue_init_win32(void);
#pragma aux ow_sound_queue_init_win32 "*"
int32_t __watcall ow_sound_queue_init_win32(void)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_queue_init(&q);
}

int32_t __watcall ow_sound_first_empty_win32(void);
#pragma aux ow_sound_first_empty_win32 "*"
int32_t __watcall ow_sound_first_empty_win32(void)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_first_empty(&q);
}

int32_t __watcall ow_sound_count_id_win32(int32_t id);
#pragma aux ow_sound_count_id_win32 "*"
int32_t __watcall ow_sound_count_id_win32(int32_t id)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_count_id(&q, id);
}

int32_t __watcall ow_sound_update_win32(void);
#pragma aux ow_sound_update_win32 "*"
int32_t __watcall ow_sound_update_win32(void)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_update(&q);
}

int32_t __watcall ow_sound_submit_win32(int32_t incoming);
#pragma aux ow_sound_submit_win32 "*"
int32_t __watcall ow_sound_submit_win32(int32_t incoming)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_submit(&q, incoming);
}

int32_t __watcall ow_sound_stop_request_win32(int32_t incoming);
#pragma aux ow_sound_stop_request_win32 "*"
int32_t __watcall ow_sound_stop_request_win32(int32_t incoming)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_stop_request(&q, incoming);
}

int32_t __watcall ow_sound_clear_slot_win32(int32_t index);
#pragma aux ow_sound_clear_slot_win32 "*"
int32_t __watcall ow_sound_clear_slot_win32(int32_t index)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_clear_slot(&q, index);
}

int32_t __watcall ow_sound_sweep_win32(void);
#pragma aux ow_sound_sweep_win32 "*"
int32_t __watcall ow_sound_sweep_win32(void)
{
    ow_sound_queue q;
    game_sound_queue(&q);
    return ow_sound_sweep(&q);
}

int32_t __watcall ow_sound_flush_slots_win32(int32_t unused, int32_t channel);
#pragma aux ow_sound_flush_slots_win32 "*"
int32_t __watcall ow_sound_flush_slots_win32(int32_t unused, int32_t channel)
{
    ow_sound_queue q;
    (void)unused;
    game_sound_queue(&q);
    if (ow_p3_audio_active()) {
        int32_t i;
        ow_p3_audio_flush(channel);
        for (i = 0; i < 20; ++i)
            q.slots[i][0] = q.slots[i][1] = -1;
        return 160;
    }
    return ow_sound_flush_slots(&q, channel);
}

int32_t __watcall ow_sound_refresh_win32(uint8_t *device);
#pragma aux ow_sound_refresh_win32 "*"
int32_t __watcall ow_sound_refresh_win32(uint8_t *device)
{
    ow_sound_channels m;
    m.disabled = va(ow_exe_base, 0x01285594u);
    m.session = (const int32_t *)va(ow_exe_base, 0x00FA38C8u);
    m.available = (int32_t *)va(ow_exe_base, 0x0128558Cu);
    m.active = va(ow_exe_base, 0x00FA3728u);
    m.records = (int32_t (*)[4])va(ow_exe_base, 0x00FA373Cu);
    m.done = game_qmix_is_done;
    if (ow_p3_audio_active()) {
        uint32_t zero = 0u;
        ow_p3_audio_refresh_listener(
            (const int32_t *)va(ow_exe_base, 0x012D6CE8u),
            (const int32_t *)va(ow_exe_base, 0x012D6D00u),
            *(const int32_t *)va(ow_exe_base, 0x013FAFDCu));
        ow_p3_audio_refresh_slots(m.active, m.available);
        if (device != NULL)
            memcpy(device + 0x68, &zero, sizeof zero);
        return (int32_t)(uintptr_t)device;
    }
    return ow_sound_refresh(device, &m);
}

/* The renderer passes live function pointers for the node callback
 * and vtable method. These are already relocated. */
static int32_t game_dispatch_pointer(uint32_t target, ow_cb_args *a)
{
    return ow_regs9_neutral((const void *)(uintptr_t)target, a);
}

static const ow_sound_ops ow_game_dispatch_ops = { game_dispatch_pointer };

int32_t __watcall ow_dispatch_object_win32(int32_t index, int32_t edx, int32_t unused, int32_t ecx);
#pragma aux ow_dispatch_object_win32 "*"
int32_t __watcall ow_dispatch_object_win32(int32_t index, int32_t edx, int32_t unused, int32_t ecx)
{
    const uint8_t *table = va(ow_exe_base, 0x0071B874u);
    const uint8_t *obj;
    (void)unused;
    memcpy(&obj, table + 4 * index, sizeof obj);
    return ow_dispatch_object(obj, index, edx, ecx, &ow_game_sound_ops,
                              &ow_game_dispatch_ops);
}

int32_t __watcall ow_dispatch_player_win32(int32_t index);
#pragma aux ow_dispatch_player_win32 "*"
int32_t __watcall ow_dispatch_player_win32(int32_t index)
{
    uint8_t *p = va(ow_exe_base, 0x0072365Cu) + 0x48E4 * index;
    return ow_dispatch_player(p, &ow_game_sound_ops);
}

int32_t __watcall ow_dispatch_actor_win32(uint8_t *obj);
#pragma aux ow_dispatch_actor_win32 "*"
int32_t __watcall ow_dispatch_actor_win32(uint8_t *obj)
{
    return ow_dispatch_actor(obj, &ow_game_sound_ops);
}

int32_t __watcall ow_view_transform_win32(int32_t index);
#pragma aux ow_view_transform_win32 "*"
int32_t __watcall ow_view_transform_win32(int32_t index)
{
    const uint8_t *node;
    memcpy(&node, va(ow_exe_base, 0x00F90018u), sizeof node);
    return ow_view_transform(index, node, &ow_game_sound_ops);
}

int32_t __watcall ow_dispatch_node_win32(uint8_t *node, int32_t edx, int32_t ebx, int32_t ecx);
#pragma aux ow_dispatch_node_win32 "*"
int32_t __watcall ow_dispatch_node_win32(uint8_t *node, int32_t edx, int32_t ebx, int32_t ecx)
{
    uint32_t callback;
    memcpy(&callback, va(ow_exe_base, 0x00FA1CF8u), 4);
    return ow_dispatch_node(node, edx, ebx, ecx, callback, &ow_game_dispatch_ops);
}

int32_t __watcall ow_selector_reset_win32(void);
#pragma aux ow_selector_reset_win32 "*"
int32_t __watcall ow_selector_reset_win32(void)
{
    return ow_selector_reset(va(ow_exe_base, 0x00FA1CFCu));
}

int32_t __watcall ow_selector_parent_win32(int32_t row);
#pragma aux ow_selector_parent_win32 "*"
int32_t __watcall ow_selector_parent_win32(int32_t row)
{
    return ow_selector_parent(va(ow_exe_base, 0x00FA1CFCu), row);
}

uint64_t __watcall ow_selector_bind_win32(int32_t row, int32_t parent);
#pragma aux ow_selector_bind_win32 "*"
uint64_t __watcall ow_selector_bind_win32(int32_t row, int32_t parent)
{
    return ow_selector_bind(va(ow_exe_base, 0x00FA1CFCu), row, parent);
}

int32_t __watcall ow_selector_attach_win32(int32_t row, int32_t slot, int32_t child);
#pragma aux ow_selector_attach_win32 "*"
int32_t __watcall ow_selector_attach_win32(int32_t row, int32_t slot, int32_t child)
{
    return ow_selector_attach(va(ow_exe_base, 0x00FA1CFCu), row, slot, child);
}

uint64_t __watcall ow_selector_child_win32(int32_t row, int32_t slot);
#pragma aux ow_selector_child_win32 "*"
uint64_t __watcall ow_selector_child_win32(int32_t row, int32_t slot)
{
    return ow_selector_child(va(ow_exe_base, 0x00FA1CFCu), row, slot);
}

uint64_t __watcall ow_selector_set_win32(int32_t row, int32_t slot, int32_t value);
#pragma aux ow_selector_set_win32 "*"
uint64_t __watcall ow_selector_set_win32(int32_t row, int32_t slot, int32_t value)
{
    return ow_selector_set(va(ow_exe_base, 0x00FA1CFCu), row, slot, value);
}

int32_t __watcall ow_view_offset_win32(int32_t index);
#pragma aux ow_view_offset_win32 "*"
int32_t __watcall ow_view_offset_win32(int32_t index)
{
    return ow_view_offset(index, (uint32_t)(uintptr_t)va(ow_exe_base, 0x012D6CE8u));
}

int32_t __watcall ow_view_basis_win32(int32_t index);
#pragma aux ow_view_basis_win32 "*"
int32_t __watcall ow_view_basis_win32(int32_t index)
{
    return ow_view_basis(index, (uint32_t)(uintptr_t)va(ow_exe_base, 0x012D6D00u));
}

uint64_t __watcall ow_track_step_win32(uint8_t *frame, int32_t delta);
#pragma aux ow_track_step_win32 "*"
uint64_t __watcall ow_track_step_win32(uint8_t *frame, int32_t delta)
{
    return ow_track_step(frame, delta, va(ow_exe_base, 0x00FA1CFCu));
}

int32_t __watcall ow_track_update_win32(uint8_t *state);
#pragma aux ow_track_update_win32 "*"
int32_t __watcall ow_track_update_win32(uint8_t *state)
{
    return ow_track_update(state, va(ow_exe_base, 0x00FA1CFCu));
}

int32_t __watcall ow_dispatch_object_frame_win32(uint8_t *obj);
#pragma aux ow_dispatch_object_frame_win32 "*"
int32_t __watcall ow_dispatch_object_frame_win32(uint8_t *obj)
{
    return ow_dispatch_object_frame(obj, va(ow_exe_base, 0x00FA1CFCu),
                                    va(ow_exe_base, 0x00FA265Cu),
                                    va(ow_exe_base, 0x00FA2730u),
                                    &ow_game_sound_ops);
}

int32_t __watcall ow_dispatch_object_track_win32(uint8_t *obj);
#pragma aux ow_dispatch_object_track_win32 "*"
int32_t __watcall ow_dispatch_object_track_win32(uint8_t *obj)
{
    return ow_dispatch_object_track(obj, va(ow_exe_base, 0x00FA1CFCu));
}

int32_t __watcall ow_object_frame_flag_win32(uint8_t *obj, int32_t value);
#pragma aux ow_object_frame_flag_win32 "*"
int32_t __watcall ow_object_frame_flag_win32(uint8_t *obj, int32_t value)
{
    return ow_object_frame_flag(obj, value);
}

int32_t __watcall ow_mission_overlay_enabled_win32(void);
#pragma aux ow_mission_overlay_enabled_win32 "*"
int32_t __watcall ow_mission_overlay_enabled_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x0064B1D8u);
}

int32_t __watcall ow_overlay_set_104_win32(uint8_t *obj, int32_t value);
#pragma aux ow_overlay_set_104_win32 "*"
int32_t __watcall ow_overlay_set_104_win32(uint8_t *obj, int32_t value)
{
    memcpy(obj + 0x104, &value, 4);
    return (int32_t)(uintptr_t)obj;
}

int32_t __watcall ow_mission_menu_active_win32(void);
#pragma aux ow_mission_menu_active_win32 "*"
int32_t __watcall ow_mission_menu_active_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x007207F8u);
}

int32_t __watcall ow_player_setup_enable_win32(int32_t eax);
#pragma aux ow_player_setup_enable_win32 "*"
int32_t __watcall ow_player_setup_enable_win32(int32_t eax)
{
    return ow_player_setup_flag(eax, va(ow_exe_base, 0x007210D2u), 1);
}

int32_t __watcall ow_player_setup_disable_win32(int32_t eax);
#pragma aux ow_player_setup_disable_win32 "*"
int32_t __watcall ow_player_setup_disable_win32(int32_t eax)
{
    return ow_player_setup_flag(eax, va(ow_exe_base, 0x007210D2u), 0);
}

int32_t __watcall ow_player_body_win32(int32_t index);
#pragma aux ow_player_body_win32 "*"
int32_t __watcall ow_player_body_win32(int32_t index)
{
    return ow_player_body(index, (uint32_t)(uintptr_t)va(ow_exe_base, 0x0072365Cu));
}

int32_t __watcall ow_triggers_pause_win32(int32_t eax);
#pragma aux ow_triggers_pause_win32 "*"
int32_t __watcall ow_triggers_pause_win32(int32_t eax)
{
    *va(ow_exe_base, 0x00A031A4u) = 1;
    return eax;
}

int32_t __watcall ow_triggers_resume_win32(void);
#pragma aux ow_triggers_resume_win32 "*"
int32_t __watcall ow_triggers_resume_win32(void)
{
    return ow_triggers_resume(va(ow_exe_base, 0x00A031A4u),
                              (int32_t *)va(ow_exe_base, 0x00A0319Cu),
                              &ow_game_sound_ops);
}

int32_t __watcall ow_frame_count_get_win32(void);
#pragma aux ow_frame_count_get_win32 "*"
int32_t __watcall ow_frame_count_get_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x00F8FFF0u);
}

uint64_t __watcall ow_session_exchange_win32(uint8_t *session, int32_t value);
#pragma aux ow_session_exchange_win32 "*"
uint64_t __watcall ow_session_exchange_win32(uint8_t *session, int32_t value)
{
    return ow_session_exchange(session, value);
}

int32_t __watcall ow_render_latch_frame_win32(void);
#pragma aux ow_render_latch_frame_win32 "*"
int32_t __watcall ow_render_latch_frame_win32(void)
{
    return ow_render_latch_frame((int32_t *)va(ow_exe_base, 0x0052D220u),
                                 (int32_t *)va(ow_exe_base, 0x012D6A48u),
                                 (int32_t *)va(ow_exe_base, 0x012D6A58u),
                                 (const uint32_t *)va(ow_exe_base, 0x00F8FFF0u),
                                 (const int16_t *)va(ow_exe_base, 0x0052CEC0u));
}

int32_t __watcall ow_render_set_range_pair_win32(int32_t value);
#pragma aux ow_render_set_range_pair_win32 "*"
int32_t __watcall ow_render_set_range_pair_win32(int32_t value)
{
    *(int32_t *)va(ow_exe_base, 0x0052D210u) = value;
    *(int32_t *)va(ow_exe_base, 0x0052D214u) = value;
    return value;
}

int32_t __watcall ow_render_force_visible_enable_win32(int32_t eax);
#pragma aux ow_render_force_visible_enable_win32 "*"
int32_t __watcall ow_render_force_visible_enable_win32(int32_t eax)
{
    *(int32_t *)va(ow_exe_base, 0x012D6A54u) = 1;
    return eax;
}

int32_t __watcall ow_render_switch_updates_disable_win32(int32_t eax);
#pragma aux ow_render_switch_updates_disable_win32 "*"
int32_t __watcall ow_render_switch_updates_disable_win32(int32_t eax)
{
    *(int32_t *)va(ow_exe_base, 0x012D6C40u) = 0;
    return eax;
}

int32_t __watcall ow_render_switch_updates_enable_win32(int32_t eax);
#pragma aux ow_render_switch_updates_enable_win32 "*"
int32_t __watcall ow_render_switch_updates_enable_win32(int32_t eax)
{
    *(int32_t *)va(ow_exe_base, 0x012D6C40u) = 1;
    return eax;
}

int32_t __watcall ow_view_rect_win32(int32_t index, int32_t *rect);
#pragma aux ow_view_rect_win32 "*"
int32_t __watcall ow_view_rect_win32(int32_t index, int32_t *rect)
{
    return ow_view_rect(index, rect, va(ow_exe_base, 0x012D6CE0u));
}

int32_t __watcall ow_fog_rgb_win32(void);
#pragma aux ow_fog_rgb_win32 "*"
int32_t __watcall ow_fog_rgb_win32(void)
{
    return (int32_t)ow_fog_rgb(va(ow_exe_base, 0x012D6D60u));
}

int32_t __watcall ow_display_fill_view_win32(int32_t index);
#pragma aux ow_display_fill_view_win32 "*"
int32_t __watcall ow_display_fill_view_win32(int32_t index)
{
    return ow_display_fill_view(index, va(ow_exe_base, 0x01353B38u),
                                va(ow_exe_base, 0x012D6CE0u),
                                *va(ow_exe_base, 0x01353045u),
                                &ow_game_d3d_ops);
}

int32_t __watcall ow_render_shift_a_win32(int32_t value);
#pragma aux ow_render_shift_a_win32 "*"
int32_t __watcall ow_render_shift_a_win32(int32_t value)
{
    *(int32_t *)va(ow_exe_base, 0x0052D2B8u) = value;
    return value;
}

int32_t __watcall ow_display_fill_rect_win32(const uint8_t *obj, const int32_t *rect);
#pragma aux ow_display_fill_rect_win32 "*"
int32_t __watcall ow_display_fill_rect_win32(const uint8_t *obj, const int32_t *rect)
{
    return ow_display_fill_rect(obj, rect, va(ow_exe_base, 0x012D6D60u),
                                *va(ow_exe_base, 0x01353045u),
                                &ow_game_d3d_ops);
}

int32_t __watcall ow_input_pause_key_win32(int32_t eax);
#pragma aux ow_input_pause_key_win32 "*"
int32_t __watcall ow_input_pause_key_win32(int32_t eax)
{
    return ow_input_pause_key(eax, va(ow_exe_base, 0x01355DC4u));
}

int32_t __watcall ow_render_shift_b_win32(int32_t value);
#pragma aux ow_render_shift_b_win32 "*"
int32_t __watcall ow_render_shift_b_win32(int32_t value)
{
    *(int32_t *)va(ow_exe_base, 0x0052DBF4u) = value;
    return value;
}

int32_t __watcall ow_render_shift_c_win32(int32_t value);
#pragma aux ow_render_shift_c_win32 "*"
int32_t __watcall ow_render_shift_c_win32(int32_t value)
{
    *(int32_t *)va(ow_exe_base, 0x0052DFBCu) = value;
    return value;
}

typedef int32_t (OW_STD *ow_bucket_lock_fn)(void *, void *, uint32_t *,
                                           uint32_t, void *);
typedef int32_t (OW_STD *ow_bucket_unlock_fn)(void *, void *);

static int32_t bucket_surface_lock(void *surface, void *rect, uint32_t *descriptor)
{
    void **vt = *(void ***)surface;
    return ((ow_bucket_lock_fn)vt[0x64 / 4])(surface, rect, descriptor, 1, NULL);
}

static int32_t bucket_surface_unlock(void *surface, void *address)
{
    void **vt = *(void ***)surface;
    return ((ow_bucket_unlock_fn)vt[0x80 / 4])(surface, address);
}

static const ow_bucket_surface_ops ow_game_bucket_surface = {
    bucket_surface_lock, bucket_surface_unlock
};

typedef int32_t (OW_STD *ow_surface_dc_method)(void *, int32_t);

static int32_t surface_get_dc(void *surface, int32_t arg)
{
    void **vt = *(void ***)surface;
    return ((ow_surface_dc_method)vt[0x44 / 4])(surface, arg);
}

static int32_t surface_release_dc(void *surface, int32_t arg)
{
    void **vt = *(void ***)surface;
    return ((ow_surface_dc_method)vt[0x68 / 4])(surface, arg);
}

uint64_t __watcall ow_hud_set_triple_win32(uint8_t *hud, int32_t x, int32_t y, int32_t z);
#pragma aux ow_hud_set_triple_win32 "*"
uint64_t __watcall ow_hud_set_triple_win32(uint8_t *hud, int32_t x, int32_t y, int32_t z)
{
    return ow_hud_set_triple(hud, x, y, z);
}

int32_t __watcall ow_hud_clear_field_win32(uint8_t *hud);
#pragma aux ow_hud_clear_field_win32 "*"
int32_t __watcall ow_hud_clear_field_win32(uint8_t *hud)
{
    return ow_hud_clear_field(hud);
}

int32_t __watcall ow_local_hud_refresh_win32(int32_t eax);
#pragma aux ow_local_hud_refresh_win32 "*"
int32_t __watcall ow_local_hud_refresh_win32(int32_t eax)
{
    return ow_local_hud_refresh(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_hud_prepare_win32(int32_t eax);
#pragma aux ow_hud_prepare_win32 "*"
int32_t __watcall ow_hud_prepare_win32(int32_t eax)
{
    return ow_local_hud_pass(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), 0x442030, &ow_game_sound_ops);
}

int32_t __watcall ow_hud_finish_win32(int32_t eax);
#pragma aux ow_hud_finish_win32 "*"
int32_t __watcall ow_hud_finish_win32(int32_t eax)
{
    return ow_local_hud_pass(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), 0x4424E0, &ow_game_sound_ops);
}

int32_t __watcall ow_hud_clear_win32(int32_t eax);
#pragma aux ow_hud_clear_win32 "*"
int32_t __watcall ow_hud_clear_win32(int32_t eax)
{
    return ow_local_hud_pass(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), 0x442024, &ow_game_sound_ops);
}

int32_t __watcall ow_hud_draw_win32(int32_t eax);
#pragma aux ow_hud_draw_win32 "*"
int32_t __watcall ow_hud_draw_win32(int32_t eax)
{
    return ow_local_hud_pass(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), 0x441E48, &ow_game_sound_ops);
}

int32_t __watcall ow_hud_view_packets_win32(int32_t index);
#pragma aux ow_hud_view_packets_win32 "*"
int32_t __watcall ow_hud_view_packets_win32(int32_t index)
{
    return ow_hud_view_packets(index,
                     (void *)va(ow_exe_base, 0x00F89BE8u),
                     (void *)va(ow_exe_base, 0x00F89C28u), &ow_game_sound_ops);
}

int32_t __watcall ow_hud_update_win32(int32_t eax);
#pragma aux ow_hud_update_win32 "*"
int32_t __watcall ow_hud_update_win32(int32_t eax)
{
    return ow_local_hud_refresh(eax,
                     (void *)va(ow_exe_base, 0x0072365Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_sound_frame_win32(int32_t state);
#pragma aux ow_sound_frame_win32 "*"
int32_t __watcall ow_sound_frame_win32(int32_t state)
{
    return ow_sound_frame(state,
                     (void *)va(ow_exe_base, 0x00F89C48u),
                     (void *)va(ow_exe_base, 0x00FA265Cu),
                     (void *)va(ow_exe_base, 0x00FA2730u),
                                (void *)va(ow_exe_base, 0x0135638Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_sound_frame_38_win32(void);
#pragma aux ow_sound_frame_38_win32 "*"
int32_t __watcall ow_sound_frame_38_win32(void)
{
    return ow_sound_frame_38((void *)va(ow_exe_base, 0x00F89C48u),
                     (void *)va(ow_exe_base, 0x00FA265Cu),
                     (void *)va(ow_exe_base, 0x00FA2730u),
                                (void *)va(ow_exe_base, 0x0135638Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_sound_frame_positions_win32(void);
#pragma aux ow_sound_frame_positions_win32 "*"
int32_t __watcall ow_sound_frame_positions_win32(void)
{
    return ow_sound_frame_positions((void *)va(ow_exe_base, 0x00F89C48u),
                     (void *)va(ow_exe_base, 0x00FA265Cu),
                     (void *)va(ow_exe_base, 0x00FA2730u),
                                (void *)va(ow_exe_base, 0x0135638Cu), &ow_game_sound_ops);
}

uint64_t __watcall ow_render_part_transform_win32(uint8_t *part, uint8_t *out, int32_t force);
#pragma aux ow_render_part_transform_win32 "*"
uint64_t __watcall ow_render_part_transform_win32(uint8_t *part, uint8_t *out, int32_t force)
{
    return ow_render_part_transform(part, out, force, &ow_game_render_ops);
}

uint64_t __watcall ow_render_part_visible_win32(const uint8_t *part, const int32_t *point);
#pragma aux ow_render_part_visible_win32 "*"
uint64_t __watcall ow_render_part_visible_win32(const uint8_t *part, const int32_t *point)
{
    return ow_render_part_visible(part, point, &ow_game_render_ops);
}

int32_t __watcall ow_render_part_head_win32(void);
#pragma aux ow_render_part_head_win32 "*"
int32_t __watcall ow_render_part_head_win32(void)
{
    return *(int32_t *)(void *)va(ow_exe_base, 0x00F90014u);
}

int32_t __watcall ow_render_scale_entry_win32(int32_t bits);
#pragma aux ow_render_scale_entry_win32 "*"
int32_t __watcall ow_render_scale_entry_win32(int32_t bits)
{
    return ow_render_scale(bits,
                     (void *)va(ow_exe_base, 0x0052D1E8u),
                     (void *)va(ow_exe_base, 0x0052D1E4u));
}

int32_t __watcall ow_render_scale_win32(int32_t bits);
#pragma aux ow_render_scale_win32 "*"
int32_t __watcall ow_render_scale_win32(int32_t bits)
{
    return ow_render_scale(bits,
                     (void *)va(ow_exe_base, 0x0052D1E8u),
                     (void *)va(ow_exe_base, 0x0052D1E4u));
}

int32_t __watcall ow_render_clip_integer_win32(void);
#pragma aux ow_render_clip_integer_win32 "*"
int32_t __watcall ow_render_clip_integer_win32(void)
{
    return ow_render_clip_integer(*(float *)(void *)va(ow_exe_base, 0x0052D1D8u));
}

uint64_t __watcall ow_sprite_bounds_win32(uint8_t *renderer, const uint8_t *packet);
#pragma aux ow_sprite_bounds_win32 "*"
uint64_t __watcall ow_sprite_bounds_win32(uint8_t *renderer, const uint8_t *packet)
{
    return ((uint64_t)(uintptr_t)renderer << 32)
         | (uint32_t)ow_sprite_bounds(renderer, packet,
                     (void *)va(ow_exe_base, 0x01291D20u), &ow_game_render_ops);
}

uint64_t __watcall ow_mesh_bounds_win32(uint8_t *renderer, const uint8_t *meshes, int32_t count,
        const uint8_t *tex, int32_t arg);
#pragma aux ow_mesh_bounds_win32 "*"
uint64_t __watcall ow_mesh_bounds_win32(uint8_t *renderer, const uint8_t *meshes, int32_t count,
        const uint8_t *tex, int32_t arg)
{
    return ((uint64_t)(uintptr_t)renderer << 32)
         | (uint32_t)ow_mesh_bounds(renderer, meshes, count, tex, arg,
                     (void *)va(ow_exe_base, 0x01291D20u), &ow_game_render_ops);
}

uint64_t __watcall ow_sprite_submit_win32(uint8_t *renderer, const uint8_t *packet);
#pragma aux ow_sprite_submit_win32 "*"
uint64_t __watcall ow_sprite_submit_win32(uint8_t *renderer, const uint8_t *packet)
{
    ow_render_mesh_globals g;
    bind_mesh_globals(&g);
    return ((uint64_t)(uintptr_t)renderer << 32)
         | (uint32_t)ow_sprite_submit(renderer, packet, *(int32_t *)(void *)va(ow_exe_base, 0x0052D1E8u), &g, &ow_game_render_ops);
}

int32_t __watcall ow_render_option_win32(int32_t value);
#pragma aux ow_render_option_win32 "*"
int32_t __watcall ow_render_option_win32(int32_t value)
{
    return ow_render_option(value,
                     (void *)va(ow_exe_base, 0x0052D204u));
}

uint64_t __watcall ow_render_collect_win32(int32_t context, int32_t index);
#pragma aux ow_render_collect_win32 "*"
uint64_t __watcall ow_render_collect_win32(int32_t context, int32_t index)
{
    return ow_render_collect(context, index,
                     (void *)va(ow_exe_base, 0x012D6A00u),
                     (void *)va(ow_exe_base, 0x0052D200u),
                             (void *)va(ow_exe_base, 0x012BA6D8u),
                     (void *)va(ow_exe_base, 0x012C23D8u),
                     (void *)va(ow_exe_base, 0x012C6ED8u), &ow_game_render_ops);
}

int32_t __watcall ow_view_words_win32(void);
#pragma aux ow_view_words_win32 "*"
int32_t __watcall ow_view_words_win32(void)
{
    return ow_view_words((void *)va(ow_exe_base, 0x012D6C8Cu),
                     (void *)va(ow_exe_base, 0x012D6D7Cu), *(int32_t *)(void *)va(ow_exe_base, 0x012D6CE0u));
}

int32_t __watcall ow_view_setup_win32(int32_t index, const int32_t *args);
#pragma aux ow_view_setup_win32 "*"
int32_t __watcall ow_view_setup_win32(int32_t index, const int32_t *args)
{
    return ow_view_setup(index, args,
                     (void *)va(ow_exe_base, 0x012D6D7Cu), &ow_game_screen_load_ops);
}

int32_t __watcall ow_part_effects_win32(void);
#pragma aux ow_part_effects_win32 "*"
int32_t __watcall ow_part_effects_win32(void)
{
    return ow_part_effects((void *)va(ow_exe_base, 0x012D7374u),
                     (void *)va(ow_exe_base, 0x012D7784u), &ow_game_render_ops);
}

void __watcall ow_prepare_lights_win32(void);
#pragma aux ow_prepare_lights_win32 "*"
void __watcall ow_prepare_lights_win32(void)
{
    ow_prepare_lights((void *)va(ow_exe_base, 0x01329050u),
                     (void *)va(ow_exe_base, 0x0052D2A0u),
                     (void *)va(ow_exe_base, 0x0052D2A4u),
                           (void *)va(ow_exe_base, 0x0052D1E4u), &ow_game_render_ops);
}

uint64_t __watcall ow_surface_get_dc_win32(const uint8_t *display, int32_t arg, uint32_t surface);
#pragma aux ow_surface_get_dc_win32 "*"
uint64_t __watcall ow_surface_get_dc_win32(const uint8_t *display, int32_t arg, uint32_t surface)
{
    return ow_surface_dc(display, arg, surface, surface_get_dc);
}

uint64_t __watcall ow_surface_release_dc_win32(const uint8_t *display, int32_t arg, uint32_t surface);
#pragma aux ow_surface_release_dc_win32 "*"
uint64_t __watcall ow_surface_release_dc_win32(const uint8_t *display, int32_t arg, uint32_t surface)
{
    return ow_surface_dc(display, arg, surface, surface_release_dc);
}

static void bind_solid_queue(ow_solid_queue_globals *g)
{
    g->tiles = va(ow_exe_base, 0x013A6DC8u);
    g->rows = va(ow_exe_base, 0x01361AB0u);
    g->view = *(uint8_t **)va(ow_exe_base, 0x013FAF5Cu);
    g->queue = (uint32_t *)va(ow_exe_base, 0x0135C6B0u);
    g->count = (uint32_t *)va(ow_exe_base, 0x013FAF18u);
    g->min_y = *(int32_t *)va(ow_exe_base, 0x013FAF10u);
    g->max_y = *(int32_t *)va(ow_exe_base, 0x013FAF4Cu);
    g->stamp = *(uint32_t *)va(ow_exe_base, 0x0052D3ECu);
}

static void draw_solid_tiles(uint8_t *pattern, int wide)
{
    ow_solid_fill(*(uint8_t **)va(ow_exe_base, 0x01329B14u),
                  *(int32_t *)va(ow_exe_base, 0x013FAE50u),
                  *(uint32_t **)va(ow_exe_base, 0x0052D3E8u),
                  *(int32_t *)va(ow_exe_base, 0x013FAF18u), pattern, wide);
}

/* Match the MMX routine's EMMS at 0x510B8D even with scalar stores. */
static void solid_end_mmx(void);
#pragma aux solid_end_mmx = 0x0F 0x77 modify exact []

uint32_t __watcall ow_solid_fill_mmx_win32(uint32_t eax);
#pragma aux ow_solid_fill_mmx_win32 "*"
uint32_t __watcall ow_solid_fill_mmx_win32(uint32_t eax)
{
    draw_solid_tiles(va(ow_exe_base, 0x013FADC8u), 1);
    solid_end_mmx();
    return eax;
}

uint32_t __watcall ow_solid_fill_scalar_win32(uint32_t eax);
#pragma aux ow_solid_fill_scalar_win32 "*"
uint32_t __watcall ow_solid_fill_scalar_win32(uint32_t eax)
{
    draw_solid_tiles(va(ow_exe_base, 0x013FAE14u), 0);
    return eax;
}

uint32_t __watcall ow_solid_queue_win32(void);
#pragma aux ow_solid_queue_win32 "*"
uint32_t __watcall ow_solid_queue_win32(void)
{
    ow_solid_queue_globals g;
    uint32_t eax;
    bind_solid_queue(&g);
    eax = ow_solid_queue(&g);
    if (*(uint32_t *)va(ow_exe_base, 0x0052D3DCu))
        return ow_solid_fill_mmx_win32(eax);
    return ow_solid_fill_scalar_win32(eax);
}

static void bind_textured_queue(ow_textured_queue_globals *g)
{
    g->tiles = va(ow_exe_base, 0x013A6DC8u);
    g->rows = va(ow_exe_base, 0x01361AB0u);
    g->offsets = va(ow_exe_base, 0x013A1EC0u);
    g->view = *(uint8_t **)va(ow_exe_base, 0x013FAF5Cu);
    g->params = va(ow_exe_base, 0x013FADD4u);
    g->queue = (uint32_t *)va(ow_exe_base, 0x0135C6B0u);
    g->count = (uint32_t *)va(ow_exe_base, 0x013FAF18u);
    g->min_y = *(int32_t *)va(ow_exe_base, 0x013FAF10u);
    g->max_y = *(int32_t *)va(ow_exe_base, 0x013FAF4Cu);
    g->stamp = *(uint32_t *)va(ow_exe_base, 0x0052D3ECu);
    g->mmx = *(uint32_t *)va(ow_exe_base, 0x0052D3DCu);
    g->mode = *(uint32_t *)va(ow_exe_base, 0x0052D42Cu);
}

int32_t __watcall ow_textured_queue_win32(void);
#pragma aux ow_textured_queue_win32 "*"
int32_t __watcall ow_textured_queue_win32(void)
{
    ow_textured_queue_globals g;
    bind_textured_queue(&g);
    return ow_textured_queue(&g, &ow_game_render_ops);
}

static void bind_sw_line(ow_sw_line_globals *g)
{
    g->target = *(uint8_t **)va(ow_exe_base, 0x01329B14u);
    g->pitch = *(int32_t *)va(ow_exe_base, 0x01329B10u);
    g->color = va(ow_exe_base, 0x013FAF6Eu);
    g->view = *(uint8_t **)va(ow_exe_base, 0x013FAF5Cu);
    g->offsets = va(ow_exe_base, 0x013A1EC8u);
    g->tiles = va(ow_exe_base, 0x013A6DC8u);
}

uint64_t __watcall ow_sw_line_win32(int32_t, int32_t, int32_t, int32_t);
#pragma aux ow_sw_line_win32 "*"
uint64_t __watcall ow_sw_line_win32(int32_t x0, int32_t y0,
                                     int32_t x1, int32_t y1)
{
    ow_sw_line_globals g;
    bind_sw_line(&g);
    return ow_sw_line(x0, y0, x1, y1, &g);
}

uint64_t __watcall ow_sw_line_alt_win32(int32_t, int32_t, int32_t, int32_t);
#pragma aux ow_sw_line_alt_win32 "*"
uint64_t __watcall ow_sw_line_alt_win32(int32_t x0, int32_t y0,
                                         int32_t x1, int32_t y1)
{
    ow_sw_line_globals g;
    bind_sw_line(&g);
    return ow_sw_line_alt(x0, y0, x1, y1, &g);
}

static void bind_sw_perspective(ow_sw_perspective_globals *g)
{
    g->state = va(ow_exe_base, 0x013FADD0u);
    g->settings = va(ow_exe_base, 0x0052D3DCu);
    g->tiles = va(ow_exe_base, 0x013A6DC8u);
    g->rows = va(ow_exe_base, 0x01361AB0u);
    g->offsets = va(ow_exe_base, 0x013A1EC0u);
    g->view = *(uint8_t **)va(ow_exe_base, 0x013FAF5Cu);
    g->regular = (uint32_t *)va(ow_exe_base, 0x0135C6B0u);
    g->overlap = (uint32_t *)va(ow_exe_base, 0x013572B0u);
}

int32_t __watcall ow_sw_perspective_lit_win32(void);
#pragma aux ow_sw_perspective_lit_win32 "*"
int32_t __watcall ow_sw_perspective_lit_win32(void)
{
    ow_sw_perspective_globals g;
    bind_sw_perspective(&g);
    return ow_sw_perspective_lit(&g, &ow_game_render_ops);
}

int32_t __watcall ow_sw_perspective_simple_win32(void);
#pragma aux ow_sw_perspective_simple_win32 "*"
int32_t __watcall ow_sw_perspective_simple_win32(void)
{
    ow_sw_perspective_globals g;
    bind_sw_perspective(&g);
    return ow_sw_perspective_simple(&g, &ow_game_render_ops);
}

int32_t __watcall ow_sw_perspective_mask_win32(void);
#pragma aux ow_sw_perspective_mask_win32 "*"
int32_t __watcall ow_sw_perspective_mask_win32(void)
{
    ow_sw_perspective_globals g;
    bind_sw_perspective(&g);
    return ow_sw_perspective_mask(&g, &ow_game_render_ops);
}

static void bind_sw_texels(ow_sw_texel_globals *g)
{
    g->target = *(uint8_t **)va(ow_exe_base, 0x01329B14u);
    g->texture = *(uint8_t **)va(ow_exe_base, 0x013FAE58u);
    g->queue = *(uint32_t **)va(ow_exe_base, 0x0052D3E8u);
    g->count = *(int32_t *)va(ow_exe_base, 0x013FAF18u);
    g->u_mask = *(uint32_t *)va(ow_exe_base, 0x013FAE0Cu);
    g->v_mask = *(uint32_t *)va(ow_exe_base, 0x013FADFCu);
    g->pitch = *(uint32_t *)va(ow_exe_base, 0x013FAE50u);
    g->after = *(uint32_t *)va(ow_exe_base, 0x013FAE3Cu);
    g->skip = *(uint32_t *)va(ow_exe_base, 0x013FAE48u);
    g->keyed = (*(uint8_t *)va(ow_exe_base, 0x013FAE24u) & 8) != 0;
}

uint32_t __watcall ow_sw_draw_mmx_mode_win32(uint32_t eax);
#pragma aux ow_sw_draw_mmx_mode_win32 "*"
uint32_t __watcall ow_sw_draw_mmx_mode_win32(uint32_t eax)
{
    ow_sw_texel_globals g;
    bind_sw_texels(&g);
    ow_sw_draw_texture(&g, 1, 1);
    solid_end_mmx();
    return eax;
}

uint32_t __watcall ow_sw_draw_mmx_win32(uint32_t eax);
#pragma aux ow_sw_draw_mmx_win32 "*"
uint32_t __watcall ow_sw_draw_mmx_win32(uint32_t eax)
{
    ow_sw_texel_globals g;
    bind_sw_texels(&g);
    ow_sw_draw_texture(&g, 1, 0);
    solid_end_mmx();
    return eax;
}

uint32_t __watcall ow_sw_draw_scalar_mode_win32(uint32_t eax);
#pragma aux ow_sw_draw_scalar_mode_win32 "*"
uint32_t __watcall ow_sw_draw_scalar_mode_win32(uint32_t eax)
{
    ow_sw_texel_globals g;
    bind_sw_texels(&g);
    ow_sw_draw_texture(&g, 0, 1);
    return eax;
}

uint32_t __watcall ow_sw_draw_scalar_win32(uint32_t eax);
#pragma aux ow_sw_draw_scalar_win32 "*"
uint32_t __watcall ow_sw_draw_scalar_win32(uint32_t eax)
{
    ow_sw_texel_globals g;
    bind_sw_texels(&g);
    ow_sw_draw_texture(&g, 0, 0);
    return eax;
}

static void bind_sw_raster(ow_sw_raster_globals *g)
{
    g->state = va(ow_exe_base, 0x013FADD0u);
    g->settings = va(ow_exe_base, 0x0052D3DCu);
    g->target = *(uint8_t **)va(ow_exe_base, 0x01329B14u);
    g->regular = (uint32_t *)va(ow_exe_base, 0x0135C6B0u);
    g->overlap = (uint32_t *)va(ow_exe_base, 0x013572B0u);
    g->dither = va(ow_exe_base, 0x013566B0u);
}

uint32_t __watcall ow_sw_draw_lit_win32(uint32_t eax);
#pragma aux ow_sw_draw_lit_win32 "*"
uint32_t __watcall ow_sw_draw_lit_win32(uint32_t eax)
{
    ow_sw_raster_globals g;
    bind_sw_raster(&g);
    return ow_sw_draw_lit(eax, &g);
}

uint32_t __watcall ow_sw_draw_overlap_win32(uint32_t eax);
#pragma aux ow_sw_draw_overlap_win32 "*"
uint32_t __watcall ow_sw_draw_overlap_win32(uint32_t eax)
{
    ow_sw_raster_globals g;
    bind_sw_raster(&g);
    return ow_sw_draw_overlap(eax, &g);
}

uint32_t __watcall ow_sw_draw_mask_win32(uint32_t eax);
#pragma aux ow_sw_draw_mask_win32 "*"
uint32_t __watcall ow_sw_draw_mask_win32(uint32_t eax)
{
    ow_sw_raster_globals g;
    bind_sw_raster(&g);
    return ow_sw_draw_mask(eax, &g);
}

static void bind_sw_packet(ow_sw_packet_globals *g)
{
    g->state = (uint32_t *)va(ow_exe_base, 0x013FADC8u);
    g->stamp = (uint32_t *)va(ow_exe_base, 0x0052D3ECu);
    g->edges = va(ow_exe_base, 0x013A1FC0u);
    g->textures = va(ow_exe_base, 0x012888F8u);
    g->materials = va(ow_exe_base, 0x013290BCu);
    g->light = *(uint32_t *)va(ow_exe_base, 0x0052D410u);
    g->mode = *(uint32_t *)va(ow_exe_base, 0x0052D1F0u);
}

int32_t __watcall ow_packet_submit_software_win32(const uint8_t *packet);
#pragma aux ow_packet_submit_software_win32 "*"
int32_t __watcall ow_packet_submit_software_win32(const uint8_t *packet)
{
    ow_sw_packet_globals g;
    bind_sw_packet(&g);
    return ow_packet_submit_software(packet, &g, &ow_game_render_ops);
}

static void bind_edge_scan(ow_edge_scan_globals *g)
{
    g->tiles = *(uint8_t **)va(ow_exe_base, 0x0052D3E0u);
    g->rows = *(uint8_t **)va(ow_exe_base, 0x0052D3E4u);
    g->offsets = *(uint8_t **)va(ow_exe_base, 0x0052D3F4u);
    g->masks = *(uint8_t **)va(ow_exe_base, 0x0052D3F8u);
    g->bounds = *(uint8_t **)va(ow_exe_base, 0x013FAE2Cu);
    g->flags = *(uint8_t **)va(ow_exe_base, 0x013FAE30u);
    g->view = *(uint8_t **)va(ow_exe_base, 0x013FAF5Cu);
    g->stamp = *(uint32_t *)va(ow_exe_base, 0x0052D3ECu);
    g->min_y = (int32_t *)va(ow_exe_base, 0x013FAF10u);
    g->max_y = (int32_t *)va(ow_exe_base, 0x013FAF4Cu);
    g->covered = (uint32_t *)va(ow_exe_base, 0x013FAE60u);
}

uint8_t *__watcall ow_edge_scan_win32(uint8_t *edge);
#pragma aux ow_edge_scan_win32 "*"
uint8_t *__watcall ow_edge_scan_win32(uint8_t *edge)
{
    ow_edge_scan_globals g;
    bind_edge_scan(&g);
    return ow_edge_scan(edge, &g);
}

static int32_t win_draw_primitive(void *dev, int32_t primitive,
                                   int32_t vertex_type, const void *data,
                                   uint32_t count, uint32_t flags)
{
    typedef int32_t (OW_STD *draw_fn)(void *, int32_t, int32_t,
                                      const void *, uint32_t, uint32_t);
    void **vt = *(void ***)dev;
    return ((draw_fn)vt[0x74 / 4])(dev, primitive, vertex_type, data, count, flags);
}

static void bind_d3d_packets(ow_d3d_packet_globals *g)
{
    g->state = va(ow_exe_base, 0x01355B30u);
    g->handles = va(ow_exe_base, 0x012858F8u);
    g->textures = va(ow_exe_base, 0x012888F8u);
    g->ops = &ow_game_d3d_ops;
    g->draw = win_draw_primitive;
}

uint64_t __watcall ow_packet_submit_d3d_win32(uint8_t *display, const uint8_t *packet, int32_t ecx);
#pragma aux ow_packet_submit_d3d_win32 "*"
uint64_t __watcall ow_packet_submit_d3d_win32(uint8_t *display, const uint8_t *packet, int32_t ecx)
{
    ow_d3d_packet_globals g;
    /* The unknown-kind exit at 4F297B retains the modified DL.
     * DrawPrimitive callers consume only EAX. */
    uint32_t edx = ((uint32_t)(uintptr_t)packet & ~255u) | (packet[7] & 2);
    if (ow_p3_ren_active()) {
        int32_t gw = (display != NULL) ? *(const int32_t *)(display + 0x58) : 640;
        int32_t gh = (display != NULL) ? *(const int32_t *)(display + 0x5C) : 480;
        ow_p3_ren_submit_packet(packet, gw, gh);
    }
    bind_d3d_packets(&g);
    return ((uint64_t)edx << 32)
         | (uint32_t)ow_packet_submit_d3d(display, packet, ecx, &g);
}

int32_t __watcall ow_d3d_set_blend_win32(const uint8_t *obj, int32_t mode, int32_t ecx);
#pragma aux ow_d3d_set_blend_win32 "*"
int32_t __watcall ow_d3d_set_blend_win32(const uint8_t *obj, int32_t mode, int32_t ecx)
{
    return ow_d3d_set_blend(obj, mode, ecx,
                     (void *)va(ow_exe_base, 0x01355B30u),
                            *(int32_t *)(void *)va(ow_exe_base, 0x01355BA8u), &ow_game_d3d_ops);
}

int32_t __watcall ow_impact_reset_win32(void);
#pragma aux ow_impact_reset_win32 "*"
int32_t __watcall ow_impact_reset_win32(void)
{
    return ow_impact_reset(va(ow_exe_base, 0x0064A950u));
}

int32_t __watcall ow_impact_first_free_win32(void);
#pragma aux ow_impact_first_free_win32 "*"
int32_t __watcall ow_impact_first_free_win32(void)
{
    return ow_impact_first_free(va(ow_exe_base, 0x0064A950u));
}

uint64_t __watcall ow_impact_spawn_win32(int32_t count, int32_t type, const uint8_t *xyz);
#pragma aux ow_impact_spawn_win32 "*"
uint64_t __watcall ow_impact_spawn_win32(int32_t count, int32_t type, const uint8_t *xyz)
{
    return ow_impact_spawn(count, type, xyz, va(ow_exe_base, 0x0064A950u),
                           &ow_game_sound_ops);
}

int32_t __watcall ow_impact_step_win32(int32_t eax);
#pragma aux ow_impact_step_win32 "*"
int32_t __watcall ow_impact_step_win32(int32_t eax)
{
    return ow_impact_step(eax, va(ow_exe_base, 0x0064A950u),
                          va(ow_exe_base, 0x0064A90Cu), &ow_game_sound_ops);
}

uint64_t __watcall ow_impact_draw_win32(int32_t renderer);
#pragma aux ow_impact_draw_win32 "*"
uint64_t __watcall ow_impact_draw_win32(int32_t renderer)
{
    return ow_impact_draw(renderer, va(ow_exe_base, 0x0064A950u),
                          va(ow_exe_base, 0x0064A90Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_node_cycle_win32(uint8_t *node);
#pragma aux ow_node_cycle_win32 "*"
int32_t __watcall ow_node_cycle_win32(uint8_t *node)
{
    return ow_node_cycle(node, *(uint16_t *)va(ow_exe_base, 0x012D6A58u),
                            &ow_game_render_ops);
}

int32_t __watcall ow_node_bounce_win32(uint8_t *node);
#pragma aux ow_node_bounce_win32 "*"
int32_t __watcall ow_node_bounce_win32(uint8_t *node)
{
    return ow_node_bounce(node, *(uint16_t *)va(ow_exe_base, 0x012D6A58u),
                            &ow_game_render_ops);
}

int32_t __watcall ow_node_random_win32(uint8_t *node);
#pragma aux ow_node_random_win32 "*"
int32_t __watcall ow_node_random_win32(uint8_t *node)
{
    return ow_node_random(node, *(uint16_t *)va(ow_exe_base, 0x012D6A58u),
                            &ow_game_render_ops);
}

int32_t __watcall ow_node_weighted_win32(uint8_t *node);
#pragma aux ow_node_weighted_win32 "*"
int32_t __watcall ow_node_weighted_win32(uint8_t *node)
{
    return ow_node_weighted(node, *(uint16_t *)va(ow_exe_base, 0x012D6A58u),
                            &ow_game_render_ops);
}

uint64_t __watcall ow_node_delay_win32(uint8_t *node, int32_t active);
#pragma aux ow_node_delay_win32 "*"
uint64_t __watcall ow_node_delay_win32(uint8_t *node, int32_t active)
{
    return ow_node_delay(node, active, &ow_game_render_ops);
}

uint64_t __watcall ow_node_command_win32(uint8_t *node, int32_t command);
#pragma aux ow_node_command_win32 "*"
uint64_t __watcall ow_node_command_win32(uint8_t *node, int32_t command)
{
    return ow_node_command(node, command, *(uint16_t *)va(ow_exe_base, 0x012D6A58u),
                           &ow_game_render_ops);
}

int32_t __watcall ow_view_parameters_win32(void);
#pragma aux ow_view_parameters_win32 "*"
int32_t __watcall ow_view_parameters_win32(void)
{
    return ow_view_parameters((uint32_t)(uintptr_t)va(ow_exe_base, 0x012D6D6Cu),
                              *(int32_t *)va(ow_exe_base, 0x012D7334u));
}

int32_t __watcall ow_view_slot_free_win32(void);
#pragma aux ow_view_slot_free_win32 "*"
int32_t __watcall ow_view_slot_free_win32(void)
{
    return (int32_t)(uintptr_t)ow_view_slot_free(va(ow_exe_base, 0x01329050u));
}

uint64_t __watcall ow_surface_lock_win32(uint8_t *display, void *selected,
                                         uint32_t *out_target, uint32_t *out_pitch,
                                         void *rect);
#pragma aux ow_surface_lock_win32 "*"
uint64_t __watcall ow_surface_lock_win32(uint8_t *display, void *selected,
                                         uint32_t *out_target, uint32_t *out_pitch,
                                         void *rect)
{
    return ow_surface_lock(display, selected, out_target, out_pitch, rect,
                           (uint32_t *)va(ow_exe_base, 0x01329B14u),
                           (uint32_t *)va(ow_exe_base, 0x01329B10u),
                           &ow_game_bucket_surface, &ow_game_render_ops);
}

int32_t __watcall ow_surface_unlock_win32(const uint8_t *display, void *selected,
                                          void *address);
#pragma aux ow_surface_unlock_win32 "*"
static void p3_mirror_locked_backbuffer(const uint8_t *display)
{
    uint32_t target = *(const uint32_t *)va(ow_exe_base, 0x01329B14u);
    uint32_t pitch = *(const uint32_t *)va(ow_exe_base, 0x01329B10u);
    int32_t w = (display != NULL) ? *(const int32_t *)(display + 0x58) : 640;
    int32_t h = (display != NULL) ? *(const int32_t *)(display + 0x5C) : 480;
    int32_t d3d = *(const int32_t *)va(ow_exe_base, 0x01355BB4u);
    if (target != 0u && pitch != 0u) {
        ow_p3_ren_mirror_backbuffer((const uint16_t *)(uintptr_t)target,
                                    w, h, (int32_t)pitch, d3d);
    }
}

int32_t __watcall ow_surface_unlock_win32(const uint8_t *display, void *selected,
                                          void *address)
{
    if (selected == NULL && ow_p3_ren_active())
        p3_mirror_locked_backbuffer(display);
    return ow_surface_unlock(display, selected, address,
                             (uint32_t *)va(ow_exe_base, 0x01329B14u),
                             &ow_game_bucket_surface);
}

int32_t __watcall ow_backbuffer_lock_win32(void);
#pragma aux ow_backbuffer_lock_win32 "*"
int32_t __watcall ow_backbuffer_lock_win32(void)
{
    return ow_backbuffer_lock(va(ow_exe_base, 0x01353B38u),
                              (uint32_t *)va(ow_exe_base, 0x01329B14u),
                              (uint32_t *)va(ow_exe_base, 0x01329B10u),
                              &ow_game_bucket_surface, &ow_game_render_ops);
}

int32_t __watcall ow_backbuffer_unlock_win32(void);
#pragma aux ow_backbuffer_unlock_win32 "*"
int32_t __watcall ow_backbuffer_unlock_win32(void)
{
    if (ow_p3_ren_active())
        p3_mirror_locked_backbuffer(va(ow_exe_base, 0x01353B38u));
    return ow_backbuffer_unlock(va(ow_exe_base, 0x01353B38u),
                                (uint32_t *)va(ow_exe_base, 0x01329B14u),
                                &ow_game_bucket_surface);
}

int32_t __watcall ow_buckets_device_win32(uint8_t *heads, int32_t edi);
#pragma aux ow_buckets_device_win32 "*"
int32_t __watcall ow_buckets_device_win32(uint8_t *heads, int32_t edi)
{
    return ow_buckets_device(heads, edi, va(ow_exe_base, 0x01353B38u),
                             &ow_game_render_ops);
}

int32_t __watcall ow_packet_device_win32(uint8_t *packet, int32_t ecx_in);
#pragma aux ow_packet_device_win32 "*"
int32_t __watcall ow_packet_device_win32(uint8_t *packet, int32_t ecx_in)
{
    return ow_packet_device(packet, va(ow_exe_base, 0x01353B38u),
                            ecx_in, &ow_game_render_ops);
}

uint64_t __watcall ow_buckets_d3d_win32(uint8_t *unused, uint8_t *heads, int32_t edi);
#pragma aux ow_buckets_d3d_win32 "*"
uint64_t __watcall ow_buckets_d3d_win32(uint8_t *unused, uint8_t *heads, int32_t edi)
{
    (void)unused;
    return ow_buckets_d3d(heads, edi, va(ow_exe_base, 0x01353B38u),
                          &ow_game_render_ops);
}

uint64_t __watcall ow_buckets_begin_win32(uint8_t *owner, int32_t count);
#pragma aux ow_buckets_begin_win32 "*"
uint64_t __watcall ow_buckets_begin_win32(uint8_t *owner, int32_t count)
{
    return ow_buckets_begin(owner, count,
                            (uint8_t **)va(ow_exe_base, 0x01355BC0u),
                            &ow_game_render_ops);
}

uint64_t __watcall ow_buckets_begin_alt_win32(uint8_t *owner, int32_t count);
#pragma aux ow_buckets_begin_alt_win32 "*"
uint64_t __watcall ow_buckets_begin_alt_win32(uint8_t *owner, int32_t count)
{
    return ow_buckets_begin(owner, count,
                            (uint8_t **)va(ow_exe_base, 0x01355BC0u),
                            &ow_game_render_ops);
}

uint64_t __watcall ow_buckets_reverse_win32(uint8_t *owner, int32_t count);
#pragma aux ow_buckets_reverse_win32 "*"
uint64_t __watcall ow_buckets_reverse_win32(uint8_t *owner, int32_t count)
{
    return ow_buckets_reverse(owner, count, (uint8_t **)va(ow_exe_base, 0x01355BC0u));
}

uint64_t __watcall ow_buckets_forward_win32(uint8_t *owner, int32_t count);
#pragma aux ow_buckets_forward_win32 "*"
uint64_t __watcall ow_buckets_forward_win32(uint8_t *owner, int32_t count)
{
    return ow_buckets_forward(owner, count,
                              (uint8_t **)va(ow_exe_base, 0x01355BC0u),
                              &ow_game_render_ops);
}

int32_t __watcall ow_packet_draw_win32(uint8_t *packet, int32_t ecx_in);
#pragma aux ow_packet_draw_win32 "*"
int32_t __watcall ow_packet_draw_win32(uint8_t *packet, int32_t ecx_in)
{
    return ow_packet_draw(packet, va(ow_exe_base, 0x01353B38u),
                          ecx_in, &ow_game_render_ops);
}

int32_t __watcall ow_buckets_draw_win32(uint8_t *heads, int32_t edi);
#pragma aux ow_buckets_draw_win32 "*"
int32_t __watcall ow_buckets_draw_win32(uint8_t *heads, int32_t edi)
{
    return ow_buckets_draw(heads, edi, va(ow_exe_base, 0x01353B38u),
                           &ow_game_render_ops);
}

static void ow_qmixer_globals_fill(ow_qmixer_globals *g)
{
    g->disabled = (const uint8_t *)va(ow_exe_base, 0x01285594u);
    g->slots = (int32_t *)va(ow_exe_base, 0x012855B8u);
    g->session = (const int32_t *)va(ow_exe_base, 0x00FA38C8u);
    g->channel = (const int32_t *)va(ow_exe_base, 0x00FA38C4u);
    g->polar_pos = (const int32_t *)va(ow_exe_base, 0x012857A0u);
    g->error_shown = (uint8_t *)va(ow_exe_base, 0x00FA3724u);
    g->volume = (const int32_t *)va(ow_exe_base, 0x013FAFDCu);
    g->free_callback = (void *)va(ow_exe_base, 0x004D2FF8u);
}

int32_t __watcall ow_snd_load_4d2f20_win32(int32_t obj, const char *path, int32_t id);
#pragma aux ow_snd_load_4d2f20_win32 "*"
int32_t __watcall ow_snd_load_4d2f20_win32(int32_t obj, const char *path, int32_t id)
{
    ow_qmixer_globals g;
    if (ow_p3_audio_active()) {
        return ow_p3_audio_voice_load(path, id);
    }
    ow_qmixer_globals_fill(&g);
    return ow_snd_load_4d2f20(obj, path, id, &g,
                              &ow_game_qmixer_ops,
                              &ow_game_sound_ops);
}

void __watcall ow_snd_free_4d31d4_win32(int32_t unused_eax, int32_t slot);
#pragma aux ow_snd_free_4d31d4_win32 "*"
void __watcall ow_snd_free_4d31d4_win32(int32_t unused_eax, int32_t slot)
{
    ow_qmixer_globals g;
    (void)unused_eax;
    if (ow_p3_audio_active()) {
        ow_p3_audio_voice_free(slot);
        return;
    }
    ow_qmixer_globals_fill(&g);
    ow_snd_free_4d31d4(slot, &g, &ow_game_qmixer_ops,
                       &ow_game_sound_ops);
}

int32_t __watcall ow_snd_channel_done_4d32ac_win32(void);
#pragma aux ow_snd_channel_done_4d32ac_win32 "*"
int32_t __watcall ow_snd_channel_done_4d32ac_win32(void)
{
    ow_qmixer_globals g;
    if (ow_p3_audio_active()) {
        return ow_p3_audio_voice_is_done();
    }
    ow_qmixer_globals_fill(&g);
    return ow_snd_channel_done_4d32ac(&g, &ow_game_qmixer_ops);
}

void __stdcall ow_snd_free_callback_4d2ff8_win32(int32_t a1, int32_t a2, int32_t slot);
#pragma aux ow_snd_free_callback_4d2ff8_win32 "*"
void __stdcall ow_snd_free_callback_4d2ff8_win32(int32_t a1, int32_t a2, int32_t slot)
{
    ow_qmixer_globals g;
    ow_qmixer_globals_fill(&g);
    ow_snd_free_callback_4d2ff8(a1, a2, slot, &g,
                                &ow_game_qmixer_ops,
                                &ow_game_sound_ops);
}

int32_t __watcall ow_snd_play_4d32e0_win32(int32_t obj, int32_t id);
#pragma aux ow_snd_play_4d32e0_win32 "*"
int32_t __watcall ow_snd_play_4d32e0_win32(int32_t obj, int32_t id)
{
    ow_qmixer_globals g;
    if (ow_p3_audio_active()) {
        (void)ow_p3_audio_voice_play(id);
        return obj;
    }
    ow_qmixer_globals_fill(&g);
    return ow_snd_play_4d32e0(obj, id, &g, &ow_game_qmixer_ops,
                              &ow_game_sound_ops);
}

void __watcall ow_snd_stop_4d34f0_win32(void);
#pragma aux ow_snd_stop_4d34f0_win32 "*"
void __watcall ow_snd_stop_4d34f0_win32(void)
{
    ow_qmixer_globals g;
    if (ow_p3_audio_active()) {
        ow_p3_audio_voice_stop();
        return;
    }
    ow_qmixer_globals_fill(&g);
    ow_snd_stop_4d34f0(&g, &ow_game_qmixer_ops,
                       &ow_game_sound_ops);
}

/* batch 171: mission setup/cleanup, control destructors, scrollbar setup,
 * CD audio stop/query helpers, and in-game pause menu initialization. */
static int32_t game_qmix_activate(int32_t session, int32_t active)
{
    return (*(ow_qmix_i2_fn *)va(ow_exe_base, 0x01410910u))(session, active);
}

static int32_t game_sound_set_active(int32_t eax_in, int32_t active)
{
    ow_qmixer_globals g;
    ow_qmixer_globals_fill(&g);
    return ow_sound_set_active(eax_in, active,
                               (int32_t *)va(ow_exe_base, 0x01285598u),
                               game_qmix_activate, &g, &ow_game_qmixer_ops,
                               &ow_game_sound_ops);
}

int32_t __watcall ow_sound_activate_win32(int32_t eax_in);
#pragma aux ow_sound_activate_win32 "*"
int32_t __watcall ow_sound_activate_win32(int32_t eax_in)
{
    return game_sound_set_active(eax_in, 1);
}

int32_t __watcall ow_sound_deactivate_win32(int32_t eax_in);
#pragma aux ow_sound_deactivate_win32 "*"
int32_t __watcall ow_sound_deactivate_win32(int32_t eax_in)
{
    return game_sound_set_active(eax_in, 0);
}

/* Capture EDX as well as EAX from the two-register destructor calls. */
typedef uint64_t (__watcall *ow_control_drop_fn)(uint32_t, uint32_t);

static uint64_t game_control_drop_regs(uint32_t addr, uint32_t eax, uint32_t edx)
{
    return ((ow_control_drop_fn)va(ow_exe_base, addr))(eax, edx);
}

static uint64_t game_control_drop_pointer(uint32_t target, uint32_t eax,
                                          uint32_t edx)
{
    return ((ow_control_drop_fn)(uintptr_t)target)(eax, edx);
}

static const ow_control_dtor_ops ow_game_control_dtor_ops = {
    game_control_drop_regs, game_control_drop_pointer
};

uint64_t __watcall ow_control_pictures_dtor_win32(uint8_t *pictures);
#pragma aux ow_control_pictures_dtor_win32 "*"
uint64_t __watcall ow_control_pictures_dtor_win32(uint8_t *pictures)
{
    return ow_control_pictures_dtor(pictures, &ow_game_control_dtor_ops);
}

uint64_t __watcall ow_textbox_dtor_win32(uint8_t *record, uint32_t flags);
#pragma aux ow_textbox_dtor_win32 "*"
uint64_t __watcall ow_textbox_dtor_win32(uint8_t *record, uint32_t flags)
{
    return ow_textbox_dtor(
        record, flags, (uint32_t)(uintptr_t)va(ow_exe_base, 0x00527184u),
        (uint32_t)(uintptr_t)va(ow_exe_base, 0x00526D5Cu),
        &ow_game_control_dtor_ops);
}

typedef int32_t (__watcall *ow_live_obj_dtor_fn)(uint32_t, uint32_t);

static int32_t game_live_object_dtor(uint32_t fn, uint32_t obj, uint32_t flags)
{
    return ((ow_live_obj_dtor_fn)(uintptr_t)fn)(obj, flags);
}

int32_t __watcall ow_live_object_release_win32(int32_t eax_in);
#pragma aux ow_live_object_release_win32 "*"
int32_t __watcall ow_live_object_release_win32(int32_t eax_in)
{
    return ow_live_object_release(
        eax_in, (uint32_t *)va(ow_exe_base, 0x0071B878u),
        (const int32_t *)va(ow_exe_base, 0x0071BC60u),
        game_live_object_dtor);
}

typedef int32_t (OW_STD *ow_term_thread_fn)(uint32_t, uint32_t);
typedef uint32_t (OW_STD *ow_mci_cmd_fn)(uint32_t, uint32_t, uint32_t, void *);
typedef int32_t (OW_STD *ow_mci_err_fn)(uint32_t, char *, uint32_t);

static int32_t game_terminate_thread(uint32_t handle, uint32_t code)
{
    return (*(ow_term_thread_fn *)va(ow_exe_base, 0x014106C0u))(handle, code);
}

static uint32_t game_mci_send_command(uint32_t dev, uint32_t msg,
                                      uint32_t flags, void *parms)
{
    return (*(ow_mci_cmd_fn *)va(ow_exe_base, 0x01410540u))(dev, msg, flags,
                                                            parms);
}

static int32_t game_mci_get_error_string(uint32_t err, char *buf, uint32_t len)
{
    return (*(ow_mci_err_fn *)va(ow_exe_base, 0x0141053Cu))(err, buf, len);
}

static const ow_cd_audio_ops ow_game_cd_audio_ops = {
    game_terminate_thread, game_mci_send_command, game_mci_get_error_string
};

int32_t __watcall ow_music_stop_win32(void);
#pragma aux ow_music_stop_win32 "*"
int32_t __watcall ow_music_stop_win32(void)
{
    return ow_music_stop((int32_t *)va(ow_exe_base, 0x00F8C028u),
                         (int32_t *)va(ow_exe_base, 0x00F8C1D4u),
                         (uint8_t *)va(ow_exe_base, 0x00F8C080u),
                         (uint32_t)(uintptr_t)va(ow_exe_base, 0x00A045B8u),
                         &ow_game_sound_ops);
}

int32_t __watcall ow_cd_music_stop_win32(void);
#pragma aux ow_cd_music_stop_win32 "*"
int32_t __watcall ow_cd_music_stop_win32(void)
{
    if (ow_p3_audio_active()) {
        return ow_p3_audio_cd_command(5u, 0);
    }
    return ow_cd_music_stop((uint8_t *)va(ow_exe_base, 0x0135631Cu),
                            &ow_game_sound_ops);
}

int32_t __watcall ow_cd_audio_command_win32(uint8_t *cd_obj, int32_t cmd);
#pragma aux ow_cd_audio_command_win32 "*"
int32_t __watcall ow_cd_audio_command_win32(uint8_t *cd_obj, int32_t cmd)
{
    if (ow_p3_audio_active()) {
        return ow_p3_audio_cd_command_obj(cd_obj, (uint32_t)(uint8_t)cmd);
    }
    return ow_cd_audio_command(cd_obj, (uint8_t)cmd,
                               &ow_game_cd_audio_ops, &ow_game_sound_ops);
}

uint64_t __watcall ow_cd_has_audio_tracks_win32(const uint8_t *cd_obj,
                                                int32_t *out);
#pragma aux ow_cd_has_audio_tracks_win32 "*"
uint64_t __watcall ow_cd_has_audio_tracks_win32(const uint8_t *cd_obj,
                                                int32_t *out)
{
    return ow_cd_has_audio_tracks(cd_obj, out, &ow_game_cd_audio_ops);
}

uint8_t * __watcall ow_listbox_scrollbar_setup_win32(uint8_t *record);
#pragma aux ow_listbox_scrollbar_setup_win32 "*"
uint8_t * __watcall ow_listbox_scrollbar_setup_win32(uint8_t *record)
{
    return ow_listbox_scrollbar_setup(record, &ow_game_spt_ctor_ops);
}

uint8_t * __watcall ow_listview_scrollbar_setup_win32(uint8_t *record);
#pragma aux ow_listview_scrollbar_setup_win32 "*"
uint8_t * __watcall ow_listview_scrollbar_setup_win32(uint8_t *record)
{
    return ow_listview_scrollbar_setup(record, &ow_game_spt_ctor_ops);
}

int32_t __watcall ow_display_mode_count_win32(void);
#pragma aux ow_display_mode_count_win32 "*"
int32_t __watcall ow_display_mode_count_win32(void)
{
    return ow_display_mode_count((const int32_t *)va(ow_exe_base, 0x01353BD8u));
}

typedef int32_t (OW_STD *ow_lstrlen_fn)(const char *);
typedef int32_t (OW_STD *ow_text_extent_fn)(int32_t, const char *, int32_t,
                                            int32_t *);

static int32_t game_lstrlen_a(const char *text)
{
    return (*(ow_lstrlen_fn *)va(ow_exe_base, 0x014106E4u))(text);
}

static int32_t game_text_extent_a(int32_t hdc, const char *text, int32_t len,
                                  int32_t *size_xy)
{
    return (*(ow_text_extent_fn *)va(ow_exe_base, 0x01410218u))(hdc, text, len,
                                                                size_xy);
}

static const ow_font_height_ops ow_game_font_height_ops = {
    game_lstrlen_a, game_text_extent_a, game_tu_call_regs
};

int32_t __watcall ow_font_text_height_win32(int32_t unused_font,
                                            const char *text);
#pragma aux ow_font_text_height_win32 "*"
int32_t __watcall ow_font_text_height_win32(int32_t unused_font,
                                            const char *text)
{
    (void)unused_font;
    return ow_font_text_height((uint8_t *)va(ow_exe_base, 0x01353B38u),
                               text, &ow_game_font_height_ops);
}

int32_t __watcall ow_cd_music_available_win32(void);
#pragma aux ow_cd_music_available_win32 "*"
int32_t __watcall ow_cd_music_available_win32(void)
{
    return ow_cd_music_available(
        (uint8_t *)va(ow_exe_base, 0x0135631Cu),
        (const int32_t *)va(ow_exe_base, 0x01356340u),
        (const int32_t *)va(ow_exe_base, 0x00F8C094u),
        &ow_game_sound_ops);
}

int32_t __watcall ow_mission_menu_init_win32(void);
#pragma aux ow_mission_menu_init_win32 "*"
int32_t __watcall ow_mission_menu_init_win32(void)
{
    ow_mission_menu_init_globals g;
    g.string_handle_slot = (void *const *)va(ow_exe_base, 0x012B20F8u);
    g.shortcut_keys = (uint8_t *)va(ow_exe_base, 0x007207C8u);
    g.menu_main = (uint8_t *)va(ow_exe_base, 0x0052858Cu);
    g.menu_audio = (uint8_t *)va(ow_exe_base, 0x00720E40u);
    g.tpl_audio_cd = (const uint8_t *)va(ow_exe_base, 0x00526A2Cu);
    g.tpl_audio_nocd = (const uint8_t *)va(ow_exe_base, 0x0052679Cu);
    g.cb_audio_cd = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0046DA2Cu);
    g.cb_audio_nocd = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0046DAD4u);
    g.menu_other[0] = (uint8_t *)va(ow_exe_base, 0x0052886Cu);
    g.menu_other[1] = (uint8_t *)va(ow_exe_base, 0x00528AFCu);
    g.menu_other[2] = (uint8_t *)va(ow_exe_base, 0x00528D8Cu);
    g.menu_other[3] = (uint8_t *)va(ow_exe_base, 0x0052901Cu);
    g.toggle_fog = (uint8_t *)va(ow_exe_base, 0x00720B00u);
    g.fog_val = (const int32_t *)va(ow_exe_base, 0x007207ECu);
    g.cb_fog = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0046D958u);
    g.toggle_music = (uint8_t *)va(ow_exe_base, 0x00720CA0u);
    g.music_val = (const int32_t *)va(ow_exe_base, 0x00F8C218u);
    g.cb_music = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0046DBC8u);
    g.menu_res = (uint8_t *)va(ow_exe_base, 0x00720960u);
    g.cb_res = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0046D540u);
    g.display_modes = (const uint8_t *)va(ow_exe_base, 0x01353BDCu);
    g.display_dev = (uint32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    g.font_obj = (uint32_t)(uintptr_t)va(ow_exe_base, 0x00720808u);
    g.audio_obj_slot = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    g.menu_x = (int32_t *)va(ow_exe_base, 0x007207F0u);
    g.menu_y = (int32_t *)va(ow_exe_base, 0x007207F4u);
    g.menu_active = (int32_t *)va(ow_exe_base, 0x007207F8u);
    g.menu_state_fc = (int32_t *)va(ow_exe_base, 0x007207FCu);
    g.menu_state_800 = (int32_t *)va(ow_exe_base, 0x00720800u);
    g.menu_state_804 = (int32_t *)va(ow_exe_base, 0x00720804u);
    g.menu_current = (uint32_t *)va(ow_exe_base, 0x00720950u);
    g.menu_item_h = (int32_t *)va(ow_exe_base, 0x00720954u);
    return ow_mission_menu_init(&g, &ow_game_sound_ops,
                                &ow_game_string_load_ops);
}

/* ---- Batch 172 adapters ---- */
typedef int32_t (OW_STD *ow_close_handle_iat_fn)(uintptr_t);
typedef int32_t (OW_STD *ow_qmix_open_wave_iat_fn)(int32_t, const char *,
                                                   int32_t, int32_t);
typedef uint32_t (OW_STD *ow_select_obj_iat_fn)(int32_t, uint32_t);
typedef uint32_t (OW_STD *ow_set_color_iat_fn)(int32_t, uint32_t);
typedef int32_t (OW_STD *ow_set_bk_mode_iat_fn)(int32_t, int32_t);
typedef int32_t (OW_STD *ow_text_out_iat_fn)(int32_t, int32_t, int32_t,
                                             const char *, int32_t);
typedef int32_t (OW_STD *ow_lstrcpy_iat_fn)(char *, const char *);
typedef void (__watcall *ow_hud_vcall_172_fn)(uint32_t, uint32_t);

static void game_close_handle_172(uintptr_t handle)
{
    (void)(*(ow_close_handle_iat_fn *)va(ow_exe_base, 0x01410630u))(handle);
}

static const ow_file_size_ops ow_game_file_size_ops = {
    game_tu_call_regs, game_close_handle_172
};

uint32_t __watcall ow_file_size_win32(const char *path);
#pragma aux ow_file_size_win32 "*"
uint32_t __watcall ow_file_size_win32(const char *path)
{
    return ow_file_size(
        path, (void *const *)va(ow_exe_base, 0x00FA347Cu),
        (const int32_t *)va(ow_exe_base, 0x00FA3480u),
        &ow_game_file_size_ops);
}

static int32_t game_qmix_open_wave_172(int32_t session, const char *path,
                                       int32_t a3, int32_t flags)
{
    char resolved[OW_PHASE3_PATH_CAP];
    if (ow_p3_vfs_active() &&
        ow_p3_vfs_resolve_path(path, resolved, (uint32_t)sizeof resolved))
        path = resolved;
    return (*(ow_qmix_open_wave_iat_fn *)va(ow_exe_base, 0x01410944u))(
        session, path, a3, flags);
}

static const ow_qmix_open_wave_ops ow_game_qmix_open_wave_ops = {
    game_tu_call_regs, game_qmix_open_wave_172
};

int32_t __stdcall ow_qmix_open_wave_search_win32(int32_t obj, int32_t session,
                                                 const char *rel_path,
                                                 int32_t a3, int32_t flags);
#pragma aux ow_qmix_open_wave_search_win32 "*"
int32_t __stdcall ow_qmix_open_wave_search_win32(int32_t obj, int32_t session,
                                                 const char *rel_path,
                                                 int32_t a3, int32_t flags)
{
    ow_qmix_open_wave_globals g;
    (void)obj;
    g.disabled = (const uint8_t *)va(ow_exe_base, 0x01285594u);
    g.search_count = (const int32_t *)va(ow_exe_base, 0x00FA2B6Cu);
    g.dirs = (const char *const *)va(ow_exe_base, 0x00FA2B70u);
    g.types = (const int32_t *)va(ow_exe_base, 0x00FA2BD4u);
    return ow_qmix_open_wave_search(session, rel_path, a3, flags, &g,
                                    &ow_game_qmix_open_wave_ops);
}

int32_t __watcall ow_pickups_draw_win32(uint8_t *display_obj);
#pragma aux ow_pickups_draw_win32 "*"
int32_t __watcall ow_pickups_draw_win32(uint8_t *display_obj)
{
    ow_pickups_draw_globals g;
    g.count_word = (const int16_t *)va(ow_exe_base, 0x007210D0u);
    g.records = (uint8_t *)va(ow_exe_base, 0x00721158u);
    return ow_pickups_draw(display_obj, &g, &ow_game_sound_ops);
}

uint8_t *__watcall ow_nuke_clear_win32(uint8_t *nuke);
#pragma aux ow_nuke_clear_win32 "*"
uint8_t *__watcall ow_nuke_clear_win32(uint8_t *nuke)
{
    return ow_nuke_clear(nuke);
}

void __watcall ow_particles_step_win32(int32_t dt);
#pragma aux ow_particles_step_win32 "*"
void __watcall ow_particles_step_win32(int32_t dt)
{
    ow_particles_step(dt, (uint8_t *)va(ow_exe_base, 0x006488F8u),
                      &ow_game_sound_ops);
}

void __watcall ow_countdown_draw_win32(void);
#pragma aux ow_countdown_draw_win32 "*"
void __watcall ow_countdown_draw_win32(void)
{
    ow_countdown_draw_globals g;
    g.visible = (int32_t *)va(ow_exe_base, 0x0065716Cu);
    g.mins = (const int32_t *)va(ow_exe_base, 0x00657164u);
    g.secs = (const int32_t *)va(ow_exe_base, 0x00657168u);
    g.label = (const char *)va(ow_exe_base, 0x00657170u);
    g.fmt_countdown = (const char *)va(ow_exe_base, 0x00520EB0u);
    g.style = (uint8_t *)va(ow_exe_base, 0x0064AF48u);
    g.status_flag = (const uint8_t *)va(ow_exe_base, 0x0064AF44u);
    g.status_lines = (const char *)va(ow_exe_base, 0x00656DB0u);
    g.status_line5_a = (const char *)va(ow_exe_base, 0x00657030u);
    g.status_line5_b = (const char *)va(ow_exe_base, 0x006570B0u);
    ow_countdown_draw(&g, &ow_game_sound_ops);
}

static uint32_t game_select_object_172(int32_t hdc, uint32_t obj)
{
    return (*(ow_select_obj_iat_fn *)va(ow_exe_base, 0x0141022Cu))(hdc, obj);
}

static uint32_t game_set_bk_color_172(int32_t hdc, uint32_t color)
{
    return (*(ow_set_color_iat_fn *)va(ow_exe_base, 0x01410230u))(hdc, color);
}

static uint32_t game_set_text_color_172(int32_t hdc, uint32_t color)
{
    return (*(ow_set_color_iat_fn *)va(ow_exe_base, 0x01410238u))(hdc, color);
}

static int32_t game_set_bk_mode_172(int32_t hdc, int32_t mode)
{
    return (*(ow_set_bk_mode_iat_fn *)va(ow_exe_base, 0x01410234u))(hdc, mode);
}

static int32_t game_text_out_172(int32_t hdc, int32_t x, int32_t y,
                                 const char *text, int32_t len)
{
    return (*(ow_text_out_iat_fn *)va(ow_exe_base, 0x0141023Cu))(
        hdc, x, y, text, len);
}

static const ow_text_draw_ops ow_game_text_draw_ops = {
    game_tu_call_regs, game_lstrlen_a, game_select_object_172,
    game_set_bk_color_172, game_set_text_color_172, game_set_bk_mode_172,
    game_text_out_172
};

int32_t __watcall ow_text_draw_win32(uint8_t *style, const char *text,
                                     int32_t x, int32_t y, int32_t font_id);
#pragma aux ow_text_draw_win32 "*"
int32_t __watcall ow_text_draw_win32(uint8_t *style, const char *text,
                                     int32_t x, int32_t y, int32_t font_id)
{
    return ow_text_draw((uint8_t *)va(ow_exe_base, 0x01353B38u),
                        style, text, x, y, font_id, &ow_game_text_draw_ops);
}

int32_t __watcall ow_hud_view_project_offset_win32(const int32_t *a,
                                                   const int32_t *mat,
                                                   const int32_t *b,
                                                   int32_t *out);
#pragma aux ow_hud_view_project_offset_win32 "*"
int32_t __watcall ow_hud_view_project_offset_win32(const int32_t *a,
                                                   const int32_t *mat,
                                                   const int32_t *b,
                                                   int32_t *out)
{
    return ow_hud_view_project_offset(
        a, mat, b, out, (int32_t *)va(ow_exe_base, 0x00F89BE0u),
        &ow_game_sound_ops);
}

void __watcall ow_hud_reticle_win32(int32_t slot, int32_t *vec, int32_t mode);
#pragma aux ow_hud_reticle_win32 "*"
void __watcall ow_hud_reticle_win32(int32_t slot, int32_t *vec, int32_t mode)
{
    ow_hud_reticle_globals g;
    g.packets = (uint8_t *)va(ow_exe_base, 0x00F89BE8u);
    g.state = (uint8_t *)va(ow_exe_base, 0x00F89C28u);
    ow_hud_reticle(slot, vec, mode, &g, &ow_game_sound_ops);
}

void __watcall ow_player_camera_update_win32(int32_t player_idx,
                                             int32_t *out_vec);
#pragma aux ow_player_camera_update_win32 "*"
void __watcall ow_player_camera_update_win32(int32_t player_idx,
                                             int32_t *out_vec)
{
    ow_player_camera_update(player_idx, out_vec,
                            (uint8_t *)va(ow_exe_base, 0x0072365Cu),
                            &ow_game_sound_ops);
}

int32_t __watcall ow_view_scale_x_win32(int32_t index);
#pragma aux ow_view_scale_x_win32 "*"
int32_t __watcall ow_view_scale_x_win32(int32_t index)
{
    return ow_view_scale_x(index, (const int32_t *)va(ow_exe_base, 0x012D6CE0u),
                           (const uint8_t *)va(ow_exe_base, 0x012D6D74u));
}

int32_t __watcall ow_view_scale_y_win32(int32_t index);
#pragma aux ow_view_scale_y_win32 "*"
int32_t __watcall ow_view_scale_y_win32(int32_t index)
{
    return ow_view_scale_y(index, (const int32_t *)va(ow_exe_base, 0x012D6CE0u),
                           (const uint8_t *)va(ow_exe_base, 0x012D6D74u));
}

void __watcall ow_view_dimensions_win32(int32_t *w, int32_t *h);
#pragma aux ow_view_dimensions_win32 "*"
void __watcall ow_view_dimensions_win32(int32_t *w, int32_t *h)
{
    ow_view_dimensions(w, h, (const int32_t *)va(ow_exe_base, 0x012D6CE0u),
                       (const uint8_t *)va(ow_exe_base, 0x012D6D74u));
}

void __watcall ow_view_center_win32(int32_t index, int32_t *cx, int32_t *cy);
#pragma aux ow_view_center_win32 "*"
void __watcall ow_view_center_win32(int32_t index, int32_t *cx, int32_t *cy)
{
    ow_view_center(index, cx, cy, (const int32_t *)va(ow_exe_base, 0x012D6CE0u),
                   (const uint8_t *)va(ow_exe_base, 0x012D6D74u));
}

void __watcall ow_player_hud_message_push_win32(uint8_t *player,
                                                const char *text);
#pragma aux ow_player_hud_message_push_win32 "*"
void __watcall ow_player_hud_message_push_win32(uint8_t *player,
                                                const char *text)
{
    ow_player_hud_message_push(player, text, &ow_game_sound_ops);
}

static int32_t game_lstrcpy_172(char *dst, const char *src)
{
    return (*(ow_lstrcpy_iat_fn *)va(ow_exe_base, 0x014106DCu))(dst, src);
}

int32_t __watcall ow_hud_msg_set_win32(uint8_t *hud, const char *text,
                                       int32_t line);
#pragma aux ow_hud_msg_set_win32 "*"
int32_t __watcall ow_hud_msg_set_win32(uint8_t *hud, const char *text,
                                       int32_t line)
{
    return ow_hud_msg_set(hud, text, line, game_lstrcpy_172);
}

int32_t __watcall ow_player_hud_message_tick_win32(uint8_t *player, int32_t dt);
#pragma aux ow_player_hud_message_tick_win32 "*"
int32_t __watcall ow_player_hud_message_tick_win32(uint8_t *player, int32_t dt)
{
    ow_hud_msg_tick_globals g;
    g.empty0 = (const char *)va(ow_exe_base, 0x00522095u);
    g.empty1 = (const char *)va(ow_exe_base, 0x00522096u);
    g.empty2 = (const char *)va(ow_exe_base, 0x00522097u);
    return ow_player_hud_message_tick(player, dt, &g, &ow_game_sound_ops);
}

void __watcall ow_hud_panel_bg_draw_win32(uint8_t *panel);
#pragma aux ow_hud_panel_bg_draw_win32 "*"
void __watcall ow_hud_panel_bg_draw_win32(uint8_t *panel)
{
    ow_hud_panel_bg_draw(panel, &ow_game_sound_ops);
}

static void game_hud_sub_draw_172(uint32_t fn, uint32_t sub, uint32_t vt)
{
    ((ow_hud_vcall_172_fn)(uintptr_t)fn)(sub, vt);
}

void __watcall ow_hud_overlay_draw_win32(uint8_t *hud);
#pragma aux ow_hud_overlay_draw_win32 "*"
void __watcall ow_hud_overlay_draw_win32(uint8_t *hud)
{
    ow_hud_overlay_draw(hud, game_hud_sub_draw_172, &ow_game_sound_ops);
}

uint32_t __watcall ow_binding_key_code_win32(uint32_t action, int32_t slot);
#pragma aux ow_binding_key_code_win32 "*"
uint32_t __watcall ow_binding_key_code_win32(uint32_t action, int32_t slot)
{
    return ow_binding_key_code(action, slot,
                               (const uint8_t *)va(ow_exe_base, 0x01355BC4u));
}

void __watcall ow_mission_hotkeys_poll_win32(int32_t player_idx);
#pragma aux ow_mission_hotkeys_poll_win32 "*"
void __watcall ow_mission_hotkeys_poll_win32(int32_t player_idx)
{
    ow_mission_hotkeys_globals g;
    g.hotkey_slot = (int32_t *)va(ow_exe_base, 0x00748518u);
    g.clear_gate = (const int32_t *)va(ow_exe_base, 0x00748514u);
    g.player_flag = (const uint8_t *)va(ow_exe_base, 0x00727C8Bu);
    ow_mission_hotkeys_poll(player_idx, &g, &ow_game_sound_ops);
}

/* ---- Batch 173 adapters ---- */
typedef int32_t (__cdecl *ow_wsprintf_i_iat_fn)(char *, const char *, int32_t);
typedef void (__watcall *ow_menu_cb_173_fn)(uint8_t *);

void __watcall ow_view_scale_set_4c576c_win32(int32_t sx, int32_t sy);
#pragma aux ow_view_scale_set_4c576c_win32 "*"
void __watcall ow_view_scale_set_4c576c_win32(int32_t sx, int32_t sy)
{
    ow_view_proj_set_globals g;
    g.ix = (int32_t *)va(ow_exe_base, 0x00F8D348u);
    g.iy = (int32_t *)va(ow_exe_base, 0x00F8D34Cu);
    g.fx = (float *)va(ow_exe_base, 0x00F8D358u);
    g.fy = (float *)va(ow_exe_base, 0x00F8D35Cu);
    ow_view_scale_set_4c576c(sx, sy, &g, &ow_game_render_ops);
}

void __watcall ow_view_center_set_4c56b0_win32(int32_t cx, int32_t cy);
#pragma aux ow_view_center_set_4c56b0_win32 "*"
void __watcall ow_view_center_set_4c56b0_win32(int32_t cx, int32_t cy)
{
    ow_view_proj_set_globals g;
    g.ix = (int32_t *)va(ow_exe_base, 0x00F8D340u);
    g.iy = (int32_t *)va(ow_exe_base, 0x00F8D344u);
    g.fx = (float *)va(ow_exe_base, 0x00F8D350u);
    g.fy = (float *)va(ow_exe_base, 0x00F8D354u);
    ow_view_center_set_4c56b0(cx, cy, &g, &ow_game_render_ops);
}

int32_t __watcall ow_view_frustum_init_4e0d04_win32(int32_t index,
                                                    const int32_t *args6);
#pragma aux ow_view_frustum_init_4e0d04_win32 "*"
int32_t __watcall ow_view_frustum_init_4e0d04_win32(int32_t index,
                                                    const int32_t *args6)
{
    ow_view_frustum_globals g;
    g.disp_w = (const int32_t *)va(ow_exe_base, 0x0052D284u);
    g.disp_h = (const int32_t *)va(ow_exe_base, 0x0052D288u);
    g.views = (uint8_t *)va(ow_exe_base, 0x012D6D6Cu);
    g.trig_f = (float *)va(ow_exe_base, 0x012D7340u);
    g.trig_q12 = (int32_t *)va(ow_exe_base, 0x012D7358u);
    return ow_view_frustum_init_4e0d04(index, args6, &g);
}

int32_t __watcall ow_view_zoom_4e11b0_win32(int32_t index, int32_t delta);
#pragma aux ow_view_zoom_4e11b0_win32 "*"
int32_t __watcall ow_view_zoom_4e11b0_win32(int32_t index, int32_t delta)
{
    ow_view_zoom_globals g;
    g.disp_w = (const int32_t *)va(ow_exe_base, 0x0052D284u);
    g.disp_h = (const int32_t *)va(ow_exe_base, 0x0052D288u);
    g.views = (uint8_t *)va(ow_exe_base, 0x012D6D6Cu);
    return ow_view_zoom_4e11b0(index, delta, &g, &ow_game_render_ops);
}

static const ow_view_setup_4e1498_ops ow_game_view_setup4_ops = {
    game_tu_call_regs, game_sl_call_eax_stack6
};

int32_t __watcall ow_view_setup_4e1498_win32(int32_t index,
                                             const int32_t *args6);
#pragma aux ow_view_setup_4e1498_win32 "*"
int32_t __watcall ow_view_setup_4e1498_win32(int32_t index,
                                             const int32_t *args6)
{
    ow_view_setup_4e1498_globals g;
    g.max_index = (int32_t *)va(ow_exe_base, 0x012D7338u);
    g.disp_w = (const int32_t *)va(ow_exe_base, 0x0052D284u);
    g.disp_h = (const int32_t *)va(ow_exe_base, 0x0052D288u);
    g.views = (uint8_t *)va(ow_exe_base, 0x012D6D6Cu);
    g.slots = (int32_t *)va(ow_exe_base, 0x012D6CE0u);
    g.root_part = (uint8_t **)va(ow_exe_base, 0x012D6CC4u);
    g.cam_parts = (uint8_t **)va(ow_exe_base, 0x012D6CD0u);
    return ow_view_setup_4e1498(index, args6, &g, &ow_game_view_setup4_ops);
}

void __watcall ow_view_transform_4e1750_win32(int32_t index);
#pragma aux ow_view_transform_4e1750_win32 "*"
void __watcall ow_view_transform_4e1750_win32(int32_t index)
{
    ow_view_transform_globals g;
    g.cam_parts = (uint8_t **)va(ow_exe_base, 0x012D6CD0u);
    g.slots = (const int32_t *)va(ow_exe_base, 0x012D6CE0u);
    g.views = (const uint8_t *)va(ow_exe_base, 0x012D6D6Cu);
    g.scale_mat = (int32_t *)va(ow_exe_base, 0x012D6C94u);
    g.saved_pos = (int32_t *)va(ow_exe_base, 0x012D6CE8u);
    g.saved_mat = (int32_t *)va(ow_exe_base, 0x012D6D00u);
    ow_view_transform_4e1750(index, &g, &ow_game_render_ops);
}

uint32_t __watcall ow_input_consume_key_win32(uint32_t key);
#pragma aux ow_input_consume_key_win32 "*"
uint32_t __watcall ow_input_consume_key_win32(uint32_t key)
{
    return ow_input_consume_key(
        key, (const int32_t *)va(ow_exe_base, 0x012B2418u),
        (uint8_t *)va(ow_exe_base, 0x012B262Cu));
}

static int32_t game_fmt_int_173(char *buf, const char *fmt, int32_t val)
{
    return (*(ow_wsprintf_i_iat_fn *)va(ow_exe_base, 0x014106FCu))(
        buf, fmt, val);
}

static const ow_mission_menu_draw_ops ow_game_menu_draw_ops = {
    game_tu_call_regs, game_fmt_int_173
};

void __watcall ow_mission_menu_draw_win32(void);
#pragma aux ow_mission_menu_draw_win32 "*"
void __watcall ow_mission_menu_draw_win32(void)
{
    ow_mission_menu_draw_globals g;
    g.menu_active = (const int32_t *)va(ow_exe_base, 0x007207F8u);
    g.menu_current = (uint8_t *const *)va(ow_exe_base, 0x00720950u);
    g.menu_x = (const int32_t *)va(ow_exe_base, 0x007207F0u);
    g.menu_y = (const int32_t *)va(ow_exe_base, 0x007207F4u);
    g.menu_item_h = (const int32_t *)va(ow_exe_base, 0x00720954u);
    g.style = (uint8_t *)va(ow_exe_base, 0x00720808u);
    g.dots6 = (const char *)va(ow_exe_base, 0x005292ACu);
    g.fmt_int = (const char *)va(ow_exe_base, 0x00521FF4u);
    ow_mission_menu_draw(&g, &ow_game_menu_draw_ops);
}

int32_t __watcall ow_mission_menu_input_win32(void);
#pragma aux ow_mission_menu_input_win32 "*"
int32_t __watcall ow_mission_menu_input_win32(void)
{
    ow_mission_menu_input_globals g;
    g.nav_flags = (uint8_t *)va(ow_exe_base, 0x007207DCu);
    g.keys = (const uint8_t *)va(ow_exe_base, 0x007207C8u);
    g.fog_latch = (int32_t *)va(ow_exe_base, 0x00528540u);
    g.fog_opt = (uint8_t *const *)va(ow_exe_base, 0x00528EA8u);
    g.fog_state = (int32_t *)va(ow_exe_base, 0x007207ECu);
    g.taunt_latches = (int32_t *)va(ow_exe_base, 0x00528544u);
    g.menu_active = (int32_t *)va(ow_exe_base, 0x007207F8u);
    g.menu_current = (uint8_t **)va(ow_exe_base, 0x00720950u);
    g.menu_hotkey = (uint8_t *)va(ow_exe_base, 0x0052901Cu);
    g.menu_state_800 = (int32_t *)va(ow_exe_base, 0x00720800u);
    return ow_mission_menu_input(&g, &ow_game_sound_ops);
}

static void game_menu_cb_173(uint32_t fn, uint8_t *arg)
{
    ((ow_menu_cb_173_fn)(uintptr_t)fn)(arg);
}

static const ow_mission_menu_update_ops ow_game_menu_update_ops = {
    game_tu_call_regs, game_load_string, game_menu_cb_173
};

void __watcall ow_mission_menu_update_win32(void);
#pragma aux ow_mission_menu_update_win32 "*"
void __watcall ow_mission_menu_update_win32(void)
{
    ow_mission_menu_update_globals g;
    g.nav_flags = (const uint8_t *)va(ow_exe_base, 0x007207DCu);
    g.menu_active = (int32_t *)va(ow_exe_base, 0x007207F8u);
    g.esc_ready = (int32_t *)va(ow_exe_base, 0x007207FCu);
    g.menu_state_800 = (int32_t *)va(ow_exe_base, 0x00720800u);
    g.nav_latch = (int32_t *)va(ow_exe_base, 0x00720804u);
    g.menu_current = (uint8_t **)va(ow_exe_base, 0x00720950u);
    g.menu_main = (uint8_t *)va(ow_exe_base, 0x0052858Cu);
    g.cd_was_playing = (int32_t *)va(ow_exe_base, 0x00720958u);
    g.menu_was_open = (int32_t *)va(ow_exe_base, 0x0072095Cu);
    g.menu_need_init = (int32_t *)va(ow_exe_base, 0x00528588u);
    g.cd_mode_out = (int32_t *)va(ow_exe_base, 0x0052857Cu);
    g.cd_track_saved = (int32_t *)va(ow_exe_base, 0x00528580u);
    g.cd_track_cur = (int32_t *)va(ow_exe_base, 0x00528584u);
    g.audio_cb_slot = (uint32_t *)va(ow_exe_base, 0x005285FCu);
    g.audio_menu = (uint8_t *)va(ow_exe_base, 0x00720E40u);
    g.tpl_cd = (const uint8_t *)va(ow_exe_base, 0x00526A2Cu);
    g.tpl_nocd = (const uint8_t *)va(ow_exe_base, 0x0052679Cu);
    g.music_mgr = (const int32_t *)va(ow_exe_base, 0x00A045A4u);
    g.cd_obj_b8 = (uint8_t *)va(ow_exe_base, 0x00A045B8u);
    g.cd_dev = (uint8_t *)va(ow_exe_base, 0x0135631Cu);
    g.sound_mgr = (const int32_t *)va(ow_exe_base, 0x0135638Cu);
    ow_mission_menu_update(&g, &ow_game_menu_update_ops);
}

void __watcall ow_particles_draw_win32(int32_t render_ctx);
#pragma aux ow_particles_draw_win32 "*"
void __watcall ow_particles_draw_win32(int32_t render_ctx)
{
    ow_particles_draw(render_ctx,
                      (const uint8_t *)va(ow_exe_base, 0x006488F8u),
                      &ow_game_sound_ops);
}

/* Batch 174: World-FX dispatch/drawers, 3D health bars/beacon reticle,
 * and sky/geometry pass. */
int32_t __watcall ow_fx_draw_dispatch_win32(int32_t ctx, int32_t unused_edx);
#pragma aux ow_fx_draw_dispatch_win32 "*"
int32_t __watcall ow_fx_draw_dispatch_win32(int32_t ctx, int32_t unused_edx)
{
    ow_fx_dispatch_globals g;
    g.beams_pool = va(ow_exe_base, 0x00F86DA4u);
    g.flares_pool = va(ow_exe_base, 0x00F893CCu);
    g.streams_pool = va(ow_exe_base, 0x00F883ACu);
    g.ribbons_pool = va(ow_exe_base, 0x00F8846Cu);
    g.bolts_pool = va(ow_exe_base, 0x00F8991Cu);
    g.debris_pool = va(ow_exe_base, 0x00F85454u);
    return ow_fx_draw_dispatch(ctx, unused_edx, &g, &ow_game_sound_ops);
}

void __watcall ow_fx_beams_draw_win32(int32_t ctx, int32_t unused_edx,
                                      uint8_t *pool, int32_t count);
#pragma aux ow_fx_beams_draw_win32 "*"
void __watcall ow_fx_beams_draw_win32(int32_t ctx, int32_t unused_edx,
                                      uint8_t *pool, int32_t count)
{
    ow_fx_beams_draw(ctx, unused_edx, pool, count,
                     (const uint8_t *)va(ow_exe_base, 0x00657610u),
                     &ow_game_sound_ops);
}

void __watcall ow_fx_flares_draw_win32(int32_t ctx, int32_t unused_edx,
                                       uint8_t *pool, int32_t count);
#pragma aux ow_fx_flares_draw_win32 "*"
void __watcall ow_fx_flares_draw_win32(int32_t ctx, int32_t unused_edx,
                                       uint8_t *pool, int32_t count)
{
    ow_fx_flares_draw(ctx, unused_edx, pool, count,
                      (const uint8_t *)va(ow_exe_base, 0x00643388u),
                      &ow_game_sound_ops);
}

void __watcall ow_fx_stream_spawn_win32(uint8_t *pool, int32_t count);
#pragma aux ow_fx_stream_spawn_win32 "*"
void __watcall ow_fx_stream_spawn_win32(uint8_t *pool, int32_t count)
{
    ow_fx_stream_spawn(pool, count, &ow_game_sound_ops);
}

void __watcall ow_fx_ribbons_draw_win32(int32_t ctx, int32_t unused_edx,
                                        uint8_t *pool, int32_t count);
#pragma aux ow_fx_ribbons_draw_win32 "*"
void __watcall ow_fx_ribbons_draw_win32(int32_t ctx, int32_t unused_edx,
                                        uint8_t *pool, int32_t count)
{
    ow_fx_ribbons_draw(ctx, unused_edx, pool, count,
                       (const uint8_t *)va(ow_exe_base, 0x00643264u),
                       &ow_game_sound_ops);
}

void __watcall ow_fx_lightning_draw_win32(int32_t ctx, int32_t unused_edx,
                                          uint8_t *pool, int32_t count);
#pragma aux ow_fx_lightning_draw_win32 "*"
void __watcall ow_fx_lightning_draw_win32(int32_t ctx, int32_t unused_edx,
                                          uint8_t *pool, int32_t count)
{
    ow_fx_lightning_draw(ctx, unused_edx, pool, count,
                         (const uint8_t *)va(ow_exe_base, 0x00657424u),
                         &ow_game_sound_ops);
}

void __watcall ow_fx_trigger_lightning_draw_win32(int32_t ctx);
#pragma aux ow_fx_trigger_lightning_draw_win32 "*"
void __watcall ow_fx_trigger_lightning_draw_win32(int32_t ctx)
{
    ow_fx_trigger_lightning_draw(
        ctx,
        (const int32_t *)va(ow_exe_base, 0x00A039B0u),
        (const int32_t *)va(ow_exe_base, 0x00A039B4u),
        va(ow_exe_base, 0x00A03CE0u),
        &ow_game_sound_ops);
}

void __watcall ow_fx_debris_sync_win32(uint8_t *rec);
#pragma aux ow_fx_debris_sync_win32 "*"
void __watcall ow_fx_debris_sync_win32(uint8_t *rec)
{
    ow_fx_debris_sync(rec, &ow_game_sound_ops);
}

void __watcall ow_health_bars_draw_win32(int32_t view_idx);
#pragma aux ow_health_bars_draw_win32 "*"
void __watcall ow_health_bars_draw_win32(int32_t view_idx)
{
    ow_health_bars_globals g;
    g.enabled = (const uint8_t *)va(ow_exe_base, 0x00527C48u);
    g.slots = (const uint8_t *)va(ow_exe_base, 0x006574B8u);
    ow_health_bars_draw(view_idx, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_clip_point_to_rect_win32(int32_t *pt, int32_t xmin,
                                              int32_t ymin, int32_t xmax,
                                              int32_t ymax, int32_t cx,
                                              int32_t cy);
#pragma aux ow_clip_point_to_rect_win32 "*"
int32_t __watcall ow_clip_point_to_rect_win32(int32_t *pt, int32_t xmin,
                                              int32_t ymin, int32_t xmax,
                                              int32_t ymax, int32_t cx,
                                              int32_t cy)
{
    return ow_clip_point_to_rect(pt, xmin, ymin, xmax, ymax, cx, cy);
}

void __watcall ow_beacon_reticle_draw_win32(int32_t view_idx);
#pragma aux ow_beacon_reticle_draw_win32 "*"
void __watcall ow_beacon_reticle_draw_win32(int32_t view_idx)
{
    ow_beacon_reticle_globals g;
    g.pos = (const int32_t *)va(ow_exe_base, 0x006575D8u);
    g.active = (const int32_t *)va(ow_exe_base, 0x006575E4u);
    ow_beacon_reticle_draw(view_idx, &g, &ow_game_sound_ops);
}

void __watcall ow_clip_rect_set_win32(int32_t x0, int32_t y0, int32_t x1,
                                      int32_t y1);
#pragma aux ow_clip_rect_set_win32 "*"
void __watcall ow_clip_rect_set_win32(int32_t x0, int32_t y0, int32_t x1,
                                      int32_t y1)
{
    ow_clip_rect_globals g;
    g.w = (int16_t *)va(ow_exe_base, 0x00F89C28u);
    g.h = (int16_t *)va(ow_exe_base, 0x00F89C2Au);
    g.cx = (int32_t *)va(ow_exe_base, 0x00F89C2Cu);
    g.cy = (int32_t *)va(ow_exe_base, 0x00F89C30u);
    g.x0 = (int16_t *)va(ow_exe_base, 0x00F89C34u);
    g.x1 = (int16_t *)va(ow_exe_base, 0x00F89C36u);
    g.y0 = (int16_t *)va(ow_exe_base, 0x00F89C38u);
    g.y1 = (int16_t *)va(ow_exe_base, 0x00F89C3Au);
    ow_clip_rect_set(x0, y0, x1, y1, &g);
}

void __watcall ow_line_packet_draw_clipped_win32(uint8_t *pkt);
#pragma aux ow_line_packet_draw_clipped_win32 "*"
void __watcall ow_line_packet_draw_clipped_win32(uint8_t *pkt)
{
    ow_clip_rect_globals g;
    g.w = (int16_t *)va(ow_exe_base, 0x00F89C28u);
    g.h = (int16_t *)va(ow_exe_base, 0x00F89C2Au);
    g.cx = (int32_t *)va(ow_exe_base, 0x00F89C2Cu);
    g.cy = (int32_t *)va(ow_exe_base, 0x00F89C30u);
    g.x0 = (int16_t *)va(ow_exe_base, 0x00F89C34u);
    g.x1 = (int16_t *)va(ow_exe_base, 0x00F89C36u);
    g.y0 = (int16_t *)va(ow_exe_base, 0x00F89C38u);
    g.y1 = (int16_t *)va(ow_exe_base, 0x00F89C3Au);
    ow_line_packet_draw_clipped(pkt, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_poly_backface_cull_win32(void);
#pragma aux ow_poly_backface_cull_win32 "*"
int32_t __watcall ow_poly_backface_cull_win32(void)
{
    return ow_poly_backface_cull(
        (const uint8_t *const *)va(ow_exe_base, 0x0052D1B4u));
}

void __watcall ow_sky_geometry_draw_win32(uint8_t *ctx);
#pragma aux ow_sky_geometry_draw_win32 "*"
void __watcall ow_sky_geometry_draw_win32(uint8_t *ctx)
{
    ow_sky_geometry_globals g;
    g.slots = va(ow_exe_base, 0x012D7784u);
    g.vpool = va(ow_exe_base, 0x01291910u);
    g.max_z = (float *)va(ow_exe_base, 0x01291D7Cu);
    g.far_z = (float *)va(ow_exe_base, 0x01291D80u);
    g.d8c = (const int32_t *)va(ow_exe_base, 0x01291D8Cu);
    g.min_z = (float *)va(ow_exe_base, 0x01291D90u);
    g.d98 = (int32_t *)va(ow_exe_base, 0x01291D98u);
    g.da4 = (int32_t *)va(ow_exe_base, 0x01291DA4u);
    g.db0 = (uint32_t *)va(ow_exe_base, 0x01291DB0u);
    g.db4 = (int32_t *)va(ow_exe_base, 0x01291DB4u);
    g.dd4 = (uint32_t *)va(ow_exe_base, 0x01291DD4u);
    g.dd8 = (int32_t *)va(ow_exe_base, 0x01291DD8u);
    g.ddc = (int32_t *)va(ow_exe_base, 0x01291DDCu);
    g.de0 = (int32_t *)va(ow_exe_base, 0x01291DE0u);
    g.poly_out = va(ow_exe_base, 0x01291DE4u);
    g.vpool_next = (uint8_t **)va(ow_exe_base, 0x01291E38u);
    g.poly_in = va(ow_exe_base, 0x01291E3Cu);
    g.tex_out = (uint16_t *)va(ow_exe_base, 0x01291E90u);
    g.poly_in_ptr = (uint8_t **)va(ow_exe_base, 0x0052D1B0u);
    g.poly_out_ptr = (uint8_t **)va(ow_exe_base, 0x0052D1B4u);
    g.z_clip_far = (const float *)va(ow_exe_base, 0x0052D1D8u);
    g.far_const = (const float *)va(ow_exe_base, 0x0052D414u);
    g.flags = (uint32_t *)va(ow_exe_base, 0x013FAE24u);
    g.tex_flags = (const uint8_t *)va(ow_exe_base, 0x01288908u);
    ow_sky_geometry_draw(ctx, &g, &ow_game_render_ops);
}

/* Batch 175: Full HUD inner + widgets + scoreboard closure (28 hooks). */
typedef int32_t (OW_STD *ow_delobj_175_fn)(uint32_t);

static void game_delete_object_175(uint32_t obj)
{
    (void)(*(ow_delobj_175_fn *)va(ow_exe_base, 0x01410200u))(obj);
}

static const ow_hud_target_brackets_ops ow_game_hud_brackets_ops = {
    game_tu_call_regs, win_time_get_time
};

static const ow_hud_overlay_screen_ops ow_game_hud_overlay_screen_ops = {
    game_tu_call_regs, game_load_string
};

int32_t __watcall ow_cos_4c5230_win32(int32_t angle);
#pragma aux ow_cos_4c5230_win32 "*"
int32_t __watcall ow_cos_4c5230_win32(int32_t angle)
{
    return ow_cos_4c5230(
        (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA), angle);
}

int32_t __watcall ow_fps_get_4cc524_win32(void);
#pragma aux ow_fps_get_4cc524_win32 "*"
int32_t __watcall ow_fps_get_4cc524_win32(void)
{
    return ow_fps_get_4cc524((const int32_t *)va(ow_exe_base, 0x0052CECCu));
}

void __watcall ow_hud_help_close_win32(void);
#pragma aux ow_hud_help_close_win32 "*"
void __watcall ow_hud_help_close_win32(void)
{
    ow_hud_help_close((uint8_t *)va(ow_exe_base, 0x0064AF44u),
                      &ow_game_sound_ops);
}

int32_t __watcall ow_hud_set_redraw_5299d0_win32(int32_t val);
#pragma aux ow_hud_set_redraw_5299d0_win32 "*"
int32_t __watcall ow_hud_set_redraw_5299d0_win32(int32_t val)
{
    return ow_hud_set_redraw_5299d0(
        val, (int32_t *)va(ow_exe_base, 0x005299D0u));
}

uint8_t * __watcall ow_hud_icon_set_frames_win32(uint8_t *icon,
                                                 const uint8_t *frame_a,
                                                 const uint8_t *frame_b);
#pragma aux ow_hud_icon_set_frames_win32 "*"
uint8_t * __watcall ow_hud_icon_set_frames_win32(uint8_t *icon,
                                                 const uint8_t *frame_a,
                                                 const uint8_t *frame_b)
{
    return ow_hud_icon_set_frames(icon, frame_a, frame_b);
}

void __watcall ow_hud_damage_level_set_win32(uint8_t *widget, int32_t value);
#pragma aux ow_hud_damage_level_set_win32 "*"
void __watcall ow_hud_damage_level_set_win32(uint8_t *widget, int32_t value)
{
    ow_hud_damage_level_set(widget, value);
}

uint8_t * __watcall ow_text_set_fg_rgb_win32(uint8_t *style, int32_t r,
                                             int32_t g, int32_t b);
#pragma aux ow_text_set_fg_rgb_win32 "*"
uint8_t * __watcall ow_text_set_fg_rgb_win32(uint8_t *style, int32_t r,
                                             int32_t g, int32_t b)
{
    return ow_text_set_fg_rgb(style, r, g, b);
}

uint8_t * __watcall ow_text_set_bg_rgb_win32(uint8_t *style, int32_t r,
                                             int32_t g, int32_t b);
#pragma aux ow_text_set_bg_rgb_win32 "*"
uint8_t * __watcall ow_text_set_bg_rgb_win32(uint8_t *style, int32_t r,
                                             int32_t g, int32_t b)
{
    return ow_text_set_bg_rgb(style, r, g, b);
}

void __watcall ow_text_measure_4ed820_win32(uint8_t *unused_style,
                                            const char *text,
                                            int32_t *out_w, int32_t *out_h);
#pragma aux ow_text_measure_4ed820_win32 "*"
void __watcall ow_text_measure_4ed820_win32(uint8_t *unused_style,
                                            const char *text,
                                            int32_t *out_w, int32_t *out_h)
{
    (void)unused_style;
    ow_text_measure_4ed820((uint8_t *)va(ow_exe_base, 0x01353B38u),
                           text, out_w, out_h, &ow_game_font_height_ops);
}

uint8_t * __watcall ow_text_style_ctor_win32(uint8_t *style);
#pragma aux ow_text_style_ctor_win32 "*"
uint8_t * __watcall ow_text_style_ctor_win32(uint8_t *style)
{
    return ow_text_style_ctor(style,
                              (const char *)va(ow_exe_base, 0x00524BACu),
                              game_lstrcpy_172);
}

uint8_t * __watcall ow_text_style_dtor_win32(uint8_t *style);
#pragma aux ow_text_style_dtor_win32 "*"
uint8_t * __watcall ow_text_style_dtor_win32(uint8_t *style)
{
    return ow_text_style_dtor(style, game_delete_object_175);
}

void __watcall ow_hud_line_draw_clipped_win32(uint8_t *pkt);
#pragma aux ow_hud_line_draw_clipped_win32 "*"
void __watcall ow_hud_line_draw_clipped_win32(uint8_t *pkt)
{
    ow_hud_line_draw_clipped(pkt, &ow_game_sound_ops);
}

void __watcall ow_hud_blip_shape_draw_win32(int32_t shape, int32_t x,
                                            int32_t y, int32_t r,
                                            int32_t g, int32_t b,
                                            int32_t size,
                                            int32_t jitter_mask);
#pragma aux ow_hud_blip_shape_draw_win32 "*"
void __watcall ow_hud_blip_shape_draw_win32(int32_t shape, int32_t x,
                                            int32_t y, int32_t r,
                                            int32_t g, int32_t b,
                                            int32_t size,
                                            int32_t jitter_mask)
{
    ow_hud_blip_shape_draw(shape, x, y, r, g, b, size, jitter_mask,
                           &ow_game_sound_ops);
}

int32_t __watcall ow_clip_line_2d_win32(int32_t *x1, int32_t *y1,
                                        int32_t *x2, int32_t *y2,
                                        int32_t min_x, int32_t min_y,
                                        int32_t max_x, int32_t max_y);
#pragma aux ow_clip_line_2d_win32 "*"
int32_t __watcall ow_clip_line_2d_win32(int32_t *x1, int32_t *y1,
                                        int32_t *x2, int32_t *y2,
                                        int32_t min_x, int32_t min_y,
                                        int32_t max_x, int32_t max_y)
{
    return ow_clip_line_2d(x1, y1, x2, y2, min_x, min_y, max_x, max_y);
}

void __watcall ow_hud_bitmap_draw_win32(uint8_t *w);
#pragma aux ow_hud_bitmap_draw_win32 "*"
void __watcall ow_hud_bitmap_draw_win32(uint8_t *w)
{
    ow_hud_bitmap_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_weapon_icon_draw_win32(uint8_t *w);
#pragma aux ow_hud_weapon_icon_draw_win32 "*"
void __watcall ow_hud_weapon_icon_draw_win32(uint8_t *w)
{
    ow_hud_weapon_icon_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_label_draw_win32(uint8_t *w);
#pragma aux ow_hud_label_draw_win32 "*"
void __watcall ow_hud_label_draw_win32(uint8_t *w)
{
    ow_hud_label_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_centered_label_draw_win32(uint8_t *w);
#pragma aux ow_hud_centered_label_draw_win32 "*"
void __watcall ow_hud_centered_label_draw_win32(uint8_t *w)
{
    ow_hud_centered_label_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_damage_icon_draw_win32(uint8_t *w);
#pragma aux ow_hud_damage_icon_draw_win32 "*"
void __watcall ow_hud_damage_icon_draw_win32(uint8_t *w)
{
    ow_hud_damage_icon_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_bar_draw_win32(uint8_t *w);
#pragma aux ow_hud_bar_draw_win32 "*"
void __watcall ow_hud_bar_draw_win32(uint8_t *w)
{
    ow_hud_bar_draw(w, &ow_game_sound_ops);
}

void __watcall ow_hud_target_brackets_draw_win32(uint8_t *obj);
#pragma aux ow_hud_target_brackets_draw_win32 "*"
void __watcall ow_hud_target_brackets_draw_win32(uint8_t *obj)
{
    ow_hud_target_brackets_draw(obj, &ow_game_hud_brackets_ops);
}

void __watcall ow_hud_unit_names_draw_win32(uint8_t *obj);
#pragma aux ow_hud_unit_names_draw_win32 "*"
void __watcall ow_hud_unit_names_draw_win32(uint8_t *obj)
{
    ow_hud_unit_names_draw(obj, game_lstrcpy_172, &ow_game_sound_ops);
}

void __watcall ow_hud_radar_draw_win32(uint8_t *radar);
#pragma aux ow_hud_radar_draw_win32 "*"
void __watcall ow_hud_radar_draw_win32(uint8_t *radar)
{
    ow_hud_radar_draw(radar, &ow_game_sound_ops);
}

void __watcall ow_hud_overlay_screen_draw_win32(uint8_t *sb);
#pragma aux ow_hud_overlay_screen_draw_win32 "*"
void __watcall ow_hud_overlay_screen_draw_win32(uint8_t *sb)
{
    ow_hud_overlay_screen_globals g;
    g.str_na_full = (const char *)va(ow_exe_base, 0x00521024u);
    g.str_na_compact = (const char *)va(ow_exe_base, 0x00521028u);
    g.help_hdr[0][0] = (const char *)va(ow_exe_base, 0x0052102Cu);
    g.help_hdr[0][1] = (const char *)va(ow_exe_base, 0x00521041u);
    g.help_hdr[0][2] = (const char *)va(ow_exe_base, 0x0052104Au);
    g.help_hdr[1][0] = (const char *)va(ow_exe_base, 0x00521055u);
    g.help_hdr[1][1] = (const char *)va(ow_exe_base, 0x0052106Au);
    g.help_hdr[1][2] = (const char *)va(ow_exe_base, 0x00521073u);
    g.help_hdr[2][0] = (const char *)va(ow_exe_base, 0x0052107Eu);
    g.help_hdr[2][1] = (const char *)va(ow_exe_base, 0x00521093u);
    g.help_hdr[2][2] = (const char *)va(ow_exe_base, 0x0052109Cu);
    g.help_hdr[3][0] = (const char *)va(ow_exe_base, 0x005210A7u);
    g.help_hdr[3][1] = (const char *)va(ow_exe_base, 0x005210BCu);
    g.help_hdr[3][2] = (const char *)va(ow_exe_base, 0x005210C5u);
    g.help_hdr[4][0] = (const char *)va(ow_exe_base, 0x005210D0u);
    g.help_hdr[4][1] = (const char *)va(ow_exe_base, 0x005210E5u);
    g.help_hdr[4][2] = (const char *)va(ow_exe_base, 0x005210EEu);
    ow_hud_overlay_screen_draw(sb, &g, &ow_game_hud_overlay_screen_ops);
}

void __watcall ow_hud_finish_inner_win32(uint8_t *hud);
#pragma aux ow_hud_finish_inner_win32 "*"
void __watcall ow_hud_finish_inner_win32(uint8_t *hud)
{
    ow_hud_finish_inner(hud, game_hud_sub_draw_172, &ow_game_sound_ops);
}

void __watcall ow_hud_draw_inner_win32(uint8_t *hud);
#pragma aux ow_hud_draw_inner_win32 "*"
void __watcall ow_hud_draw_inner_win32(uint8_t *hud)
{
    ow_hud_draw_inner(hud, game_hud_sub_draw_172, game_lstrcpy_172,
                      &ow_game_sound_ops);
}

void __watcall ow_hud_prepare_inner_win32(uint8_t *hud);
#pragma aux ow_hud_prepare_inner_win32 "*"
void __watcall ow_hud_prepare_inner_win32(uint8_t *hud)
{
    ow_hud_prepare_globals g;
    g.latch_hud = (int32_t *)va(ow_exe_base, 0x006575E8u);
    g.latch_radar = (int32_t *)va(ow_exe_base, 0x006575ECu);
    g.latch_sb = (int32_t *)va(ow_exe_base, 0x006575F0u);
    g.latch_obj = (int32_t *)va(ow_exe_base, 0x006575F4u);
    g.latch_help = (int32_t *)va(ow_exe_base, 0x006575F8u);
    g.latch_close = (int32_t *)va(ow_exe_base, 0x006575FCu);
    ow_hud_prepare_inner(hud, &g, &ow_game_view_setup4_ops);
}

void __watcall ow_hud_stat_update_win32(uint8_t *hud, int32_t kind,
                                        int32_t val, int32_t sel);
#pragma aux ow_hud_stat_update_win32 "*"
void __watcall ow_hud_stat_update_win32(uint8_t *hud, int32_t kind,
                                        int32_t val, int32_t sel)
{
    ow_hud_stat_update(hud, kind, val, sel, game_lstrcpy_172,
                       &ow_game_sound_ops);
}

/* batch 176: all 3 audio loops + transitive closure (29 hooks). */
typedef uint32_t (OW_STD *ow_aux_num_devs_fn)(void);
typedef uint32_t (OW_STD *ow_mixer_api_fn)(uint32_t, void *, uint32_t);

static uint32_t game_aux_get_num_devs(void)
{
    return (*(ow_aux_num_devs_fn *)va(ow_exe_base, 0x01410524u))();
}
static uint32_t game_mixer_get_line_info(uint32_t obj, void *mxl, uint32_t flags)
{
    return (*(ow_mixer_api_fn *)va(ow_exe_base, 0x01410554u))(obj, mxl, flags);
}
static uint32_t game_mixer_get_line_controls(uint32_t obj, void *mxlc, uint32_t flags)
{
    return (*(ow_mixer_api_fn *)va(ow_exe_base, 0x01410550u))(obj, mxlc, flags);
}
static uint32_t game_mixer_set_control_details(uint32_t obj, void *mcd, uint32_t flags)
{
    return (*(ow_mixer_api_fn *)va(ow_exe_base, 0x0141055Cu))(obj, mcd, flags);
}

static const ow_mixer_ops ow_game_mixer_ops = {
    game_aux_get_num_devs,
    game_mixer_get_line_info,
    game_mixer_get_line_controls,
    game_mixer_set_control_details
};

static void game_audio_state_fill(ow_audio_state *s)
{
    s->audio_base = (uint8_t *)va(ow_exe_base, 0x00F89C3Cu);
    s->dgroup_52bbe0 = (uint8_t *)va(ow_exe_base, 0x0052BBE0u);
    s->dist_52c6e4 = (const int32_t *)va(ow_exe_base, 0x0052C6E4u);
    s->snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    s->snd_dev = (const int32_t *)va(ow_exe_base, 0x0135638Cu);
    s->sfx_vol_min = (const int32_t *)va(ow_exe_base, 0x013FAFCCu);
    s->sfx_vol_max = (const int32_t *)va(ow_exe_base, 0x013FAFD0u);
    s->sfx_vol_cur = (int32_t *)va(ow_exe_base, 0x013FAFDCu);
    s->cd_obj_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x0135631Cu);
    s->mixer_obj_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x00A045ACu);
    s->cd_music_obj_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x00A045B8u);
}

uint8_t * __watcall ow_entity_slot_426958_win32(int32_t idx);
#pragma aux ow_entity_slot_426958_win32 "*"
uint8_t * __watcall ow_entity_slot_426958_win32(int32_t idx)
{
    return ow_entity_slot_426958(idx, (uint8_t *)va(ow_exe_base, 0x00647920u));
}

void __watcall ow_sound_event_loop_win32(int32_t this_obj);
#pragma aux ow_sound_event_loop_win32 "*"
void __watcall ow_sound_event_loop_win32(int32_t this_obj)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    ow_sound_event_loop(this_obj, &s, &ow_game_sound_ops);
}

void __watcall ow_sound_closest2_vec3_win32(int32_t unused_eax,
                                            const int32_t *pts,
                                            int32_t count,
                                            int32_t *out_idx,
                                            int32_t *out_dist);
#pragma aux ow_sound_closest2_vec3_win32 "*"
void __watcall ow_sound_closest2_vec3_win32(int32_t unused_eax,
                                            const int32_t *pts,
                                            int32_t count,
                                            int32_t *out_idx,
                                            int32_t *out_dist)
{
    (void)unused_eax;
    ow_sound_closest2_vec3(pts, count, out_idx, out_dist,
                           (const int32_t *)va(ow_exe_base, 0x00F8C2B8u),
                           &ow_game_sound_ops);
}

void __watcall ow_sound_mission7_emitter_win32(int32_t this_obj);
#pragma aux ow_sound_mission7_emitter_win32 "*"
void __watcall ow_sound_mission7_emitter_win32(int32_t this_obj)
{
    ow_sound_mission7_globals g;
    g.pts_52bd98 = (const int32_t *)va(ow_exe_base, 0x0052BD98u);
    g.radius_52cb34 = (const int32_t *)va(ow_exe_base, 0x0052CB34u);
    g.underwater_f8c2d1 = (const uint8_t *)va(ow_exe_base, 0x00F8C2D1u);
    g.snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    g.snd_dev_135638c = (const int32_t *)va(ow_exe_base, 0x0135638Cu);
    ow_sound_mission7_emitter(this_obj, &g, &ow_game_sound_ops);
}

void __watcall ow_music_cue_set_win32(int32_t unused_eax, uint8_t *cue,
                                      uint8_t *hdr, int32_t vol,
                                      const uint32_t *s);
#pragma aux ow_music_cue_set_win32 "*"
void __watcall ow_music_cue_set_win32(int32_t unused_eax, uint8_t *cue,
                                      uint8_t *hdr, int32_t vol,
                                      const uint32_t *s)
{
    (void)unused_eax;
    ow_music_cue_set(cue, hdr, (uint8_t)vol, s);
}

void __watcall ow_music_track_switch_win32(int32_t slot);
#pragma aux ow_music_track_switch_win32 "*"
void __watcall ow_music_track_switch_win32(int32_t slot)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    ow_music_track_switch((int8_t)slot, &s, &ow_game_sound_ops);
}

void __watcall ow_ambient_sound_tick_win32(void);
#pragma aux ow_ambient_sound_tick_win32 "*"
void __watcall ow_ambient_sound_tick_win32(void)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    ow_ambient_sound_tick(&s, &ow_game_sound_ops);
}

void __watcall ow_music_state_transition_win32(int32_t unused_eax,
                                               int32_t target);
#pragma aux ow_music_state_transition_win32 "*"
void __watcall ow_music_state_transition_win32(int32_t unused_eax,
                                               int32_t target)
{
    ow_audio_state s;
    (void)unused_eax;
    game_audio_state_fill(&s);
    ow_music_state_transition((int8_t)target, &s, &ow_game_sound_ops);
}

int32_t __watcall ow_music_combat_check_win32(int32_t eax_in);
#pragma aux ow_music_combat_check_win32 "*"
int32_t __watcall ow_music_combat_check_win32(int32_t eax_in)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    return (int32_t)(((uint32_t)eax_in & 0xFFFFFF00u)
                     | (uint32_t)ow_music_combat_check(&s));
}

void __watcall ow_music_mission_tick_win32(int32_t this_obj);
#pragma aux ow_music_mission_tick_win32 "*"
void __watcall ow_music_mission_tick_win32(int32_t this_obj)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    ow_music_mission_tick(this_obj, &s, &ow_game_sound_ops);
}

void __watcall ow_cd_track_play_segment_win32(void);
#pragma aux ow_cd_track_play_segment_win32 "*"
void __watcall ow_cd_track_play_segment_win32(void)
{
    ow_audio_state s;
    game_audio_state_fill(&s);
    ow_cd_track_play_segment(&s, &ow_game_sound_ops);
}

int32_t __watcall ow_time_mark_us_win32(void);
#pragma aux ow_time_mark_us_win32 "*"
int32_t __watcall ow_time_mark_us_win32(void)
{
    ow_time_globals g;
    g.qpc_flag = (int32_t *)va(ow_exe_base, 0x00F9000Cu);
    g.qpc_scale = (const double *)va(ow_exe_base, 0x00F90004u);
    return ow_time_mark_us(&g, (uint32_t *)va(ow_exe_base, 0x00F8FFF8u),
                           &ow_game_time_ops);
}

void __watcall ow_qmix_music_play_win32(const int32_t *dev, int32_t slot,
                                        int32_t vol, int32_t pos);
#pragma aux ow_qmix_music_play_win32 "*"
void __watcall ow_qmix_music_play_win32(const int32_t *dev, int32_t slot,
                                        int32_t vol, int32_t pos)
{
    ow_qmixer_globals g;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38BCu);
    ow_qmix_music_play(dev, slot, vol, pos, &g,
                       &ow_game_qmixer_ops, &ow_game_sound_ops);
}

int32_t __watcall ow_qmix_music_get_pos_win32(void);
#pragma aux ow_qmix_music_get_pos_win32 "*"
int32_t __watcall ow_qmix_music_get_pos_win32(void)
{
    ow_qmixer_globals g;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38BCu);
    return ow_qmix_music_get_pos(&g, &ow_game_qmixer_ops, &ow_game_sound_ops);
}

void __watcall ow_qmix_music_set_vol_win32(int32_t unused_eax, int32_t vol);
#pragma aux ow_qmix_music_set_vol_win32 "*"
void __watcall ow_qmix_music_set_vol_win32(int32_t unused_eax, int32_t vol)
{
    ow_qmixer_globals g;
    (void)unused_eax;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38BCu);
    ow_qmix_channel_set_vol(vol, &g, &ow_game_qmixer_ops, &ow_game_sound_ops);
}

void __watcall ow_qmix_music_stop_win32(int32_t unused_eax, int32_t flush);
#pragma aux ow_qmix_music_stop_win32 "*"
void __watcall ow_qmix_music_stop_win32(int32_t unused_eax, int32_t flush)
{
    ow_qmixer_globals g;
    (void)unused_eax;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38BCu);
    ow_qmix_channel_stop((uint8_t)flush, &g,
                         &ow_game_qmixer_ops, &ow_game_sound_ops);
}

void __watcall ow_qmix_ambient_play_win32(const uint8_t *dev, int32_t slot,
                                          int32_t vol);
#pragma aux ow_qmix_ambient_play_win32 "*"
void __watcall ow_qmix_ambient_play_win32(const uint8_t *dev, int32_t slot,
                                          int32_t vol)
{
    ow_qmixer_globals g;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38C0u);
    ow_qmix_ambient_play((const int32_t *)(dev + 0x20u), slot, vol, &g,
                         &ow_game_qmixer_ops, &ow_game_sound_ops);
}

void __watcall ow_qmix_ambient_set_vol_win32(int32_t unused_eax, int32_t vol);
#pragma aux ow_qmix_ambient_set_vol_win32 "*"
void __watcall ow_qmix_ambient_set_vol_win32(int32_t unused_eax, int32_t vol)
{
    ow_qmixer_globals g;
    (void)unused_eax;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38C0u);
    ow_qmix_channel_set_vol(vol, &g, &ow_game_qmixer_ops, &ow_game_sound_ops);
}

void __watcall ow_qmix_ambient_stop_win32(int32_t unused_eax, int32_t flush);
#pragma aux ow_qmix_ambient_stop_win32 "*"
void __watcall ow_qmix_ambient_stop_win32(int32_t unused_eax, int32_t flush)
{
    ow_qmixer_globals g;
    (void)unused_eax;
    ow_qmixer_globals_fill(&g);
    g.channel = (const int32_t *)va(ow_exe_base, 0x00FA38C0u);
    ow_qmix_channel_stop((uint8_t)flush, &g,
                         &ow_game_qmixer_ops, &ow_game_sound_ops);
}

int32_t __watcall ow_cd_set_play_range_win32(uint8_t *cd_obj,
                                             uint32_t from, uint32_t to);
#pragma aux ow_cd_set_play_range_win32 "*"
int32_t __watcall ow_cd_set_play_range_win32(uint8_t *cd_obj,
                                             uint32_t from, uint32_t to)
{
    return ow_cd_set_play_range(cd_obj, from, to);
}

uint32_t __watcall ow_cd_status_pos_win32(const uint8_t *cd_obj,
                                          uint32_t *out_pos);
#pragma aux ow_cd_status_pos_win32 "*"
uint32_t __watcall ow_cd_status_pos_win32(const uint8_t *cd_obj,
                                          uint32_t *out_pos)
{
    return ow_cd_status_pos(cd_obj, out_pos, &ow_game_cd_audio_ops);
}

uint32_t __watcall ow_cd_status_mode_win32(const uint8_t *cd_obj,
                                           uint32_t *out_mode);
#pragma aux ow_cd_status_mode_win32 "*"
uint32_t __watcall ow_cd_status_mode_win32(const uint8_t *cd_obj,
                                           uint32_t *out_mode)
{
    return ow_cd_status_mode(cd_obj, out_mode, &ow_game_cd_audio_ops);
}

int32_t __watcall ow_cd_music_play_win32(int32_t unused_eax,
                                         uint32_t from, uint32_t to);
#pragma aux ow_cd_music_play_win32 "*"
int32_t __watcall ow_cd_music_play_win32(int32_t unused_eax,
                                         uint32_t from, uint32_t to)
{
    (void)unused_eax;
    return ow_cd_music_play((uint8_t *)va(ow_exe_base, 0x0135631Cu),
                            from, to, &ow_game_sound_ops);
}

int32_t __watcall ow_cd_music_pause_win32(void);
#pragma aux ow_cd_music_pause_win32 "*"
int32_t __watcall ow_cd_music_pause_win32(void)
{
    return ow_cd_music_pause((uint8_t *)va(ow_exe_base, 0x0135631Cu),
                             &ow_game_sound_ops);
}

int32_t __watcall ow_cd_music_pos_win32(int32_t unused_eax, uint32_t *out_pos);
#pragma aux ow_cd_music_pos_win32 "*"
int32_t __watcall ow_cd_music_pos_win32(int32_t unused_eax, uint32_t *out_pos)
{
    (void)unused_eax;
    return ow_cd_music_pos((uint8_t *)va(ow_exe_base, 0x0135631Cu),
                           out_pos, &ow_game_sound_ops);
}

void __watcall ow_mixer_set_cd_volume_win32(uint8_t *mixer, uint32_t vol);
#pragma aux ow_mixer_set_cd_volume_win32 "*"
void __watcall ow_mixer_set_cd_volume_win32(uint8_t *mixer, uint32_t vol)
{
    ow_mixer_set_cd_volume(mixer, vol,
                           (const int32_t *)va(ow_exe_base, 0x013FAFACu),
                           (uint32_t *)va(ow_exe_base, 0x0052D4F4u),
                           &ow_game_sound_ops);
}

void __watcall ow_mixer_apply_preset_win32(uint8_t *mixer, uint32_t preset);
#pragma aux ow_mixer_apply_preset_win32 "*"
void __watcall ow_mixer_apply_preset_win32(uint8_t *mixer, uint32_t preset)
{
    ow_mixer_preset_tables t;
    t.presets[0] = (uint32_t *)va(ow_exe_base, 0x013FAF70u);
    t.presets[1] = (uint32_t *)va(ow_exe_base, 0x0052D4B8u);
    t.presets[2] = (uint32_t *)va(ow_exe_base, 0x0052D4F4u);
    t.presets[3] = (uint32_t *)va(ow_exe_base, 0x0052D530u);
    ow_mixer_apply_preset(mixer, preset, &t,
                          &ow_game_mixer_ops, &ow_game_sound_ops);
}

void __watcall ow_mixer_set_line_volume_win32(uint8_t *mixer,
                                              uint32_t comp_type,
                                              uint32_t vol);
#pragma aux ow_mixer_set_line_volume_win32 "*"
void __watcall ow_mixer_set_line_volume_win32(uint8_t *mixer,
                                              uint32_t comp_type,
                                              uint32_t vol)
{
    ow_mixer_set_line_volume(mixer, comp_type, vol,
                             (const char *)va(ow_exe_base, 0x00524CDBu),
                             &ow_game_mixer_ops, &ow_game_sound_ops);
}

const char * __watcall ow_crt_strstr_win32(const char *haystack,
                                           const char *needle);
#pragma aux ow_crt_strstr_win32 "*"
const char * __watcall ow_crt_strstr_win32(const char *haystack,
                                           const char *needle)
{
    return ow_crt_strstr(haystack, needle);
}

/* batch 177: 37 SP sub-ticks beneath 0x433F70 (177a + 177b). */

typedef float (__watcall *ow_ret_f32_fn)(void);
static float game_frame_dt_scaled_sec(void)
{
    return ((ow_ret_f32_fn)va(ow_exe_base, 0x004CC534u))();
}

static void game_camera_globals_177(ow_camera_globals *g)
{
    g->tmp_in_f853c8 = (int32_t *)va(ow_exe_base, 0x00F853C8u);
    g->tmp_ang_f853d4 = (int16_t *)va(ow_exe_base, 0x00F853D4u);
    g->tmp_out_f853dc = (int32_t *)va(ow_exe_base, 0x00F853DCu);
    g->mat_f853e8 = (int32_t *)va(ow_exe_base, 0x00F853E8u);
    g->prev_pos_f85418 = (int32_t *)va(ow_exe_base, 0x00F85418u);
}

static void game_demolition_globals_177(ow_demolition_globals *g)
{
    g->state_648294 = (uint8_t *)va(ow_exe_base, 0x00648294u);
    g->vel_6478ec = (int32_t *)va(ow_exe_base, 0x006478ECu);
    g->snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
}

void __watcall ow_door_anim_tick_win32(void);
#pragma aux ow_door_anim_tick_win32 "*"
void __watcall ow_door_anim_tick_win32(void)
{
    ow_door_anim_globals g;
    g.doors_647754 = (uint8_t *)va(ow_exe_base, 0x00647754u);
    g.sound_obj_a045a4 = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    g.snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    ow_door_anim_tick(&g, &ow_game_sound_ops);
}

void __watcall ow_blow_tower_tick_win32(void);
#pragma aux ow_blow_tower_tick_win32 "*"
void __watcall ow_blow_tower_tick_win32(void)
{
    ow_demolition_globals g;
    game_demolition_globals_177(&g);
    ow_blow_tower_tick(&g, &ow_game_sound_ops);
}

void __watcall ow_structure_collapse_reset_win32(int32_t part_id, void *node);
#pragma aux ow_structure_collapse_reset_win32 "*"
void __watcall ow_structure_collapse_reset_win32(int32_t part_id, void *node)
{
    ow_demolition_globals g;
    game_demolition_globals_177(&g);
    ow_structure_collapse_reset(part_id, node, &g);
}

void __watcall ow_structure_collapse_tick_win32(void);
#pragma aux ow_structure_collapse_tick_win32 "*"
void __watcall ow_structure_collapse_tick_win32(void)
{
    ow_demolition_globals g;
    game_demolition_globals_177(&g);
    ow_structure_collapse_tick(&g, &ow_game_sound_ops);
}

int32_t * __watcall ow_vec3_jitter_rand_win32(const int32_t *base, int32_t rx,
                                              int32_t ry, int32_t rz);
#pragma aux ow_vec3_jitter_rand_win32 "*"
int32_t * __watcall ow_vec3_jitter_rand_win32(const int32_t *base, int32_t rx,
                                              int32_t ry, int32_t rz)
{
    return ow_vec3_jitter_rand(
        base, rx, ry, rz, (int32_t *)va(ow_exe_base, 0x00647910u),
        &ow_game_sound_ops);
}

void __watcall ow_patrol_mover_tick_win32(void);
#pragma aux ow_patrol_mover_tick_win32 "*"
void __watcall ow_patrol_mover_tick_win32(void)
{
    ow_patrol_mover_globals g;
    g.ent_idx_648850 = (const int32_t *)va(ow_exe_base, 0x00648850u);
    g.entities_647920 = (uint8_t *)va(ow_exe_base, 0x00647920u);
    g.wps_648854 = (const int32_t *)va(ow_exe_base, 0x00648854u);
    g.t_648884 = (float *)va(ow_exe_base, 0x00648884u);
    g.prev_648888 = (int32_t *)va(ow_exe_base, 0x00648888u);
    g.next_64888c = (int32_t *)va(ow_exe_base, 0x0064888Cu);
    g.node_648890 = (uint8_t *const *)va(ow_exe_base, 0x00648890u);
    g.sound_obj_a045a4 = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    ow_patrol_mover_tick(&g, game_frame_dt_scaled_sec, &ow_game_sound_ops);
}

void * __watcall ow_particle_spawn_vel_win32(const int32_t *pos,
                                             const int32_t *vel,
                                             int32_t scale, int32_t kind);
#pragma aux ow_particle_spawn_vel_win32 "*"
void * __watcall ow_particle_spawn_vel_win32(const int32_t *pos,
                                             const int32_t *vel,
                                             int32_t scale, int32_t kind)
{
    return ow_particle_spawn_vel(pos, vel, scale, (int8_t)kind,
                                 &ow_game_sound_ops);
}

void __watcall ow_collapse_marker_trigger_win32(const int32_t *pos);
#pragma aux ow_collapse_marker_trigger_win32 "*"
void __watcall ow_collapse_marker_trigger_win32(const int32_t *pos)
{
    ow_collapse_marker_trigger(
        pos, (uint8_t *const *)va(ow_exe_base, 0x0064AC2Cu),
        &ow_game_sound_ops);
}

void * __watcall ow_unit_slot_436740_win32(int32_t idx);
#pragma aux ow_unit_slot_436740_win32 "*"
void * __watcall ow_unit_slot_436740_win32(int32_t idx)
{
    return ow_unit_slot_436740(
        idx, (const int32_t *)va(ow_exe_base, 0x0064B5E8u),
        (void *const *)va(ow_exe_base, 0x0064B1DCu));
}

void __watcall ow_target_overlay_tick_win32(void);
#pragma aux ow_target_overlay_tick_win32 "*"
void __watcall ow_target_overlay_tick_win32(void)
{
    ow_target_overlay_globals g;
    g.enabled_527c48 = (const uint8_t *)va(ow_exe_base, 0x00527C48u);
    g.slots_6574b8 = (uint8_t *)va(ow_exe_base, 0x006574B8u);
    ow_target_overlay_tick(&g, &ow_game_sound_ops);
}

void __watcall ow_net_queue_event4_win32(uint32_t type, uint32_t param);
#pragma aux ow_net_queue_event4_win32 "*"
void __watcall ow_net_queue_event4_win32(uint32_t type, uint32_t param)
{
    ow_net_event4_globals g;
    g.pos_7205f8 = (int32_t *)va(ow_exe_base, 0x007205F8u);
    g.slot_720630 = (const int32_t *)va(ow_exe_base, 0x00720630u);
    g.buf_71f3e0 = (uint8_t *)va(ow_exe_base, 0x0071F3E0u);
    ow_net_queue_event4((uint8_t)type, (uint8_t)param, &g, &ow_game_sound_ops);
}

void __watcall ow_powerup_respawn_tick_win32(int32_t dt);
#pragma aux ow_powerup_respawn_tick_win32 "*"
void __watcall ow_powerup_respawn_tick_win32(int32_t dt)
{
    ow_powerup_respawn_globals g;
    g.enabled_7210d2 = (const uint8_t *)va(ow_exe_base, 0x007210D2u);
    g.count_7210d0 = (const int16_t *)va(ow_exe_base, 0x007210D0u);
    g.timer_7210d4 = (int16_t *)va(ow_exe_base, 0x007210D4u);
    g.slots_7211e8 = (uint8_t *)va(ow_exe_base, 0x007211E8u);
    ow_powerup_respawn_tick(dt, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_player_health_pct_win32(const uint8_t *player);
#pragma aux ow_player_health_pct_win32 "*"
int32_t __watcall ow_player_health_pct_win32(const uint8_t *player)
{
    return ow_player_health_pct(player);
}

void __watcall ow_world_switch_set_state_win32(uint32_t id, uint32_t unused_edx,
                                               uint32_t state);
#pragma aux ow_world_switch_set_state_win32 "*"
void __watcall ow_world_switch_set_state_win32(uint32_t id, uint32_t unused_edx,
                                               uint32_t state)
{
    (void)unused_edx;
    ow_world_switch_set_state(
        (uint16_t)id, (uint16_t)state,
        (uint8_t *const *)va(ow_exe_base, 0x00F8528Cu),
        &ow_game_sound_ops);
}

void __watcall ow_vec3_look_angles_win32(int16_t *out, const int32_t *from,
                                         const int32_t *to);
#pragma aux ow_vec3_look_angles_win32 "*"
void __watcall ow_vec3_look_angles_win32(int16_t *out, const int32_t *from,
                                         const int32_t *to)
{
    ow_vec3_look_angles(out, from, to, &ow_game_sound_ops);
}

void __watcall ow_mission_voice_timer_tick_win32(void);
#pragma aux ow_mission_voice_timer_tick_win32 "*"
void __watcall ow_mission_voice_timer_tick_win32(void)
{
    ow_voice_timer_globals g;
    g.timer_f852bc = (int32_t *)va(ow_exe_base, 0x00F852BCu);
    g.state_f852b8 = (uint8_t *)va(ow_exe_base, 0x00F852B8u);
    g.voice_id_52bbcc = (int32_t *)va(ow_exe_base, 0x0052BBCCu);
    ow_mission_voice_timer_tick(&g, &ow_game_sound_ops);
}

void __watcall ow_camera_tick_win32(uint8_t *player);
#pragma aux ow_camera_tick_win32 "*"
void __watcall ow_camera_tick_win32(uint8_t *player)
{
    ow_camera_globals g;
    game_camera_globals_177(&g);
    ow_camera_tick(player, &g, &ow_game_sound_ops);
}

void __watcall ow_camera_wall_clip_win32(uint8_t *player);
#pragma aux ow_camera_wall_clip_win32 "*"
void __watcall ow_camera_wall_clip_win32(uint8_t *player)
{
    ow_camera_globals g;
    game_camera_globals_177(&g);
    ow_camera_wall_clip(player, &g, &ow_game_sound_ops);
}

void __watcall ow_sound_stop_current_win32(void);
#pragma aux ow_sound_stop_current_win32 "*"
void __watcall ow_sound_stop_current_win32(void)
{
    ow_sound_stop_current(
        (const int32_t *)va(ow_exe_base, 0x0135638Cu),
        (const int32_t *)va(ow_exe_base, 0x00FA265Cu),
        &ow_game_sound_ops);
}

void * __watcall ow_sound_door_pos_get_win32(uint32_t unused_eax, int32_t idx);
#pragma aux ow_sound_door_pos_get_win32 "*"
void * __watcall ow_sound_door_pos_get_win32(uint32_t unused_eax, int32_t idx)
{
    (void)unused_eax;
    return ow_sound_door_pos_get(idx, (uint8_t *)va(ow_exe_base, 0x00F89C88u));
}

void * __watcall ow_sound_special_door_pos_win32(void);
#pragma aux ow_sound_special_door_pos_win32 "*"
void * __watcall ow_sound_special_door_pos_win32(void)
{
    return ow_sound_special_door_pos(va(ow_exe_base, 0x00F89DF0u));
}

void __watcall ow_sound_set_player_pos_win32(uint32_t unused_eax,
                                             const int32_t *pos);
#pragma aux ow_sound_set_player_pos_win32 "*"
void __watcall ow_sound_set_player_pos_win32(uint32_t unused_eax,
                                             const int32_t *pos)
{
    (void)unused_eax;
    ow_sound_set_player_pos(pos, (int32_t *)va(ow_exe_base, 0x00F8C2C4u));
}

void __watcall ow_sound_set_player_hp_win32(uint32_t unused_eax, int32_t hp);
#pragma aux ow_sound_set_player_hp_win32 "*"
void __watcall ow_sound_set_player_hp_win32(uint32_t unused_eax, int32_t hp)
{
    (void)unused_eax;
    ow_sound_set_player_hp(hp, (int32_t *)va(ow_exe_base, 0x00F8C1ECu));
}

void __watcall ow_sound_set_underwater_win32(uint32_t unused_eax,
                                             uint32_t flag);
#pragma aux ow_sound_set_underwater_win32 "*"
void __watcall ow_sound_set_underwater_win32(uint32_t unused_eax,
                                             uint32_t flag)
{
    (void)unused_eax;
    ow_sound_set_underwater((uint8_t)flag,
                            (uint8_t *)va(ow_exe_base, 0x00F8C2D1u));
}

void __watcall ow_sound_set_splash_state_win32(uint32_t unused_eax,
                                               uint32_t active);
#pragma aux ow_sound_set_splash_state_win32 "*"
void __watcall ow_sound_set_splash_state_win32(uint32_t unused_eax,
                                               uint32_t active)
{
    ow_splash_globals g;
    (void)unused_eax;
    g.splash_f8c2d0 = (uint8_t *)va(ow_exe_base, 0x00F8C2D0u);
    g.player_pos_f8c2c4 = (const int32_t *)va(ow_exe_base, 0x00F8C2C4u);
    g.snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    g.snd_dev_135638c = (const int32_t *)va(ow_exe_base, 0x0135638Cu);
    ow_sound_set_splash_state((uint8_t)active, &g, &ow_game_sound_ops);
}

uint8_t __watcall ow_sound_emitter_set_pos_win32(uint32_t unused_eax,
                                                 int32_t slot,
                                                 const int32_t *pos);
#pragma aux ow_sound_emitter_set_pos_win32 "*"
uint8_t __watcall ow_sound_emitter_set_pos_win32(uint32_t unused_eax,
                                                 int32_t slot,
                                                 const int32_t *pos)
{
    (void)unused_eax;
    return ow_sound_emitter_set_pos(
        (int8_t)slot, pos, (uint8_t *)va(ow_exe_base, 0x00F8BB54u));
}

int32_t __watcall ow_angle_approach_i16_win32(int32_t cur, int32_t tgt,
                                              int32_t rate);
#pragma aux ow_angle_approach_i16_win32 "*"
int32_t __watcall ow_angle_approach_i16_win32(int32_t cur, int32_t tgt,
                                              int32_t rate)
{
    return ow_angle_approach_i16(cur, tgt, rate, &ow_game_sound_ops);
}

int32_t __watcall ow_world_raycast_win32(int32_t a0, int32_t a1, int32_t a2,
                                         int32_t a3, int32_t st0, int32_t st1);
#pragma aux ow_world_raycast_win32 "*"
int32_t __watcall ow_world_raycast_win32(int32_t a0, int32_t a1, int32_t a2,
                                         int32_t a3, int32_t st0, int32_t st1)
{
    return ow_world_raycast(
        a0, a1, a2, a3, st0, st1, (uint32_t *)va(ow_exe_base, 0x00F8D390u),
        &ow_game_sound_ops);
}

float __watcall ow_frame_dt_sec_win32(void);
#pragma aux ow_frame_dt_sec_win32 "*"
float __watcall ow_frame_dt_sec_win32(void)
{
    return ow_frame_dt_sec((const float *)va(ow_exe_base, 0x00F8FFE8u));
}

float __watcall ow_frame_dt_scaled_sec_win32(void);
#pragma aux ow_frame_dt_scaled_sec_win32 "*"
float __watcall ow_frame_dt_scaled_sec_win32(void)
{
    return ow_frame_dt_scaled_sec((const float *)va(ow_exe_base, 0x00F8FFECu));
}

void __watcall ow_anim_node_set_frame_win32(uint8_t *node, uint32_t frame);
#pragma aux ow_anim_node_set_frame_win32 "*"
void __watcall ow_anim_node_set_frame_win32(uint8_t *node, uint32_t frame)
{
    ow_anim_node_set_frame(node, frame, &ow_game_sound_ops);
}

void __watcall ow_shatter_collect_tris_win32(uint8_t *node);
#pragma aux ow_shatter_collect_tris_win32 "*"
void __watcall ow_shatter_collect_tris_win32(uint8_t *node)
{
    ow_shatter_collect_globals g;
    g.tri_count_12d6a1c = (int32_t *)va(ow_exe_base, 0x012D6A1Cu);
    g.batch_count_12d6a20 = (int32_t *)va(ow_exe_base, 0x012D6A20u);
    g.aux_count_12d6a24 = (int32_t *)va(ow_exe_base, 0x012D6A24u);
    g.flag_a_12d6a4c = (int32_t *)va(ow_exe_base, 0x012D6A4Cu);
    g.flag_b_12d6a50 = (int32_t *)va(ow_exe_base, 0x012D6A50u);
    g.xform_ctx_12d6a54 = (const int32_t *)va(ow_exe_base, 0x012D6A54u);
    g.scale_cur_52d210 = (int32_t *)va(ow_exe_base, 0x0052D210u);
    g.scale_src_52d214 = (const int32_t *)va(ow_exe_base, 0x0052D214u);
    g.parts_buf_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x012BA6D8u);
    g.mats_buf_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x012C23D8u);
    g.scratch_va = (uint32_t)(uintptr_t)va(ow_exe_base, 0x012C6ED8u);
    ow_shatter_collect_tris(node, &g, &ow_game_sound_ops);
}

void __watcall ow_camera_set_look_target_win32(const int32_t *pos, int32_t idx);
#pragma aux ow_camera_set_look_target_win32 "*"
void __watcall ow_camera_set_look_target_win32(const int32_t *pos, int32_t idx)
{
    ow_camera_set_look_target(
        pos, idx, (uint8_t *const *)va(ow_exe_base, 0x012D6CC8u));
}

void __watcall ow_view_set_angles_win32(const void *ang, int32_t idx);
#pragma aux ow_view_set_angles_win32 "*"
void __watcall ow_view_set_angles_win32(const void *ang, int32_t idx)
{
    ow_view_set_angles(ang, idx,
                       (uint8_t *const *)va(ow_exe_base, 0x012D6CD0u));
}

void __watcall ow_view_set_pos_win32(const void *pos, int32_t idx);
#pragma aux ow_view_set_pos_win32 "*"
void __watcall ow_view_set_pos_win32(const void *pos, int32_t idx)
{
    ow_view_set_pos(pos, idx, (uint8_t *const *)va(ow_exe_base, 0x012D6CD0u));
}

void __watcall ow_shatter_spawn_win32(uint8_t *node, const int32_t *pos,
                                      int32_t base_vz, int32_t ttl);
#pragma aux ow_shatter_spawn_win32 "*"
void __watcall ow_shatter_spawn_win32(uint8_t *node, const int32_t *pos,
                                      int32_t base_vz, int32_t ttl)
{
    ow_shatter_spawn_globals g;
    g.root_12d7780 = (uint8_t *const *)va(ow_exe_base, 0x012D7780u);
    g.ctx_12d777c = (uint8_t *const *)va(ow_exe_base, 0x012D777Cu);
    g.slots_12d7784 = (uint8_t *)va(ow_exe_base, 0x012D7784u);
    g.cur_slot_12d8244 = (uint8_t **)va(ow_exe_base, 0x012D8244u);
    ow_shatter_spawn(node, pos, base_vz, ttl, &g, &ow_game_sound_ops);
}

void __watcall ow_shatter_record_parts_win32(const uint8_t *entries,
                                             int32_t count,
                                             const uint8_t *mats);
#pragma aux ow_shatter_record_parts_win32 "*"
void __watcall ow_shatter_record_parts_win32(const uint8_t *entries,
                                             int32_t count,
                                             const uint8_t *mats)
{
    ow_shatter_record_parts(
        entries, count, mats,
        (uint8_t *const *)va(ow_exe_base, 0x012D8244u), &ow_game_sound_ops);
}

/* batch 178: 0x411E78 Units/AI tick and 20 sub-routines. */
typedef uint8_t (__watcall *ow_u178_vcall04_fn)(void *);
typedef void (__watcall *ow_u178_vcall08_fn)(void *, int32_t, int32_t, int32_t, void *);
typedef void (__watcall *ow_u178_vcall14_fn)(void *, int32_t, int32_t);
typedef void (__watcall *ow_u178_vcall28_fn)(void *, int32_t);

static uint8_t game_u178_vcall04(void *actor)
{
    const void *const *vt;
    memcpy(&vt, (const uint8_t *)actor + 0x3C, sizeof vt);
    return ((ow_u178_vcall04_fn)vt[0x04 / 4])(actor);
}

static void game_u178_vcall08(void *actor, int32_t a1, int32_t dmg,
                            int32_t hit_type, void *dir)
{
    const void *const *vt;
    memcpy(&vt, (const uint8_t *)actor + 0x3C, sizeof vt);
    ((ow_u178_vcall08_fn)vt[0x08 / 4])(actor, a1, dmg, hit_type, dir);
}

static void game_u178_vcall14(void *actor, int32_t squad_idx, int32_t rank)
{
    const void *const *vt;
    memcpy(&vt, (const uint8_t *)actor + 0x3C, sizeof vt);
    ((ow_u178_vcall14_fn)vt[0x14 / 4])(actor, squad_idx, rank);
}

static void game_u178_vcall28(void *actor, int32_t dt)
{
    const void *const *vt;
    memcpy(&vt, (const uint8_t *)actor + 0x3C, sizeof vt);
    ((ow_u178_vcall28_fn)vt[0x28 / 4])(actor, dt);
}

static const ow_units_ops ow_game_units178_ops = {
    game_tu_call_regs, game_u178_vcall04, game_u178_vcall08,
    game_u178_vcall14, game_u178_vcall28
};

static void game_units_globals_178(ow_units_globals *g)
{
    g->unit_count_530010 = (int32_t *)va(ow_exe_base, 0x00530010u);
    g->squads_530014 = (uint8_t *)va(ow_exe_base, 0x00530014u);
    g->vis_nodes_533a14 = (uint8_t **)va(ow_exe_base, 0x00533A14u);
    g->vis_owners_533ad4 = (uint8_t *)va(ow_exe_base, 0x00533AD4u);
}

int32_t __watcall ow_unit_count_get_win32(void);
#pragma aux ow_unit_count_get_win32 "*"
int32_t __watcall ow_unit_count_get_win32(void)
{
    return ow_unit_count_get((const int32_t *)va(ow_exe_base, 0x00530010u));
}

void __watcall ow_squad_waypoint_tick_win32(uint8_t *squad);
#pragma aux ow_squad_waypoint_tick_win32 "*"
void __watcall ow_squad_waypoint_tick_win32(uint8_t *squad)
{
    ow_squad_waypoint_tick(squad, &ow_game_units178_ops);
}

void __watcall ow_squad_abstract_combat_win32(uint8_t *squad);
#pragma aux ow_squad_abstract_combat_win32 "*"
void __watcall ow_squad_abstract_combat_win32(uint8_t *squad)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_squad_abstract_combat(squad, &g, &ow_game_units178_ops);
}

void __watcall ow_squad_unmaterialized_order_tick_win32(uint8_t *squad,
                                                        int32_t dt);
#pragma aux ow_squad_unmaterialized_order_tick_win32 "*"
void __watcall ow_squad_unmaterialized_order_tick_win32(uint8_t *squad,
                                                        int32_t dt)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_squad_unmaterialized_order_tick(squad, dt, &g, &ow_game_units178_ops);
}

void __watcall ow_units_update_tick_win32(const int32_t *focus_pts,
                                          int32_t focus_cnt);
#pragma aux ow_units_update_tick_win32 "*"
void __watcall ow_units_update_tick_win32(const int32_t *focus_pts,
                                          int32_t focus_cnt)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_units_update_tick(focus_pts, focus_cnt, &g, &ow_game_units178_ops);
}

void __watcall ow_squad_materialize_win32(int32_t squad_idx);
#pragma aux ow_squad_materialize_win32 "*"
void __watcall ow_squad_materialize_win32(int32_t squad_idx)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_squad_materialize(squad_idx, &g, &ow_game_units178_ops);
}

void __watcall ow_squad_abstract_move_win32(uint8_t *squad,
                                            const int32_t *dst, int32_t dt);
#pragma aux ow_squad_abstract_move_win32 "*"
void __watcall ow_squad_abstract_move_win32(uint8_t *squad,
                                            const int32_t *dst, int32_t dt)
{
    ow_squad_abstract_move(squad, dst, dt);
}

void __watcall ow_units_lod_materialize_win32(const int32_t *focus_pts,
                                              int32_t focus_cnt, int32_t dt);
#pragma aux ow_units_lod_materialize_win32 "*"
void __watcall ow_units_lod_materialize_win32(const int32_t *focus_pts,
                                              int32_t focus_cnt, int32_t dt)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_units_lod_materialize(focus_pts, focus_cnt, dt, &g, &ow_game_units178_ops);
}

void __watcall ow_squad_acquire_target_win32(uint8_t *squad);
#pragma aux ow_squad_acquire_target_win32 "*"
void __watcall ow_squad_acquire_target_win32(uint8_t *squad)
{
    ow_units_globals g;
    game_units_globals_178(&g);
    ow_squad_acquire_target(squad, &g, &ow_game_units178_ops);
}

int32_t * __watcall ow_formation_offset_local_win32(int32_t form, int32_t rank,
                                                    int32_t spacing,
                                                    int32_t *out);
#pragma aux ow_formation_offset_local_win32 "*"
int32_t * __watcall ow_formation_offset_local_win32(int32_t form, int32_t rank,
                                                    int32_t spacing,
                                                    int32_t *out)
{
    return ow_formation_offset_local(
        form, rank, spacing, out,
        (const int32_t *)va(ow_exe_base, 0x00527B80u),
        (const int32_t *)va(ow_exe_base, 0x00527BC8u));
}

int32_t * __watcall ow_formation_offset_world_win32(int32_t form, int32_t rank,
                                                    int32_t spacing,
                                                    int32_t *out,
                                                    const int32_t *mat);
#pragma aux ow_formation_offset_world_win32 "*"
int32_t * __watcall ow_formation_offset_world_win32(int32_t form, int32_t rank,
                                                    int32_t spacing,
                                                    int32_t *out,
                                                    const int32_t *mat)
{
    return ow_formation_offset_world(
        (int8_t)form, rank, spacing, out, mat, &ow_game_units178_ops);
}

int32_t __watcall ow_actor_list_count_win32(void);
#pragma aux ow_actor_list_count_win32 "*"
int32_t __watcall ow_actor_list_count_win32(void)
{
    return ow_actor_list_count((const int32_t *)va(ow_exe_base, 0x0064B5E8u));
}

void * __watcall ow_actor_list_base_win32(void);
#pragma aux ow_actor_list_base_win32 "*"
void * __watcall ow_actor_list_base_win32(void)
{
    return ow_actor_list_base(va(ow_exe_base, 0x0064B1DCu));
}

int32_t __watcall ow_live_unit_attach_visual_win32(int32_t idx, uint8_t *vis);
#pragma aux ow_live_unit_attach_visual_win32 "*"
int32_t __watcall ow_live_unit_attach_visual_win32(int32_t idx, uint8_t *vis)
{
    return ow_live_unit_attach_visual(
        idx, vis, (uint8_t *const *)va(ow_exe_base, 0x0071B878u),
        &ow_game_units178_ops);
}

uint8_t __watcall ow_live_unit_arrived_win32(int32_t idx, const int32_t *nav,
                                             int32_t rad);
#pragma aux ow_live_unit_arrived_win32 "*"
uint8_t __watcall ow_live_unit_arrived_win32(int32_t idx, const int32_t *nav,
                                             int32_t rad)
{
    return ow_live_unit_arrived(
        idx, nav, rad, (const int32_t *)va(ow_exe_base, 0x0071BC60u),
        (uint8_t *const *)va(ow_exe_base, 0x0071B878u), &ow_game_units178_ops);
}

void __watcall ow_actor_bind_node_win32(uint8_t *actor, void *node);
#pragma aux ow_actor_bind_node_win32 "*"
void __watcall ow_actor_bind_node_win32(uint8_t *actor, void *node)
{
    ow_actor_bind_node(actor, node);
}

void __watcall ow_actor_set_pos_win32(uint8_t *actor, const int32_t *pos);
#pragma aux ow_actor_set_pos_win32 "*"
void __watcall ow_actor_set_pos_win32(uint8_t *actor, const int32_t *pos)
{
    ow_actor_set_pos(actor, pos);
}

void __watcall ow_actor_set_angles_win32(uint8_t *actor, const int16_t *ang);
#pragma aux ow_actor_set_angles_win32 "*"
void __watcall ow_actor_set_angles_win32(uint8_t *actor, const int16_t *ang)
{
    ow_actor_set_angles(actor, ang);
}

void * __watcall ow_nav_point_get_win32(int32_t idx);
#pragma aux ow_nav_point_get_win32 "*"
void * __watcall ow_nav_point_get_win32(int32_t idx)
{
    return ow_nav_point_get(idx, va(ow_exe_base, 0x00A01AC0u));
}

void __watcall ow_trigger_event_fire_win32(const uint8_t *ev);
#pragma aux ow_trigger_event_fire_win32 "*"
void __watcall ow_trigger_event_fire_win32(const uint8_t *ev)
{
    ow_trigger_fire_globals g;
    g.trig_count_a026ec = (uint32_t *)va(ow_exe_base, 0x00A026ECu);
    g.trigs_a026f0 = (uint8_t *)va(ow_exe_base, 0x00A026F0u);
    g.act_count_a02ad8 = (uint32_t *)va(ow_exe_base, 0x00A02AD8u);
    g.acts_a02adc = (uint8_t *)va(ow_exe_base, 0x00A02ADCu);
    ow_trigger_event_fire(ev, &g, &ow_game_units178_ops);
}

int32_t __watcall ow_mission_unit_find_win32(int32_t mis_id,
                                             int32_t *out_is_player);
#pragma aux ow_mission_unit_find_win32 "*"
int32_t __watcall ow_mission_unit_find_win32(int32_t mis_id,
                                             int32_t *out_is_player)
{
    return ow_mission_unit_find(
        mis_id, out_is_player,
        (const int16_t *)va(ow_exe_base, 0x00A026D2u), &ow_game_units178_ops);
}

/* batch 179: 0x4A9888 Projectile & Env Pool Tick (29 hooks). */
typedef void (__watcall *ow_p179_vcall0C_fn)(void *, int32_t, int32_t);

static void game_p179_vcall0C(void *actor, int32_t owner_idx, int32_t proj_type)
{
    const void *const *vt;
    memcpy(&vt, (const uint8_t *)actor + 0x3C, sizeof vt);
    ((ow_p179_vcall0C_fn)vt[0x0C / 4])(actor, owner_idx, proj_type);
}

static const ow_proj_ops ow_game_proj179_ops = {
    game_tu_call_regs, game_frame_dt_scaled_sec,
    game_u178_vcall04, game_u178_vcall08, game_p179_vcall0C
};

static void game_proj_globals_179(ow_proj_globals *g)
{
    g->projs_f85454 = (uint8_t *)va(ow_exe_base, 0x00F85454u);
    g->lights_f87484 = (void **)va(ow_exe_base, 0x00F87484u);
    g->homing_f87e0c = (uint8_t *)va(ow_exe_base, 0x00F87E0Cu);
    g->trails_f8846c = (uint8_t *)va(ow_exe_base, 0x00F8846Cu);
    g->ballistic_f8900c = (uint8_t *)va(ow_exe_base, 0x00F8900Cu);
    g->swarm_f8969c = (uint8_t *)va(ow_exe_base, 0x00F8969Cu);
    g->lightning_f8991c = (uint8_t *)va(ow_exe_base, 0x00F8991Cu);
    g->ray_hit_f85424 = (uint8_t *)va(ow_exe_base, 0x00F85424u);
    g->beam_f8c008 = (uint8_t *)va(ow_exe_base, 0x00F8C008u);
    g->snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    g->sound_obj_a045a4 = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    g->burns_64a60c = (uint8_t *)va(ow_exe_base, 0x0064A60Cu);
    g->destr_count_64791c = (const int32_t *)va(ow_exe_base, 0x0064791Cu);
    g->destr_647920 = (uint8_t *)va(ow_exe_base, 0x00647920u);
    g->world_656b48 = (void *const *)va(ow_exe_base, 0x00656B48u);
    g->ground_657258 = (uint8_t *)va(ow_exe_base, 0x00657258u);
    g->voxel_12d6c44 = (const uint8_t *)va(ow_exe_base, 0x012D6C44u);
    g->col_mode_1353054 = (int32_t *)va(ow_exe_base, 0x01353054u);
    g->col_mat_1353058 = (void **)va(ow_exe_base, 0x01353058u);
    g->col_block_1353698 = (uint8_t *)va(ow_exe_base, 0x01353698u);
    g->voxel_shift_52d2b8 = (const uint8_t *)va(ow_exe_base, 0x0052D2B8u);
}

uint8_t __watcall ow_proj_env_pool_tick_win32(float dt_frames);
#pragma aux ow_proj_env_pool_tick_win32 "*"
uint8_t __watcall ow_proj_env_pool_tick_win32(float dt_frames)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    return ow_proj_env_pool_tick(dt_frames, &g, &ow_game_proj179_ops);
}

void __watcall ow_trail_ribbon_tick_win32(uint8_t *pool, int32_t cnt, int32_t dt);
#pragma aux ow_trail_ribbon_tick_win32 "*"
void __watcall ow_trail_ribbon_tick_win32(uint8_t *pool, int32_t cnt, int32_t dt)
{
    ow_trail_ribbon_tick(pool, cnt, (int8_t)dt);
}

void __watcall ow_homing_mover_tick_win32(uint8_t *pool, int32_t cnt, int32_t grav);
#pragma aux ow_homing_mover_tick_win32 "*"
void __watcall ow_homing_mover_tick_win32(uint8_t *pool, int32_t cnt, int32_t grav)
{
    ow_homing_mover_tick(pool, cnt, grav, &ow_game_proj179_ops);
}

void __watcall ow_homing_steer_angles_win32(uint8_t *slot, float dt);
#pragma aux ow_homing_steer_angles_win32 "*"
void __watcall ow_homing_steer_angles_win32(uint8_t *slot, float dt)
{
    ow_homing_steer_angles(slot, dt, &ow_game_proj179_ops);
}

void __watcall ow_ballistic_mover_tick_win32(uint8_t *pool, int32_t cnt, int32_t grav);
#pragma aux ow_ballistic_mover_tick_win32 "*"
void __watcall ow_ballistic_mover_tick_win32(uint8_t *pool, int32_t cnt, int32_t grav)
{
    ow_ballistic_mover_tick(pool, cnt, grav, &ow_game_proj179_ops);
}

void __watcall ow_swarm_mover_tick_win32(uint8_t *pool, int32_t cnt);
#pragma aux ow_swarm_mover_tick_win32 "*"
void __watcall ow_swarm_mover_tick_win32(uint8_t *pool, int32_t cnt)
{
    ow_swarm_mover_tick(pool, cnt, &ow_game_proj179_ops);
}

int32_t __watcall ow_burn_pool_tick_win32(float dt);
#pragma aux ow_burn_pool_tick_win32 "*"
int32_t __watcall ow_burn_pool_tick_win32(float dt)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    return ow_burn_pool_tick(dt, &g, &ow_game_proj179_ops);
}

void __watcall ow_burn_slot_step_win32(uint8_t *slot, float dt);
#pragma aux ow_burn_slot_step_win32 "*"
void __watcall ow_burn_slot_step_win32(uint8_t *slot, float dt)
{
    ow_burn_slot_step(slot, dt, &ow_game_proj179_ops);
}

void __watcall ow_proj_linear_step_win32(uint8_t *proj, float dt_sec, int32_t gravity);
#pragma aux ow_proj_linear_step_win32 "*"
void __watcall ow_proj_linear_step_win32(uint8_t *proj, float dt_sec, int32_t gravity)
{
    ow_proj_linear_step(proj, dt_sec, gravity);
}

void __watcall ow_proj_free_win32(uint8_t *proj);
#pragma aux ow_proj_free_win32 "*"
void __watcall ow_proj_free_win32(uint8_t *proj)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    ow_proj_free(proj, &g, &ow_game_proj179_ops);
}

int32_t __watcall ow_proj_loop_sound_id_win32(void *unused, uint32_t type);
#pragma aux ow_proj_loop_sound_id_win32 "*"
int32_t __watcall ow_proj_loop_sound_id_win32(void *unused, uint32_t type)
{
    (void)unused;
    return ow_proj_loop_sound_id(type);
}

void __watcall ow_ballistic_slot_free_win32(uint8_t *proj);
#pragma aux ow_ballistic_slot_free_win32 "*"
void __watcall ow_ballistic_slot_free_win32(uint8_t *proj)
{
    ow_ballistic_slot_free(proj);
}

void __watcall ow_homing_slot_free_win32(uint8_t *proj);
#pragma aux ow_homing_slot_free_win32 "*"
void __watcall ow_homing_slot_free_win32(uint8_t *proj)
{
    ow_homing_slot_free(proj);
}

void __watcall ow_swarm_slot_free_win32(uint8_t *proj);
#pragma aux ow_swarm_slot_free_win32 "*"
void __watcall ow_swarm_slot_free_win32(uint8_t *proj)
{
    ow_swarm_slot_free(proj);
}

int32_t __watcall ow_proj_collide_step_win32(uint8_t *proj);
#pragma aux ow_proj_collide_step_win32 "*"
int32_t __watcall ow_proj_collide_step_win32(uint8_t *proj)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    return ow_proj_collide_step(proj, &g, &ow_game_proj179_ops);
}

int32_t __watcall ow_actor_segment_hit_win32(uint8_t *const *actors, int32_t cnt,
                                             const int32_t *p0, const int32_t *p1,
                                             int32_t seg_len, int32_t rad);
#pragma aux ow_actor_segment_hit_win32 "*"
int32_t __watcall ow_actor_segment_hit_win32(uint8_t *const *actors, int32_t cnt,
                                             const int32_t *p0, const int32_t *p1,
                                             int32_t seg_len, int32_t rad)
{
    return ow_actor_segment_hit(actors, cnt, p0, p1, seg_len, rad,
                                &ow_game_proj179_ops);
}

void * __watcall ow_ground_height_query_win32(const int32_t *pos);
#pragma aux ow_ground_height_query_win32 "*"
void * __watcall ow_ground_height_query_win32(const int32_t *pos)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    return ow_ground_height_query(pos, &g, &ow_game_proj179_ops);
}

int32_t __watcall ow_terrain_height_at_win32(uint8_t *q, const int32_t *pos);
#pragma aux ow_terrain_height_at_win32 "*"
int32_t __watcall ow_terrain_height_at_win32(uint8_t *q, const int32_t *pos)
{
    return ow_terrain_height_at(
        q, pos, (void *const *)va(ow_exe_base, 0x00656B48u), &ow_game_proj179_ops);
}

void __watcall ow_collide_push_vec_win32(int32_t *out, const uint8_t *hits,
                                         int32_t idx);
#pragma aux ow_collide_push_vec_win32 "*"
void __watcall ow_collide_push_vec_win32(int32_t *out, const uint8_t *hits,
                                         int32_t idx)
{
    ow_collide_push_vec(out, hits, (int16_t)idx);
}

void __watcall ow_part_collide_world_win32(uint8_t *part, uint8_t *hits,
                                           int32_t test_terrain, void *extra,
                                           void *arg4);
#pragma aux ow_part_collide_world_win32 "*"
void __watcall ow_part_collide_world_win32(uint8_t *part, uint8_t *hits,
                                           int32_t test_terrain, void *extra,
                                           void *arg4)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    ow_part_collide_world(part, hits, test_terrain, extra, arg4,
                          &g, &ow_game_proj179_ops);
}

int32_t __watcall ow_voxel_grid_cell_empty_win32(int32_t x, int32_t y, int32_t z);
#pragma aux ow_voxel_grid_cell_empty_win32 "*"
int32_t __watcall ow_voxel_grid_cell_empty_win32(int32_t x, int32_t y, int32_t z)
{
    return ow_voxel_grid_cell_empty(
        x, y, z, (const uint8_t *)va(ow_exe_base, 0x012D6C44u));
}

void __watcall ow_vec3_normalize_q12_win32(const int32_t *in, int32_t *out);
#pragma aux ow_vec3_normalize_q12_win32 "*"
void __watcall ow_vec3_normalize_q12_win32(const int32_t *in, int32_t *out)
{
    ow_vec3_normalize_q12(in, out);
}

int32_t __watcall ow_proj_world_ray_hit_win32(uint8_t *proj, int32_t *oid,
                                              int32_t *sid);
#pragma aux ow_proj_world_ray_hit_win32 "*"
int32_t __watcall ow_proj_world_ray_hit_win32(uint8_t *proj, int32_t *oid,
                                              int32_t *sid)
{
    return ow_proj_world_ray_hit(
        proj, oid, sid, (uint8_t *)va(ow_exe_base, 0x00F85424u),
        &ow_game_proj179_ops);
}

void __watcall ow_world_ray_segment_win32(const int32_t *p0, const int32_t *p1,
                                          int32_t steps, uint8_t *out);
#pragma aux ow_world_ray_segment_win32 "*"
void __watcall ow_world_ray_segment_win32(const int32_t *p0, const int32_t *p1,
                                          int32_t steps, uint8_t *out)
{
    ow_world_ray_segment(
        p0, p1, steps, out, (uint8_t *)va(ow_exe_base, 0x01353698u),
        &ow_game_proj179_ops);
}

void __watcall ow_world_cell_ray_win32(uint8_t *part, uint8_t *out, int32_t rad);
#pragma aux ow_world_cell_ray_win32 "*"
void __watcall ow_world_cell_ray_win32(uint8_t *part, uint8_t *out, int32_t rad)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    ow_world_cell_ray(part, out, rad, &g, &ow_game_proj179_ops);
}

void * __watcall ow_ballistic_ground_test_win32(const int32_t *pos,
                                                int32_t up_tiles,
                                                int32_t down_tiles);
#pragma aux ow_ballistic_ground_test_win32 "*"
void * __watcall ow_ballistic_ground_test_win32(const int32_t *pos,
                                                int32_t up_tiles,
                                                int32_t down_tiles)
{
    ow_proj_globals g;
    game_proj_globals_179(&g);
    return ow_ballistic_ground_test(pos, up_tiles, down_tiles, &g,
                                    &ow_game_proj179_ops);
}

uint8_t __watcall ow_proj_detonate_win32(int32_t unused, int32_t slot_idx);
#pragma aux ow_proj_detonate_win32 "*"
uint8_t __watcall ow_proj_detonate_win32(int32_t unused, int32_t slot_idx)
{
    ow_proj_globals g;
    (void)unused;
    game_proj_globals_179(&g);
    return ow_proj_detonate((int16_t)slot_idx, &g, &ow_game_proj179_ops);
}

void * __watcall ow_explosion_particle_spawn_win32(const int32_t *pos,
                                                   int32_t scale, int32_t kind,
                                                   int32_t flash);
#pragma aux ow_explosion_particle_spawn_win32 "*"
void * __watcall ow_explosion_particle_spawn_win32(const int32_t *pos,
                                                   int32_t scale, int32_t kind,
                                                   int32_t flash)
{
    return ow_explosion_particle_spawn(pos, scale, (int8_t)kind, flash,
                                       &ow_game_proj179_ops);
}

void __watcall ow_destructible_splash_loop_win32(const int32_t *pos, int32_t rad,
                                                 int32_t dmg, int32_t unused);
#pragma aux ow_destructible_splash_loop_win32 "*"
void __watcall ow_destructible_splash_loop_win32(const int32_t *pos, int32_t rad,
                                                 int32_t dmg, int32_t unused)
{
    ow_proj_globals g;
    (void)unused;
    game_proj_globals_179(&g);
    ow_destructible_splash_loop(pos, rad, (int16_t)dmg, &g, &ow_game_proj179_ops);
}

/* batch 180: player helpers, HUD nav/auto-target, physics collision & kbd readers (35 hooks). */
static float game_frame_dt_sec_180(void)
{
    return ((ow_ret_f32_fn)va(ow_exe_base, 0x004CC52Cu))();
}

static const ow_player_ops ow_game_player180_ops = {
    game_tu_call_regs, game_frame_dt_sec_180,
    game_u178_vcall04, game_u178_vcall08
};

static void game_player_globals_180(ow_player_globals *g)
{
    g->msg_oob_kill_747e7c = (const char *)va(ow_exe_base, 0x00747E7Cu);
    g->msg_oob_warn_747ffc = (const char *)va(ow_exe_base, 0x00747FFCu);
    g->msg_oob_clear_747efc = (const char *)va(ow_exe_base, 0x00747EFCu);
    g->pickup_cnt_7210d0 = (const int16_t *)va(ow_exe_base, 0x007210D0u);
    g->pickups_721158 = (uint8_t *)va(ow_exe_base, 0x00721158u);
    g->area_cnt_a026a1 = (const uint8_t *)va(ow_exe_base, 0x00A026A1u);
    g->area_idx_a026a2 = (const uint8_t *)va(ow_exe_base, 0x00A026A2u);
    g->area_done_a026ba = (uint8_t *)va(ow_exe_base, 0x00A026BAu);
    g->nav_a01ac0 = (const uint8_t *)va(ow_exe_base, 0x00A01AC0u);
    g->player_mis_a026d2 = (const int16_t *)va(ow_exe_base, 0x00A026D2u);
    g->trig_cnt_a026ec = (const uint32_t *)va(ow_exe_base, 0x00A026ECu);
    g->trigs_a026f0 = (uint8_t *)va(ow_exe_base, 0x00A026F0u);
    g->act_cnt_a02ad8 = (const uint32_t *)va(ow_exe_base, 0x00A02AD8u);
    g->acts_a02adc = (const uint8_t *)va(ow_exe_base, 0x00A02ADCu);
    g->aim_origin_6575d8 = (int32_t *)va(ow_exe_base, 0x006575D8u);
    g->actors_64b1dc = (uint8_t *const *)va(ow_exe_base, 0x0064B1DCu);
    g->actor_cnt_64b5e8 = (const int32_t *)va(ow_exe_base, 0x0064B5E8u);
    g->reticle_f89be8 = (uint8_t *)va(ow_exe_base, 0x00F89BE8u);
    g->target_box_657130 = (uint8_t *)va(ow_exe_base, 0x00657130u);
    g->burns_64a60c = (const uint8_t *)va(ow_exe_base, 0x0064A60Cu);
    g->hud_flag_656dac = (uint8_t *)va(ow_exe_base, 0x00656DACu);
    g->input_hist_fa273c = (uint8_t *)va(ow_exe_base, 0x00FA273Cu);
    g->kbd_scratch_648898 = (uint8_t *)va(ow_exe_base, 0x00648898u);
    g->str_handle_12b20f8 = (void *)va(ow_exe_base, 0x012B20F8u);
    g->sound_obj_a045a4 = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    g->snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    g->switch_pos_f8c2b8 = (const int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    g->debris_vel_527b74 = (const int32_t *)va(ow_exe_base, 0x00527B74u);
    g->world_root_12d7368 = (uint8_t *const *)va(ow_exe_base, 0x012D7368u);
    g->wpq_sp_12d736c = (int32_t *)va(ow_exe_base, 0x012D736Cu);
    g->wpq_stack_52d28c = (uint8_t *const *)va(ow_exe_base, 0x0052D28Cu);
    g->wpq_scale_52d218 = (const int32_t *)va(ow_exe_base, 0x0052D218u);
    g->fidget_idx_643260 = (int32_t *)va(ow_exe_base, 0x00643260u);
}

void __watcall ow_player_world_bounds_check_win32(uint8_t *player);
#pragma aux ow_player_world_bounds_check_win32 "*"
void __watcall ow_player_world_bounds_check_win32(uint8_t *player)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    ow_player_world_bounds_check(player, &g, &ow_game_player180_ops);
}

void * __watcall ow_pickup_find_near_win32(const int32_t *pos, int32_t radius);
#pragma aux ow_pickup_find_near_win32 "*"
void * __watcall ow_pickup_find_near_win32(const int32_t *pos, int32_t radius)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    return ow_pickup_find_near(pos, radius, &g, &ow_game_player180_ops);
}

uint8_t __watcall ow_trigger_player_area_tick_win32(const int32_t *pos);
#pragma aux ow_trigger_player_area_tick_win32 "*"
uint8_t __watcall ow_trigger_player_area_tick_win32(const int32_t *pos)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    return ow_trigger_player_area_tick(pos, &g, &ow_game_player180_ops);
}

void __watcall ow_player_hud_nav_markers_win32(uint8_t *player);
#pragma aux ow_player_hud_nav_markers_win32 "*"
void __watcall ow_player_hud_nav_markers_win32(uint8_t *player)
{
    ow_player_hud_nav_markers(player, &ow_game_player180_ops);
}

void __watcall ow_player_hud_trail_push_win32(uint8_t *hud, int32_t val);
#pragma aux ow_player_hud_trail_push_win32 "*"
void __watcall ow_player_hud_trail_push_win32(uint8_t *hud, int32_t val)
{
    ow_player_hud_trail_push(hud, val);
}

void * __watcall ow_hud_marker_init_win32(uint8_t *m);
#pragma aux ow_hud_marker_init_win32 "*"
void * __watcall ow_hud_marker_init_win32(uint8_t *m)
{
    return ow_hud_marker_init(m);
}

int32_t __watcall ow_hud_marker_add_win32(uint8_t *hud, uint8_t *m);
#pragma aux ow_hud_marker_add_win32 "*"
int32_t __watcall ow_hud_marker_add_win32(uint8_t *hud, uint8_t *m)
{
    return ow_hud_marker_add(hud, m, &ow_game_player180_ops);
}

void __watcall ow_hud_compass_marker_push_win32(uint8_t *c, const uint8_t *m);
#pragma aux ow_hud_compass_marker_push_win32 "*"
void __watcall ow_hud_compass_marker_push_win32(uint8_t *c, const uint8_t *m)
{
    ow_hud_compass_marker_push(c, m);
}

void __watcall ow_player_aim_origin_set_win32(const int32_t *pos);
#pragma aux ow_player_aim_origin_set_win32 "*"
void __watcall ow_player_aim_origin_set_win32(const int32_t *pos)
{
    ow_player_aim_origin_set(pos, (int32_t *)va(ow_exe_base, 0x006575D8u));
}

uint8_t __watcall ow_auto_target_scan_win32(const int32_t *mat,
                                            const int32_t *orig,
                                            uint8_t *slot, float scale);
#pragma aux ow_auto_target_scan_win32 "*"
uint8_t __watcall ow_auto_target_scan_win32(const int32_t *mat,
                                            const int32_t *orig,
                                            uint8_t *slot, float scale)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    return ow_auto_target_scan(mat, orig, slot, scale, &g, &ow_game_player180_ops);
}

void __watcall ow_target_slot_clear_win32(uint8_t *slot);
#pragma aux ow_target_slot_clear_win32 "*"
void __watcall ow_target_slot_clear_win32(uint8_t *slot)
{
    ow_target_slot_clear(slot);
}

void __watcall ow_target_validate_win32(uint8_t *slot, const int32_t *orig,
                                        float scale);
#pragma aux ow_target_validate_win32 "*"
void __watcall ow_target_validate_win32(uint8_t *slot, const int32_t *orig,
                                        float scale)
{
    ow_target_validate(slot, orig, scale, &ow_game_player180_ops);
}

void __watcall ow_reticle_state_set_win32(int32_t idx, int32_t locked);
#pragma aux ow_reticle_state_set_win32 "*"
void __watcall ow_reticle_state_set_win32(int32_t idx, int32_t locked)
{
    ow_reticle_state_set(idx, (uint8_t)locked,
                         (uint8_t *)va(ow_exe_base, 0x00F89BE8u));
}

void __watcall ow_target_box_update_win32(const char *name, int32_t dx,
                                          int32_t bx, int32_t ecx);
#pragma aux ow_target_box_update_win32 "*"
void __watcall ow_target_box_update_win32(const char *name, int32_t dx,
                                          int32_t bx, int32_t ecx)
{
    ow_target_box_update(name, (int16_t)dx, (int16_t)bx, ecx,
                         (uint8_t *)va(ow_exe_base, 0x00657130u));
}

void __watcall ow_target_box_clear_win32(void);
#pragma aux ow_target_box_clear_win32 "*"
void __watcall ow_target_box_clear_win32(void)
{
    ow_target_box_clear((uint8_t *)va(ow_exe_base, 0x00657130u));
}

void __watcall ow_weapon_cooldown_tick_win32(uint8_t *w, int32_t dt);
#pragma aux ow_weapon_cooldown_tick_win32 "*"
void __watcall ow_weapon_cooldown_tick_win32(uint8_t *w, int32_t dt)
{
    ow_weapon_cooldown_tick(w, dt);
}

void __watcall ow_hud_ammo_format_win32(uint8_t *hud, int32_t slot, int32_t val);
#pragma aux ow_hud_ammo_format_win32 "*"
void __watcall ow_hud_ammo_format_win32(uint8_t *hud, int32_t slot, int32_t val)
{
    ow_hud_ammo_format(hud, (int16_t)slot, (int16_t)val);
}

void __watcall ow_hud_player_pos_update_win32(uint8_t *hud, int32_t x,
                                              int32_t y, int32_t z);
#pragma aux ow_hud_player_pos_update_win32 "*"
void __watcall ow_hud_player_pos_update_win32(uint8_t *hud, int32_t x,
                                              int32_t y, int32_t z)
{
    ow_hud_player_pos_update(hud, x, y, z, &ow_game_player180_ops);
}

int32_t __watcall ow_burn_zone_check_win32(const int32_t *pos);
#pragma aux ow_burn_zone_check_win32 "*"
int32_t __watcall ow_burn_zone_check_win32(const int32_t *pos)
{
    return ow_burn_zone_check(pos, (const uint8_t *)va(ow_exe_base, 0x0064A60Cu),
                              &ow_game_player180_ops);
}

uint8_t __watcall ow_hud_flag_get_win32(void);
#pragma aux ow_hud_flag_get_win32 "*"
uint8_t __watcall ow_hud_flag_get_win32(void)
{
    return ow_hud_flag_get((const uint8_t *)va(ow_exe_base, 0x00656DACu));
}

void __watcall ow_hud_flag_set_win32(int32_t v);
#pragma aux ow_hud_flag_set_win32 "*"
void __watcall ow_hud_flag_set_win32(int32_t v)
{
    ow_hud_flag_set((uint8_t)v, (uint8_t *)va(ow_exe_base, 0x00656DACu));
}

uint8_t __watcall ow_input_action_read_win32(int32_t act, int32_t slot,
                                             int32_t dev);
#pragma aux ow_input_action_read_win32 "*"
uint8_t __watcall ow_input_action_read_win32(int32_t act, int32_t slot,
                                             int32_t dev)
{
    return ow_input_action_read(act, slot, dev,
                                (uint8_t *)va(ow_exe_base, 0x00FA273Cu),
                                &ow_game_player180_ops);
}

uint8_t __watcall ow_input_dev_any_pressed_win32(int32_t dev);
#pragma aux ow_input_dev_any_pressed_win32 "*"
uint8_t __watcall ow_input_dev_any_pressed_win32(int32_t dev)
{
    return ow_input_dev_any_pressed(dev, &ow_game_player180_ops);
}

uint8_t __watcall ow_input_any_move_pressed_win32(void);
#pragma aux ow_input_any_move_pressed_win32 "*"
uint8_t __watcall ow_input_any_move_pressed_win32(void)
{
    return ow_input_any_move_pressed(&ow_game_player180_ops);
}

void __watcall ow_kbd_turn_read_win32(uint8_t *p);
#pragma aux ow_kbd_turn_read_win32 "*"
void __watcall ow_kbd_turn_read_win32(uint8_t *p)
{
    ow_kbd_turn_read(p, (uint8_t *)va(ow_exe_base, 0x00648898u),
                     &ow_game_player180_ops);
}

void __watcall ow_kbd_walk_read_win32(uint8_t *p);
#pragma aux ow_kbd_walk_read_win32 "*"
void __watcall ow_kbd_walk_read_win32(uint8_t *p)
{
    ow_kbd_walk_read(p, (uint8_t *)va(ow_exe_base, 0x00648898u),
                     &ow_game_player180_ops);
}

void __watcall ow_kbd_pitch_read_win32(uint8_t *p);
#pragma aux ow_kbd_pitch_read_win32 "*"
void __watcall ow_kbd_pitch_read_win32(uint8_t *p)
{
    ow_kbd_pitch_read(p, (uint8_t *)va(ow_exe_base, 0x00648898u));
}

void __watcall ow_kbd_airborne_read_win32(uint8_t *p);
#pragma aux ow_kbd_airborne_read_win32 "*"
void __watcall ow_kbd_airborne_read_win32(uint8_t *p)
{
    ow_kbd_airborne_read(p, (uint8_t *)va(ow_exe_base, 0x00648898u),
                         &ow_game_player180_ops);
}

void __watcall ow_player_angles_integrate_win32(uint8_t *p);
#pragma aux ow_player_angles_integrate_win32 "*"
void __watcall ow_player_angles_integrate_win32(uint8_t *p)
{
    ow_player_angles_integrate(p, &ow_game_player180_ops);
}

void __watcall ow_player_pos_integrate_win32(uint8_t *p);
#pragma aux ow_player_pos_integrate_win32 "*"
void __watcall ow_player_pos_integrate_win32(uint8_t *p)
{
    ow_player_pos_integrate(p, (uint8_t *)va(ow_exe_base, 0x00648898u),
                            &ow_game_player180_ops);
}

void __watcall ow_player_physics_collide_win32(uint8_t *p);
#pragma aux ow_player_physics_collide_win32 "*"
void __watcall ow_player_physics_collide_win32(uint8_t *p)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    ow_player_physics_collide(p, &g, &ow_game_player180_ops);
}

void __watcall ow_world_point_query_win32(const int32_t *pos, uint8_t *out);
#pragma aux ow_world_point_query_win32 "*"
void __watcall ow_world_point_query_win32(const int32_t *pos, uint8_t *out)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    ow_world_point_query(pos, out, &g, &ow_game_player180_ops);
}

int32_t __watcall ow_world_query_scale_get_win32(void);
#pragma aux ow_world_query_scale_get_win32 "*"
int32_t __watcall ow_world_query_scale_get_win32(void)
{
    return ow_world_query_scale_get((const int32_t *)va(ow_exe_base, 0x0052D218u));
}

void __watcall ow_player_slide_response_win32(const uint8_t *p,
                                              const int32_t *nrm, int16_t *out);
#pragma aux ow_player_slide_response_win32 "*"
void __watcall ow_player_slide_response_win32(const uint8_t *p,
                                              const int32_t *nrm, int16_t *out)
{
    ow_player_slide_response(p, nrm, out, &ow_game_player180_ops);
}

void __watcall ow_player_anim_posture_step_win32(uint8_t *p);
#pragma aux ow_player_anim_posture_step_win32 "*"
void __watcall ow_player_anim_posture_step_win32(uint8_t *p)
{
    ow_player_globals g;
    game_player_globals_180(&g);
    ow_player_anim_posture_step(p, &g, &ow_game_player180_ops);
}

/* batch 181: Phase 2 closing batch (6 hooks). */
static uint32_t game_time_get_ms_181(void)
{
    return (uint32_t)game_load_text_tick();
}

static const ow_close181_ops ow_game_close181_ops = {
    game_tu_call_regs, game_frame_dt_sec_180,
    game_u178_vcall08, game_time_get_ms_181
};

static void game_close181_globals(ow_close181_globals *g)
{
    g->action_gate_527b34 = (const int32_t *)va(ow_exe_base, 0x00527B34u);
    g->cheat_flags_647418 = (int32_t *)va(ow_exe_base, 0x00647418u);
    g->saved_sig_647520 = (int32_t *)va(ow_exe_base, 0x00647520u);
    g->players_ptr_647524 = (uint8_t **)va(ow_exe_base, 0x00647524u);
    g->lobby_open_71f278 = (const int32_t *)va(ow_exe_base, 0x0071F278u);
    g->net_mgr_71bed4 = (void *)va(ow_exe_base, 0x0071BED4u);
    g->str_handle_12b20f8 = (void *)va(ow_exe_base, 0x012B20F8u);
    g->str_gizmo_on_520a00 = (const char *)va(ow_exe_base, 0x00520A00u);
    g->str_lynden_on_520a1f = (const char *)va(ow_exe_base, 0x00520A1Fu);
    g->str_jon_on_520a4d = (const char *)va(ow_exe_base, 0x00520A4Du);
    g->str_gizmo_off_520a79 = (const char *)va(ow_exe_base, 0x00520A79u);
    g->str_lynden_off_520a98 = (const char *)va(ow_exe_base, 0x00520A98u);
    g->str_jon_off_520ac6 = (const char *)va(ow_exe_base, 0x00520AC6u);
    g->cam_latch_527c3c = (uint8_t *)va(ow_exe_base, 0x00527C3Cu);
    g->hud_latch_527c38 = (int32_t *)va(ow_exe_base, 0x00527C38u);
    g->hud_vis_64b1d8 = (uint8_t *)va(ow_exe_base, 0x0064B1D8u);
    g->glider_latch_527c34 = (uint16_t *)va(ow_exe_base, 0x00527C34u);
    g->cheat31_latch_527c40 = (int32_t *)va(ow_exe_base, 0x00527C40u);
    g->cam_idx_64af3c = (int32_t *)va(ow_exe_base, 0x0064AF3Cu);
    g->cam_mode_64af40 = (int32_t *)va(ow_exe_base, 0x0064AF40u);
    g->mp_timer_on_64b5f8 = (const int32_t *)va(ow_exe_base, 0x0064B5F8u);
    g->mp_timer_val_64b5f4 = (int32_t *)va(ow_exe_base, 0x0064B5F4u);
    g->mp_done_656d4c = (int32_t *)va(ow_exe_base, 0x00656D4Cu);
    g->mp_score_656d6c = (int32_t *)va(ow_exe_base, 0x00656D6Cu);
    g->sound_obj_a045a4 = (const uint32_t *)va(ow_exe_base, 0x00A045A4u);
    g->wav_520d44 = (const char *)va(ow_exe_base, 0x00520D44u);
    g->wav_520d60 = (const char *)va(ow_exe_base, 0x00520D60u);
    g->wav_520d7c = (const char *)va(ow_exe_base, 0x00520D7Cu);
    g->wav_520d98 = (const char *)va(ow_exe_base, 0x00520D98u);
    g->wav_520db4 = (const char *)va(ow_exe_base, 0x00520DB4u);
    g->wav_520dd0 = (const char *)va(ow_exe_base, 0x00520DD0u);
    g->wav_520dec = (const char *)va(ow_exe_base, 0x00520DECu);
    g->wav_520e08 = (const char *)va(ow_exe_base, 0x00520E08u);
    g->wav_520e24 = (const char *)va(ow_exe_base, 0x00520E24u);
    g->wav_520e40 = (const char *)va(ow_exe_base, 0x00520E40u);
    g->wav_520e5c = (const char *)va(ow_exe_base, 0x00520E5Cu);
    g->wav_520e78 = (const char *)va(ow_exe_base, 0x00520E78u);
    g->wav_520e94 = (const char *)va(ow_exe_base, 0x00520E94u);
    g->players_72365c = (uint8_t *)va(ow_exe_base, 0x0072365Cu);
    g->death_flag_723658 = (uint8_t *)va(ow_exe_base, 0x00723658u);
    g->fall_snd_723659 = (uint8_t *)va(ow_exe_base, 0x00723659u);
    g->respawn_t0_748500 = (uint32_t *)va(ow_exe_base, 0x00748500u);
    g->respawn_now_748504 = (uint32_t *)va(ow_exe_base, 0x00748504u);
    g->respawn_dt_7484fc = (uint32_t *)va(ow_exe_base, 0x007484FCu);
    g->sig_scale_748508 = (int32_t *)va(ow_exe_base, 0x00748508u);
    g->saved_suit_748510 = (int32_t *)va(ow_exe_base, 0x00748510u);
    g->order_ack_748514 = (int32_t *)va(ow_exe_base, 0x00748514u);
    g->order_sel_748518 = (const int32_t *)va(ow_exe_base, 0x00748518u);
    g->order_latch_5292c0 = (int32_t *)va(ow_exe_base, 0x005292C0u);
    g->msg_full_747f7c = (const char *)va(ow_exe_base, 0x00747F7Cu);
    g->msg_shield_747dfc = (const char *)va(ow_exe_base, 0x00747DFCu);
    g->msg_cloak_747d7c = (const char *)va(ow_exe_base, 0x00747D7Cu);
    g->snd_req_fa265c = (uint8_t *)va(ow_exe_base, 0x00FA265Cu);
    g->voice_obj_135638c = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g->dbl_50_522074 = (const double *)va(ow_exe_base, 0x00522074u);
    g->dbl_001_52207c = (const double *)va(ow_exe_base, 0x0052207Cu);
    g->dbl_095_522084 = (const double *)va(ow_exe_base, 0x00522084u);
    g->hud_toggle_latch_527b40 = (int32_t *)va(ow_exe_base, 0x00527B40u);
    g->light_latch_527b38 = (int32_t *)va(ow_exe_base, 0x00527B38u);
    g->sex_latch_527b3c = (int32_t *)va(ow_exe_base, 0x00527B3Cu);
    g->str_sex_520c20 = (const char *)va(ow_exe_base, 0x00520C20u);
    g->kbd_scratch_648898 = (uint8_t *)va(ow_exe_base, 0x00648898u);
    g->live_units_71b878 = (uint8_t *const *)va(ow_exe_base, 0x0071B878u);
}

int32_t __watcall ow_action_cheat_dispatch_win32(int32_t action_id);
#pragma aux ow_action_cheat_dispatch_win32 "*"
int32_t __watcall ow_action_cheat_dispatch_win32(int32_t action_id)
{
    ow_close181_globals g;
    game_close181_globals(&g);
    return ow_action_cheat_dispatch(action_id, &g, &ow_game_close181_ops);
}

void __watcall ow_player_body_control_tick_win32(uint8_t *body, int32_t slot);
#pragma aux ow_player_body_control_tick_win32 "*"
void __watcall ow_player_body_control_tick_win32(uint8_t *body, int32_t slot)
{
    ow_close181_globals g;
    game_close181_globals(&g);
    ow_player_body_control_tick(body, (int16_t)slot, &g, &ow_game_close181_ops);
}

void __watcall ow_mission_sim_tick_win32(void);
#pragma aux ow_mission_sim_tick_win32 "*"
void __watcall ow_mission_sim_tick_win32(void)
{
    ow_close181_globals g;
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        ow_trace_pre_sim_tick((uint8_t *)ow_exe_base);
        memset(&a, 0, sizeof a);
        (void)ow_regs9_neutral(ow_trace_orig_mission_sim_tick(), &a);
        ow_trace_post_sim_tick((uint8_t *)ow_exe_base);
        return;
    }
    if (ow_trace_enabled())
        ow_trace_pre_sim_tick((uint8_t *)ow_exe_base);
    game_close181_globals(&g);
    ow_mission_sim_tick(&g, &ow_game_close181_ops);
    if (ow_trace_enabled())
        ow_trace_post_sim_tick((uint8_t *)ow_exe_base);
}

void __watcall ow_unit_stats_init_by_type_win32(int32_t slot, int32_t type_id);
#pragma aux ow_unit_stats_init_by_type_win32 "*"
void __watcall ow_unit_stats_init_by_type_win32(int32_t slot, int32_t type_id)
{
    ow_unit_stats_init_by_type(slot, type_id,
                               (uint8_t *const *)va(ow_exe_base, 0x0071B878u));
}

void __watcall ow_player_local_actions_tick_win32(int32_t slot, int32_t dt_ticks);
#pragma aux ow_player_local_actions_tick_win32 "*"
void __watcall ow_player_local_actions_tick_win32(int32_t slot, int32_t dt_ticks)
{
    ow_close181_globals g;
    game_close181_globals(&g);
    ow_player_local_actions_tick(slot, dt_ticks, &g, &ow_game_close181_ops);
}

void __watcall ow_player_sim_tick_win32(void);
#pragma aux ow_player_sim_tick_win32 "*"
void __watcall ow_player_sim_tick_win32(void)
{
    ow_close181_globals g;
    game_close181_globals(&g);
    ow_player_sim_tick(&g, &ow_game_close181_ops);
}

/* batch 125: sine helper + lightning sweep */
int32_t __watcall ow_sin_4c51c4_win32(int32_t angle);
#pragma aux ow_sin_4c51c4_win32 "*"
int32_t __watcall ow_sin_4c51c4_win32(int32_t angle)
{
    return ow_sin_4c51c4(
        (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA), angle);
}

void __watcall ow_lightning_sweep_win32(uint8_t *recs, int32_t count);
#pragma aux ow_lightning_sweep_win32 "*"
void __watcall ow_lightning_sweep_win32(uint8_t *recs, int32_t count)
{
    ow_lightning_sweep_globals g;
    g.sin_table = (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA);
    ow_lightning_sweep(recs, count, &g, &ow_game_sound_ops);
}

/* batch 126: post-load setup + records base */
uint8_t * __watcall ow_player_records_base_472714_win32(void);
#pragma aux ow_player_records_base_472714_win32 "*"
uint8_t * __watcall ow_player_records_base_472714_win32(void)
{
    return ow_player_records_base_472714(
        (uint8_t *)va(ow_exe_base, 0x0072365Cu));
}

void __watcall ow_mission_post_ramps_setup_435668_win32(int32_t eax_in, int32_t edx_in, int32_t ebx_in, int32_t ecx_in);
#pragma aux ow_mission_post_ramps_setup_435668_win32 "*"
void __watcall ow_mission_post_ramps_setup_435668_win32(int32_t eax_in, int32_t edx_in, int32_t ebx_in, int32_t ecx_in)
{
    static const uint32_t no_inserts = 0;
    ow_post_load_globals g;
    ow_net_fwd_globals net;
    g.player_records = (uint8_t *)va(ow_exe_base, 0x0072365Cu);
    g.slot_table = (int32_t *)va(ow_exe_base, 0x0064B1DCu);
    g.slot_count = (int32_t *)va(ow_exe_base, 0x0064B5E8u);
    g.player_count = (int32_t *)va(ow_exe_base, 0x0064B5E4u);
    g.net_flag = (int32_t *)va(ow_exe_base, 0x0064B5F8u);
    g.world = (uint8_t *)va(ow_exe_base, 0x009FF620u);
    g.fields = (uint8_t *)va(ow_exe_base, 0x0064AE7Cu);
    g.clip_range = (float *)va(ow_exe_base, 0x0052D1D8u);
    g.sin_table = (const int32_t *)va(ow_exe_base, OW_SIN_TABLE_VA);
    g.arg_64adc8 = (int32_t)(uintptr_t)va(ow_exe_base, 0x0064ADC8u);
    g.arg_64b090 = (int32_t)(uintptr_t)va(ow_exe_base, 0x0064B090u);
    g.byte_657130 = (uint8_t *)va(ow_exe_base, 0x00657130u);
    g.string_buf = (char *)va(ow_exe_base, 0x00657170u);
    g.handle_slot = (const int32_t *)va(ow_exe_base, 0x012B20F8u);
    ow_net_fwd_fill(&net);
    ow_mission_post_ramps_setup_435668(
        eax_in, edx_in, ebx_in, ecx_in, &g, &net,
        &ow_game_sound_ops, &ow_game_string_load_ops,
        &no_inserts);
}

int32_t __watcall ow_ddraw_init_win32(uint8_t *obj, int32_t arg);
#pragma aux ow_ddraw_init_win32 "*"
int32_t __watcall ow_ddraw_init_win32(uint8_t *obj, int32_t arg)
{
    ow_ddraw_init_globals g;
    g.gate_135402c = (const int32_t *)va(ow_exe_base, 0x0135402Cu);
    g.d3d_flag = (int32_t *)va(ow_exe_base, 0x01355BB4u);
    g.flag_1355ba4 = (int32_t *)va(ow_exe_base, 0x01355BA4u);
    g.coop_cache = (int32_t *)va(ow_exe_base, 0x0052D2C8u);
    g.mode_count = (int32_t *)va(ow_exe_base, 0x01353BD8u);
    g.caps_out = (uint8_t *)va(ow_exe_base, 0x01353BD8u);
    g.state = (uint8_t *)va(ow_exe_base, 0x01355B30u);
    g.hal_iid = (const void *)va(ow_exe_base, 0x00526674u);
    g.dd2_iid = (const void *)va(ow_exe_base, 0x005265C4u);
    g.d3d_iid = (const void *)va(ow_exe_base, 0x00526644u);
    g.window = va(ow_exe_base, 0x01356430u);
    g.enum_callback = (void *)va(ow_exe_base, 0x004F2DFCu);
    g.modes_callback = (void *)va(ow_exe_base, 0x004F0304u);
    g.sort_key = (int32_t)(uintptr_t)va(ow_exe_base, 0x004F0224u);
    g.cfg_guid_name = (const char *)va(ow_exe_base, 0x00524BBCu);
    g.cfg_renderer_name =
        (const char *)va(ow_exe_base, 0x00524BCCu);
    return ow_ddraw_init(obj, arg, &g, &ow_game_d3d_ops);
}

static void ow_present_globals_fill(ow_present_globals *g)
{
    g->surf_slot = (int32_t *)va(ow_exe_base, 0x01353B14u);
    g->rect_a = (int32_t *)va(ow_exe_base, 0x01353B18u);
    g->rect_b = (int32_t *)va(ow_exe_base, 0x01353B28u);
    g->coop_cache = (int32_t *)va(ow_exe_base, 0x0052D2C8u);
    g->device_count = (int32_t *)va(ow_exe_base, 0x0135402Cu);
    g->devices = (uint8_t *)va(ow_exe_base, 0x01354030u);
    g->device = (uint8_t *)va(ow_exe_base, 0x01353B38u);
    g->dd2_iid = (const void *)va(ow_exe_base, 0x005265C4u);
    g->d3d2_iid = (const void *)va(ow_exe_base, 0x00526644u);
    g->hal_guid = (const void *)va(ow_exe_base, 0x00526674u);
    g->modes_callback = (void *)va(ow_exe_base, 0x004F0304u);
    g->enum_callback = (void *)va(ow_exe_base, 0x004F2DFCu);
    g->sort_key = (int32_t)(uintptr_t)va(ow_exe_base, 0x004F0224u);
}

void __watcall ow_surface_present_4f2bf4_win32(uint8_t *obj, int32_t edi_in, int32_t ebx_in, int32_t ebp_in);
#pragma aux ow_surface_present_4f2bf4_win32 "*"
void __watcall ow_surface_present_4f2bf4_win32(uint8_t *obj, int32_t edi_in, int32_t ebx_in, int32_t ebp_in)
{
    ow_present_globals g;
    ow_present_globals_fill(&g);
    ow_surface_present_4f2bf4(obj, edi_in, ebx_in, ebp_in, &g,
                              &ow_game_d3d_ops);
}

int32_t __watcall ow_dd_enumerate_probe_4f2de8_win32(void);
#pragma aux ow_dd_enumerate_probe_4f2de8_win32 "*"
int32_t __watcall ow_dd_enumerate_probe_4f2de8_win32(void)
{
    ow_present_globals g;
    ow_present_globals_fill(&g);
    return ow_dd_enumerate_probe_4f2de8(&g, &ow_game_d3d_ops);
}

int32_t __stdcall ow_dd_enum_probe_callback_4f2dfc_win32(const void *guid, const char *desc, const char *name, void *ctx);
#pragma aux ow_dd_enum_probe_callback_4f2dfc_win32 "*"
int32_t __stdcall ow_dd_enum_probe_callback_4f2dfc_win32(const void *guid, const char *desc, const char *name, void *ctx)
{
    ow_present_globals g;
    ow_present_globals_fill(&g);
    return ow_dd_enum_probe_callback_4f2dfc(guid, desc, name, ctx,
                                            &g, &ow_game_d3d_ops);
}

static const ow_menu_ops ow_game_menu_ops = {
    game_tu_call_regs
};

void __stdcall ow_main_menu_event_handler_win32(int32_t a0,
                                                int32_t a1,
                                                int32_t a2,
                                                int32_t a3);
#pragma aux ow_main_menu_event_handler_win32 "*"
void __stdcall ow_main_menu_event_handler_win32(int32_t a0,
                                                int32_t a1,
                                                int32_t a2,
                                                int32_t a3)
{
    ow_menu_globals g;
    (void)a1;
    (void)a2;
    (void)a3;
    g.flag_b0 = (uint8_t *)va(ow_exe_base, 0x00F850B0u);
    g.sound_word = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g.chm_name = (const char *)va(ow_exe_base, 0x00524037u);
    g.window = va(ow_exe_base, 0x01356430u);
    ow_main_menu_event_handler(a0, &g, &ow_game_menu_ops);
}

/* batch 141: mission_loading_screen. The GDI/USER/QMIXER
 * calls go through the game's own IAT slots, the font
 * enum through its callback at 0x48DCC0. */
typedef int32_t (__stdcall *ow_ld_getdc_fn)(int32_t);
typedef int32_t (__stdcall *ow_ld_reldc_fn)(int32_t, int32_t);
typedef int32_t (__stdcall *ow_ld_enum_fn)(int32_t, const char *,
                                           void *, int32_t *);
typedef int32_t (__stdcall *ow_ld_font_fn)(int32_t, int32_t, int32_t,
    int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
    int32_t, int32_t, int32_t, const char *);
typedef int32_t (__stdcall *ow_ld_delobj_fn)(int32_t);
typedef int32_t (__stdcall *ow_ld_room_fn)(int32_t, int32_t, int32_t);
typedef int32_t (__stdcall *ow_ld_imm_fn)(int32_t, int32_t);
typedef int32_t (__watcall *ow_ld_regs6_fn)(int32_t, int32_t, int32_t,
                                            int32_t, int32_t, int32_t);
typedef int32_t (__watcall *ow_ld_ret_fn)(void);

static uint8_t *game_ld_world_get(void)
{
    return (uint8_t *)(uintptr_t)(
        ((ow_ld_ret_fn)va(ow_exe_base, 0x004843D4u))());
}
static int32_t game_ld_imm(int32_t hwnd)
{
    return ((ow_ld_imm_fn)va(ow_exe_base, 0x0051D89Au))(hwnd, 0);
}
static int32_t game_ld_get_dc(void)
{
    return (*(ow_ld_getdc_fn *)va(ow_exe_base, 0x014103E8u))(0);
}
static void game_ld_enum_fonts(int32_t hdc, const char *face,
                               int32_t *found)
{
    (void)(*(ow_ld_enum_fn *)va(ow_exe_base, 0x01410204u))(
        hdc, face, va(ow_exe_base, 0x0048DCC0u), found);
}
static void game_ld_release_dc(int32_t hdc)
{
    (void)(*(ow_ld_reldc_fn *)va(ow_exe_base, 0x01410464u))(0, hdc);
}
static int32_t game_ld_create_font(int32_t height, int32_t width,
                                   int32_t weight, int32_t charset,
                                   const char *face)
{
    return (*(ow_ld_font_fn *)va(ow_exe_base, 0x014101F0u))(
        height, width, 0, 0, weight, 0, 0, 0, charset, 0, 0, 0, 0,
        face);
}
static void game_ld_delete_object(int32_t obj)
{
    (void)(*(ow_ld_delobj_fn *)va(ow_exe_base, 0x01410200u))(obj);
}
static void game_ld_qmfx_room(int32_t session)
{
    (void)(*(ow_ld_room_fn *)va(ow_exe_base, 0x01410964u))(
        session, 0x46FFFE00, 0);
}
static int32_t game_ld_movie_play(uint8_t *cfg, int32_t ebx)
{
    return ((ow_ld_regs6_fn)va(ow_exe_base, 0x00500764u))(
        (int32_t)(uintptr_t)cfg, 0, ebx, -1, -1, 0xF);
}
static void game_ld_wait_pair(int32_t a, int32_t b)
{
    (void)((ow_ld_regs6_fn)va(ow_exe_base, 0x0048BA44u))(
        0, 0, 0, 0, a, b);
}

static const ow_loading_ops ow_game_loading_ops = {
    game_tu_call_regs, game_ms_call0, game_ld_world_get,
    game_ld_imm, game_ld_get_dc, game_ld_enum_fonts,
    game_ld_release_dc, game_ld_create_font, game_ld_delete_object,
    game_ld_qmfx_room, game_ld_movie_play, game_ld_wait_pair,
    game_ms_fog_range, game_ms_fog_factors
};

int32_t __watcall ow_mission_loading_screen_win32(int32_t argc,
                                                  char **argv);
#pragma aux ow_mission_loading_screen_win32 "*"
int32_t __watcall ow_mission_loading_screen_win32(int32_t argc,
                                                  char **argv)
{
    ow_loading_globals g;
    if (ow_trace_original_sim() && ow_trace_mission()[0] == '\0') {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        a.eax = argc;
        a.edx = (int32_t)(uintptr_t)argv;
        return ow_regs9_neutral(ow_trace_orig_loading_screen(), &a);
    }
    g.state_slot = (int32_t *)va(ow_exe_base, 0x00A045A4u);
    g.state_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x00A045A8u);
    g.state_aux = (int32_t)(uintptr_t)va(ow_exe_base, 0x00A045ACu);
    g.mml_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x00647048u);
    g.cmp_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x0064348Cu);
    g.display_slot = (int32_t *)va(ow_exe_base, 0x0135638Cu);
    g.display_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x01356390u);
    g.display_dev = (int32_t)(uintptr_t)va(ow_exe_base, 0x01353B38u);
    g.imm_ctx = (int32_t *)va(ow_exe_base, 0x00F8472Cu);
    g.mouse = (uint32_t *)va(ow_exe_base, 0x01355EE0u);
    g.mouse_buttons = (const uint32_t *)va(ow_exe_base, 0x00FA2B4Cu);
    g.cd_flag = (uint8_t *)va(ow_exe_base, 0x01285594u);
    g.gry_name = (const char *)va(ow_exe_base, 0x00523329u);
    g.sound_word = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g.sound_zero = (int32_t *)va(ow_exe_base, 0x00FA2668u);
    g.fonts = (int32_t *)va(ow_exe_base, 0x00A04720u);
    g.string_handle_slot = (void *const *)va(ow_exe_base, 0x012B20F8u);
    g.qmfx_slot = (const int32_t *)va(ow_exe_base, 0x00FA38C8u);
    g.name_src = (const char *)va(ow_exe_base, 0x0052334Du);
    if (ow_trace_enabled() && ow_trace_mission()[0] != '\0')
        g.name_src = ow_trace_mission();
    g.name_cmp = (const char *)va(ow_exe_base, 0x0052334Eu);
    g.flag_n = (uint8_t *)va(ow_exe_base, 0x00F84730u);
    g.flag_g = (uint8_t *)va(ow_exe_base, 0x00F84731u);
    g.net_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x0071BED4u);
    g.movie_avail = (int32_t *)va(ow_exe_base, 0x00529DD8u);
    g.movie1_tpl = (const uint8_t *)va(ow_exe_base, 0x00529DDCu);
    g.movie2_tpl = (const uint8_t *)va(ow_exe_base, 0x00529F08u);
    g.pcx_vtbl = (int32_t)(uintptr_t)va(ow_exe_base, 0x00526778u);
    g.logo_pcx = (const char *)va(ow_exe_base, 0x0052334Fu);
    g.logo_done = (int32_t *)va(ow_exe_base, 0x00F8C2D8u);
    g.mission_name = (char *)va(ow_exe_base, 0x00A04608u);
    g.rand_byte = (uint8_t *)va(ow_exe_base, 0x00A04635u);
    g.startup_ptr = va(ow_exe_base, 0x0044425Cu);
    g.setup_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x00A045C8u);
    g.world_struct = (uint8_t *)va(ow_exe_base, 0x0064B5FCu);
    g.g_world = (uint8_t **)va(ow_exe_base, 0x00656B48u);
    g.rpc_path = (char *)va(ow_exe_base, 0x00A04120u);
    g.gpc_path = (char *)va(ow_exe_base, 0x00A040A0u);
    g.byte_f8c2d0 = (uint8_t *)va(ow_exe_base, 0x00F8C2D0u);
    g.inited = (int32_t *)va(ow_exe_base, 0x00A043A0u);
    g.net_eaa8 = (const int32_t *)va(ow_exe_base, 0x0071EAA8u);
    g.screen_obj = (int32_t)(uintptr_t)va(ow_exe_base, 0x00F84C18u);
    return ow_mission_loading_screen(argc, argv, &g,
                                     &ow_game_loading_ops,
                                     &ow_game_string_load_ops);
}

/* batch 129: dpc_tpc_load_named */
static const ow_dpc_tpc_named_ops ow_game_named_ops = {
    game_tu_call_regs, game_ul_read_into
};
void __watcall ow_dpc_tpc_load_named_win32(const char *name);
#pragma aux ow_dpc_tpc_load_named_win32 "*"
void __watcall ow_dpc_tpc_load_named_win32(const char *name)
{
    ow_dpc_tpc_named_globals g;
    g.textures = (ow_texture *)va(ow_exe_base, 0x012888F8u);
    g.tpc_buf = (uint8_t *)va(ow_exe_base, 0x00B8472Cu);
    g.dpc_buf = (uint8_t *)va(ow_exe_base, 0x00A0472Cu);
    g.current_data = (uint8_t **)va(ow_exe_base, 0x012B3970u);
    g.palette_rgb = (uint8_t *)va(ow_exe_base, 0x00F84734u);
    ow_dpc_tpc_load_named(name, &g, &ow_game_named_ops);
}

/* batch 130: net_build_address */
typedef int32_t (OW_STD *ow_com_cca_fn)(void *lobby,
    const void *elements, int32_t count, void *out,
    int32_t *size);
static int32_t win_dp_create_compound_address(void *lobby,
    const void *elements, int32_t count, void *out,
    int32_t *size)
{
    void **vt = *(void ***)lobby;
    return ((ow_com_cca_fn)vt[0x38 / 4])(lobby, elements,
                                         count, out, size);
}
typedef void *(OW_STD *ow_galloc_fn)(int32_t flags,
                                     int32_t bytes);
typedef void *(OW_STD *ow_gptr_fn)(void *p);
typedef int32_t (OW_STD *ow_gint_fn)(void *p);
static void *win_global_alloc(int32_t flags, int32_t bytes)
{
    ow_galloc_fn fn =
        *(ow_galloc_fn *)va(ow_exe_base, 0x01410678u);
    return fn(flags, bytes);
}
static void *win_global_lock(void *handle)
{
    ow_gptr_fn fn = *(ow_gptr_fn *)va(ow_exe_base, 0x01410684u);
    return fn(handle);
}
static void *win_global_handle(void *ptr)
{
    ow_gptr_fn fn = *(ow_gptr_fn *)va(ow_exe_base, 0x01410680u);
    return fn(ptr);
}
static int32_t win_global_unlock(void *handle)
{
    ow_gint_fn fn = *(ow_gint_fn *)va(ow_exe_base, 0x01410688u);
    return fn(handle);
}
static int32_t win_global_free(void *handle)
{
    ow_gint_fn fn = *(ow_gint_fn *)va(ow_exe_base, 0x0141067Cu);
    return fn(handle);
}
static const ow_net_addr_ops ow_game_net_addr_ops = {
    win_com_query_interface, win_com_release,
    win_dp_create_compound_address, game_tb_assign,
    game_tb_measure, win_global_alloc, win_global_lock,
    win_global_handle, win_global_unlock, win_global_free,
    game_tu_call_regs
};
int32_t __watcall ow_net_build_address_win32(uint8_t *obj,
    void **out_addr, int32_t *out_size, const uint8_t *record);
#pragma aux ow_net_build_address_win32 "*"
int32_t __watcall ow_net_build_address_win32(uint8_t *obj,
    void **out_addr, int32_t *out_size, const uint8_t *record)
{
    ow_net_addr_globals g;
    g.lobby2_iid = (const void *)va(ow_exe_base, 0x0052F558u);
    g.elem_guid = (const void *)va(ow_exe_base, 0x0052F568u);
    g.modem_guid1 = (const void *)va(ow_exe_base, 0x0052F578u);
    g.modem_guid2 = (const void *)va(ow_exe_base, 0x0052F588u);
    g.tcpip_guid = (const void *)va(ow_exe_base, 0x0052F598u);
    g.sp_modem = (const void *)va(ow_exe_base, 0x00526324u);
    g.sp_tcpip = (const void *)va(ow_exe_base, 0x00526304u);
    g.sp_serial = (const void *)va(ow_exe_base, 0x005262F4u);
    g.empty_str = (const void *)va(ow_exe_base, 0x00524A11u);
    return ow_net_build_address(obj, out_addr, out_size, record,
                                &g, &ow_game_net_addr_ops);
}

int32_t __watcall ow_net_player_reset_4f581c_win32(uint8_t *player);
#pragma aux ow_net_player_reset_4f581c_win32 "*"
int32_t __watcall ow_net_player_reset_4f581c_win32(uint8_t *player)
{
    return ow_net_player_reset_4f581c(player);
}

int32_t __watcall ow_net_player_claim_4f5844_win32(uint8_t *player);
#pragma aux ow_net_player_claim_4f5844_win32 "*"
int32_t __watcall ow_net_player_claim_4f5844_win32(uint8_t *player)
{
    return ow_net_player_claim_4f5844(player);
}

int32_t __watcall ow_net_player_bump_4f587c_win32(uint8_t *player);
#pragma aux ow_net_player_bump_4f587c_win32 "*"
int32_t __watcall ow_net_player_bump_4f587c_win32(uint8_t *player)
{
    return ow_net_player_bump_4f587c(player);
}

char * __watcall ow_net_set_str_74_4f7074_win32(uint8_t *obj, const char *src);
#pragma aux ow_net_set_str_74_4f7074_win32 "*"
char * __watcall ow_net_set_str_74_4f7074_win32(uint8_t *obj, const char *src)
{
    return ow_net_set_str_74_4f7074(obj, src,
                                    &ow_game_lstrcpy_ops);
}

int32_t __watcall ow_ddraw_get_caps_win32(uint8_t *obj, uint8_t *out);
#pragma aux ow_ddraw_get_caps_win32 "*"
int32_t __watcall ow_ddraw_get_caps_win32(uint8_t *obj, uint8_t *out)
{
    return ow_ddraw_get_caps(obj, out, &ow_game_d3d_ops);
}

int32_t __watcall ow_ddraw_create_surface_win32(uint8_t *obj, void *out_slot, int32_t width, int32_t height, int32_t caps, int32_t back_buffers);
#pragma aux ow_ddraw_create_surface_win32 "*"
int32_t __watcall ow_ddraw_create_surface_win32(uint8_t *obj, void *out_slot, int32_t width, int32_t height, int32_t caps, int32_t back_buffers)
{
    return ow_ddraw_create_surface(
        obj, out_slot, width, height, caps, back_buffers,
        (int32_t *)va(ow_exe_base, 0x01355BB0u), &ow_game_d3d_ops);
}

int32_t __watcall ow_ddraw_release_surface_4ef050_win32(uint8_t *obj, int32_t *slot);
#pragma aux ow_ddraw_release_surface_4ef050_win32 "*"
int32_t __watcall ow_ddraw_release_surface_4ef050_win32(uint8_t *obj, int32_t *slot)
{
    return ow_ddraw_release_surface_4ef050(
        obj, slot, (int32_t *)va(ow_exe_base, 0x01355BB0u),
        &ow_game_d3d_ops);
}

int32_t __watcall ow_surface_attach_clipper_win32(uint8_t *obj, int32_t outer, int32_t esi_in);
#pragma aux ow_surface_attach_clipper_win32 "*"
int32_t __watcall ow_surface_attach_clipper_win32(uint8_t *obj, int32_t outer, int32_t esi_in)
{
    return ow_surface_attach_clipper(obj, outer, esi_in,
                                     &ow_game_d3d_ops);
}

int32_t __watcall ow_surface_detach_clipper_4ef3d4_win32(uint8_t *obj, int32_t unused_edx, int32_t esi_in);
#pragma aux ow_surface_detach_clipper_4ef3d4_win32 "*"
int32_t __watcall ow_surface_detach_clipper_4ef3d4_win32(uint8_t *obj, int32_t unused_edx, int32_t esi_in)
{
    /* esi_in arrives in EBX: the thunk moves the live
     * ESI there first (the return-residue source) */
    (void)unused_edx;
    return ow_surface_detach_clipper_4ef3d4(obj, esi_in,
                                            &ow_game_d3d_ops);
}

void __watcall ow_sound_event_win32(int32_t unused_eax,
                                    int32_t mode);
#pragma aux ow_sound_event_win32 "*"
void __watcall ow_sound_event_win32(int32_t unused_eax,
                                    int32_t mode)
{
    ow_sound_event_globals g;
    (void)unused_eax;
    g.mode_store = (int32_t *)va(ow_exe_base, 0x00F8C1C4u);
    g.snd_id = (int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g.flag_9c6f = (uint8_t *)va(ow_exe_base, 0x00F89C6Fu);
    g.flag_9c71 = (uint8_t *)va(ow_exe_base, 0x00F89C71u);
    g.flag_c108 = (uint8_t *)va(ow_exe_base, 0x00F8C108u);
    g.flag_c238 = (uint8_t *)va(ow_exe_base, 0x00F8C238u);
    g.flag_9c70 = (uint8_t *)va(ow_exe_base, 0x00F89C70u);
    g.flag_c1c8 = (uint8_t *)va(ow_exe_base, 0x00F8C1C8u);
    g.field_9c50 = (int32_t *)va(ow_exe_base, 0x00F89C50u);
    g.flag_c1c9 = (uint8_t *)va(ow_exe_base, 0x00F8C1C9u);
    g.flag_9c87 = (uint8_t *)va(ow_exe_base, 0x00F89C87u);
    ow_sound_event(mode, &g, &ow_game_sound_ops);
}

void __watcall ow_force_field_tick_win32(int32_t unused_eax,
                                         const int32_t *pos);
#pragma aux ow_force_field_tick_win32 "*"
void __watcall ow_force_field_tick_win32(int32_t unused_eax,
                                         const int32_t *pos)
{
    ow_nearest1_globals g;
    (void)unused_eax;
    g.slot = (int32_t *)va(ow_exe_base, 0x00F8C250u);
    g.flag = (uint8_t *)va(ow_exe_base, 0x00F8C25Cu);
    g.target = (const int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    ow_force_field_tick(pos, &g);
}

void __watcall ow_nearest_track1_win32(int32_t unused_eax,
                                       const int32_t *pos);
#pragma aux ow_nearest_track1_win32 "*"
void __watcall ow_nearest_track1_win32(int32_t unused_eax,
                                       const int32_t *pos)
{
    ow_nearest1_globals g;
    (void)unused_eax;
    g.slot = (int32_t *)va(ow_exe_base, 0x00F8C240u);
    g.flag = (uint8_t *)va(ow_exe_base, 0x00F8C24Cu);
    g.target = (const int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    ow_nearest_track1(pos, &g);
}

void __watcall ow_nearest_track2_win32(int32_t unused_eax,
                                       const int32_t *pos);
#pragma aux ow_nearest_track2_win32 "*"
void __watcall ow_nearest_track2_win32(int32_t unused_eax,
                                       const int32_t *pos)
{
    ow_nearest2_globals g;
    (void)unused_eax;
    g.slot_a = (int32_t *)va(ow_exe_base, 0x00F8C2A0u);
    g.slot_b = (int32_t *)va(ow_exe_base, 0x00F8C2ACu);
    g.flag_a = (uint8_t *)va(ow_exe_base, 0x00F8C23Cu);
    g.flag_b = (uint8_t *)va(ow_exe_base, 0x00F8C23Du);
    g.target = (const int32_t *)va(ow_exe_base, 0x00F8C2B8u);
    ow_nearest_track2(pos, &g);
}

void __watcall ow_player_spawn_finalize_win32(void);
#pragma aux ow_player_spawn_finalize_win32 "*"
void __watcall ow_player_spawn_finalize_win32(void)
{
    ow_spawn_finalize_globals g;
    g.count = (const int32_t *)va(ow_exe_base, 0x00A039A8u);
    g.entries = (const uint8_t *)va(ow_exe_base, 0x00A0391Du);
    g.out_count = (uint8_t *)va(ow_exe_base, 0x00A026A1u);
    g.out = (uint8_t *)va(ow_exe_base, 0x00A026A2u);
    ow_player_spawn_finalize(&g);
}

int32_t __cdecl ow_string_load_win32(void **handle_slot, int32_t id,
                                     char *buf, int32_t bufsize,
                                     ...);
#pragma aux ow_string_load_win32 "*"
int32_t __cdecl ow_string_load_win32(void **handle_slot, int32_t id,
                                     char *buf, int32_t bufsize,
                                     ...)
{
    /* the first insert lives right after bufsize in the
     * __cdecl frame, exactly where the original reads
     * its args tail */
    const void *inserts =
        (const void *)((const char *)&bufsize + sizeof bufsize);
    return ow_string_load(*handle_slot, id, buf, bufsize, inserts,
                          &ow_game_string_load_ops);
}

void __watcall ow_sound_set_fields_win32(int32_t state,
                                         int32_t edx_val,
                                         int32_t ebx_val);
#pragma aux ow_sound_set_fields_win32 "*"
void __watcall ow_sound_set_fields_win32(int32_t state,
                                         int32_t edx_val,
                                         int32_t ebx_val)
{
    ow_sound_set_fields_globals g;
    g.field_c096 = (uint16_t *)va(ow_exe_base, 0x00F8C096u);
    g.flag_c098 = (uint8_t *)va(ow_exe_base, 0x00F8C098u);
    g.snd_obj = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g.field_c1d4 = (int32_t *)va(ow_exe_base, 0x00F8C1D4u);
    g.field_c1d8 = (int32_t *)va(ow_exe_base, 0x00F8C1D8u);
    g.flag_c23a = (uint8_t *)va(ow_exe_base, 0x00F8C23Au);
    ow_sound_set_fields(state, edx_val, ebx_val, &g,
                        &ow_game_sound_ops);
}

void __watcall ow_sound_event_4b679c_win32(int32_t state);
#pragma aux ow_sound_event_4b679c_win32 "*"
void __watcall ow_sound_event_4b679c_win32(int32_t state)
{
    ow_sound_stop_globals g;
    g.snd_obj = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g.flag_c004 = (uint8_t *)va(ow_exe_base, 0x00F8C004u);
    g.field_9df9 = (const int32_t *)va(ow_exe_base, 0x00F89DF9u);
    g.flag_9dfc = (uint8_t *)va(ow_exe_base, 0x00F89DFCu);
    ow_sound_event_4b679c(state, &g, &ow_game_sound_ops);
}

void __watcall ow_sound_event_4b3544_win32(int32_t state);
#pragma aux ow_sound_event_4b3544_win32 "*"
void __watcall ow_sound_event_4b3544_win32(int32_t state)
{
    ow_sound_event3544_globals g;
    g.snd_obj = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g.flag_c23a = (uint8_t *)va(ow_exe_base, 0x00F8C23Au);
    g.field_c1d4 = (int32_t *)va(ow_exe_base, 0x00F8C1D4u);
    g.field_c1d8 = (int32_t *)va(ow_exe_base, 0x00F8C1D8u);
    g.field_c094 = (int32_t *)va(ow_exe_base, 0x00F8C094u);
    g.flag_c098 = (uint8_t *)va(ow_exe_base, 0x00F8C098u);
    g.field_9c44 = (int32_t *)va(ow_exe_base, 0x00F89C44u);
    g.flag_c004 = (uint8_t *)va(ow_exe_base, 0x00F8C004u);
    ow_sound_event_4b3544(state, &g, &ow_game_sound_ops);
}

void __watcall ow_sound_play_win32(int32_t flag_al);
#pragma aux ow_sound_play_win32 "*"
void __watcall ow_sound_play_win32(int32_t flag_al)
{
    ow_sound_play_globals g;
    g.snd_obj = (const uint32_t *)va(ow_exe_base, 0x0135638Cu);
    g.snd_id = (const int32_t *)va(ow_exe_base, 0x00FA265Cu);
    g.field_2660 = (const int32_t *)va(ow_exe_base, 0x00FA2660u);
    g.table = (const uint8_t *)va(ow_exe_base, 0x0052BE80u);
    g.out_w0 = (uint16_t *)va(ow_exe_base, 0x00FA2680u);
    g.out_w1 = (uint16_t *)va(ow_exe_base, 0x00FA2682u);
    g.out_266c = (int32_t *)va(ow_exe_base, 0x00FA266Cu);
    g.out_2674 = (int32_t *)va(ow_exe_base, 0x00FA2674u);
    g.out_2678 = (int32_t *)va(ow_exe_base, 0x00FA2678u);
    g.out_267c = (int32_t *)va(ow_exe_base, 0x00FA267Cu);
    g.out_2668 = (int32_t *)va(ow_exe_base, 0x00FA2668u);
    g.flag_c23b = (uint8_t *)va(ow_exe_base, 0x00F8C23Bu);
    g.flag_9c69 = (uint8_t *)va(ow_exe_base, 0x00F89C69u);
    g.flag_c018 = (uint8_t *)va(ow_exe_base, 0x00F8C018u);
    g.field_52bc18 = (const int32_t *)va(ow_exe_base, 0x0052BC18u);
    g.field_c092 = (const int32_t *)va(ow_exe_base, 0x00F8C092u);
    g.field_9c50 = (int32_t *)va(ow_exe_base, 0x00F89C50u);
    g.field_c2cc = (const int32_t *)va(ow_exe_base, 0x00F8C2CCu);
    g.str_523b1a = (const char *)va(ow_exe_base, 0x00523B1Au);
    ow_sound_play(flag_al, &g, &ow_game_sound_ops);
}

int32_t __watcall ow_startup_callback_win32(int32_t code, int32_t unused,
                                            int32_t ebx, int32_t ecx);
#pragma aux ow_startup_callback_win32 "*"
int32_t __watcall ow_startup_callback_win32(int32_t code, int32_t unused,
                                            int32_t ebx, int32_t ecx)
{
    (void)unused;
    return ow_startup_callback(code, ebx, ecx, &ow_game_sound_ops);
}

int32_t __watcall ow_input_device_status_win32(int32_t source);
#pragma aux ow_input_device_status_win32 "*"
int32_t __watcall ow_input_device_status_win32(int32_t source)
{
    return ow_input_device_status(source,
            (const uint8_t *)va(ow_exe_base, 0x00FA2B44u));
}

typedef int16_t (OW_STD *ow_keyboard_async_fn)(int32_t key);

static int16_t win_keyboard_async(int32_t key)
{
    return (*(ow_keyboard_async_fn *)va(ow_exe_base, 0x014103DCu))(key);
}

int32_t __watcall ow_input_keyboard_win32(int32_t eax);
#pragma aux ow_input_keyboard_win32 "*"
int32_t __watcall ow_input_keyboard_win32(int32_t eax)
{
    return ow_input_keyboard(eax, (uint8_t *)va(ow_exe_base, 0x01355DC4u),
                             win_keyboard_async, &ow_game_sound_ops);
}

int32_t __watcall ow_input_merge_keys_win32(int32_t eax);
#pragma aux ow_input_merge_keys_win32 "*"
int32_t __watcall ow_input_merge_keys_win32(int32_t eax)
{
    return ow_input_merge_keys(eax, (uint8_t *)va(ow_exe_base, 0x012B242Cu),
            *(const int32_t *)va(ow_exe_base, 0x0052D204u), &ow_game_sound_ops);
}

int32_t __watcall ow_input_keyboard_flag_win32(int32_t eax);
#pragma aux ow_input_keyboard_flag_win32 "*"
int32_t __watcall ow_input_keyboard_flag_win32(int32_t eax)
{
    return ow_input_keyboard_flag(eax,
            *(const uint8_t *)va(ow_exe_base, 0x00FA2B58u));
}

static int32_t win_pointer_state(uint32_t handle, uint8_t state[16])
{
    typedef int32_t (__stdcall *get_fn)(void *, uint32_t, void *);
    void *obj = (void *)(uintptr_t)handle;
    void **vt = *(void ***)obj;
    return ((get_fn)vt[9])(obj, 16, state);
}

static int32_t win_pointer_acquire(uint32_t handle)
{
    typedef int32_t (__stdcall *acquire_fn)(void *);
    void *obj = (void *)(uintptr_t)handle;
    void **vt = *(void ***)obj;
    return ((acquire_fn)vt[7])(obj);
}

int32_t __watcall ow_pointer_refresh_win32(uint8_t *device);
#pragma aux ow_pointer_refresh_win32 "*"
int32_t __watcall ow_pointer_refresh_win32(uint8_t *device)
{
    static const ow_pointer_ops ops = { win_pointer_state, win_pointer_acquire };
    return ow_pointer_refresh(device, &ops);
}

int32_t __watcall ow_pointer_x_win32(const uint8_t *device);
#pragma aux ow_pointer_x_win32 "*"
int32_t __watcall ow_pointer_x_win32(const uint8_t *device)
{
    return ow_pointer_axis(device, 0);
}

int32_t __watcall ow_pointer_y_win32(const uint8_t *device);
#pragma aux ow_pointer_y_win32 "*"
int32_t __watcall ow_pointer_y_win32(const uint8_t *device)
{
    return ow_pointer_axis(device, 1);
}

int32_t __watcall ow_pointer_button0_win32(const uint8_t *device);
#pragma aux ow_pointer_button0_win32 "*"
int32_t __watcall ow_pointer_button0_win32(const uint8_t *device)
{
    return ow_pointer_button(device, 0, 0);
}

int32_t __watcall ow_pointer_button1_win32(const uint8_t *device, int32_t edx);
#pragma aux ow_pointer_button1_win32 "*"
int32_t __watcall ow_pointer_button1_win32(const uint8_t *device, int32_t edx)
{
    return ow_pointer_button(device, 1, edx);
}

int32_t __watcall ow_pointer_button2_win32(const uint8_t *device);
#pragma aux ow_pointer_button2_win32 "*"
int32_t __watcall ow_pointer_button2_win32(const uint8_t *device)
{
    return ow_pointer_button(device, 2, 0);
}

int32_t __watcall ow_input_pointer_win32(int32_t eax, int32_t edx);
#pragma aux ow_input_pointer_win32 "*"
int32_t __watcall ow_input_pointer_win32(int32_t eax, int32_t edx)
{
    ow_input_pointer_globals g;
    (void)eax;
    if (ow_p3_input_active()) {
        ow_p3_input_sample_pointer((uint8_t *)va(ow_exe_base, 0x01355EC9u));
        return 0;
    }
    g.device = (int32_t)(uintptr_t)va(ow_exe_base, 0x01355EE0u);
    g.values = (uint8_t *)va(ow_exe_base, 0x01355EC9u);
    g.timing = (int32_t *)va(ow_exe_base, 0x01355ED0u);
    g.delay = (const int32_t *)va(ow_exe_base, 0x0052D2E8u);
    g.tick = win_time_get_time;
    return ow_input_pointer(edx, &g, &ow_game_sound_ops);
}

static int32_t win_joy_poll(void *obj)
{
    void **vt = *(void ***)obj;
    return ((ow_com_release_fn)vt[0x64 / 4])(obj);
}

static int32_t win_device_state(void *obj, int32_t size, void *state)
{
    typedef int32_t (OW_STD *get_fn)(void *, int32_t, void *);
    void **vt = *(void ***)obj;
    return ((get_fn)vt[0x24 / 4])(obj, size, state);
}

static int32_t win_device_acquire(void *obj)
{
    return win_pointer_acquire((uint32_t)(uintptr_t)obj);
}

static const ow_joystick_ops win_joy_ops = {
    win_joy_poll, win_device_state, win_device_acquire
};

int32_t __watcall ow_input_joystick_win32(void);
#pragma aux ow_input_joystick_win32 "*"
int32_t __watcall ow_input_joystick_win32(void)
{
    if (ow_p3_input_active()) {
        ow_p3_input_sample_gamepad((uint8_t *)va(ow_exe_base, 0x012D8348u));
        return 0;
    }
    return ow_input_joystick((uint8_t *)va(ow_exe_base, 0x012D8348u),
            (uint8_t *)va(ow_exe_base, 0x012D83B0u),
            (const int32_t *)va(ow_exe_base, 0x0052D29Cu),
            win_time_get_time, &ow_game_sound_ops);
}

int32_t __watcall ow_joystick_refresh_win32(uint8_t *device);
#pragma aux ow_joystick_refresh_win32 "*"
int32_t __watcall ow_joystick_refresh_win32(uint8_t *device)
{
    return ow_joystick_refresh(device, &win_joy_ops);
}

int32_t __watcall ow_joystick_button_win32(const uint8_t *device, int32_t index);
#pragma aux ow_joystick_button_win32 "*"
int32_t __watcall ow_joystick_button_win32(const uint8_t *device, int32_t index)
{
    return ow_joystick_button(device, index);
}

int32_t __watcall ow_joystick_pov_win32(const uint8_t *device, int32_t index, int32_t angle);
#pragma aux ow_joystick_pov_win32 "*"
int32_t __watcall ow_joystick_pov_win32(const uint8_t *device, int32_t index, int32_t angle)
{
    return ow_joystick_pov(device, index, angle);
}

int32_t __watcall ow_joystick_caps_win32(const uint8_t *device);
#pragma aux ow_joystick_caps_win32 "*"
int32_t __watcall ow_joystick_caps_win32(const uint8_t *device)
{
    return (int32_t)(uintptr_t)ow_joystick_caps(device);
}

int32_t __watcall ow_joystick_button_count_win32(const uint8_t *device);
#pragma aux ow_joystick_button_count_win32 "*"
int32_t __watcall ow_joystick_button_count_win32(const uint8_t *device)
{
    return ow_joystick_button_count(device);
}

int32_t __watcall ow_joystick_x_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_x_pos_win32 "*"
int32_t __watcall ow_joystick_x_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 0);
}

int32_t __watcall ow_joystick_x_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_x_neg_win32 "*"
int32_t __watcall ow_joystick_x_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 1);
}

int32_t __watcall ow_joystick_y_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_y_pos_win32 "*"
int32_t __watcall ow_joystick_y_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 2);
}

int32_t __watcall ow_joystick_y_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_y_neg_win32 "*"
int32_t __watcall ow_joystick_y_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 3);
}

int32_t __watcall ow_joystick_z_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_z_pos_win32 "*"
int32_t __watcall ow_joystick_z_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 4);
}

int32_t __watcall ow_joystick_z_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_z_neg_win32 "*"
int32_t __watcall ow_joystick_z_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 5);
}

int32_t __watcall ow_joystick_rx_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_rx_pos_win32 "*"
int32_t __watcall ow_joystick_rx_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 6);
}

int32_t __watcall ow_joystick_rx_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_rx_neg_win32 "*"
int32_t __watcall ow_joystick_rx_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 7);
}

int32_t __watcall ow_joystick_ry_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_ry_pos_win32 "*"
int32_t __watcall ow_joystick_ry_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 8);
}

int32_t __watcall ow_joystick_ry_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_ry_neg_win32 "*"
int32_t __watcall ow_joystick_ry_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 9);
}

int32_t __watcall ow_joystick_rz_pos_win32(const uint8_t *device);
#pragma aux ow_joystick_rz_pos_win32 "*"
int32_t __watcall ow_joystick_rz_pos_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 10);
}

int32_t __watcall ow_joystick_rz_neg_win32(const uint8_t *device);
#pragma aux ow_joystick_rz_neg_win32 "*"
int32_t __watcall ow_joystick_rz_neg_win32(const uint8_t *device)
{
    return ow_joystick_axis(device, 11);
}

static void win_sequence_notify(uint32_t callback, int32_t action)
{
    typedef void (__watcall *notify_fn)(int32_t);
    /* The slot already holds a runtime pointer (0x41EF03). */
    ((notify_fn)(uintptr_t)callback)(action);
}

int32_t __watcall ow_input_sequence_win32(int32_t eax);
#pragma aux ow_input_sequence_win32 "*"
int32_t __watcall ow_input_sequence_win32(int32_t eax)
{
    ow_input_sequence_globals g;
    g.state = (uint8_t *)va(ow_exe_base, 0x012B2094u);
    g.nodes = (const uint8_t *)va(ow_exe_base, 0x01291E94u);
    g.base = (uint32_t)(uintptr_t)g.nodes;
    g.size = 0x012B2090u - 0x01291E94u;
    g.tick = win_time_get_time;
    g.notify = win_sequence_notify;
    return ow_input_sequence(eax, &g);
}

static int32_t win_key_events(void *obj, uint32_t *events, uint32_t *count)
{
    typedef int32_t (OW_STD *data_fn)(void *, uint32_t, void *,
                                      uint32_t *, uint32_t);
    void **vt = *(void ***)obj;
    return ((data_fn)vt[0x28 / 4])(obj, 16, events, count, 0);
}

static int32_t win_key_sequence(int32_t scan)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = scan;
    return game_tu_call_regs(0x4D939C, &a);
}

static int32_t p3_key_state(void *obj, int32_t size, void *state)
{
    (void)obj;
    (void)size;
    return ow_p3_input_read_dik_state((uint8_t *)state);
}

static int32_t p3_key_events(void *obj, uint32_t *events, uint32_t *count)
{
    (void)obj;
    return ow_p3_input_read_dik_events(events, count);
}

static int32_t p3_key_acquire(void *obj)
{
    (void)obj;
    return 0;
}

static const ow_key_ops p3_key_ops = {
    p3_key_state, p3_key_events, p3_key_acquire, win_key_sequence
};

static const ow_key_ops win_key_ops = {
    win_device_state, win_key_events, win_device_acquire, win_key_sequence
};

int32_t __watcall ow_input_read_keys_win32(void);
#pragma aux ow_input_read_keys_win32 "*"
int32_t __watcall ow_input_read_keys_win32(void)
{
    return ow_input_read_keys((uint8_t *)va(ow_exe_base, 0x012B240Cu),
            (void *const *)va(ow_exe_base, 0x012B2194u),
            ow_p3_input_active() ? &p3_key_ops : &win_key_ops);
}

int32_t __watcall ow_input_read_events_win32(void);
#pragma aux ow_input_read_events_win32 "*"
int32_t __watcall ow_input_read_events_win32(void)
{
    return ow_input_read_events((uint8_t *)va(ow_exe_base, 0x012B240Cu),
            (void *const *)va(ow_exe_base, 0x012B2194u),
            (const uint32_t *)va(ow_exe_base, 0x0052D20Cu),
            ow_p3_input_active() ? &p3_key_ops : &win_key_ops);
}

int32_t __watcall ow_input_first_key_win32(void);
#pragma aux ow_input_first_key_win32 "*"
int32_t __watcall ow_input_first_key_win32(void)
{
    return ow_input_first_key((const uint8_t *)va(ow_exe_base, 0x012B262Cu));
}

int32_t __watcall ow_input_clear_merged_key_win32(int32_t key);
#pragma aux ow_input_clear_merged_key_win32 "*"
int32_t __watcall ow_input_clear_merged_key_win32(int32_t key)
{
    return ow_input_clear_merged_key(key,
            (uint8_t *)va(ow_exe_base, 0x012B262Cu));
}

int32_t __watcall ow_binding_first_key_win32(void);
#pragma aux ow_binding_first_key_win32 "*"
int32_t __watcall ow_binding_first_key_win32(void)
{
    return ow_binding_first_key(&ow_game_sound_ops);
}

int32_t __watcall ow_binding_keyboard_win32(int32_t binding);
#pragma aux ow_binding_keyboard_win32 "*"
int32_t __watcall ow_binding_keyboard_win32(int32_t binding)
{
    return ow_binding_keyboard(binding,
            (const uint8_t *)va(ow_exe_base, 0x01355BC4u), &ow_game_sound_ops);
}

int32_t __watcall ow_binding_first_pointer_win32(int32_t eax, int32_t edx);
#pragma aux ow_binding_first_pointer_win32 "*"
int32_t __watcall ow_binding_first_pointer_win32(int32_t eax, int32_t edx)
{
    (void)eax;
    return ow_binding_first_pointer(
            (const uint8_t *)va(ow_exe_base, 0x01355EE0u), edx, &ow_game_sound_ops);
}

int32_t __watcall ow_binding_pointer_win32(int32_t binding);
#pragma aux ow_binding_pointer_win32 "*"
int32_t __watcall ow_binding_pointer_win32(int32_t binding)
{
    return ow_binding_device(binding,
            (const uint8_t *)va(ow_exe_base, 0x01355DC8u),
            (uint8_t *)va(ow_exe_base, 0x01355EC8u), &ow_game_sound_ops);
}

int32_t __watcall ow_binding_first_joystick_win32(void);
#pragma aux ow_binding_first_joystick_win32 "*"
int32_t __watcall ow_binding_first_joystick_win32(void)
{
    return ow_binding_first_joystick(
            (const uint8_t *)va(ow_exe_base, 0x012D83B0u), &ow_game_sound_ops);
}

int32_t __watcall ow_binding_joystick_win32(int32_t binding);
#pragma aux ow_binding_joystick_win32 "*"
int32_t __watcall ow_binding_joystick_win32(int32_t binding)
{
    return ow_binding_device(binding,
            (const uint8_t *)va(ow_exe_base, 0x012D8248u),
            (uint8_t *)va(ow_exe_base, 0x012D8348u), &ow_game_sound_ops);
}

int32_t __watcall ow_input_tree_build_win32(const uint8_t *stream,
                                           int32_t length, uint32_t callback);
#pragma aux ow_input_tree_build_win32 "*"
int32_t __watcall ow_input_tree_build_win32(const uint8_t *stream,
                                           int32_t length, uint32_t callback)
{
    uint8_t *block = (uint8_t *)va(ow_exe_base, 0x01291E94u);
    return ow_input_tree_build(stream, length, callback, block,
                               (uint32_t)(uintptr_t)block);
}

int32_t __watcall ow_input_tree_init_win32(void);
#pragma aux ow_input_tree_init_win32 "*"
int32_t __watcall ow_input_tree_init_win32(void)
{
    return ow_input_tree_init((uint8_t *)va(ow_exe_base, 0x00647418u),
            (uint32_t)(uintptr_t)va(ow_exe_base, 0x005279F4u),
            (uint32_t)(uintptr_t)va(ow_exe_base, 0x0041EFD4u),
            &ow_game_sound_ops);
}

/* Use the game's USER32 and MCI import slots. */
static int32_t win_pump_peek(ow_pump_msg *msg)
{
    typedef int32_t (OW_STD *fn)(ow_pump_msg *, void *, uint32_t, uint32_t,
                                 uint32_t);
    return (*(fn *)va(ow_exe_base, 0x01410450u))(msg, NULL, 0, 0, 1);
}

static int32_t win_pump_accelerate(int32_t hwnd, int32_t table, ow_pump_msg *msg)
{
    typedef int32_t (OW_STD *fn)(int32_t, int32_t, ow_pump_msg *);
    return (*(fn *)va(ow_exe_base, 0x014104B4u))(hwnd, table, msg);
}

static void win_pump_translate(ow_pump_msg *msg)
{
    typedef int32_t (OW_STD *fn)(ow_pump_msg *);
    (void)(*(fn *)va(ow_exe_base, 0x014104B8u))(msg);
}

static void win_pump_dispatch(ow_pump_msg *msg)
{
    typedef int32_t (OW_STD *fn)(ow_pump_msg *);
    (void)(*(fn *)va(ow_exe_base, 0x014103BCu))(msg);
}

static uint8_t *win_action_flags(void)
{
    return (uint8_t *)va(ow_exe_base, 0x00647418u);
}

int32_t __watcall ow_action_flags_reset_win32(void);
#pragma aux ow_action_flags_reset_win32 "*"
int32_t __watcall ow_action_flags_reset_win32(void)
{
    return ow_action_flags_reset(win_action_flags());
}

int32_t __watcall ow_action_flags_reset_extra_win32(void);
#pragma aux ow_action_flags_reset_extra_win32 "*"
int32_t __watcall ow_action_flags_reset_extra_win32(void)
{
    return ow_action_flags_reset_extra(win_action_flags());
}

int32_t __watcall ow_action_flag_enable_win32(int32_t index);
#pragma aux ow_action_flag_enable_win32 "*"
int32_t __watcall ow_action_flag_enable_win32(int32_t index)
{
    return ow_action_flag_enable(index, win_action_flags());
}

int32_t __watcall ow_action_flag_set_win32(int32_t index, int32_t value);
#pragma aux ow_action_flag_set_win32 "*"
int32_t __watcall ow_action_flag_set_win32(int32_t index, int32_t value)
{
    return ow_action_flag_set(index, value, win_action_flags());
}

int32_t __watcall ow_action_flag_get_win32(int32_t index);
#pragma aux ow_action_flag_get_win32 "*"
int32_t __watcall ow_action_flag_get_win32(int32_t index)
{
    return ow_action_flag_get(index, win_action_flags());
}

int32_t __watcall ow_action_gate_set_win32(int32_t value);
#pragma aux ow_action_gate_set_win32 "*"
int32_t __watcall ow_action_gate_set_win32(int32_t value)
{
    return ow_action_gate_set(value, (uint8_t *)va(ow_exe_base, 0x00527B34u));
}

static int32_t win_mci_cmd(const char *command, char *reply, uint32_t size,
                           int32_t hwnd)
{
    typedef uint32_t (OW_STD *fn)(const char *, char *, uint32_t, void *);
    return (int32_t)(*(fn *)va(ow_exe_base, 0x01410544u))(
        command, reply, size, (void *)(uintptr_t)hwnd);
}

static void win_mci_format(char *out, const char *fmt, int32_t value)
{
    typedef int32_t (__cdecl *fn)(char *, const char *, ...);
    (void)(*(fn *)va(ow_exe_base, 0x014106FCu))(out, fmt, (int)value);
}

static int32_t win_mci_compare(const char *a, const char *b)
{
    typedef int32_t (OW_STD *fn)(const char *, const char *);
    return (*(fn *)va(ow_exe_base, 0x014106D4u))(a, b);
}

static const ow_mci_ops win_mci = {
    win_mci_cmd, win_mci_format, win_mci_compare
};

static void win_movie_control(ow_movie_control *g)
{
    g->window = (const uint8_t *)va(ow_exe_base, 0x01356430u);
    g->volume = (const int32_t *)va(ow_exe_base, 0x0052D56Cu);
    g->playing = (int32_t *)va(ow_exe_base, 0x013FB010u);
}

int32_t __watcall ow_movie_start_win32(int32_t mode);
#pragma aux ow_movie_start_win32 "*"
int32_t __watcall ow_movie_start_win32(int32_t mode)
{
    ow_movie_control g;
    win_movie_control(&g);
    return ow_movie_start(mode, &g, &win_mci, &ow_game_sound_ops);
}

int32_t __watcall ow_movie_seek_win32(int32_t edge);
#pragma aux ow_movie_seek_win32 "*"
int32_t __watcall ow_movie_seek_win32(int32_t edge)
{
    ow_movie_control g;
    win_movie_control(&g);
    return ow_movie_seek(edge, &g, &win_mci);
}

int32_t __watcall ow_movie_step_win32(int32_t direction);
#pragma aux ow_movie_step_win32 "*"
int32_t __watcall ow_movie_step_win32(int32_t direction)
{
    ow_movie_control g;
    win_movie_control(&g);
    return ow_movie_step(direction, &g, &win_mci);
}

int32_t __watcall ow_movie_stopped_win32(void);
#pragma aux ow_movie_stopped_win32 "*"
int32_t __watcall ow_movie_stopped_win32(void)
{
    return ow_movie_stopped(&win_mci);
}

static int32_t win_movie_wait_message(void)
{
    typedef int32_t (OW_STD *fn)(void);
    return (*(fn *)va(ow_exe_base, 0x014104C0u))();
}

int32_t __watcall ow_movie_wait_win32(int32_t allow_skip);
#pragma aux ow_movie_wait_win32 "*"
int32_t __watcall ow_movie_wait_win32(int32_t allow_skip)
{
    return ow_movie_wait(allow_skip,
                         (int32_t *)va(ow_exe_base, 0x013FB010u),
                         (const uint8_t *)va(ow_exe_base, 0x01356430u),
                         win_movie_wait_message, win_keyboard_async,
                         &ow_game_sound_ops);
}

static void win_movie_open_format(char *out, const char *path, int32_t parent)
{
    typedef int32_t (__cdecl *fn)(char *, const char *, ...);
    (void)(*(fn *)va(ow_exe_base, 0x014106FCu))(
        out, "open \"%s\" alias mov style child parent %d", path, (int)parent);
}

static void win_movie_place_format(char *out, int32_t x, int32_t y,
                                   int32_t w, int32_t h)
{
    typedef int32_t (__cdecl *fn)(char *, const char *, ...);
    (void)(*(fn *)va(ow_exe_base, 0x014106FCu))(
        out, "put mov window client at %i %i %i %i", x, y, w, h);
}

static void win_movie_error(int32_t code, char *text, uint32_t size)
{
    typedef int32_t (OW_STD *fn)(int32_t, char *, uint32_t);
    (void)(*(fn *)va(ow_exe_base, 0x0141053Cu))(code, text, size);
}

static const ow_movie_format win_movie_fmt = {
    win_movie_open_format, win_movie_place_format, win_movie_error
};

static void win_movie_globals(ow_movie_globals *g)
{
    g->state = (int32_t *)va(ow_exe_base, 0x013FB010u);
    g->child = (int32_t *)va(ow_exe_base, 0x013FB00Cu);
    g->volume = (const int32_t *)va(ow_exe_base, 0x0052D56Cu);
    g->window = va(ow_exe_base, 0x01356430u);
    g->search = (const ow_ff_search_dirs *)va(ow_exe_base, 0x00FA2B6Cu);
}

int32_t __watcall ow_input_flush_win32(void);
#pragma aux ow_input_flush_win32 "*"
int32_t __watcall ow_input_flush_win32(void)
{
    return ow_input_flush(va(ow_exe_base, 0x00FA273Cu), &ow_game_sound_ops);
}

int32_t __watcall ow_movie_scaling_win32(int32_t scale);
#pragma aux ow_movie_scaling_win32 "*"
int32_t __watcall ow_movie_scaling_win32(int32_t scale)
{
    return ow_movie_scaling(scale, (int32_t *)va(ow_exe_base, 0x013FB010u));
}

int32_t __watcall ow_movie_playing_win32(void);
#pragma aux ow_movie_playing_win32 "*"
int32_t __watcall ow_movie_playing_win32(void)
{
    return ow_movie_playing((const int32_t *)va(ow_exe_base, 0x013FB010u));
}

int32_t __watcall ow_movie_finished_win32(int32_t eax);
#pragma aux ow_movie_finished_win32 "*"
int32_t __watcall ow_movie_finished_win32(int32_t eax)
{
    return ow_movie_finished(eax, (int32_t *)va(ow_exe_base, 0x013FB010u));
}

int32_t __watcall ow_movie_place_win32(int32_t x, int32_t y, int32_t w, int32_t h);
#pragma aux ow_movie_place_win32 "*"
int32_t __watcall ow_movie_place_win32(int32_t x, int32_t y, int32_t w, int32_t h)
{
    return ow_movie_place(x, y, w, h,
                          (const int32_t *)va(ow_exe_base, 0x013FB010u),
                          &win_movie_fmt, &win_mci, &ow_game_sound_ops);
}

int32_t __watcall ow_movie_open_win32(const char *path, int32_t x, int32_t y,
                                       int32_t w, int32_t h);
#pragma aux ow_movie_open_win32 "*"
int32_t __watcall ow_movie_open_win32(const char *path, int32_t x, int32_t y,
                                       int32_t w, int32_t h)
{
    ow_movie_globals g;
    win_movie_globals(&g);
    return ow_movie_open(path, x, y, w, h, &g, &win_movie_fmt,
                         &win_mci, &ow_game_sound_ops);
}

int32_t __watcall ow_movie_play_win32(const char *path, int32_t x, int32_t y,
                                       int32_t w, int32_t h, int32_t flags);
#pragma aux ow_movie_play_win32 "*"
int32_t __watcall ow_movie_play_win32(const char *path, int32_t x, int32_t y,
                                       int32_t w, int32_t h, int32_t flags)
{
    ow_movie_globals g;
    win_movie_globals(&g);
    return ow_movie_play(path, x, y, w, h, flags, &g, &win_mci, &ow_game_sound_ops);
}

static void win_movie_send(const char *command)
{
    (void)win_mci_cmd(command, NULL, 0, 0);
}

int32_t __watcall ow_movie_close_win32(void);
#pragma aux ow_movie_close_win32 "*"
int32_t __watcall ow_movie_close_win32(void)
{
    return ow_movie_close((int32_t *)va(ow_exe_base, 0x013FB010u),
                          win_movie_send);
}

int32_t __watcall ow_pump_mode_set_win32(int32_t mode);
#pragma aux ow_pump_mode_set_win32 "*"
int32_t __watcall ow_pump_mode_set_win32(int32_t mode)
{
    return ow_pump_mode_set(mode, (int32_t *)va(ow_exe_base, 0x0052D200u));
}

int32_t __watcall ow_message_pump_win32(void);
#pragma aux ow_message_pump_win32 "*"
int32_t __watcall ow_message_pump_win32(void)
{
    static const ow_pump_ops win = {
        win_pump_peek, win_pump_accelerate, win_pump_translate, win_pump_dispatch
    };
    if (ow_trace_enabled())
        ow_trace_keep_window_active((uint8_t *)ow_exe_base);
    if (ow_trace_original_sim()) {
        ow_cb_args a;
        memset(&a, 0, sizeof a);
        return ow_regs9_neutral(ow_trace_orig_message_pump(), &a);
    }
    return ow_message_pump((const uint8_t *)va(ow_exe_base, 0x01356430u),
                           (const int32_t *)va(ow_exe_base, 0x0052D200u),
                           (int32_t)(uintptr_t)va(ow_exe_base, 0x012B20B8u),
                           &win, &ow_game_sound_ops);
}

int32_t __watcall ow_input_poll_win32(void);
#pragma aux ow_input_poll_win32 "*"
int32_t __watcall ow_input_poll_win32(void)
{
    return ow_input_poll((int32_t *)va(ow_exe_base, 0x00FA2B54u),
                         &ow_game_sound_ops);
}

int32_t __watcall ow_display_get_mode_state_win32(void);
#pragma aux ow_display_get_mode_state_win32 "*"
int32_t __watcall ow_display_get_mode_state_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x012B20B4u);
}

int32_t __watcall ow_input_bank_mode_win32(void);
#pragma aux ow_input_bank_mode_win32 "*"
int32_t __watcall ow_input_bank_mode_win32(void)
{
    return *(const int32_t *)va(ow_exe_base, 0x0052D204u);
}

int32_t __watcall ow_input_reset_merged_win32(void);
#pragma aux ow_input_reset_merged_win32 "*"
int32_t __watcall ow_input_reset_merged_win32(void)
{
    return ow_input_reset_merged((uint8_t *)va(ow_exe_base, 0x012B242Cu));
}

int32_t __watcall ow_input_reset_banks_win32(int32_t eax);
#pragma aux ow_input_reset_banks_win32 "*"
int32_t __watcall ow_input_reset_banks_win32(int32_t eax)
{
    return ow_input_reset_banks(eax, (uint8_t *)va(ow_exe_base, 0x012B242Cu),
            *(int32_t *)va(ow_exe_base, 0x0052D204u), &ow_game_sound_ops);
}

int32_t __watcall ow_input_key_read_win32(int32_t key);
#pragma aux ow_input_key_read_win32 "*"
int32_t __watcall ow_input_key_read_win32(int32_t key)
{
    return ow_input_key_read(key, (const uint8_t *)va(ow_exe_base, 0x012B262Cu));
}

int32_t __watcall ow_input_key_set_win32(int32_t key);
#pragma aux ow_input_key_set_win32 "*"
int32_t __watcall ow_input_key_set_win32(int32_t key)
{
    return ow_input_key_set(key, (uint8_t *)va(ow_exe_base, 0x012B262Cu));
}

int32_t __watcall ow_input_key_clear_win32(int32_t key);
#pragma aux ow_input_key_clear_win32 "*"
int32_t __watcall ow_input_key_clear_win32(int32_t key)
{
    return ow_input_key_clear(key, (int32_t *)va(ow_exe_base, 0x0052D204u),
            (uint8_t *)va(ow_exe_base, 0x012B242Cu),
            (uint8_t *)va(ow_exe_base, 0x012B252Cu));
}

int32_t __watcall ow_input_reset_events_win32(int32_t eax);
#pragma aux ow_input_reset_events_win32 "*"
int32_t __watcall ow_input_reset_events_win32(int32_t eax)
{
    return ow_input_reset_events(eax, (uint8_t *)va(ow_exe_base, 0x012B242Cu));
}

int32_t __watcall ow_input_clear_50_win32(void);
#pragma aux ow_input_clear_50_win32 "*"
int32_t __watcall ow_input_clear_50_win32(void)
{
    return (int32_t)(uintptr_t)memset(va(ow_exe_base, 0x012D8348u), 0, 50);
}

int32_t __watcall ow_input_clear_8_win32(void);
#pragma aux ow_input_clear_8_win32 "*"
int32_t __watcall ow_input_clear_8_win32(void)
{
    return (int32_t)(uintptr_t)memset(va(ow_exe_base, 0x01355EC8u), 0, 8);
}

int32_t __watcall ow_input_state_win32(int32_t binding,
                                       int32_t source);
#pragma aux ow_input_state_win32 "*"
int32_t __watcall ow_input_state_win32(int32_t binding,
                                       int32_t source)
{
    return ow_input_state(
        binding, source,
        (uint8_t *)va(ow_exe_base, 0x00FA273Cu),
        &ow_game_sound_ops);
}

int32_t __stdcall ow_dd_enum_modes_win32(const uint8_t *desc,
                                         uint32_t *ctx);
#pragma aux ow_dd_enum_modes_win32 "*"
int32_t __stdcall ow_dd_enum_modes_win32(const uint8_t *desc,
                                         uint32_t *ctx)
{
    return ow_dd_enum_modes_callback(desc, ctx);
}

void __watcall ow_sound_load_named_win32(int32_t unused_eax,
                                         const char *name);
#pragma aux ow_sound_load_named_win32 "*"
void __watcall ow_sound_load_named_win32(int32_t unused_eax,
                                         const char *name)
{
    ow_sound_load_globals g;
    (void)unused_eax;
    g.str_base = (const char *)va(ow_exe_base, 0x00523ECFu);
    g.field_52bc18 = (int32_t *)va(ow_exe_base, 0x0052BC18u);
    g.field_52bc14 = (int32_t *)va(ow_exe_base, 0x0052BC14u);
    g.flag_9dfc = (uint8_t *)va(ow_exe_base, 0x00F89DFCu);
    g.flag_9c84 = (uint8_t *)va(ow_exe_base, 0x00F89C84u);
    g.flag_9c73 = (uint8_t *)va(ow_exe_base, 0x00F89C73u);
    g.flag_9c86 = (uint8_t *)va(ow_exe_base, 0x00F89C86u);
    ow_sound_load_named(name, &g, &ow_game_sound_ops);
}

void __watcall ow_stat_add_436764_win32(int32_t index,
                                        int32_t value);
#pragma aux ow_stat_add_436764_win32 "*"
void __watcall ow_stat_add_436764_win32(int32_t index,
                                        int32_t value)
{
    ow_stat_add_436764(index, value,
                       (int32_t *)va(ow_exe_base, 0x00656D6Cu));
}

void __watcall ow_stat_add_436778_win32(int32_t index,
                                        int32_t value);
#pragma aux ow_stat_add_436778_win32 "*"
void __watcall ow_stat_add_436778_win32(int32_t index,
                                        int32_t value)
{
    ow_stat_add_436778(index, value,
                       (int32_t *)va(ow_exe_base, 0x00656D4Cu));
}

void __watcall ow_stat_add_43678c_win32(int32_t a, int32_t b,
                                        int32_t value);
#pragma aux ow_stat_add_43678c_win32 "*"
void __watcall ow_stat_add_43678c_win32(int32_t a, int32_t b,
                                        int32_t value)
{
    ow_stat_add_43678c(a, b, value,
                       (int32_t *)va(ow_exe_base, 0x00656B4Cu));
}

void __watcall ow_stat_add_4367ac_win32(int32_t a, int32_t b,
                                        int32_t value);
#pragma aux ow_stat_add_4367ac_win32 "*"
void __watcall ow_stat_add_4367ac_win32(int32_t a, int32_t b,
                                        int32_t value)
{
    ow_stat_add_4367ac(a, b, value,
                       (int32_t *)va(ow_exe_base, 0x00656C4Cu));
}

typedef const char *(OW_STD *ow_str_next_fn)(const char *p);
typedef const char *(OW_STD *ow_str_prev_fn)(const char *start,
                                              const char *cur);
typedef int32_t (OW_STD *ow_lbfile_measure_fn)(int32_t font_field,
                                                const char *seg,
                                                int32_t count,
                                                int32_t *wh);

static int32_t game_lbfile_measure(int32_t font_field,
                                   const char *seg,
                                   int32_t wrap_flag, int32_t *wh)
{
    ow_lbfile_measure_fn fn =
        *(ow_lbfile_measure_fn *)va(ow_exe_base, 0x01410218u);
    return fn(font_field, seg, wrap_flag, wh);
}

static int32_t game_lbfile_size(const char *path)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)path;
    return game_tu_call_regs(0x4CE674, &a);
}

static void *game_lbfile_alloc(int32_t size)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = size;
    a.ecx = 1;
    return (void *)(uintptr_t)game_tu_call_regs(0x4F4AC0, &a);
}

static int32_t game_lbfile_read(void *buf, const char *path)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)buf;
    a.edx = (int32_t)(uintptr_t)path;
    a.ebx = 1;
    a.ecx = 1;
    a.stack[0] = 1;
    return game_tu_call_regs(0x4CE6C8, &a);
}

static void game_lbfile_free(void *p)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = (int32_t)(uintptr_t)p;
    (void)game_tu_call_regs(0x4F4BAF, &a);
}

static const char *game_str_next(const char *p)
{
    ow_str_next_fn fn =
        *(ow_str_next_fn *)va(ow_exe_base, 0x01410398u);
    return fn(p);
}

static const char *game_str_prev(const char *start,
                                 const char *cur)
{
    ow_str_prev_fn fn =
        *(ow_str_prev_fn *)va(ow_exe_base, 0x0141039Cu);
    return fn(start, cur);
}

static const ow_lbfile_ops ow_game_lbfile_ops = {
    game_lbfile_measure, game_lbfile_size, game_lbfile_alloc,
    game_lbfile_read, game_lbfile_free, game_str_next,
    game_str_prev
};

int32_t __watcall ow_listbox_load_file_win32(uint8_t *record,
                                             const char *path);
#pragma aux ow_listbox_load_file_win32 "*"
int32_t __watcall ow_listbox_load_file_win32(uint8_t *record,
                                             const char *path)
{
    return ow_listbox_load_file(record, path, &ow_game_font_ops,
                                &ow_game_lbfile_ops,
                                &ow_game_textbox_text_ops,
                                &ow_game_sound_ops);
}

static int32_t game_ui_get_display_state(int32_t eax_val)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax_val;
    return game_tu_call_regs(0x4D94F8, &a);
}

static int32_t game_ui_set_display_state(int32_t eax_val)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    a.eax = eax_val;
    return game_tu_call_regs(0x4D94B0, &a);
}

static int32_t game_ui_dialog_hwnd(void)
{
    ow_cb_args a;
    memset(&a, 0, sizeof a);
    return game_tu_call_regs(0x4D99A0, &a);
}

static int32_t game_ui_get_stock_object(int32_t what)
{
    return (int32_t)(uintptr_t)GetStockObject(what);
}

static int32_t game_ui_set_class_long(int32_t hwnd, int32_t index,
                                      int32_t value)
{
    return (int32_t)SetClassLongA((ow_handle)(uintptr_t)hwnd,
                                  index, value);
}

static const ow_ui_msg_ops ow_game_ui_msg_ops = {
    game_ui_get_display_state, game_ui_set_display_state,
    game_ui_dialog_hwnd, game_ui_get_stock_object,
    game_ui_set_class_long
};

int32_t __cdecl ow_ui_message_box_res_win32(int32_t which, ...);
#pragma aux ow_ui_message_box_res_win32 "*"
int32_t __cdecl ow_ui_message_box_res_win32(int32_t which, ...)
{
    ow_ui_msg_globals g;
    const void *inserts =
        (const void *)((const char *)&which + sizeof which);
    g.table = (const uint32_t *)va(ow_exe_base, 0x0052D57Cu);
    g.handle_slot = (const int32_t *)va(ow_exe_base, 0x012B20F8u);
    return ow_ui_message_box_res(which, inserts, &g,
                                 &ow_game_ui_msg_ops,
                                 &ow_game_string_load_ops);
}

int32_t __cdecl ow_string_load_args_win32(void **handle_slot,
                                          int32_t id, char *buf,
                                          int32_t bufsize,
                                          const void *args);
#pragma aux ow_string_load_args_win32 "*"
int32_t __cdecl ow_string_load_args_win32(void **handle_slot,
                                          int32_t id, char *buf,
                                          int32_t bufsize,
                                          const void *args)
{
    return ow_string_load_args(*handle_slot, id, buf, bufsize,
                               args, &ow_game_string_load_ops);
}

void __watcall ow_lightning_bolt_spawn_win32(uint8_t *slot_data,
                                             const int32_t *start,
                                             uint8_t *bolt,
                                             int32_t len_word,
                                             int32_t kind_arg);
#pragma aux ow_lightning_bolt_spawn_win32 "*"
void __watcall ow_lightning_bolt_spawn_win32(uint8_t *slot_data,
                                             const int32_t *start,
                                             uint8_t *bolt,
                                             int32_t len_word,
                                             int32_t kind_arg)
{
    ow_lightning_globals g;
    g.bolt_table = (const uint8_t *)va(ow_exe_base, 0x00657428u);
    ow_lightning_bolt_spawn(slot_data, start, bolt, len_word,
                            kind_arg, &g);
}


void __watcall ow_ff_close_win32(ow_ff_archive *arc);
#pragma aux ow_ff_close_win32 "*"
void __watcall ow_ff_close_win32(ow_ff_archive *arc)
{
    ow_ff_close_calls++;
    if (ow_ff_close_calls == 1)
        ow_log("owhook: ff_close live (replacement only; destructive, not shadowed)");
    ow_ff_close(arc, &ow_ff_win32_close_ops);
}

/* ---- patching ------------------------------------------------------------ */
static int apply_jmp_n(uint8_t *site, const void *target, int stolen);
static void *make_trampoline_n(const uint8_t *site, int stolen);
static int bytes_are(const uint8_t *at, const uint8_t *want, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        if (at[i] != want[i])
            return 0;
    return 1;
}

static int apply_jmp(uint8_t *site, const void *target)
{
    return apply_jmp_n(site, target, 5);
}

static int apply_jmp_n(uint8_t *site, const void *target, int stolen)
{
    ow_dword old_protect;
    int i;
    if (!VirtualProtect(site, (size_t)stolen, OW_PAGE_EXECUTE_READWRITE, &old_protect))
        return 0;
    site[0] = 0xE9;
    *(int32_t *)(site + 1) =
        (int32_t)((intptr_t)target - ((intptr_t)site + 5));
    for (i = 5; i < stolen; i++)
        site[i] = 0x90;
    VirtualProtect(site, (size_t)stolen, old_protect, &old_protect);
    return 1;
}

static void *make_trampoline(const uint8_t *site)
{
    return make_trampoline_n(site, 5);
}

static void *make_trampoline_n(const uint8_t *site, int stolen)
{
    /* the stolen whole instructions, then a jump back past the patch */
    uint8_t *tramp = (uint8_t *)VirtualAlloc(NULL, 32, 0x3000, /* COMMIT|RESERVE */
                                             OW_PAGE_EXECUTE_READWRITE);
    int i;
    if (tramp == NULL)
        return NULL;
    for (i = 0; i < stolen; i++)
        tramp[i] = site[i];
    tramp[stolen] = 0xE9;
    *(int32_t *)(tramp + stolen + 1) =
        (int32_t)(((intptr_t)site + stolen) - ((intptr_t)tramp + stolen + 5));
    return tramp;
}

/* Trampoline for a prologue whose patch window ends with a rel8
 * branch (Jcc 0x70..0x7F, or JMP 0xEB) after `pre` branch-free bytes.
 * Copying the rel8 verbatim would jump relative to the trampoline,
 * so the copy widens it to the rel32 form (0F 8x, resp. E9) aimed at
 * the original target, then jumps back past the patch as usual
 * (unreachable after the widened JMP, kept for uniformity). */
static void *make_trampoline_jcc8(const uint8_t *site, int pre)
{
    uint8_t *tramp;
    int stolen = pre + 2;
    int i;
    if (!(site[pre] >= 0x70 && site[pre] <= 0x7F) && site[pre] != 0xEB)
        return NULL;
    tramp = (uint8_t *)VirtualAlloc(NULL, 32, 0x3000,
                                    OW_PAGE_EXECUTE_READWRITE);
    if (tramp == NULL)
        return NULL;
    for (i = 0; i < pre; i++)
        tramp[i] = site[i];
    if (site[pre] == 0xEB) {
        tramp[pre] = 0xE9;
        *(int32_t *)(tramp + pre + 1) =
            (int32_t)(((intptr_t)site + stolen + (int8_t)site[pre + 1]) -
                      ((intptr_t)tramp + pre + 5));
        return tramp;
    }
    tramp[pre] = 0x0F;
    tramp[pre + 1] = (uint8_t)(0x80 | (site[pre] & 0x0F));
    *(int32_t *)(tramp + pre + 2) =
        (int32_t)(((intptr_t)site + stolen + (int8_t)site[pre + 1]) -
                  ((intptr_t)tramp + pre + 6));
    tramp[pre + 6] = 0xE9;
    *(int32_t *)(tramp + pre + 7) =
        (int32_t)(((intptr_t)site + stolen) - ((intptr_t)tramp + pre + 11));
    return tramp;
}

static void install_hooks(ow_handle base)
{
    static const uint8_t prologue[5] = {0x53, 0x51, 0x52, 0x56, 0x57};
    static const uint8_t angles_prologue[5] = {0x53, 0x51, 0x56, 0x57, 0x55};
    uint8_t *site = va(base, OW_CD_FIND_VA);
    uint8_t *stub = va(base, OW_GOG_STUB_VA);
    uint8_t *angles_site = va(base, OW_ANGLES_VA);
    char env[8];
    /* Keep checking by default. OW_SHADOW=0 exercises the C paths
     * without allocating or calling the original comparison copies. */
    int shadow = GetEnvironmentVariableA("OW_SHADOW", env, sizeof env) != 1
                 || env[0] != '0';

    ow_exe_base = base;
    ow_trace_set_rng_reader(ow_trace_read_rng);
    if (ow_trace_original_sim()) {
        ow_trace_observer_targets t;
        memset(&t, 0, sizeof t);
        t.loading_screen   = (const void *)ow_hook_mission_loading_screen;
        t.mission_run      = (const void *)ow_hook_mission_run;
        t.mission_sim_tick = (const void *)ow_hook_mission_sim_tick;
        t.trigger_fire     = (const void *)ow_hook_trigger_fire;
        t.trigger_match    = (const void *)ow_hook_trigger_match;
        t.message_pump     = (const void *)ow_hook_message_pump;
        t.display_set_mode = (const void *)ow_hook_display_set_mode;
        t.settings_save    = (const void *)ow_hook_settings_save;
        t.load_entities    = (const void *)ow_hook_entities;
        (void)ow_trace_install_observers((uint8_t *)base, &t,
                                         make_trampoline_n, apply_jmp_n, ow_log);
        return;
    }
    if (!shadow)
        ow_log("owhook: OW_SHADOW=0, original comparisons disabled");
    if (GetEnvironmentVariableA("OW_CD_FINDER", env, (uint32_t)sizeof env) &&
        (env[0] == 'g' || env[0] == 'G')) {
        ow_log("owhook: OW_CD_FINDER=gog, leaving GOG's stub in place");
    } else if (!bytes_are(site, prologue, sizeof prologue) || stub[0] != 0xBB) {
        ow_log("owhook: cd finder patch site does not match GOG 1.0, not hooking it");
    } else if (!apply_jmp(site, (const void *)ow_hook_cd_find)) {
        ow_log("owhook: VirtualProtect failed for cd finder, not hooking it");
    } else {
        ow_log("owhook: cd_find_drive_by_label hooked (original CD walk restored)");
    }

    if (!bytes_are(angles_site, angles_prologue, sizeof angles_prologue)) {
        ow_log("owhook: angles_to_matrix site does not match GOG 1.0, not hooking it");
        return;
    }
    if (shadow) {
        ow_orig_angles = (ow_angles_fn)make_trampoline(angles_site);
        if (ow_orig_angles == NULL) {
            ow_log("owhook: trampoline allocation failed, not hooking angles_to_matrix");
            return;
        }
    }
    if (apply_jmp(angles_site, (const void *)ow_hook_angles))
        ow_log(shadow ? "owhook: angles_to_matrix hooked (shadow-checking the original)"
                      : "owhook: angles_to_matrix hooked");
    else
        ow_log("owhook: VirtualProtect failed for angles_to_matrix");

    {
        /* the mat3 batch: each entry is checked against its prologue and
         * hooked only on an exact match, with an optional comparison copy */
        static const struct {
            uint32_t va;
            uint8_t bytes[8];
            int stolen;
            const void *hook;
            void **orig;
            const char *name;
        } mat3_hooks[] = {
            {0x004C6610u, {0x51, 0x56, 0x57, 0x55, 0x8B, 0x70, 0x04}, 7,
             (const void *)ow_hook_mul_vec, (void **)&ow_orig_mul_vec, "mat3_mul_vec"},
            {0x004C6684u, {0x51, 0x56, 0x57, 0x55, 0x8B, 0x70, 0x0C}, 7,
             (const void *)ow_hook_mul_vec_t, (void **)&ow_orig_mul_vec_t, "mat3_mul_vec_t"},
            {0x004C66F8u, {0x51, 0x56, 0x57, 0x55, 0x8B, 0x70, 0x04}, 7,
             (const void *)ow_hook_mul_vec, (void **)&ow_orig_mul_vec_clone, "mat3_mul_vec (clone)"},
            {0x004C676Cu, {0x51, 0x56, 0x57, 0x55, 0x8B, 0x32}, 6,
             (const void *)ow_hook_mul_vec_i16, (void **)&ow_orig_mul_vec_i16, "mat3_mul_vec_i16"},
            {0x004C67F4u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC6}, 6,
             (const void *)ow_hook_normalize, (void **)&ow_orig_normalize, "vec3_normalize"},
            {0x004C68B8u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 8,
             (const void *)ow_hook_distance, (void **)&ow_orig_distance, "vec3_distance"},
        };
        size_t i;
        for (i = 0; i < sizeof mat3_hooks / sizeof mat3_hooks[0]; i++) {
            uint8_t *s = va(base, mat3_hooks[i].va);
            char line[200];
            if (!bytes_are(s, mat3_hooks[i].bytes, (size_t)mat3_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s site does not match GOG 1.0, not hooking it",
                          mat3_hooks[i].name);
                ow_log(line);
                continue;
            }
            if (shadow) {
                *mat3_hooks[i].orig = make_trampoline_n(s, mat3_hooks[i].stolen);
                if (*mat3_hooks[i].orig == NULL) {
                    ow_log("owhook: trampoline allocation failed (mat3)");
                    continue;
                }
            }
            if (apply_jmp_n(s, mat3_hooks[i].hook, mat3_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked%s", mat3_hooks[i].name,
                          shadow ? " (shadow-checking)" : "");
                ow_log(line);
            }
        }
    }

    {
        static const struct {
            uint32_t va;
            uint8_t bytes[19];
            int stolen;
            const void *hook;
            void **orig;
            const char *name;
        } vec_hooks[] = {
            {0x004C52BCu, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC3}, 6,
             (const void *)ow_hook_atan2, (void **)&ow_orig_atan2, "atan2_fixed"},
            {0x004C5AA0u, {0x53, 0x51, 0x56, 0x57, 0x8B, 0x1D, 0xE4, 0xD2, 0xF8, 0x00}, 10,
             (const void *)ow_hook_premul, (void **)&ow_orig_premul, "mat3_mul_global"},
            {0x004C6110u, {0xDB, 0x40, 0x04, 0xD8, 0x0D, 0x14, 0xD3, 0xF8, 0x00}, 9,
             (const void *)ow_hook_xform_f, (void **)&ow_orig_xform_f, "vec3_xform_f"},
            {0x004C6084u, {0x83, 0xEC, 0x0C, 0xDB, 0x00}, 5,
             (const void *)ow_hook_xform_f_off, (void **)&ow_orig_xform_f_off, "vec3_xform_f_off"},
            {0x004C5FF8u, {0x83, 0xEC, 0x0C, 0xDF, 0x00}, 5,
             (const void *)ow_hook_xform_f16, (void **)&ow_orig_xform_f16, "vec3_xform_f16"},
            {0x004C623Cu, {0xF7, 0x40, 0x08, 0xFF, 0xFF, 0xFF, 0x7F}, 7,
             (const void *)ow_hook_project, (void **)&ow_orig_project, "vec3_project"},
            {0x004C6290u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6,
             (const void *)ow_hook_wrap3_i32, (void **)&ow_orig_wrap3_i32, "angles_wrap_i32"},
            /* Both i16 functions loop back to entry+1. Keep the entire
             * first loop in the trampoline so its JMP never re-enters
             * the detour. JL reaches the trampoline's jump back at +19. */
            {0x004C6324u, {0x52, 0x0F, 0xBF, 0x10, 0x81, 0xFA, 0xFF, 0x07, 0x00, 0x00,
                           0x7C, 0x07, 0x66, 0x81, 0x28, 0xFF, 0x0F, 0xEB, 0xEE}, 19,
             (const void *)ow_hook_wrap3_i16, (void **)&ow_orig_wrap3_i16, "angles_wrap_i16"},
            {0x004C63A4u, {0x53, 0x56, 0x57, 0x81, 0x38, 0xFF, 0x07, 0x00, 0x00}, 9,
             (const void *)ow_hook_wrap_i32, (void **)&ow_orig_wrap_i32, "angle_wrap_i32"},
            {0x004C63DCu, {0x52, 0x0F, 0xBF, 0x10, 0x81, 0xFA, 0xFF, 0x07, 0x00, 0x00,
                           0x7C, 0x07, 0x66, 0x81, 0x28, 0xFF, 0x0F, 0xEB, 0xEE}, 19,
             (const void *)ow_hook_wrap_i16, (void **)&ow_orig_wrap_i16, "angle_wrap_i16"},
        };
        size_t i;
        for (i = 0; i < sizeof vec_hooks / sizeof vec_hooks[0]; i++) {
            uint8_t *s = va(base, vec_hooks[i].va);
            char line[200];
            if (!bytes_are(s, vec_hooks[i].bytes, (size_t)vec_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s site does not match GOG 1.0, not hooking it",
                          vec_hooks[i].name);
                ow_log(line);
                continue;
            }
            if (shadow) {
                *vec_hooks[i].orig = make_trampoline_n(s, vec_hooks[i].stolen);
                if (*vec_hooks[i].orig == NULL) {
                    ow_log("owhook: trampoline allocation failed (vec)");
                    continue;
                }
            }
            if (apply_jmp_n(s, vec_hooks[i].hook, vec_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked%s", vec_hooks[i].name,
                          shadow ? " (shadow-checking)" : "");
                ow_log(line);
            }
        }
    }

    {
        static const struct {
            uint32_t va;
            uint8_t bytes[6];
            int stolen;
            const void *hook;
            void **orig;
            const char *name;
        } motion_hooks[] = {
            {0x00414FE0u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x14}, 6,
             (const void *)ow_hook_blend, (void **)&ow_orig_blend, "angles_blend_toward"},
            {0x00415134u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 6,
             (const void *)ow_hook_channel, (void **)&ow_orig_channel, "motion_channel_sample"},
            {0x00415578u, {0x56, 0x57, 0x55, 0x89, 0xE5}, 5,
             (const void *)ow_hook_root, (void **)&ow_orig_root, "motion_root_sample"},
        };
        size_t i;
        for (i = 0; i < sizeof motion_hooks / sizeof motion_hooks[0]; i++) {
            uint8_t *s = va(base, motion_hooks[i].va);
            char line[200];
            if (!bytes_are(s, motion_hooks[i].bytes, (size_t)motion_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s site does not match GOG 1.0, not hooking it",
                          motion_hooks[i].name);
                ow_log(line);
                continue;
            }
            if (shadow) {
                *motion_hooks[i].orig = make_trampoline_n(s, motion_hooks[i].stolen);
                if (*motion_hooks[i].orig == NULL) {
                    ow_log("owhook: trampoline allocation failed (motion)");
                    continue;
                }
            }
            if (apply_jmp_n(s, motion_hooks[i].hook, motion_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked%s", motion_hooks[i].name,
                          shadow ? " (shadow-checking)" : "");
                ow_log(line);
            }
        }
    }

    {
        /* the ff batch; ff_close gets no trampoline (nothing to audit
         * against once the original has unmapped and freed) */
        static const struct {
            uint32_t va;
            uint8_t bytes[11]; /* push + imul at 0x502C30 */
            int stolen;
            int jcc_pre; /* >= 0: stolen window ends in a Jcc rel8 after
                            this many bytes; widen it in the trampoline */
            const void *hook;
            void **orig;
            const char *name;
        } ff_hooks[] = {
            {0x004CD2DCu, {0xC7, 0x80, 0x30, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_ff_init, (void **)&ow_orig_ff_init, "ff_init"},
            {0x004CD5E8u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x2C}, 8, -1,
             (const void *)ow_hook_ff_open_entry, (void **)&ow_orig_ff_open, "ff_open_entry"},
            {0x004CD6CCu, {0x53, 0x85, 0xD2, 0x74, 0x07}, 5, 3,
             (const void *)ow_hook_ff_close_entry, (void **)&ow_orig_ff_close_entry, "ff_close_entry"},
            {0x004CD6E8u, {0x56, 0x85, 0xD2, 0x74, 0x05}, 5, 3,
             (const void *)ow_hook_ff_get_ptr, (void **)&ow_orig_ff_get_ptr, "ff_get_ptr"},
            {0x004CD720u, {0x56, 0x57, 0x89, 0xC6, 0x85, 0xD2}, 6, -1,
             (const void *)ow_hook_ff_release_ptr, (void **)&ow_orig_ff_release_ptr, "ff_release_ptr"},
            {0x004CD760u, {0x56, 0x57, 0x55, 0x89, 0xDF, 0x89, 0xCB}, 7, -1,
             (const void *)ow_hook_ff_read, (void **)&ow_orig_ff_read, "ff_read"},
            {0x004CD7C0u, {0x56, 0x57, 0x55, 0x85, 0xD2}, 5, -1,
             (const void *)ow_hook_ff_seek, (void **)&ow_orig_ff_seek, "ff_seek"},
            {0x004CD852u, {0x8B, 0xC0, 0x85, 0xD2, 0x74, 0x05}, 6, 4,
             (const void *)ow_hook_ff_tell, (void **)&ow_orig_ff_tell, "ff_tell"},
            {0x004CD534u, {0x53, 0x51, 0x52, 0x56, 0x55, 0x89, 0xC3}, 7, -1,
             (const void *)ow_hook_ff_close, NULL, "ff_close"},
            {0x004CD338u, {0x53, 0x89, 0xC3, 0xE8, 0xF4, 0x01, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_ff_close_wrap, NULL, "ff_close_wrap"},
            {0x004D4DECu, {0x83, 0xEC, 0x04, 0x89, 0x04, 0x24}, 6, -1,
             (const void *)ow_hook_render_set_clip_range, NULL, "render_set_clip_range"},
            {0x004DF874u, {0xA3, 0x1C, 0xD2, 0x52, 0x00, 0xC3}, 6, -1,
             (const void *)ow_hook_render_set_lod_divisor, NULL, "render_set_lod_divisor"},
            {0x004E71DCu, {0x53, 0x8B, 0x1A, 0x89, 0x58, 0x14, 0x8B, 0x5A}, 8, -1,
             (const void *)ow_hook_nuke_set_position, NULL, "nuke_set_position"},
            {0x004E723Cu, {0xD1, 0xFA, 0x89, 0x50, 0x48, 0xDB, 0x40, 0x48}, 8, -1,
             (const void *)ow_hook_nuke_set_level, NULL, "nuke_set_level"},
            {0x004E729Cu, {0xE8, 0x83, 0x97, 0x00, 0x00, 0x85, 0xC0, 0x0F}, 8, -1,
             (const void *)ow_hook_d3d_is_enabled, NULL, "d3d_is_enabled"},
            {0x004E7C28u, {0xA0, 0x45, 0x30, 0x35, 0x01, 0xC3}, 6, -1,
             (const void *)ow_hook_display_is_565, (void **)&ow_orig_display_565, "display_is_565"},
            {0x004F0A24u, {0xA1, 0xB4, 0x5B, 0x35, 0x01, 0xC3}, 6, -1,
             (const void *)ow_hook_render_mode_query, (void **)&ow_orig_mode_query, "render_mode_query"},
            {0x004FEE5Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x8B, 0x15}, 8, -1,
             (const void *)ow_hook_free_tracked_allocs, NULL, "free_tracked_allocs"},
            {0x004FEE24u, {0x53, 0x51, 0x52, 0xFF, 0x35, 0x24, 0xD4, 0x52}, 8, -1,
             (const void *)ow_hook_convert_palette_alloc, NULL, "convert_palette_alloc"},
            /* End after AND DH,1Fh. SHL DH,3 starts at 0x4E8143. */
            {0x004E813Cu, {0x53, 0x52, 0x88, 0xC6, 0x80, 0xE6, 0x1F}, 7, -1,
             (const void *)ow_hook_pixel16_to_rgb, (void **)&ow_orig_pixel16, "pixel16_to_rgb"},
            {0x004CD344u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x30, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_ff_open, NULL, "ff_open"},
            {0x004CEC10u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_path_join, (void **)&ow_orig_path_join, "path_join"},
            {0x004CE044u, {0x52, 0xBA, 0x01, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_ff_set_current, (void **)&ow_orig_ff_set_current, "ff_set_current"},
            {0x004CE058u, {0x53, 0x89, 0xD3, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_ff_open_shell, NULL, "ff_open_shell_archive"},
            {0x004CE080u, {0x53, 0x52, 0xB8, 0x84, 0x34, 0xFA, 0x00}, 7, -1,
             (const void *)ow_hook_ff_close_shell, NULL, "ff_close_shell_archive"},
            {0x004936A0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_spt_keyword, (void **)&ow_orig_spt_keyword, "spt_keyword_id"},
            {0x0049398Cu, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xD8, 0x01}, 8, -1,
             (const void *)ow_hook_spt_common, NULL, "spt_parse_common_attrs"},
            {0x00490650u, {0x56, 0x81, 0xEC, 0x00, 0x02, 0x00, 0x00, 0x89}, 8, -1,
             (const void *)ow_hook_spt_load_picture, NULL, "spt_load_picture"},
            {0x004936D8u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04, 0x89}, 8, -1,
             (const void *)ow_hook_spt_parse_pictures, NULL, "spt_parse_pictures"},
            {0x0049455Cu, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x50, 0x89, 0xC7}, 8, -1,
             (const void *)ow_hook_spt_button_attrs, NULL, "spt_parse_button_attrs"},
            {0x00494738u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x50, 0x89, 0xC7}, 8, -1,
             (const void *)ow_hook_spt_toggle_attrs, NULL, "spt_parse_toggle_attrs"},
            {0x00494948u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x50, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_spt_slider_attrs, NULL, "spt_parse_slider_attrs"},
            {0x00495E54u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x80, 0x25}, 8, -1,
             (const void *)ow_hook_spt_listbox_attrs, NULL, "spt_parse_listbox_attrs"},
            {0x00491818u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x20}, 8, -1,
             (const void *)ow_hook_label_set_text, NULL, "label_set_text"},
            {0x00498E8Cu, {0x53, 0x51, 0x8B, 0x1D, 0xB4, 0x50, 0xF8, 0x00}, 8, -1,
             (const void *)ow_hook_spt_pic_table_add, NULL, "spt_pic_table_add"},
            {0x00498C80u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0xB4, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_spt_runanimation_body, NULL, "spt_parse_runanimation_body"},
            {0x00498EB4u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xC0}, 8, -1,
             (const void *)ow_hook_spt_parse_file, NULL, "spt_parse_file"},
            {0x0049BA44u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xC6, 0x89, 0xD7}, 8, -1,
             (const void *)ow_hook_shell_screen_load, NULL, "shell_screen_load"},
            {0x00453450u, {0x3B, 0x05, 0x60, 0xBC, 0x71, 0x00, 0x7C, 0x03}, 8, 6,
             (const void *)ow_hook_live_unit_at, (void **)&ow_orig_live_unit_at, "live_unit_at"},
            {0x0047271Cu, {0x69, 0xC0, 0xE4, 0x48, 0x00, 0x00, 0x05, 0x5C}, 6, -1,
             (const void *)ow_hook_player_record, (void **)&ow_orig_player_record, "player_record"},
            {0x004843D4u, {0xB8, 0x20, 0xF6, 0x9F, 0x00}, 5, -1,
             (const void *)ow_hook_world_get, (void **)&ow_orig_world_get, "world_get"},
            {0x004CCAF8u, {0xA3, 0xF8, 0x1C, 0xFA, 0x00}, 5, -1,
             (const void *)ow_hook_set_startup_callback, (void **)&ow_orig_set_startup_callback, "set_startup_callback"},
            {0x004CC53Cu, {0x66, 0xA1, 0xC0, 0xCE, 0x52, 0x00}, 6, -1,
             (const void *)ow_hook_frame_dt_ms, (void **)&ow_orig_frame_dt_ms, "frame_dt_ms"},
            {0x004CC544u, {0xA1, 0xC4, 0xCE, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_frame_scale_get, (void **)&ow_orig_frame_scale_get, "frame_scale_get"},
            {0x00490A58u, {0xC7, 0x40, 0x04, 0x00, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_spt_zero8, NULL, "spt_zero8"},
            {0x004CEC78u, {0x52, 0xB8, 0xE7, 0x47, 0x52, 0x00}, 6, -1,
             (const void *)ow_hook_cd_detect_discs, NULL, "cd_detect_discs"},
            {0x004CECA8u, {0x51, 0x52, 0x83, 0xEC, 0x20}, 5, -1,
             (const void *)ow_hook_cd_get_drive, NULL, "cd_get_drive"},
            {0x004CECECu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xC0}, 8, -1,
             (const void *)ow_hook_cd_require_disc, NULL, "cd_require_disc"},
            {0x004EC950u, {0xC7, 0x80, 0x44, 0xB5, 0x00, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_world_clear_ramps, NULL, "world_clear_ramps"},
            {0x004D9BB4u, {0x53, 0x57, 0x55, 0x81, 0xEC, 0x04, 0x04, 0x00}, 8, -1,
             (const void *)ow_hook_string_load, NULL, "string_load"},
            {0x004D9C3Cu, {0x53, 0x57, 0x55, 0x81, 0xEC, 0x00, 0x04, 0x00}, 8, -1,
             (const void *)ow_hook_string_load_args, NULL, "string_load_args"},
            {0x005023B0u, {0x53, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x88, 0x03}, 8, -1,
             (const void *)ow_hook_ui_message_box_res, NULL, "ui_message_box_res"},
            {0x004B34E4u, {0x51, 0x89, 0xC1, 0x66, 0x89, 0x1D, 0x96, 0xC0}, 8, -1,
             (const void *)ow_hook_sound_set_fields, NULL, "sound_set_fields"},
            {0x004B679Cu, {0x53, 0x51, 0x52, 0x89, 0xC1, 0x31, 0xDB, 0x0F}, 8, -1,
             (const void *)ow_hook_sound_event_4b679c, NULL, "sound_event_4b679c"},
            {0x004B3544u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC1, 0xE8, 0xED}, 8, -1,
             (const void *)ow_hook_sound_event_4b3544, NULL, "sound_event_4b3544"},
            {0x0044A880u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_listbox_refresh, NULL, "listbox_refresh"},
            {0x0044E090u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_listview_finish, NULL, "listview_finish"},
            {0x0048B19Cu, {0x53, 0x51, 0x52, 0x8B, 0x90, 0x3C, 0x02, 0x00}, 8, -1,
             (const void *)ow_hook_scrollbar_rects_48b19c, NULL, "scrollbar_rects_48b19c"},
            {0x0048ADD8u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k0, NULL, "scrollbar_colour_k0"},
            {0x0048ADFCu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k1, NULL, "scrollbar_colour_k1"},
            {0x0048AE20u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k2, NULL, "scrollbar_colour_k2"},
            {0x0048AE44u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k3, NULL, "scrollbar_colour_k3"},
            {0x0048AE68u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k4, NULL, "scrollbar_colour_k4"},
            {0x0048AE8Cu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k5, NULL, "scrollbar_colour_k5"},
            {0x0048AEB0u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k6, NULL, "scrollbar_colour_k6"},
            {0x0048AED4u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k7, NULL, "scrollbar_colour_k7"},
            {0x0048AEF8u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k8, NULL, "scrollbar_colour_k8"},
            {0x0048AF1Cu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k9, NULL, "scrollbar_colour_k9"},
            {0x0048AF40u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_scrollbar_colour_k10, NULL, "scrollbar_colour_k10"},
            {0x0048AD1Cu, {0x89, 0x90, 0x70, 0x01, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_170, NULL, "scrollbar_store_170"},
            {0x0048AD24u, {0x89, 0x90, 0x4C, 0x02, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_24c, NULL, "scrollbar_store_24c"},
            {0x0048AD3Cu, {0x89, 0x90, 0xFC, 0x00, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_fc, NULL, "scrollbar_store_fc"},
            {0x0048AD44u, {0x89, 0x90, 0x0C, 0x01, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_10c, NULL, "scrollbar_store_10c"},
            {0x0048ADC0u, {0x89, 0x90, 0x7C, 0x02, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_27c, NULL, "scrollbar_store_27c"},
            {0x0048AF64u, {0x89, 0x90, 0x74, 0x01, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_scrollbar_store_174, NULL, "scrollbar_store_174"},
            {0x0048AD2Cu, {0x89, 0x98, 0xF0, 0x00, 0x00, 0x00, 0x89, 0x90}, 8, -1,
             (const void *)ow_hook_scrollbar_pair_ec, NULL, "scrollbar_pair_ec"},
            {0x0048AF6Cu, {0x89, 0x98, 0x08, 0x01, 0x00, 0x00, 0x89, 0x90}, 8, -1,
             (const void *)ow_hook_scrollbar_pair_104, NULL, "scrollbar_pair_104"},
            {0x0048B0E8u, {0x89, 0x98, 0x44, 0x01, 0x00, 0x00, 0x89, 0x90}, 8, -1,
             (const void *)ow_hook_scrollbar_pair_140, NULL, "scrollbar_pair_140"},
            {0x0048B1F4u, {0x85, 0xD2, 0x74, 0x0A, 0x83, 0xFA, 0x01, 0x74}, 8, -1,
             (const void *)ow_hook_scrollbar_gated_238, NULL, "scrollbar_gated_238"},
            {0x0044AA18u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k0, NULL, "listbox_colour_k0"},
            {0x0044AA3Cu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k1, NULL, "listbox_colour_k1"},
            {0x0044AA60u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k2, NULL, "listbox_colour_k2"},
            {0x0044AA84u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k3, NULL, "listbox_colour_k3"},
            {0x0044AAA8u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k4, NULL, "listbox_colour_k4"},
            {0x0044AACCu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k5, NULL, "listbox_colour_k5"},
            {0x0044AAF0u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k6, NULL, "listbox_colour_k6"},
            {0x0044AB14u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k7, NULL, "listbox_colour_k7"},
            {0x0044AB38u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k8, NULL, "listbox_colour_k8"},
            {0x0044AB5Cu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listbox_colour_k9, NULL, "listbox_colour_k9"},
            {0x0044E240u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k0, NULL, "listview_colour_k0"},
            {0x0044E264u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k1, NULL, "listview_colour_k1"},
            {0x0044E288u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k2, NULL, "listview_colour_k2"},
            {0x0044E2ACu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k3, NULL, "listview_colour_k3"},
            {0x0044E2D0u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k4, NULL, "listview_colour_k4"},
            {0x0044E2F4u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k5, NULL, "listview_colour_k5"},
            {0x0044E318u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k6, NULL, "listview_colour_k6"},
            {0x0044E33Cu, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k7, NULL, "listview_colour_k7"},
            {0x0044E360u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k8, NULL, "listview_colour_k8"},
            {0x0044E384u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_listview_colour_k9, NULL, "listview_colour_k9"},
            {0x0044A9DCu, {0xC7, 0x80, 0x74, 0x42, 0x01, 0x00, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_listbox_quad, NULL, "listbox_quad"},
            {0x0044E1E4u, {0xC7, 0x80, 0x40, 0x44, 0x0C, 0x00, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_listview_quad, NULL, "listview_quad"},
            {0x0044AB80u, {0x83, 0xFA, 0x01, 0x74, 0x05, 0x83, 0xFA, 0x02}, 8, -1,
             (const void *)ow_hook_listbox_set_gated, NULL, "listbox_set_gated"},
            {0x0044E3A8u, {0x83, 0xFA, 0x01, 0x74, 0x05, 0x83, 0xFA, 0x02}, 8, -1,
             (const void *)ow_hook_listview_set_gated, NULL, "listview_set_gated"},
            {0x0044AA08u, {0x89, 0x90, 0x30, 0x42, 0x01, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_listbox_store, NULL, "listbox_store"},
            {0x0044E210u, {0x89, 0x90, 0xFC, 0x43, 0x0C, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_listview_store, NULL, "listview_store"},
            {0x004B63B4u, {0x53, 0x51, 0x83, 0xEC, 0x10, 0x89, 0xD3, 0x68}, 8, -1,
             (const void *)ow_hook_sound_load_named, NULL, "sound_load_named"},
            {0x004A4710u, {0xC7, 0x80, 0x1C, 0x03, 0x00, 0x00, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_textbox_quad, NULL, "textbox_quad"},
            {0x004A473Cu, {0x83, 0xFA, 0x01, 0x74, 0x05, 0x83, 0xFA, 0x02}, 8, -1,
             (const void *)ow_hook_textbox_set_473c, NULL, "textbox_set_473c"},
            {0x004A4750u, {0x89, 0x90, 0x4C, 0x03, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_textbox_set_4750, NULL, "textbox_set_4750"},
            {0x004A4758u, {0x89, 0x90, 0x50, 0x03, 0x00, 0x00, 0xC3, 0x90}, 6, -1,
             (const void *)ow_hook_textbox_set_4758, NULL, "textbox_set_4758"},
            {0x004A4828u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_bg_normal, NULL, "textbox_colour_bg_normal"},
            {0x004A4850u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_bg_hilight, NULL, "textbox_colour_bg_hilight"},
            {0x004A4878u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_bg_focus, NULL, "textbox_colour_bg_focus"},
            {0x004A48A0u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_bg_disabled, NULL, "textbox_colour_bg_disabled"},
            {0x004A4760u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_text, NULL, "textbox_colour_text"},
            {0x004A4788u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_hilight, NULL, "textbox_colour_hilight"},
            {0x004A47B0u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_focus, NULL, "textbox_colour_focus"},
            {0x004A47D8u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_disable, NULL, "textbox_colour_disable"},
            {0x004A4800u, {0x81, 0xE3, 0xFF, 0x00, 0x00, 0x00, 0xC1, 0xE3}, 8, -1,
             (const void *)ow_hook_textbox_colour_cursor, NULL, "textbox_colour_cursor"},
            {0x004A48C8u, {0x53, 0x51, 0x56, 0x89, 0xC3, 0x52, 0x8D, 0xB0}, 8, -1,
             (const void *)ow_hook_textbox_set_text_48c8, NULL, "textbox_set_text_48c8"},
            {0x004A48F8u, {0x51, 0x05, 0xFC, 0x00, 0x00, 0x00, 0x50, 0x52}, 8, -1,
             (const void *)ow_hook_textbox_get_text_48f8, NULL, "textbox_get_text_48f8"},
            {0x00435AF0u, {0xA1, 0x44, 0x7C, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_local_player, (void **)&ow_orig_local_player, "local_player"},
            {0x00436764u, {0x85, 0xC0, 0x7C, 0x0C, 0x83, 0xF8, 0x08, 0x7D}, 8, -1,
             (const void *)ow_hook_stat_add_436764, NULL, "stat_add_436764"},
            {0x00436778u, {0x85, 0xC0, 0x7C, 0x0C, 0x83, 0xF8, 0x08, 0x7D}, 8, -1,
             (const void *)ow_hook_stat_add_436778, NULL, "stat_add_436778"},
            {0x0043678Cu, {0x85, 0xC0, 0x7C, 0x18, 0x83, 0xF8, 0x08, 0x7D}, 8, -1,
             (const void *)ow_hook_stat_add_43678c, NULL, "stat_add_43678c"},
            {0x004367ACu, {0x85, 0xC0, 0x7C, 0x18, 0x83, 0xF8, 0x08, 0x7D}, 8, -1,
             (const void *)ow_hook_stat_add_4367ac, NULL, "stat_add_4367ac"},
            {0x004367CCu, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6, 0xE8, 0x2D}, 8, -1,
             (const void *)ow_hook_net_leader_4367cc, NULL, "net_leader_4367cc"},
            {0x004359DCu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0xBB, 0xF8}, 8, -1,
             (const void *)ow_hook_game_reset_all, NULL, "game_reset_all"},
            {0x0044AB94u, {0x53, 0x51, 0x56, 0x57, 0x83, 0xEC, 0x04, 0x89}, 8, -1,
             (const void *)ow_hook_listbox_add_item, NULL, "listbox_add_item"},
            {0x004493E0u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_listbox_layout, NULL, "listbox_layout"},
            {0x0044B654u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_listbox_reset, NULL, "listbox_reset"},
            {0x0044B70Cu, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_listbox_select, NULL, "listbox_select"},
            {0x0044B844u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_listbox_previous, NULL, "listbox_previous"},
            {0x0044B920u, {0x53, 0x52, 0x89, 0xC3, 0x8B, 0x90, 0xDC, 0x00, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_listbox_deselect, NULL, "listbox_deselect"},
            {0x0044B964u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_listbox_scroll_to, NULL, "listbox_scroll_to"},
            {0x004828A8u, {0x56, 0x57, 0xBE, 0x20, 0xF6, 0x9F, 0x00}, 7, -1,
             (const void *)ow_hook_environment_name, NULL, "environment_name"},
            {0x0048D85Cu, {0x52, 0x84, 0xC0, 0x7C, 0x04}, 5, 3,
             (const void *)ow_hook_font_slot, NULL, "font_slot"},
            {0x00490DB0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x20}, 6, -1,
             (const void *)ow_hook_control_rect, NULL, "control_rect"},
            {0x004CDC04u, {0x52, 0x31, 0xD2, 0x88, 0xC2}, 5, -1,
             (const void *)ow_hook_input_set_keyboard_flag, NULL, "input_set_keyboard_flag"},
            {0x0044B9FCu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x89, 0xE5, 0x83}, 8, -1,
             (const void *)ow_hook_listbox_load_file, NULL, "listbox_load_file"},
            {0x00471C2Cu, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC1, 0xBB, 0x5C}, 8, -1,
             (const void *)ow_hook_hud_broadcast_text, NULL, "hud_broadcast_text"},
            {0x0044425Cu, {0x52, 0x8D, 0x50, 0xFF, 0x81, 0xFA, 0xF4, 0x01}, 8, -1,
             (const void *)ow_hook_startup_callback, NULL, "startup_callback_44425c"},
            {0x004CD890u, {0x83, 0xF8, 0x01, 0x75, 0x06}, 5, -1,
             (const void *)ow_hook_input_device_status, NULL, "input_device_status"},
            {0x004CDD80u, {0x52, 0xE8, 0x72, 0xB7, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_input_poll, NULL, "input_poll"},
            {0x004D94F8u, {0xA1, 0xB4, 0x20, 0x2B, 0x01}, 5, -1,
             (const void *)ow_hook_display_get_mode_state, NULL, "display_get_mode_state"},
            {0x004DCFA4u, {0xA1, 0x04, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_input_bank_mode, NULL, "input_bank_mode"},
            {0x004DCFD0u, {0x53, 0x52, 0xBB, 0x00, 0x01, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_input_reset_merged, NULL, "input_reset_merged"},
            {0x004DD008u, {0x53, 0x52, 0x57, 0x8B, 0x15, 0x04, 0xD2, 0x52, 0x00}, 9, -1,
             (const void *)ow_hook_input_reset_banks, NULL, "input_reset_banks"},
            {0x004DD090u, {0x25, 0xFF, 0x00, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_input_key_read, NULL, "input_key_read"},
            {0x004DD09Cu, {0x25, 0xFF, 0x00, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_input_key_set, NULL, "input_key_set"},
            {0x004DD108u, {0x53, 0x51, 0x52, 0x8B, 0x15, 0x04, 0xD2, 0x52, 0x00}, 9, -1,
             (const void *)ow_hook_input_key_clear, NULL, "input_key_clear"},
            {0x004DD3F4u, {0x52, 0x31, 0xD2, 0x30, 0xE4}, 5, -1,
             (const void *)ow_hook_input_reset_events, NULL, "input_reset_events"},
            {0x004E5D08u, {0x53, 0x52, 0xBB, 0x32, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_input_clear_50, NULL, "input_clear_50"},
            {0x004F3AFCu, {0x53, 0x52, 0xBB, 0x08, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_input_clear_8, NULL, "input_clear_8"},
            {0x004E74C0u, {0xB8, 0x38, 0x3B, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_display_present_frame, NULL, "display_present_frame"},
            {0x004E7CCCu, {0x52, 0xE8, 0x52, 0x8D, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_render_begin_scene, NULL, "render_begin_scene"},
            {0x004E7CFCu, {0x52, 0xE8, 0x22, 0x8D, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_render_end_scene, NULL, "render_end_scene"},
            {0x004EEB28u, {0x53, 0x51, 0x52, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_display_release_surfaces, NULL, "display_release_surfaces"},
            {0x004EECBCu, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC3}, 6, -1,
             (const void *)ow_hook_display_restore, NULL, "display_restore"},
            {0x004EFAECu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_display_present, NULL, "display_present"},
            {0x004F0A58u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_d3d_begin_scene, NULL, "d3d_begin_scene"},
            {0x004F0A7Cu, {0x51, 0x52, 0x8B, 0x40, 0x28}, 5, -1,
             (const void *)ow_hook_d3d_end_scene, NULL, "d3d_end_scene"},
            {0x004F9F98u, {0xE8, 0x8B, 0xDC, 0xFE, 0xFF}, 5, -1,
             (const void *)ow_hook_sw_begin_scene, NULL, "sw_begin_scene"},
            {0x004CDC1Cu, {0xA0, 0x58, 0x2B, 0xFA, 0x00}, 5, -1,
             (const void *)ow_hook_input_keyboard_flag, NULL, "input_keyboard_flag"},
            {0x004DCF1Cu, {0x51, 0x52, 0x56, 0x57, 0x8B, 0x15, 0x04, 0xD2, 0x52, 0x00}, 10, -1,
             (const void *)ow_hook_input_merge_keys, NULL, "input_merge_keys"},
            {0x004E6994u, {0x53, 0x51, 0x52, 0x56, 0xB8, 0x04, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_input_joystick, NULL, "input_joystick"},
            {0x004F3870u, {0x51, 0x52, 0xE8, 0x5D, 0x60, 0xFE, 0xFF}, 7, -1,
             (const void *)ow_hook_input_keyboard, NULL, "input_keyboard"},
            {0x004F3CBCu, {0x51, 0x52, 0x56, 0xB8, 0x02, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_input_pointer, NULL, "input_pointer"},
            {0x00502A58u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_joystick_refresh, NULL, "joystick_refresh"},
            {0x00502AC0u, {0x85, 0xD2, 0x7C, 0x15, 0x83, 0xFA, 0x20}, 7, -1,
             (const void *)ow_hook_joystick_button, NULL, "joystick_button"},
            {0x00502AE4u, {0x83, 0xB8, 0x74, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_x_pos, NULL, "joystick_x_pos"},
            {0x00502AF8u, {0x83, 0xB8, 0x74, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_x_neg, NULL, "joystick_x_neg"},
            {0x00502B14u, {0x83, 0xB8, 0x78, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_y_pos, NULL, "joystick_y_pos"},
            {0x00502B24u, {0x83, 0xB8, 0x78, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_y_neg, NULL, "joystick_y_neg"},
            {0x00502B40u, {0x83, 0xB8, 0x7C, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_z_pos, NULL, "joystick_z_pos"},
            {0x00502B50u, {0x83, 0xB8, 0x7C, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_z_neg, NULL, "joystick_z_neg"},
            {0x00502B6Cu, {0x83, 0xB8, 0x80, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_rx_pos, NULL, "joystick_rx_pos"},
            {0x00502B80u, {0x83, 0xB8, 0x80, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_rx_neg, NULL, "joystick_rx_neg"},
            {0x00502BA0u, {0x83, 0xB8, 0x84, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_ry_pos, NULL, "joystick_ry_pos"},
            {0x00502BB4u, {0x83, 0xB8, 0x84, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_ry_neg, NULL, "joystick_ry_neg"},
            {0x00502BD4u, {0x83, 0xB8, 0x88, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_rz_pos, NULL, "joystick_rz_pos"},
            {0x00502BE8u, {0x83, 0xB8, 0x88, 0x02, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_joystick_rz_neg, NULL, "joystick_rz_neg"},
            {0x00502C00u, {0x51, 0x89, 0xC1, 0x31, 0xC0}, 5, -1,
             (const void *)ow_hook_joystick_pov, NULL, "joystick_pov"},
            {0x00502C30u, {0x52, 0x69, 0x90, 0xCC, 0x02, 0x00, 0x00, 0x98, 0x50, 0x00, 0x00}, 11, -1,
             (const void *)ow_hook_joystick_caps, NULL, "joystick_caps"},
            {0x00502C88u, {0x52, 0x69, 0x90, 0xCC, 0x02, 0x00, 0x00, 0x98, 0x50, 0x00, 0x00}, 11, -1,
             (const void *)ow_hook_joystick_button_count, NULL, "joystick_button_count"},
            {0x0050FF60u, {0x53, 0x51, 0x52, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_pointer_refresh, NULL, "pointer_refresh"},
            {0x0051001Cu, {0x53, 0x52, 0x83, 0xEC, 0x08}, 5, -1,
             (const void *)ow_hook_pointer_x, NULL, "pointer_x"},
            {0x00510058u, {0x53, 0x52, 0x83, 0xEC, 0x08}, 5, -1,
             (const void *)ow_hook_pointer_y, NULL, "pointer_y"},
            {0x005100F4u, {0x53, 0x52, 0x8B, 0x98, 0x7C, 0x02, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_pointer_button0, NULL, "pointer_button0"},
            {0x00510114u, {0x53, 0x52, 0x8B, 0x98, 0x7C, 0x02, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_pointer_button2, NULL, "pointer_button2"},
            {0x00510134u, {0x52, 0x83, 0xB8, 0x7C, 0x02, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_pointer_button1, NULL, "pointer_button1"},
            {0x004D939Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_input_sequence, NULL, "input_sequence"},
            {0x004DCAA0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_input_read_keys, NULL, "input_read_keys"},
            {0x004DCBECu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_input_read_events, NULL, "input_read_events"},
            {0x004DD0ACu, {0x52, 0x25, 0xFF, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_input_clear_merged_key, NULL, "input_clear_merged_key"},
            {0x004DD250u, {0x52, 0x31, 0xC0, 0x30, 0xD2}, 5, -1,
             (const void *)ow_hook_input_first_key, NULL, "input_first_key"},
            {0x004E6354u, {0x53, 0x51, 0x52, 0xB8, 0x04, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_binding_first_joystick, NULL, "binding_first_joystick"},
            {0x004E6960u, {0x53, 0x52, 0x30, 0xD2, 0x25, 0xFF, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_binding_joystick, NULL, "binding_joystick"},
            {0x004F37F0u, {0x52, 0xB8, 0x01, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_binding_first_key, NULL, "binding_first_key"},
            {0x004F380Cu, {0x53, 0x51, 0x52, 0x88, 0xC7}, 5, -1,
             (const void *)ow_hook_binding_keyboard, NULL, "binding_keyboard"},
            {0x004F3BB0u, {0x52, 0xB8, 0x02, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_binding_first_pointer, NULL, "binding_first_pointer"},
            {0x004F3C7Cu, {0x53, 0x52, 0x30, 0xD2, 0x25, 0xFF, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_binding_pointer, NULL, "binding_pointer"},
            {0x0041EF00u, {0x53, 0x51, 0x52, 0xBB, 0xD4, 0xEF, 0x41, 0x00}, 8, -1,
             (const void *)ow_hook_input_tree_init, NULL, "input_tree_init"},
            {0x004D9270u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 7, -1,
             (const void *)ow_hook_input_tree_build, NULL, "input_tree_build"},
            {0x004D98D4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_message_pump, NULL, "message_pump"},
            {0x004D9978u, {0xA3, 0x00, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_pump_mode_set, NULL, "pump_mode_set"},
            {0x0050017Cu, {0x53, 0x51, 0x52, 0x56, 0x83, 0x3D, 0x1C, 0xB0, 0x3F, 0x01, 0x00}, 11, -1,
             (const void *)ow_hook_movie_close, NULL, "movie_close"},
            {0x004F97D4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sw_tiles_begin, NULL, "sw_tiles_begin"},
            {0x004F98ECu, {0x52, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF}, 6, -1,
             (const void *)ow_hook_sw_tiles_init, NULL, "sw_tiles_init"},
            {0x004F9B24u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 6, -1,
             (const void *)ow_hook_sw_view_setup, NULL, "sw_view_setup"},
            {0x004F9D30u, {0x53, 0x52, 0xA3, 0x58, 0xAF, 0x3F, 0x01}, 7, -1,
             (const void *)ow_hook_sw_view_select, NULL, "sw_view_select"},
            {0x004F9EB0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sw_tiles_pitch, NULL, "sw_tiles_pitch"},
            {0x004F9F7Cu, {0xA3, 0x14, 0x9B, 0x32, 0x01}, 5, -1,
             (const void *)ow_hook_sw_target_set, NULL, "sw_target_set"},
            {0x0042018Cu, {0x52, 0x31, 0xC0, 0x83, 0xC0, 0x04}, 6, -1,
             (const void *)ow_hook_action_flags_reset, NULL, "action_flags_reset"},
            {0x004201A4u, {0x52, 0xB8, 0x70, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_action_flags_reset_extra, NULL, "action_flags_reset_extra"},
            {0x004201C0u, {0xC7, 0x04, 0x85, 0x18, 0x74, 0x64, 0x00, 0x01, 0x00, 0x00, 0x00}, 11, -1,
             (const void *)ow_hook_action_flag_enable, NULL, "action_flag_enable"},
            {0x004201CCu, {0x53, 0x8D, 0x1C, 0x85, 0x00, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_action_flag_set, NULL, "action_flag_set"},
            {0x00420254u, {0x52, 0x31, 0xD2, 0x83, 0xF8, 0x14}, 6, -1,
             (const void *)ow_hook_action_flag_get, NULL, "action_flag_get"},
            {0x00420280u, {0xA3, 0x34, 0x7B, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_action_gate_set, NULL, "action_gate_set"},
            {0x004CDC24u, {0x52, 0x31, 0xC0, 0x83, 0xC0, 0x08}, 6, -1,
             (const void *)ow_hook_input_flush, NULL, "input_flush"},
            {0x004E72C8u, {0xB8, 0x38, 0x3B, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_display_width, NULL, "display_width"},
            {0x004E72D4u, {0xB8, 0x38, 0x3B, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_display_height, NULL, "display_height"},
            {0x004E7B10u, {0xB8, 0x38, 0x3B, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_display_flip_gdi, NULL, "display_flip_gdi"},
            {0x005001DCu, {0xA3, 0x18, 0xB0, 0x3F, 0x01}, 5, -1,
             (const void *)ow_hook_movie_scaling, NULL, "movie_scaling"},
            {0x005001E4u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x34, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_movie_place, NULL, "movie_place"},
            {0x00500340u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x3C, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_movie_open, NULL, "movie_open"},
            {0x0050050Cu, {0x53, 0x51, 0x52, 0x56, 0x81, 0xEC, 0x90, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_movie_start, NULL, "movie_start"},
            {0x005005D4u, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x90, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_movie_seek, NULL, "movie_seek"},
            {0x00500678u, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x90, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_movie_step, NULL, "movie_step"},
            {0x0050071Cu, {0x51, 0x52, 0x81, 0xEC, 0x84, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_movie_stopped, NULL, "movie_stopped"},
            {0x00500764u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x24, 0x03, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_movie_play, NULL, "movie_play"},
            {0x005009C4u, {0xA1, 0x10, 0xB0, 0x3F, 0x01}, 5, -1,
             (const void *)ow_hook_movie_playing, NULL, "movie_playing"},
            {0x005009DCu, {0x52, 0x31, 0xD2, 0x89, 0x15, 0x10, 0xB0, 0x3F, 0x01}, 9, -1,
             (const void *)ow_hook_movie_finished, NULL, "movie_finished"},
            {0x005009E8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_movie_wait, NULL, "movie_wait"},
            {0x004C5500u, {0x52, 0x8B, 0x10, 0x89, 0x15, 0xE0, 0xD2, 0xF8, 0x00}, 9, -1,
             (const void *)ow_hook_transform_basis, NULL, "transform_basis"},
            {0x004C5554u, {0xDB, 0x00, 0xDC, 0x0D, 0xB4, 0x46, 0x52, 0x00}, 8, -1,
             (const void *)ow_hook_transform_float_basis, NULL, "transform_float_basis"},
            {0x004C55E8u, {0x52, 0x8B, 0x50, 0x24, 0x89, 0x15, 0x04, 0xD3, 0xF8, 0x00}, 10, -1,
             (const void *)ow_hook_transform_offset, NULL, "transform_offset"},
            {0x004C5624u, {0xDB, 0x00, 0xDB, 0x40, 0x08}, 5, -1,
             (const void *)ow_hook_transform_float_offset, NULL, "transform_float_offset"},
            {0x004C57DCu, {0x53, 0x89, 0xC3, 0x89, 0xD0}, 5, -1,
             (const void *)ow_hook_transform_transpose, NULL, "transform_transpose"},
            {0x004CC38Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_frame_clock_update, NULL, "frame_clock_update"},
            {0x004CC5DCu, {0x53, 0x52, 0x89, 0xC3, 0x85, 0xC0}, 6, -1,
             (const void *)ow_hook_frame_rate, NULL, "frame_rate"},
            {0x004D5BD4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 6, -1,
             (const void *)ow_hook_clip_plane, NULL, "clip_plane"},
            {0x004D94B0u, {0x52, 0x89, 0xC2, 0x85, 0xC0}, 5, -1,
             (const void *)ow_hook_display_change, NULL, "display_change"},
            {0x004D99A0u, {0xB8, 0x30, 0x64, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_main_window, NULL, "main_window"},
            {0x004E1AE4u, {0x83, 0xF8, 0x02, 0x7D, 0x08}, 5, -1,
             (const void *)ow_hook_mesh_slot, NULL, "mesh_slot"},
            {0x004E74A4u, {0x52, 0x89, 0xC2, 0xB8, 0x38, 0x3B, 0x35, 0x01}, 8, -1,
             (const void *)ow_hook_display_flip_set, NULL, "display_flip_set"},
            {0x004E7B1Cu, {0x52, 0x89, 0xC2, 0xB8, 0x38, 0x3B, 0x35, 0x01}, 8, -1,
             (const void *)ow_hook_display_cursor, NULL, "display_cursor"},
            {0x004CD1D4u, {0x52, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF}, 6, -1,
             (const void *)ow_hook_sound_request_reset, NULL, "sound_request_reset"},
            {0x004D03CCu, {0xA1, 0x98, 0x55, 0x28, 0x01}, 5, -1,
             (const void *)ow_hook_sound_device_state, NULL, "sound_device_state"},
            {0x004D1BD0u, {0x80, 0x3D, 0x94, 0x55, 0x28, 0x01, 0x00}, 7, -1,
             (const void *)ow_hook_sound_channel_state, NULL, "sound_channel_state"},
            {0x004DE950u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 6, -1,
             (const void *)ow_hook_hierarchy_visible, NULL, "hierarchy_visible"},
            {0x004CDC84u, {0x53, 0x51, 0x8D, 0x0C, 0xC5, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_input_state, NULL, "input_state_4cdc84"},
            {0x004F0304u, {0x53, 0x56, 0x8B, 0x54, 0x24, 0x0C, 0x8B, 0x4C}, 8, -1,
             (const void *)ow_hook_dd_enum_modes_callback, NULL, "dd_enum_modes_callback"},
            {0x004AE6B4u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_sound_play, NULL, "sound_play"},
            {0x004AEC04u, {0x53, 0x51, 0x56, 0x89, 0x15, 0xC4, 0xC1, 0xF8}, 8, -1,
             (const void *)ow_hook_sound_event, NULL, "sound_event"},
            {0x004AEE20u, {0x53, 0x56, 0x57, 0x89, 0xD6, 0x80, 0x3D, 0x5C}, 8, -1,
             (const void *)ow_hook_force_field_tick, NULL, "force_field_tick"},
            {0x004AEDCCu, {0x53, 0x56, 0x57, 0x89, 0xD6, 0x80, 0x3D, 0x4C}, 8, -1,
             (const void *)ow_hook_nearest_track1, NULL, "nearest_track_4aedcc"},
            {0x004AECC4u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xD3, 0x80, 0x3D}, 8, -1,
             (const void *)ow_hook_nearest_track2, NULL, "nearest_track_4aecc4"},
            {0x00482940u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x8B, 0x15}, 8, -1,
             (const void *)ow_hook_player_spawn_finalize, NULL, "player_spawn_finalize"},
            {0x004B631Cu, {0x56, 0x57, 0x89, 0xD7, 0x89, 0xDE}, 6, -1,
             (const void *)ow_hook_sound_play_named, NULL, "sound_play_named"},
            {0x00487A10u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x00}, 8, -1,
             (const void *)ow_hook_voice_play, NULL, "voice_play"},
            {0x0043852Cu, {0x56, 0x57, 0x89, 0xC6, 0x89, 0xDF}, 6, -1,
             (const void *)ow_hook_lightning_bolt_spawn, NULL, "lightning_bolt_spawn"},
            {0x00498674u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x60, 0x89}, 8, -1,
             (const void *)ow_hook_spt_transrot_attrs, NULL, "spt_parse_transrot_attrs"},
            {0x004987B8u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x64, 0x89}, 8, -1,
             (const void *)ow_hook_spt_moveto_attrs, NULL, "spt_parse_moveto_attrs"},
            {0x00498290u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08, 0x89, 0x14}, 8, -1,
             (const void *)ow_hook_spt_animation_body, NULL, "spt_parse_animation_body"},
            {0x004983A0u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x54, 0x89, 0xC1}, 8, -1,
             (const void *)ow_hook_spt_object3d_attrs, NULL, "spt_parse_object3d_attrs"},
            {0x004984D4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08, 0x89, 0x54}, 8, -1,
             (const void *)ow_hook_spt_object19_body, NULL, "spt_parse_object19_body"},
            {0x00496A24u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x80, 0x04}, 8, -1,
             (const void *)ow_hook_spt_listview_attrs, NULL, "spt_parse_listview_attrs"},
            {0x00497428u, {0x51, 0x56, 0x81, 0xEC, 0x8C, 0x02, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_spt_container_attrs, NULL, "spt_parse_container_attrs"},
            {0x0049792Cu, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x68, 0x30, 0x00}, 8, -1,
             (const void *)ow_hook_spt_container_body, NULL, "spt_parse_container_body"},
            {0x004972A4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x14, 0x89, 0x54}, 8, -1,
             (const void *)ow_hook_spt_listview_body, NULL, "spt_parse_listview_body"},
            {0x00496824u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x14, 0x89, 0x54}, 8, -1,
             (const void *)ow_hook_spt_listbox_body, NULL, "spt_parse_listbox_body"},
            {0x00495498u, {0x51, 0x56, 0x57, 0x81, 0xEC, 0xCC, 0x03, 0x00}, 8, -1,
             (const void *)ow_hook_spt_scrollbar_attrs, NULL, "spt_parse_scrollbar_attrs"},
            {0x00495D1Cu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08, 0x89, 0x54}, 8, -1,
             (const void *)ow_hook_spt_scrollbar_body, NULL, "spt_parse_scrollbar_body"},
            {0x00494BDCu, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x90, 0x03}, 8, -1,
             (const void *)ow_hook_spt_textbox_attrs, NULL, "spt_parse_textbox_attrs"},
            {0x0049534Cu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08, 0x89, 0x54}, 8, -1,
             (const void *)ow_hook_spt_textbox_body, NULL, "spt_parse_textbox_body"},
            {0x00494610u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x0C, 0x10, 0x00}, 8, -1,
             (const void *)ow_hook_spt_button_body, NULL, "spt_parse_button_body"},
            {0x00494820u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x0C, 0x10, 0x00}, 8, -1,
             (const void *)ow_hook_spt_toggle_body, NULL, "spt_parse_toggle_body"},
            {0x00490B34u, {0x52, 0xC7, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}, 7, -1,
             (const void *)ow_hook_control_ctor, (void **)&ow_orig_control_ctor, "control_ctor"},
            {0x00491618u, {0x52, 0xE8, 0x16, 0xF5, 0xFF, 0xFF, 0x05, 0xF4}, 8, -1,
             (const void *)ow_hook_label_ctor, NULL, "label_ctor"},
            {0x00487AF0u, {0x53, 0x51, 0x52, 0x89, 0xC2, 0xE8, 0x3A, 0x90}, 8, -1,
             (const void *)ow_hook_scrollbar_ctor, NULL, "scrollbar_ctor"},
            {0x0048B21Cu, {0xE8, 0xCF, 0xC8, 0xFF, 0xFF, 0xC7, 0x80, 0xD8}, 8, -1,
             (const void *)ow_hook_hscrollbar_ctor, NULL, "hscrollbar_ctor"},
            {0x0048B27Cu, {0xE8, 0x6F, 0xC8, 0xFF, 0xFF, 0xC7, 0x80, 0xD8}, 8, -1,
             (const void *)ow_hook_vscrollbar_ctor, NULL, "vscrollbar_ctor"},
            {0x00492958u, {0x53, 0x52, 0x89, 0xC3, 0xE8, 0xD3, 0xE1, 0xFF}, 8, -1,
             (const void *)ow_hook_animation_ctor, NULL, "animation_ctor"},
            {0x004A3064u, {0x53, 0x51, 0x52, 0x89, 0xC3, 0xE8, 0xC6, 0xDA}, 8, -1,
             (const void *)ow_hook_textbox_ctor, NULL, "textbox_ctor"},
            {0x00449528u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC}, 8, -1,
             (const void *)ow_hook_listbox_ctor, NULL, "listbox_ctor"},
            {0x0044C488u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x89, 0xC6, 0xE8}, 8, -1,
             (const void *)ow_hook_listview_ctor, NULL, "listview_ctor"},
            {0x0048ADC8u, {0x89, 0x90, 0x24, 0x02, 0x00, 0x00, 0xC3}, 7, -1,
             (const void *)ow_hook_scrollbar_set_224, NULL, "scrollbar_set_224"},
            {0x0048ADD0u, {0x89, 0x90, 0x28, 0x02, 0x00, 0x00, 0xC3}, 7, -1,
             (const void *)ow_hook_scrollbar_set_228, NULL, "scrollbar_set_228"},
            {0x0048B1E4u, {0x89, 0x90, 0x5C, 0x01, 0x00, 0x00, 0xC3}, 7, -1,
             (const void *)ow_hook_scrollbar_set_15c, NULL, "scrollbar_set_15c"},
            {0x0048AF7Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xB8}, 8, -1,
             (const void *)ow_hook_scrollbar_layout_a, NULL, "scrollbar_layout_a"},
            {0x0048B0F8u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xB8}, 8, -1,
             (const void *)ow_hook_scrollbar_layout_b, NULL, "scrollbar_layout_b"},
            {0x0044BC40u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 8, -1,
             (const void *)ow_hook_listview_item_init, NULL, "listview_item_init"},
            {0x0048AD4Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x89, 0xC3, 0x8B}, 8, -1,
             (const void *)ow_hook_scrollbar_thumb, NULL, "scrollbar_thumb"},
            {0x0048AB40u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC2}, 8, -1,
             (const void *)ow_hook_scrollbar_finish, NULL, "scrollbar_finish"},
            {0x0048AC50u, {0x56, 0x57, 0x55, 0x89, 0xC6, 0x89, 0x90, 0x3C}, 8, -1,
             (const void *)ow_hook_scrollbar_set_rect, NULL, "scrollbar_set_rect"},
            {0x004A45E8u, {0x53, 0x51, 0x52, 0x83, 0xB8, 0x1C, 0x03, 0x00}, 8, -1,
             (const void *)ow_hook_textbox_finish, NULL, "textbox_finish"},
            {0x00490C24u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_control_dirty, (void **)&ow_orig_control_dirty, "control_dirty"},
            {0x00490C7Cu, {0x52, 0x8B, 0x50, 0x01, 0xC7, 0x80, 0xB8, 0x00}, 8, -1,
             (const void *)ow_hook_control_sync, NULL, "control_sync"},
            {0x0048A9F0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_scrollbar_dirty, (void **)&ow_orig_scrollbar_dirty, "scrollbar_dirty"},
            {0x0048AA4Cu, {0x52, 0x89, 0xC2, 0xE8, 0x28, 0x62, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_scrollbar_sync, NULL, "scrollbar_sync"},
            {0x004202A0u, {0x53, 0x52, 0x89, 0xC3, 0xE8, 0x8B, 0x08, 0x07}, 8, -1,
             (const void *)ow_hook_container_ctor, NULL, "container_ctor"},
            {0x004203C8u, {0x53, 0x51, 0x52, 0x8B, 0x50, 0x08, 0x89, 0x90}, 8, -1,
             (const void *)ow_hook_container_finish, NULL, "container_finish"},
            {0x00420400u, {0x53, 0x8B, 0x98, 0xDC, 0x00, 0x00, 0x00, 0x89}, 8, -1,
             (const void *)ow_hook_container_add, NULL, "container_add"},
            {0x00493508u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x04, 0x89, 0xC3}, 8, -1,
             (const void *)ow_hook_spt_read_token, NULL, "spt_read_token"},
            {0x004F396Bu, {0x53, 0x51, 0x52, 0x8A, 0x10}, 5, -1,
             (const void *)ow_hook_atoi, (void **)&ow_orig_atoi, "atoi"},
            {0x004CEF20u, {0x53, 0x51, 0x89, 0xC3, 0x39, 0xD0}, 6, -1,
             (const void *)ow_hook_strcmp, (void **)&ow_orig_strcmp, "strcmp"},
            {0x004CEEFBu, {0x53, 0x51, 0x88, 0xD1, 0x31, 0xDB}, 6, -1,
             (const void *)ow_hook_strrchr, (void **)&ow_orig_strrchr, "strrchr"},
            {0x005000D6u, {0x51, 0x56, 0x89, 0xC6, 0xEB, 0x0B}, 6, 4,
             (const void *)ow_hook_strncpy, (void **)&ow_orig_strncpy, "strncpy"},
            {0x004D3BE8u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x14}, 8, -1,
             (const void *)ow_hook_tpc_load, NULL, "tpc_load"},
            {0x004CE6C8u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08}, 6, -1,
             (const void *)ow_hook_file_read_into, NULL, "file_read_into"},
            {0x004EC994u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x1C}, 9, -1,
             (const void *)ow_hook_world_load_ramps, NULL, "world_load_ramps"},
            {0x0050EE30u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 6, -1,
             (const void *)ow_hook_hf_point, (void **)&ow_orig_hf_point, "heightfield_point_test"},
            {0x004CB48Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x38}, 9, -1,
             (const void *)ow_hook_cell_ray, (void **)&ow_orig_cell_ray, "heightfield_cell_ray_test"},
            {0x00415540u, {0x53, 0x31, 0xDB, 0x8A, 0x1A, 0x83, 0xFB, 0x05}, 8, -1,
             (const void *)ow_hook_skeleton_add_node, NULL, "skeleton_add_node"},
            {0x0041555Cu, {0x53, 0x52, 0x89, 0xC3, 0x8D, 0x50, 0x48, 0xC7}, 8, -1,
             (const void *)ow_hook_skeleton_clear, NULL, "skeleton_clear"},
            {0x004157A4u, {0x53, 0x89, 0xD3, 0x8D, 0x5A, 0x48, 0xC7, 0x00}, 8, -1,
             (const void *)ow_hook_actor_set_skeleton, NULL, "actor_set_skeleton"},
            {0x00415CD8u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC}, 8, -1,
             (const void *)ow_hook_motion_read_named, NULL, "motion_read_named"},
            {0x00414F30u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_motion_load, NULL, "motion_load"},
            {0x00414E88u, {0x51, 0x56, 0x57, 0x55, 0x88, 0xD1, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_motion_set_start, NULL, "motion_set_start"},
            {0x004157C8u, {0x51, 0x89, 0xC1, 0x89, 0xD8, 0x89, 0x91, 0x34}, 8, -1,
             (const void *)ow_hook_motion_start, NULL, "motion_start"},
            {0x0041580Cu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x14}, 8, -1,
             (const void *)ow_hook_motion_advance, NULL, "motion_advance"},
            {0x004159ACu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC1}, 8, -1,
             (const void *)ow_hook_motion_apply, NULL, "motion_apply"},
            {0x00415ACCu, {0x53, 0x51, 0x52, 0x89, 0xC3, 0x8B, 0x90, 0x34}, 8, -1,
             (const void *)ow_hook_motion_ended, NULL, "motion_ended"},
            {0x00415B0Cu, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC3, 0x8B, 0x90}, 8, -1,
             (const void *)ow_hook_motion_ended_or_looping, NULL, "motion_ended_or_looping"},
            {0x00415B68u, {0x52, 0x31, 0xD2, 0x89, 0x15, 0x5C, 0x32, 0x64}, 8, -1,
             (const void *)ow_hook_motion_pool_reset, NULL, "motion_pool_reset"},
            {0x00415B74u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x89, 0xE5, 0x83}, 8, -1,
             (const void *)ow_hook_motion_read_file, NULL, "motion_read_file"},
            {0x004C650Cu, {0x51, 0x56, 0x57, 0x89, 0xC6, 0x89, 0xD1}, 7, -1,
             (const void *)ow_hook_approach, (void **)&ow_orig_approach, "approach_i32"},
            {0x004C6570u, {0x56, 0x57, 0x89, 0xC7, 0x89, 0xD6}, 6, -1,
             (const void *)ow_hook_approach_diff, (void **)&ow_orig_approach_diff, "approach_diff_i32"},
            {0x004C65D9u, {0x52, 0xE8, 0xF0, 0xFF, 0xFF, 0xFF, 0x85, 0xC0}, 8, -1,
             (const void *)ow_hook_rand, NULL, "rand"},
            {0x004C65FDu, {0x52, 0x89, 0xC2, 0xE8, 0xCA, 0xFF, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_srand, NULL, "srand"},
            {0x004D5DD0u, {0x53, 0x8B, 0x1D, 0xA4, 0x1D, 0x29, 0x01}, 7, -1,
             (const void *)ow_hook_depth_quantize, (void **)&ow_orig_depth, "depth_quantize"},
            {0x004D9084u, {0x53, 0x51, 0x52, 0x83, 0xEC, 0x48}, 6, -1,
             (const void *)ow_hook_colour_lerp, (void **)&ow_orig_colour, "colour_lerp"},
            {0x004D3F64u, {0x53, 0x52, 0xE8, 0x31, 0x33, 0x01, 0x00, 0x84}, 8, -1,
             (const void *)ow_hook_textures_clear, NULL, "textures_clear"},
            {0x004D3F98u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6, 0xC1, 0xE0}, 8, -1,
             (const void *)ow_hook_texture_bind, NULL, "texture_bind"},
            {0x004750ECu, {0x51, 0x56, 0x57, 0x89, 0xC1, 0x89, 0xDE, 0x89}, 8, -1,
             (const void *)ow_hook_player_set_field, NULL, "player_set_field"},
            {0x0047AC6Cu, {0x53, 0x51, 0x8B, 0x0D, 0x20, 0x4A, 0x95, 0x00}, 8, -1,
             (const void *)ow_hook_mission_end_queue, NULL, "mission_end_queue"},
            {0x0047AC94u, {0x53, 0x51, 0x52, 0x8B, 0x15, 0x20, 0x4A, 0x95}, 8, -1,
             (const void *)ow_hook_mission_end_queue_clear, NULL, "mission_end_queue_clear"},
            {0x00414C20u, {0x52, 0x66, 0x8B, 0x50, 0x02, 0x66, 0x81, 0xFA}, 8, -1,
             (const void *)ow_hook_skeleton_bind, NULL, "skeleton_bind"},
            {0x00414D1Eu, {0x8B, 0xC0, 0x3D, 0xFA, 0x00, 0x00, 0x00, 0x72}, 8, -1,
             (const void *)ow_hook_skeleton_table_for, NULL, "skeleton_table_for"},
            {0x00414D68u, {0x53, 0x89, 0xC3, 0x81, 0xFA, 0xFA, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_skeleton_bind_b, NULL, "skeleton_bind_b"},
            {0x004C85DCu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x30}, 6, -1,
             (const void *)ow_hook_segment_sphere, NULL, "segment_sphere_test"},
            {0x004CBAFCu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_clip_grid, NULL, "clip_grid_segment"},
            {0x004C8FD0u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x40, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_raycast, NULL, "hierarchy_raycast"},
            {0x00412CC0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x30, 0x89, 0x44}, 8, -1,
             (const void *)ow_hook_unit_create, NULL, "unit_create"},
            {0x00427B88u, {0x53, 0x51, 0x52, 0x56, 0xB9, 0x60, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_blow_tower, NULL, "blow_tower"},
            {0x00427FF8u, {0x53, 0x51, 0x52, 0x56, 0x8B, 0x35, 0x9C, 0x83}, 8, -1,
             (const void *)ow_hook_destroy_all, NULL, "destroy_all_structures"},
            {0x004EC14Cu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x1C}, 8, -1,
             (const void *)ow_hook_group_at, (void **)&ow_orig_group_at, "world_group_at"},
            {0x004EBFECu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x18}, 8, -1,
             (const void *)ow_hook_ground_at, (void **)&ow_orig_ground_at, "world_ground_at"},
            {0x004CE158u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x68, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_file_open, NULL, "file_open"},
            {0x004DFCE4u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_walk_named, NULL, "hierarchy_walk_named"},
            {0x004DD470u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x50}, 7, -1,
             (const void *)ow_hook_dpc_fixup, NULL, "dpc_fixup"},
            {0x004DD9C0u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 8, -1,
             (const void *)ow_hook_mesh_relocate, NULL, "mesh_relocate_textures"},
            {0x00422170u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x10}, 8, -1,
             (const void *)ow_hook_model_setup, NULL, "model_dpc_setup"},
            {0x004DF84Cu, {0x52, 0x89, 0xC2, 0xA3, 0x18, 0xD2, 0x52, 0x00}, 8, -1,
             (const void *)ow_hook_set_shift, NULL, "render_set_shift"},
            {0x004209A0u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC3}, 8, -1,
             (const void *)ow_hook_env_setup, NULL, "environment_dpc_setup"},
            {0x00420B00u, {0x56, 0x57, 0x55, 0x89, 0xC7}, 5, -1,
             (const void *)ow_hook_env_cb, NULL, "env_walk_callback"},
            {0x004CC988u, {0x53, 0x52, 0x8B, 0x15, 0xF4, 0x1C, 0xFA, 0x00}, 8, -1,
             (const void *)ow_hook_part_alloc, NULL, "part_alloc"},
            {0x0042244Cu, {0x51, 0x56, 0x55, 0x89, 0xC6, 0x89, 0xD1, 0x8B}, 8, -1,
             (const void *)ow_hook_object_create, NULL, "object_create"},
            {0x00422754u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xC1, 0x89, 0xD0}, 8, -1,
             (const void *)ow_hook_ctf_flag_create, NULL, "ctf_flag_create"},
            {0x00422CFCu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x8B, 0x18, 0x89}, 8, -1,
             (const void *)ow_hook_cyball_create, NULL, "cyball_create"},
            {0x004CC850u, {0x51, 0x52, 0x56, 0x57, 0x89, 0xC2, 0xB9, 0x0C}, 8, -1,
             (const void *)ow_hook_part_init, NULL, "part_init"},
            {0x004CC83Cu, {0x52, 0x8B, 0x15, 0x14, 0x00, 0xF9, 0x00, 0xA3}, 8, -1,
             (const void *)ow_hook_part_link, NULL, "part_link_head"},
            {0x004CC9D0u, {0x89, 0x90, 0x60, 0x01, 0x00, 0x00, 0xC3}, 7, -1,
             (const void *)ow_hook_part_setnode, NULL, "part_set_node"},
            {0x004CCA30u, {0x53, 0x89, 0xC3, 0x31, 0xC0, 0x88, 0xD0, 0x89}, 8, -1,
             (const void *)ow_hook_part_fieldc, NULL, "part_set_field_c"},
            {0x00435970u, {0x52, 0x89, 0xC2, 0xA1, 0x32, 0xAC, 0x64, 0x00}, 8, -1,
             (const void *)ow_hook_part_register, NULL, "part_register"},
            {0x004843DCu, {0x52, 0x8B, 0x15, 0xF9, 0x38, 0xA0, 0x00, 0xC1}, 8, -1,
             (const void *)ow_hook_part_table_add, NULL, "part_table_add"},
            {0x00482810u, {0x53, 0x51, 0x55, 0x89, 0xE5, 0x81, 0xEC, 0x2C, 0x01, 0x00}, 10, -1,
             (const void *)ow_hook_mission_read, NULL, "mission_read_file"},
            {0x0048288Cu, {0xB8, 0xC0, 0x5D, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_mission_alloc, NULL, "mission_alloc_buffer"},
            {0x0048289Cu, {0xA1, 0x18, 0xF6, 0x9F, 0x00}, 5, -1,
             (const void *)ow_hook_mission_free, NULL, "mission_free_buffer"},
            {0x0048B378u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x89, 0xC3, 0xE8}, 8, -1,
             (const void *)ow_hook_mission_world, NULL, "mission_load_world"},
            {0x0048B3D8u, {0x68, 0x31, 0x32, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_path_gpc, NULL, "mission_path_gpc"},
            {0x0048B3FCu, {0x68, 0x46, 0x32, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_path_rpc, NULL, "mission_path_rpc"},
            {0x0048B420u, {0x52, 0x89, 0xC2, 0xE8, 0x50, 0xA1, 0xFC, 0xFF}, 8, -1,
             (const void *)ow_hook_path_wf, NULL, "mission_path_wf"},
            {0x0048B464u, {0x52, 0x89, 0xC2, 0xE8, 0x0C, 0xA1, 0xFC, 0xFF}, 8, -1,
             (const void *)ow_hook_path_bfg, NULL, "mission_path_bfg"},
            {0x0048B4A8u, {0x52, 0x89, 0xC2, 0xE8, 0xC8, 0xA0, 0xFC, 0xFF}, 8, -1,
             (const void *)ow_hook_path_dbfg, NULL, "mission_path_dbfg"},
            {0x0048B4ECu, {0x52, 0x89, 0xC2, 0xE8, 0x84, 0xA0, 0xFC, 0xFF}, 8, -1,
             (const void *)ow_hook_path_fbfg, NULL, "mission_path_fbfg"},
            {0x00482C30u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0xA8, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_mission_load, NULL, "mission_load"},
            {0x00483258u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xFC, 0x02}, 10, -1,
             (const void *)ow_hook_entities, NULL, "mission_load_entities"},
            {0x004829C8u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x4C}, 8, -1,
             (const void *)ow_hook_orders, NULL, "unit_orders_parse"},
            {0x0048B728u, {0x53, 0x51, 0x52, 0x56, 0x55, 0x83, 0xEC, 0x50}, 8, -1,
             (const void *)ow_hook_mission_start, NULL, "mission_start"},
            {0x00485B98u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x8A, 0x18, 0x3A}, 8, -1,
             (const void *)ow_hook_trigger_match, NULL, "trigger_match"},
            {0x00485B20u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC1, 0x8B, 0x1D}, 8, -1,
             (const void *)ow_hook_trigger_fire, NULL, "trigger_fire"},
            {0x00484F30u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x0C, 0x02}, 10, -1,
             (const void *)ow_hook_action_run, NULL, "action_run"},
            {0x004843FCu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x64}, 9, -1,
             (const void *)ow_hook_triggers_update, NULL, "triggers_update"},
            {0x004117F0u, {0x52, 0x89, 0xC2, 0xC1, 0xE0, 0x03, 0x29, 0xD0}, 8, -1,
             (const void *)ow_hook_unit_get, NULL, "unit_get"},
            {0x0041427Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x08}, 9, -1,
             (const void *)ow_hook_orders_on_trigger, NULL, "orders_on_trigger"},
            {0x00414620u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x04, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_unit_set_invulnerable, NULL, "unit_set_invulnerable"},
            {0x004146F4u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x04, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_unit_set_unarmed, NULL, "unit_set_unarmed"},
            {0x00414774u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6, 0x8B, 0x15}, 8, -1,
             (const void *)ow_hook_unit_set_wounded, NULL, "unit_set_wounded"},
            {0x004146A0u, {0x53, 0x51, 0x52, 0x89, 0xC1, 0xB4, 0x04, 0x8B}, 8, -1,
             (const void *)ow_hook_unit_join_player, NULL, "unit_join_player"},
            {0x00453490u, {0x53, 0x52, 0x8B, 0x1C, 0x85, 0x78, 0xB8, 0x71}, 8, -1,
             (const void *)ow_hook_unit_release_link, NULL, "unit_release_link"},
            {0x00413E50u, {0x51, 0x56, 0x57, 0x89, 0xDF, 0x89, 0xC3, 0xC1}, 8, -1,
             (const void *)ow_hook_unit_spawn_pos, NULL, "unit_spawn_pos"},
            {0x004143E0u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x10}, 9, -1,
             (const void *)ow_hook_unit_activate, NULL, "unit_activate"},
            {0x00414364u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6, 0x8B, 0x15}, 8, -1,
             (const void *)ow_hook_unit_kill, NULL, "unit_kill"},
            {0x00474830u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC6, 0xB9, 0x5C}, 8, -1,
             (const void *)ow_hook_unit_give_item, NULL, "unit_give_item"},
            {0x00473B9Cu, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04, 0x89}, 8, -1,
             (const void *)ow_hook_player_give_item, NULL, "player_give_item"},
            {0x0048C6A8u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x89, 0xE5, 0x81, 0xEC}, 9, -1,
             (const void *)ow_hook_units_load, NULL, "units_load"},
            {0x004E7DB4u, {0x52, 0x89, 0xC2, 0xE8, 0x68, 0x8C, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_fog_set_enabled, NULL, "fog_set_enabled"},
            {0x004E7DF0u, {0x51, 0x56, 0x57, 0x55, 0x88, 0xC1, 0xA2, 0xA8}, 8, -1,
             (const void *)ow_hook_fog_set_colour, NULL, "fog_set_colour"},
            {0x004E7EA8u, {0x83, 0xEC, 0x04, 0x8B, 0x44, 0x24, 0x08, 0xA3}, 8, -1,
             (const void *)ow_hook_fog_set_range, NULL, "fog_set_range"},
            {0x004E7F2Cu, {0x83, 0xEC, 0x08, 0xD9, 0x44, 0x24, 0x0C, 0xD8}, 8, -1,
             (const void *)ow_hook_fog_set_factors, NULL, "fog_set_factors"},
            {0x004E7E84u, {0x51, 0x8A, 0x0D, 0xA8, 0xD2, 0x52, 0x00, 0x88}, 8, -1,
             (const void *)ow_hook_fog_get_colour, NULL, "fog_get_colour"},
            {0x004E7EA0u, {0xA1, 0xAC, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_fog_get_colour_dword, NULL, "fog_get_colour_dword"},
            {0x0046D580u, {0x53, 0x52, 0x57, 0x83, 0xEC, 0x08, 0x89, 0xE0}, 8, -1,
             (const void *)ow_hook_settings_load, NULL, "settings_load"},
            {0x0046D6B8u, {0x53, 0x51, 0x52, 0x56, 0x83, 0xEC, 0x04, 0x89}, 8, -1,
             (const void *)ow_hook_settings_save, NULL, "settings_save"},
            {0x0046D7A8u, {0x53, 0x52, 0x83, 0xEC, 0x04, 0xE8, 0x22, 0x6C}, 8, -1,
             (const void *)ow_hook_detail_level_0, NULL, "detail_level_0"},
            {0x0046D844u, {0x53, 0x52, 0x83, 0xEC, 0x04, 0xE8, 0x86, 0x6B}, 8, -1,
             (const void *)ow_hook_detail_level_1, NULL, "detail_level_1"},
            {0x0046D8D8u, {0x53, 0x52, 0xE8, 0xF5, 0x6A, 0x01, 0x00, 0x89}, 8, -1,
             (const void *)ow_hook_detail_level_2, NULL, "detail_level_2"},
            {0x0046DDA8u, {0x56, 0x57, 0x89, 0xC6, 0x89, 0xCF, 0x8B, 0x0D}, 8, -1,
             (const void *)ow_hook_pickup_create, NULL, "pickup_create"},
            {0x00437420u, {0x53, 0xBB, 0x01, 0x00, 0x00, 0x00, 0xA3, 0x64}, 8, -1,
             (const void *)ow_hook_countdown_display, NULL, "countdown_display"},
            {0x00482B54u, {0x53, 0x51, 0x52, 0x30, 0xE4, 0xBA, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_mission_reset_state, NULL, "mission_reset_state"},
            {0x0047ADC0u, {0xB8, 0x34, 0x85, 0x74, 0x00}, 5, -1,
             (const void *)ow_hook_display_obj_47adc0, NULL, "display_obj_47adc0"},
            {0x0047ADC8u, {0xA1, 0xC4, 0x99, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_global_47adc8, NULL, "global_47adc8"},
            {0x00455578u, {0xB8, 0xD4, 0xBE, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_game_active, NULL, "net_game_active"},
            {0x00455584u, {0x52, 0x89, 0xC2, 0xB8, 0xD4, 0xBE, 0x71, 0x00}, 8, -1,
             (const void *)ow_hook_net_cond_455584, NULL, "net_cond_455584"},
            {0x004555A4u, {0xB8, 0xD4, 0xBE, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_cond_4555a4, NULL, "net_cond_4555a4"},
            {0x004555BCu, {0xA1, 0xA0, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_global_4555bc, NULL, "net_global_4555bc"},
            {0x004555C4u, {0xA1, 0xFC, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_field48_4555c4, NULL, "net_field48_4555c4"},
            {0x004555D0u, {0xB8, 0xD4, 0xBE, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_field8_4555d0, NULL, "net_field8_4555d0"},
            {0x004555DCu, {0x53, 0x52, 0x8B, 0x1D, 0xFC, 0xEA, 0x71, 0x00}, 8, -1,
             (const void *)ow_hook_net_find98_4555dc, NULL, "net_find98_4555dc"},
            {0x00455610u, {0x53, 0x52, 0xA1, 0xFC, 0xEA, 0x71, 0x00}, 7, -1,
             (const void *)ow_hook_net_local_player, NULL, "net_local_player"},
            {0x00455630u, {0x53, 0x52, 0x8B, 0x1D, 0xFC, 0xEA, 0x71, 0x00}, 8, -1,
             (const void *)ow_hook_net_role_455630, NULL, "net_role_455630"},
            {0x004CE804u, {0x51, 0x52, 0x83, 0xEC, 0x04, 0x50}, 6, -1,
             (const void *)ow_hook_drive_is_cdrom, NULL, "drive_is_cdrom"},
            {0x004CE83Cu, {0x53, 0x51, 0x52, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_cd_next_cdrom_drive, NULL, "cd_next_cdrom_drive"},
            {0x004F70E8u, {0x89, 0x50, 0x6C, 0x81, 0xE2, 0xFF, 0xFF, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_net_split_4f70e8, NULL, "net_split_4f70e8"},
            {0x004F7100u, {0x53, 0x51, 0x52, 0x8B, 0x50, 0x60}, 6, -1,
             (const void *)ow_hook_net_combine_4f7100, NULL, "net_combine_4f7100"},
            {0x004F714Cu, {0x51, 0x52, 0x6A, 0xFF, 0x8B, 0x90, 0x08, 0x02, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_net_lock_4f714c, NULL, "net_lock_4f714c"},
            {0x004F7164u, {0x51, 0x52, 0x8B, 0x90, 0x08, 0x02, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_net_unlock_4f7164, NULL, "net_unlock_4f7164"},
            {0x004F5B44u, {0x53, 0x51, 0x56, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_net_find_slot_4f5b44, NULL, "net_find_slot_4f5b44"},
            {0x004F5B78u, {0x53, 0x51, 0x56, 0x89, 0xC1}, 5, -1,
             (const void *)ow_hook_net_find_slot_4f5b78, NULL, "net_find_slot_4f5b78"},
            {0x004F5BA0u, {0x53, 0x51, 0x56, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_net_find98_4f5ba0, NULL, "net_find98_4f5ba0"},
            {0x004F5BD4u, {0x53, 0x51, 0x56, 0x89, 0xD1}, 5, -1,
             (const void *)ow_hook_net_find98_4f5bd4, NULL, "net_find98_4f5bd4"},
            {0x004F5C14u, {0x53, 0x51, 0x56, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_net_find18_4f5c14, NULL, "net_find18_4f5c14"},
            {0x004F5C48u, {0x53, 0x51, 0x56, 0x89, 0xD1}, 5, -1,
             (const void *)ow_hook_net_find18_4f5c48, NULL, "net_find18_4f5c48"},
            {0x004F5C88u, {0x53, 0x51, 0x56, 0x89, 0xD1}, 5, -1,
             (const void *)ow_hook_net_find0_4f5c88, NULL, "net_find0_4f5c88"},
            {0x004F5CC8u, {0x53, 0x51, 0x56, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_net_findc_4f5cc8, NULL, "net_findc_4f5cc8"},
            {0x004F5CFCu, {0x53, 0x51, 0x56, 0x89, 0xD1}, 5, -1,
             (const void *)ow_hook_net_find10_4f5cfc, NULL, "net_find10_4f5cfc"},
            {0x004F5D3Cu, {0x53, 0x51, 0x56, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_net_find10_4f5d3c, NULL, "net_find10_4f5d3c"},
            {0x004F5D70u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0x1C, 0x24}, 9, -1,
             (const void *)ow_hook_net_stride_get_4f5d70, NULL, "net_stride_get_4f5d70"},
            {0x004F5DECu, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0x1C, 0x24}, 9, -1,
             (const void *)ow_hook_net_stride_get_4f5dec, NULL, "net_stride_get_4f5dec"},
            {0x004F5E5Cu, {0x53, 0x51, 0x56, 0x57, 0xBF, 0xFF, 0xFF, 0xFF, 0xFF}, 9, -1,
             (const void *)ow_hook_net_find8_4f5e5c, NULL, "net_find8_4f5e5c"},
            {0x004F5E9Cu, {0x53, 0x51, 0x56, 0x57, 0xBF, 0xFF, 0xFF, 0xFF, 0xFF}, 9, -1,
             (const void *)ow_hook_net_find8_4f5e9c, NULL, "net_find8_4f5e9c"},
            {0x004F5ED0u, {0x51, 0x56, 0x57, 0x89, 0xDF, 0x89, 0xC6}, 7, -1,
             (const void *)ow_hook_net_set8_4f5ed0, NULL, "net_set8_4f5ed0"},
            {0x004F5F00u, {0x51, 0x56, 0x57, 0x89, 0xDF, 0x89, 0xC6}, 7, -1,
             (const void *)ow_hook_net_setc_4f5f00, NULL, "net_setc_4f5f00"},
            {0x004F5F30u, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0xDF}, 7, -1,
             (const void *)ow_hook_net_set10_4f5f30, NULL, "net_set10_4f5f30"},
            {0x004F5F8Cu, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0xDF}, 7, -1,
             (const void *)ow_hook_net_set10_4f5f8c, NULL, "net_set10_4f5f8c"},
            {0x004F5FDCu, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0xDF}, 7, -1,
             (const void *)ow_hook_net_mod10_4f5fdc, NULL, "net_mod10_4f5fdc"},
            {0x004F6040u, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0xDF}, 7, -1,
             (const void *)ow_hook_net_mod10_4f6040, NULL, "net_mod10_4f6040"},
            {0x004F6098u, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0x1C, 0x24}, 8, -1,
             (const void *)ow_hook_net_stride_set_4f6098, NULL, "net_stride_set_4f6098"},
            {0x004F610Cu, {0x56, 0x57, 0x83, 0xEC, 0x04, 0x89, 0x1C, 0x24}, 8, -1,
             (const void *)ow_hook_net_stride_set_4f610c, NULL, "net_stride_set_4f610c"},
            {0x0047ADD0u, {0x85, 0xC0, 0x74, 0x07, 0xB8, 0x44, 0x05, 0x75, 0x00}, 9, -1,
             (const void *)ow_hook_display_select_set_47add0, NULL, "display_select_set_47add0"},
            {0x0047ADE8u, {0x81, 0x3D, 0xC4, 0x99, 0x52, 0x00, 0x34, 0x85, 0x74, 0x00}, 10, -1,
             (const void *)ow_hook_display_select_test_47ade8, NULL, "display_select_test_47ade8"},
            {0x0047ADFCu, {0x81, 0x3D, 0xC4, 0x99, 0x52, 0x00, 0x34, 0x85, 0x74, 0x00}, 10, -1,
             (const void *)ow_hook_display_select_test_ne_47adfc, NULL, "display_select_test_ne_47adfc"},
            {0x0047AE10u, {0xB8, 0x80, 0x85, 0x76, 0x00}, 5, -1,
             (const void *)ow_hook_obj_47ae10, NULL, "obj_47ae10"},
            {0x0047AE18u, {0xB8, 0x00, 0x0A, 0x95, 0x00}, 5, -1,
             (const void *)ow_hook_obj_47ae18, NULL, "obj_47ae18"},
            {0x00482590u, {0x52, 0x56, 0x57, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_savegame_name_482590, NULL, "savegame_name_482590"},
            {0x004555F0u, {0xB8, 0xD4, 0xBE, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_local_id_4555f0, NULL, "net_send_4555f0"},
            {0x004F6184u, {0x51, 0x52, 0x05, 0xE8, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_net_set_e8_4f6184, NULL, "net_set_e8_4f6184"},
            {0x004F6198u, {0x05, 0xE8, 0x00, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_net_e8_4f6198, NULL, "net_e8_4f6198"},
            {0x004F61A0u, {0x51, 0x52, 0x83, 0xC0, 0x68, 0x50}, 6, -1,
             (const void *)ow_hook_net_set_68_4f61a0, NULL, "net_set_68_4f61a0"},
            {0x00455260u, {0x52, 0xB8, 0x64, 0x7E, 0x52, 0x00}, 6, -1,
             (const void *)ow_hook_net_start, NULL, "net_start"},
            {0x00455288u, {0x52, 0x83, 0x3D, 0x54, 0xEC, 0x71, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_net_notify_455288, NULL, "net_notify_455288"},
            {0x004552A4u, {0xA3, 0x54, 0xEC, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_set_slot_4552a4, NULL, "net_set_slot_4552a4"},
            {0x00455C84u, {0x51, 0x56, 0x89, 0xC6, 0x89, 0xD1}, 6, -1,
             (const void *)ow_hook_net_close_455c84, NULL, "net_close_455c84"},
            {0x004CE038u, {0x89, 0x15, 0x74, 0x34, 0xFA, 0x00}, 6, -1,
             (const void *)ow_hook_file_set_buffer, NULL, "file_set_buffer"},
            {0x004D2EE4u, {0x80, 0x3D, 0x94, 0x55, 0x28, 0x01, 0x00}, 7, -1,
             (const void *)ow_hook_snd_exists_4d2ee4, NULL, "snd_exists_4d2ee4"},
            {0x004D9980u, {0x52, 0x83, 0x3D, 0xEC, 0x20, 0x2B, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_insert_disc_4d9980, NULL, "insert_disc_4d9980"},
            {0x004E7020u, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x04}, 8, -1,
             (const void *)ow_hook_nuke_create_4e7020, NULL, "nuke_create_4e7020"},
            {0x004E70A0u, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x04}, 8, -1,
             (const void *)ow_hook_nuke_create_4e70a0, NULL, "nuke_create_4e70a0"},
            {0x004E7138u, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x04}, 8, -1,
             (const void *)ow_hook_nuke_create_4e7138, NULL, "nuke_create_4e7138"},
            {0x004CC318u, {0x53, 0x51, 0x52, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x10}, 9, -1,
             (const void *)ow_hook_time_now_us, NULL, "time_now_us"},
            {0x004F0D8Cu, {0x53, 0x51, 0x89, 0xC3, 0x3B, 0x15, 0x34, 0x5B}, 8, -1,
             (const void *)ow_hook_d3d_set_texture_filter, NULL, "d3d_set_texture_filter"},
            {0x004F09ACu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x89, 0xC3, 0x8B}, 8, -1,
             (const void *)ow_hook_d3d_release_device, NULL, "d3d_release_device"},
            {0x004F024Cu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x89, 0xC5, 0x89}, 8, -1,
             (const void *)ow_hook_ddraw_get_caps, NULL, "ddraw_get_caps"},
            {0x004EEFC0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x6C, 0x89, 0xC7}, 8, -1,
             (const void *)ow_hook_ddraw_create_surface, NULL, "ddraw_create_surface"},
            {0x004EF050u, {0x53, 0x51, 0x89, 0xD3, 0x83, 0x78, 0x08, 0x00}, 8, -1,
             (const void *)ow_hook_ddraw_release_surface_4ef050, NULL, "ddraw_release_surface_4ef050"},
            {0x004EF354u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC3}, 8, -1,
             (const void *)ow_hook_surface_attach_clipper, NULL, "surface_attach_clipper"},
            {0x004EF3D4u, {0x53, 0x51, 0x52, 0x56, 0x83, 0xEC, 0x04, 0x89}, 8, -1,
             (const void *)ow_hook_surface_detach_clipper_4ef3d4, NULL, "surface_detach_clipper_4ef3d4"},
            {0x004F08DCu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x83, 0xEC, 0x2C}, 8, -1,
             (const void *)ow_hook_d3d_create_device, NULL, "d3d_create_device"},
            {0x004EED54u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_display_set_mode, NULL, "display_set_mode"},
            {0x004EF08Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xE5}, 8, -1,
             (const void *)ow_hook_display_create_flip_chain, NULL, "display_create_flip_chain"},
            {0x004EF420u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC3}, 8, -1,
             (const void *)ow_hook_display_set_fullscreen, NULL, "display_set_fullscreen"},
            {0x004EF210u, {0x53, 0x51, 0x52, 0x56, 0x55, 0x89, 0xC3, 0x6A}, 8, -1,
             (const void *)ow_hook_display_set_windowed_4ef210, NULL, "display_set_windowed_4ef210"},
            {0x004EF2B8u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6, 0x8B, 0x15}, 8, -1,
             (const void *)ow_hook_display_surface_pair_4ef2b8, NULL, "display_surface_pair_4ef2b8"},
            {0x004EF1F0u, {0x53, 0x51, 0x8B, 0x98, 0x90, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_display_set_cursor_4ef1f0, NULL, "display_set_cursor_4ef1f0"},
            {0x004F1098u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x83, 0xEC, 0x58}, 8, -1,
             (const void *)ow_hook_d3d_viewport_setup, NULL, "d3d_viewport_setup"},
            {0x004F11A0u, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x5C}, 8, -1,
             (const void *)ow_hook_d3d_set_background_colour_4f11a0, NULL, "d3d_set_background_colour_4f11a0"},
            {0x004F05B8u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC}, 8, -1,
             (const void *)ow_hook_d3d_query, NULL, "d3d_query"},
            {0x004F06ACu, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC3, 0x83, 0x78}, 8, -1,
             (const void *)ow_hook_d3d_release_all_4f06ac, NULL, "d3d_release_all_4f06ac"},
            {0x004F06ECu, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC7, 0x89, 0xD6}, 8, -1,
             (const void *)ow_hook_d3d_get_device_caps_4f06ec, NULL, "d3d_get_device_caps_4f06ec"},
            {0x004DA91Cu, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x84, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_net_session_update, NULL, "net_session_update"},
            {0x004F7088u, {0x51, 0x52, 0x05, 0xF4, 0x00, 0x00, 0x00, 0x50}, 8, -1,
             (const void *)ow_hook_net_set_str_f4_4f7088, NULL, "net_set_str_f4_4f7088"},
            {0x004F709Cu, {0x05, 0xF4, 0x00, 0x00, 0x00, 0xC3}, 6, -1,
             (const void *)ow_hook_net_str_f4_4f709c, NULL, "net_str_f4_4f709c"},
            {0x004F70A4u, {0x51, 0x52, 0x05, 0x74, 0x01, 0x00, 0x00, 0x50}, 8, -1,
             (const void *)ow_hook_net_set_str_174_4f70a4, NULL, "net_set_str_174_4f70a4"},
            {0x004F70B8u, {0x05, 0x74, 0x01, 0x00, 0x00, 0xC3}, 6, -1,
             (const void *)ow_hook_net_str_174_4f70b8, NULL, "net_str_174_4f70b8"},
            {0x004DAA60u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xC5}, 8, -1,
             (const void *)ow_hook_net_host, NULL, "net_host"},
            {0x004DAF7Cu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x08}, 8, -1,
             (const void *)ow_hook_net_join, NULL, "net_join"},
            {0x004DACECu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C, 0x89, 0xC5}, 8, -1,
             (const void *)ow_hook_net_host_4dacec, NULL, "net_host_4dacec"},
            {0x004D9CB0u, {0x53, 0x51, 0x89, 0xC3, 0xC7, 0x80, 0xC0, 0x2B}, 8, -1,
             (const void *)ow_hook_net_init, NULL, "net_init"},
            {0x004D9E08u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x89, 0xC3, 0x8B}, 8, -1,
             (const void *)ow_hook_net_shutdown_4d9e08, NULL, "net_shutdown_4d9e08"},
            {0x004D9F08u, {0x51, 0x52, 0x05, 0x40, 0x2B, 0x00, 0x00, 0x50}, 8, -1,
             (const void *)ow_hook_net_set_name_4d9f08, NULL, "net_set_name_4d9f08"},
            {0x004D9F1Cu, {0x05, 0x40, 0x2B, 0x00, 0x00, 0xC3}, 6, -1,
             (const void *)ow_hook_net_name_4d9f1c, NULL, "net_name_4d9f1c"},
            {0x004C65CFu, {0xFF, 0x15, 0xAC, 0xDB, 0x52, 0x00, 0x83, 0xC0, 0x0C}, 9, -1,
             (const void *)ow_hook_rand_seed_ptr, NULL, "rand_seed_ptr"},
            {0x00431EC8u, {0x51, 0x56, 0x83, 0xEC, 0x04, 0x89, 0xC1, 0x89}, 8, -1,
             (const void *)ow_hook_particle_spawn, NULL, "particle_spawn"},
            {0x00486F60u, {0x53, 0x51, 0x52, 0x57, 0x83, 0xEC, 0x44, 0xB2}, 8, -1,
             (const void *)ow_hook_comet_spawn, NULL, "comet_spawn"},
            {0x00471C5Cu, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x24}, 8, -1,
             (const void *)ow_hook_player_take_hit, NULL, "player_take_hit"},
            {0x004F581Cu, {0x53, 0x52, 0x89, 0xC3, 0x8D, 0x50, 0x20, 0x83}, 8, -1,
             (const void *)ow_hook_net_player_reset_4f581c, NULL, "net_player_reset_4f581c"},
            {0x004F5844u, {0x53, 0x51, 0x52, 0x89, 0xC1, 0xBB, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_net_player_claim_4f5844, NULL, "net_player_claim_4f5844"},
            {0x004F587Cu, {0x53, 0x52, 0x8B, 0x50, 0x04, 0x83, 0xFA, 0x01}, 8, -1,
             (const void *)ow_hook_net_player_bump_4f587c, NULL, "net_player_bump_4f587c"},
            {0x004F7074u, {0x51, 0x52, 0x83, 0xC0, 0x74, 0x50, 0x2E, 0xFF}, 8, -1,
             (const void *)ow_hook_net_set_str_74_4f7074, NULL, "net_set_str_74_4f7074"},
            {0x0048CFB0u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC}, 8, -1,
             (const void *)ow_hook_mission_load_assets, NULL, "mission_load_assets"},
            {0x00455704u, {0x53, 0x51, 0x52, 0x31, 0xDB, 0x85, 0xC0, 0x7C}, 8, -1,
             (const void *)ow_hook_net_player_present_455704, NULL, "net_player_present_455704"},
            {0x004556F8u, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_mode, NULL, "net_mode"},
            {0x00455730u, {0x53, 0x51, 0x52, 0x31, 0xDB}, 5, -1,
             (const void *)ow_hook_net_slot_status, NULL, "net_slot_status"},
            {0x0045576Cu, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_byte0, NULL, "net_rule_byte0"},
            {0x0045577Cu, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_minutes, NULL, "net_rule_minutes"},
            {0x00455790u, {0x52, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 6, -1,
             (const void *)ow_hook_net_rule_score, NULL, "net_rule_score"},
            {0x004557B0u, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_bit27, NULL, "net_rule_bit27"},
            {0x004557C4u, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_bit28, NULL, "net_rule_bit28"},
            {0x004557D8u, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_bit29, NULL, "net_rule_bit29"},
            {0x004557ECu, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_bit30, NULL, "net_rule_bit30"},
            {0x004557FCu, {0xA1, 0xA8, 0xEA, 0x71, 0x00}, 5, -1,
             (const void *)ow_hook_net_rule_bit31, NULL, "net_rule_bit31"},
            {0x0045580Cu, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_byte0, NULL, "net_write_byte0"},
            {0x00455838u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_minutes, NULL, "net_write_minutes"},
            {0x00455864u, {0x53, 0x51, 0x52, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_net_write_score, NULL, "net_write_score"},
            {0x004558A4u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_bit27, NULL, "net_write_bit27"},
            {0x004558D4u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_bit28, NULL, "net_write_bit28"},
            {0x00455904u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_bit29, NULL, "net_write_bit29"},
            {0x00455934u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_bit30, NULL, "net_write_bit30"},
            {0x00455964u, {0x53, 0x52, 0x89, 0xC2, 0xA1, 0xA8, 0xEA, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_net_write_bit31, NULL, "net_write_bit31"},
            {0x00500AE9u, {0x51, 0x56, 0x89, 0xC1, 0x89, 0xDE, 0x85, 0xF6}, 8, -1,
             (const void *)ow_hook_strnicmp, NULL, "strnicmp"},
            {0x004D2F20u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C, 0x89}, 8, -1,
             (const void *)ow_hook_snd_load_4d2f20, NULL, "snd_load_4d2f20"},
            {0x004D31D4u, {0x53, 0x51, 0x56, 0x55, 0x81, 0xEC, 0x00, 0x01}, 8, -1,
             (const void *)ow_hook_snd_free_4d31d4, NULL, "snd_free_4d31d4"},
            {0x004D32ACu, {0x53, 0x51, 0x52, 0x80, 0x3D, 0x94, 0x55, 0x28}, 8, -1,
             (const void *)ow_hook_snd_channel_done_4d32ac, NULL, "snd_channel_done_4d32ac"},
            {0x004D2FF8u, {0x53, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x08, 0x02}, 8, -1,
             (const void *)ow_hook_snd_free_callback_4d2ff8, NULL, "snd_free_callback_4d2ff8"},
            {0x004D32E0u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x24}, 8, -1,
             (const void *)ow_hook_snd_play_4d32e0, NULL, "snd_play_4d32e0"},
            {0x004D34F0u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x81, 0xEC, 0x00}, 8, -1,
             (const void *)ow_hook_snd_stop_4d34f0, NULL, "snd_stop_4d34f0"},
            {0x004C51C4u, {0x52, 0x85, 0xC0, 0x7D, 0x12, 0xF7, 0xD8, 0xBA}, 8, -1,
             (const void *)ow_hook_sin_4c51c4, NULL, "sin_4c51c4"},
            {0x004385C4u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 8, -1,
             (const void *)ow_hook_lightning_sweep, NULL, "lightning_sweep"},
            {0x00472714u, {0xB8, 0x5C, 0x36, 0x72, 0x00, 0xC3}, 6, -1,
             (const void *)ow_hook_player_records_base_472714, NULL, "player_records_base_472714"},
            {0x00435668u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x83, 0xEC}, 8, -1,
             (const void *)ow_hook_mission_post_ramps_setup_435668, NULL, "mission_post_ramps_setup"},
            {0x004EE4ACu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x20}, 8, -1,
             (const void *)ow_hook_ddraw_init, NULL, "ddraw_init"},
            {0x004F2BF4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x20, 0x89, 0xC6}, 8, -1,
             (const void *)ow_hook_surface_present_4f2bf4, NULL, "surface_present_4f2bf4"},
            {0x004F2DE8u, {0x51, 0x52, 0x6A, 0x00, 0x68, 0xFC, 0x2D, 0x4F}, 8, -1,
             (const void *)ow_hook_dd_enumerate_probe_4f2de8, NULL, "dd_enumerate_probe_4f2de8"},
            {0x004F2DFCu, {0x53, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x24, 0x02}, 8, -1,
             (const void *)ow_hook_dd_enum_probe_callback_4f2dfc, NULL, "dd_enum_probe_callback_4f2dfc"},
            {0x0048D3A8u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xE5}, 8, -1,
             (const void *)ow_hook_dpc_tpc_load_named, NULL, "dpc_tpc_load_named"},
            {0x004D9F24u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0xE0, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_net_build_address, NULL, "net_build_address"},
            {0x00507C34u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x54, 0x06, 0x00}, 8, -1,
             (const void *)ow_hook_texture_upload_507c34, NULL, "texture_upload_507c34"},
            {0x004CC834u, {0xA1, 0x18, 0x00, 0xF9, 0x00}, 5, -1,
             (const void *)ow_hook_current_node, NULL, "current_node"},
            {0x004D5E70u, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x9C, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_polygon_gradients, NULL, "polygon_gradients"},
            {0x004D638Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_packet_software, NULL, "packet_software"},
            {0x004D7270u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_project_corner, NULL, "project_corner"},
            {0x004D7950u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_packet_d3d, NULL, "packet_d3d"},
            {0x004E8000u, {0x53, 0x52, 0x89, 0xC2, 0xC1, 0xEA, 0x03}, 7, -1,
             (const void *)ow_hook_rgb_to_pixel16, NULL, "rgb_to_pixel16"},
            {0x004D6E10u, {0x53, 0x51, 0x52, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_sprite_point, NULL, "sprite_point"},
            {0x004D6F40u, {0x53, 0x51, 0x55, 0x89, 0xE5}, 5, -1,
             (const void *)ow_hook_sprite_segment, NULL, "sprite_segment"},
            {0x004D7504u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_uv_pair, NULL, "uv_pair"},
            {0x004D77ACu, {0x53, 0x51, 0x52, 0x56, 0x55}, 5, -1,
             (const void *)ow_hook_uv_waves, NULL, "uv_waves"},
            {0x004CCC00u, {0x53, 0x52, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF}, 7, -1,
             (const void *)ow_hook_sound_queue_init, NULL, "sound_queue_init"},
            {0x004CCC7Cu, {0x53, 0xBB, 0xFF, 0xFF, 0xFF, 0xFF}, 6, -1,
             (const void *)ow_hook_sound_first_empty, NULL, "sound_first_empty"},
            {0x004CCCACu, {0x53, 0x52, 0x89, 0xC3, 0x31, 0xC0}, 6, -1,
             (const void *)ow_hook_sound_count_id, NULL, "sound_count_id"},
            {0x004CCCD8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_update, NULL, "sound_update"},
            {0x004CCDE0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_submit, NULL, "sound_submit"},
            {0x004CD044u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_stop_request, NULL, "sound_stop_request"},
            {0x004CD1B8u, {0x52, 0x83, 0xF8, 0x14, 0x7D, 0x13}, 6, -1,
             (const void *)ow_hook_sound_clear_slot, NULL, "sound_clear_slot"},
            {0x004CD22Cu, {0x53, 0x51, 0x52, 0x56, 0xA1, 0x8C, 0x63, 0x35, 0x01}, 9, -1,
             (const void *)ow_hook_sound_sweep, NULL, "sound_sweep"},
            {0x004CD280u, {0x53, 0x52, 0xA1, 0x8C, 0x63, 0x35, 0x01}, 7, -1,
             (const void *)ow_hook_sound_flush_slots, NULL, "sound_flush_slots"},
            {0x004D1DD4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_refresh, NULL, "sound_refresh"},
            {0x00452100u, {0x53, 0x52, 0x8B, 0x1C, 0x85, 0x74, 0xB8, 0x71, 0x00}, 9, -1,
             (const void *)ow_hook_dispatch_object, NULL, "dispatch_object"},
            {0x00474640u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_dispatch_player, NULL, "dispatch_player"},
            {0x0049E128u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_dispatch_actor, NULL, "dispatch_actor"},
            {0x004CCAA8u, {0x53, 0x51, 0x52, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_view_transform, NULL, "view_transform"},
            {0x004CCB00u, {0x83, 0x3D, 0xF8, 0x1C, 0xFA, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_dispatch_node, NULL, "dispatch_node"},
            {0x004CCB20u, {0x53, 0x51, 0x52, 0x56, 0xBE, 0x0A, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_selector_reset, NULL, "selector_reset"},
            {0x004CCB58u, {0x52, 0x89, 0xC2, 0xC1, 0xE0, 0x04}, 6, -1,
             (const void *)ow_hook_selector_parent, NULL, "selector_parent"},
            {0x004CCB6Cu, {0x53, 0x89, 0xD3, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_selector_bind, NULL, "selector_bind"},
            {0x004CCB88u, {0x51, 0x89, 0xC1, 0xC1, 0xE0, 0x04}, 6, -1,
             (const void *)ow_hook_selector_attach, NULL, "selector_attach"},
            {0x004CCBA8u, {0x53, 0x89, 0xD3, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_selector_child, NULL, "selector_child"},
            {0x004CCBC4u, {0x51, 0x89, 0xC1, 0xC1, 0xE0, 0x04}, 6, -1,
             (const void *)ow_hook_selector_set, NULL, "selector_set"},
            {0x004E1D00u, {0x52, 0x83, 0xF8, 0x02, 0x7D, 0x11}, 6, -1,
             (const void *)ow_hook_view_offset, NULL, "view_offset"},
            {0x004E1D20u, {0x52, 0x83, 0xF8, 0x02, 0x7D, 0x11}, 6, -1,
             (const void *)ow_hook_view_basis, NULL, "view_basis"},
            {0x004169B8u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_track_step, NULL, "track_step"},
            {0x00416BBCu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_track_update, NULL, "track_update"},
            {0x00432704u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_dispatch_object_frame, NULL, "dispatch_object_frame"},
            {0x00448730u, {0x8B, 0x80, 0x88, 0x01, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_dispatch_object_track, NULL, "dispatch_object_track"},
            {0x00453540u, {0x89, 0x50, 0x40, 0xB8, 0x01, 0x00, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_object_frame_flag, NULL, "object_frame_flag"},
            {0x00433F1Cu, {0xA1, 0xD8, 0xB1, 0x64, 0x00}, 5, -1,
             (const void *)ow_hook_mission_overlay_enabled, NULL, "mission_overlay_enabled"},
            {0x0044A870u, {0x89, 0x90, 0x04, 0x01, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_overlay_set_104, NULL, "overlay_set_104"},
            {0x0046CFECu, {0xA1, 0xF8, 0x07, 0x72, 0x00}, 5, -1,
             (const void *)ow_hook_mission_menu_active, NULL, "mission_menu_active"},
            {0x0046E008u, {0xC6, 0x05, 0xD2, 0x10, 0x72, 0x00, 0x01}, 7, -1,
             (const void *)ow_hook_player_setup_enable, NULL, "player_setup_enable"},
            {0x0046E010u, {0x30, 0xE4, 0x88, 0x25, 0xD2, 0x10, 0x72, 0x00}, 8, -1,
             (const void *)ow_hook_player_setup_disable, NULL, "player_setup_disable"},
            {0x0046E4C0u, {0x69, 0xC0, 0xE4, 0x48, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_player_body, NULL, "player_body"},
            {0x00484E8Cu, {0xC6, 0x05, 0xA4, 0x31, 0xA0, 0x00, 0x01}, 7, -1,
             (const void *)ow_hook_triggers_pause, NULL, "triggers_pause"},
            {0x00484E94u, {0x30, 0xE4, 0x88, 0x25, 0xA4, 0x31, 0xA0, 0x00}, 8, -1,
             (const void *)ow_hook_triggers_resume, NULL, "triggers_resume"},
            {0x004CC55Cu, {0xA1, 0xF0, 0xFF, 0xF8, 0x00}, 5, -1,
             (const void *)ow_hook_frame_count_get, NULL, "frame_count_get"},
            {0x004DB2D8u, {0x53, 0x89, 0xD3, 0x8B, 0x90, 0x78, 0x29, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_session_exchange, NULL, "session_exchange"},
            {0x004DF30Cu, {0xA1, 0x48, 0x6A, 0x2D, 0x01}, 5, -1,
             (const void *)ow_hook_render_latch_frame, NULL, "render_latch_frame"},
            {0x004DF840u, {0xA3, 0x10, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_render_set_range_pair, NULL, "render_set_range_pair"},
            {0x004DF88Cu, {0xC7, 0x05, 0x54, 0x6A, 0x2D, 0x01, 0x01, 0x00, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_render_force_visible_enable, NULL, "render_force_visible_enable"},
            {0x004DF9B4u, {0x52, 0x31, 0xD2, 0x89, 0x15, 0x40, 0x6C, 0x2D, 0x01}, 9, -1,
             (const void *)ow_hook_render_switch_updates_disable, NULL, "render_switch_updates_disable"},
            {0x004DF9C0u, {0xC7, 0x05, 0x40, 0x6C, 0x2D, 0x01, 0x01, 0x00, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_render_switch_updates_enable, NULL, "render_switch_updates_enable"},
            {0x004E07F8u, {0x53, 0x51, 0x83, 0xEC, 0x0C}, 5, -1,
             (const void *)ow_hook_view_rect, NULL, "view_rect"},
            {0x004E1C5Cu, {0x53, 0x52, 0xA0, 0x60, 0x6D, 0x2D, 0x01}, 7, -1,
             (const void *)ow_hook_fog_rgb, NULL, "fog_rgb"},
            {0x004E751Cu, {0x52, 0x83, 0xEC, 0x10, 0x89, 0xE2}, 6, -1,
             (const void *)ow_hook_display_fill_view, NULL, "display_fill_view"},
            {0x004EB5DCu, {0xA3, 0xB8, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_render_shift_a, NULL, "render_shift_a"},
            {0x004EF5CCu, {0x53, 0x51, 0x56, 0x57, 0x83, 0xEC, 0x64}, 7, -1,
             (const void *)ow_hook_display_fill_rect, NULL, "display_fill_rect"},
            {0x004F3858u, {0xA0, 0xC4, 0x5D, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_input_pause_key, NULL, "input_pause_key"},
            {0x00505608u, {0xA3, 0xF4, 0xDB, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_render_shift_b, NULL, "render_shift_b"},
            {0x0050EDBCu, {0xA3, 0xBC, 0xDF, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_render_shift_c, NULL, "render_shift_c"},
            {0x004415A0u, {0x66, 0x89, 0x90, 0xBC, 0x24, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_hud_set_triple, NULL, "hud_set_triple"},
            {0x00442024u, {0xC7, 0x40, 0x14, 0x00, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_hud_clear_field, NULL, "hud_clear_field"},
            {0x00471B9Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_local_hud_refresh, NULL, "local_hud_refresh"},
            {0x00472594u, {0x53, 0x52, 0xBA, 0x5C, 0x36, 0x72, 0x00}, 7, -1,
             (const void *)ow_hook_hud_prepare, NULL, "hud_prepare"},
            {0x004725CCu, {0x53, 0x52, 0xBA, 0x5C, 0x36, 0x72, 0x00}, 7, -1,
             (const void *)ow_hook_hud_finish, NULL, "hud_finish"},
            {0x00472600u, {0x53, 0x52, 0xBA, 0x5C, 0x36, 0x72, 0x00}, 7, -1,
             (const void *)ow_hook_hud_clear, NULL, "hud_clear"},
            {0x004726A0u, {0x53, 0x52, 0xBA, 0x5C, 0x36, 0x72, 0x00}, 7, -1,
             (const void *)ow_hook_hud_draw, NULL, "hud_draw"},
            {0x004ADDCCu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_view_packets, NULL, "hud_view_packets"},
            {0x004ADFECu, {0xE9, 0xAB, 0x3B, 0xFC, 0xFF}, 5, -1,
             (const void *)ow_hook_hud_update, NULL, "hud_update"},
            {0x004AE960u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_frame, NULL, "sound_frame"},
            {0x004AEB88u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_frame_38, NULL, "sound_frame_38"},
            {0x004AF038u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_frame_positions, NULL, "sound_frame_positions"},
            {0x004CC630u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x48}, 7, -1,
             (const void *)ow_hook_render_part_transform, NULL, "render_part_transform"},
            {0x004CC7A8u, {0x53, 0x51, 0x56, 0x57, 0x83, 0xEC, 0x0C}, 7, -1,
             (const void *)ow_hook_render_part_visible, NULL, "render_part_visible"},
            {0x004CC82Cu, {0xA1, 0x14, 0x00, 0xF9, 0x00}, 5, -1,
             (const void *)ow_hook_render_part_head, NULL, "render_part_head"},
            {0x004D48A8u, {0xE9, 0x17, 0x05, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_render_scale_entry, NULL, "render_scale_entry"},
            {0x004D4DC4u, {0x51, 0x83, 0xEC, 0x04, 0xA3, 0xE8, 0xD1, 0x52, 0x00}, 9, -1,
             (const void *)ow_hook_render_scale, NULL, "render_scale"},
            {0x004D4E00u, {0x83, 0xEC, 0x04, 0xD9, 0x05, 0xD8, 0xD1, 0x52, 0x00}, 9, -1,
             (const void *)ow_hook_render_clip_integer, NULL, "render_clip_integer"},
            {0x004D4E18u, {0x53, 0x83, 0xEC, 0x04, 0x89, 0xC3}, 6, -1,
             (const void *)ow_hook_sprite_bounds, NULL, "sprite_bounds"},
            {0x004D4E58u, {0x56, 0x57, 0x83, 0xEC, 0x04}, 5, -1,
             (const void *)ow_hook_mesh_bounds, NULL, "mesh_bounds"},
            {0x004D7E70u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_sprite_submit, NULL, "sprite_submit"},
            {0x004DCFACu, {0x52, 0x8B, 0x15, 0x04, 0xD2, 0x52, 0x00}, 7, -1,
             (const void *)ow_hook_render_option, NULL, "render_option"},
            {0x004DF338u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_render_collect, NULL, "render_collect"},
            {0x004E0704u, {0x52, 0x8B, 0x15, 0xE0, 0x6C, 0x2D, 0x01}, 7, -1,
             (const void *)ow_hook_view_words, NULL, "view_words"},
            {0x004E1444u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_view_setup, NULL, "view_setup"},
            {0x004E409Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_part_effects, NULL, "part_effects"},
            {0x004E6E88u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_prepare_lights, NULL, "prepare_lights"},
            {0x004EFA68u, {0x51, 0x85, 0xDB, 0x75, 0x03}, 5, -1,
             (const void *)ow_hook_surface_get_dc, NULL, "surface_get_dc"},
            {0x004EFA7Cu, {0x51, 0x85, 0xDB, 0x75, 0x03}, 5, -1,
             (const void *)ow_hook_surface_release_dc, NULL, "surface_release_dc"},
            {0x004FB868u, {0x51, 0x89, 0xD1, 0x89, 0xDA}, 5, -1,
             (const void *)ow_hook_edge_ratio, NULL, "edge_ratio"},
            {0x004FB8B4u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_edge_prepare, NULL, "edge_prepare"},
            {0x004FBDE4u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_solid_queue, NULL, "solid_queue"},
            {0x00510A10u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_solid_fill_mmx, NULL, "solid_fill_mmx"},
            {0x00510B90u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_solid_fill_scalar, NULL, "solid_fill_scalar"},
            {0x004FBF38u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_textured_queue, NULL, "textured_queue"},
            {0x004FDF0Cu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x1C}, 6, -1,
             (const void *)ow_hook_sw_line, NULL, "sw_line"},
            {0x004FE084u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x18}, 6, -1,
             (const void *)ow_hook_sw_line_alt, NULL, "sw_line_alt"},
            {0x004FC22Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_perspective_lit, NULL, "sw_perspective_lit"},
            {0x004FC9ECu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_perspective_simple, NULL, "sw_perspective_simple"},
            {0x004FCF3Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_perspective_mask, NULL, "sw_perspective_mask"},
            {0x00510D20u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_mmx_mode, NULL, "sw_draw_mmx_mode"},
            {0x00511980u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_mmx, NULL, "sw_draw_mmx"},
            {0x00512400u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_scalar_mode, NULL, "sw_draw_scalar_mode"},
            {0x00512FB0u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_scalar, NULL, "sw_draw_scalar"},
            {0x004FD404u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_lit, NULL, "sw_draw_lit"},
            {0x004FD83Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_overlap, NULL, "sw_draw_overlap"},
            {0x004FDCA4u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_sw_draw_mask, NULL, "sw_draw_mask"},
            {0x004F9FC4u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_packet_submit_software, NULL, "packet_submit_software"},
            {0x00510790u, {0x52, 0x53, 0x51, 0x56, 0x57, 0x55}, 6, -1,
             (const void *)ow_hook_edge_scan, NULL, "edge_scan"},
            {0x004F15B4u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_packet_submit_d3d, NULL, "packet_submit_d3d"},
            {0x004F0DECu, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_d3d_set_blend, NULL, "d3d_set_blend"},

            {0x00433B18u, {0x52, 0x31, 0xC0, 0x83, 0xC0, 0x24}, 6, -1,
             (const void *)ow_hook_impact_reset, NULL, "impact_reset"},
            {0x00433B30u, {0x52, 0x31, 0xC0, 0x31, 0xD2}, 5, -1,
             (const void *)ow_hook_impact_first_free, NULL, "impact_first_free"},
            {0x00433B54u, {0x51, 0x56, 0x57, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_impact_spawn, NULL, "impact_spawn"},
            {0x00433BE8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_impact_step, NULL, "impact_step"},
            {0x00433CA0u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_impact_draw, NULL, "impact_draw"},
            {0x004DEF30u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_node_cycle, NULL, "node_cycle"},
            {0x004DEFB0u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_node_bounce, NULL, "node_bounce"},
            {0x004DF040u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_node_random, NULL, "node_random"},
            {0x004DF0B4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_node_weighted, NULL, "node_weighted"},
            {0x004DF154u, {0x53, 0x51, 0x89, 0xC3, 0x85, 0xD2}, 6, -1,
             (const void *)ow_hook_node_delay, NULL, "node_delay"},
            {0x004DF204u, {0x53, 0x51, 0x89, 0xD3, 0x31, 0xD2}, 6, -1,
             (const void *)ow_hook_node_command, NULL, "node_command"},
            {0x004E06B0u, {0x52, 0x8B, 0x15, 0x34, 0x73, 0x2D, 0x01}, 7, -1,
             (const void *)ow_hook_view_parameters, NULL, "view_parameters"},
            {0x004E7258u, {0x31, 0xC0, 0x83, 0xB8, 0x54, 0x90, 0x32, 0x01, 0x00}, 9, -1,
             (const void *)ow_hook_view_slot_free, NULL, "view_slot_free"},
            {0x004EEBCCu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x70}, 6, -1,
             (const void *)ow_hook_surface_lock, NULL, "surface_lock"},
            {0x004EEC98u, {0x51, 0x85, 0xD2, 0x75, 0x03}, 5, 3,
             (const void *)ow_hook_surface_unlock, NULL, "surface_unlock"},
            {0x004E7B5Cu, {0x53, 0x51, 0x52, 0x6A, 0x00}, 5, -1,
             (const void *)ow_hook_backbuffer_lock, NULL, "backbuffer_lock"},
            {0x004E7B78u, {0x53, 0x52, 0xB8, 0x38, 0x3B, 0x35, 0x01}, 7, -1,
             (const void *)ow_hook_backbuffer_unlock, NULL, "backbuffer_unlock"},
            {0x004E7D20u, {0x52, 0x89, 0xC2, 0xE8, 0xFC, 0x8C, 0x00, 0x00}, 8, -1,
             (const void *)ow_hook_buckets_device, NULL, "buckets_device"},
            {0x004E7D54u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_packet_device, NULL, "packet_device"},
            {0x004F1564u, {0x53, 0x51, 0x56, 0x55, 0x8D, 0x9A, 0xFC, 0x3F, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_buckets_d3d, NULL, "buckets_d3d"},
            {0x004F31A8u, {0x53, 0x89, 0xC3, 0xE8, 0xEC, 0x40, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_buckets_begin, NULL, "buckets_begin"},
            {0x004F31C8u, {0x53, 0x89, 0xC3, 0xE8, 0xCC, 0x40, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_buckets_begin_alt, NULL, "buckets_begin_alt"},
            {0x004F31E8u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_buckets_reverse, NULL, "buckets_reverse"},
            {0x004F3244u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_buckets_forward, NULL, "buckets_forward"},
            {0x004F32C4u, {0x52, 0x89, 0xC2, 0xE8, 0xD0, 0x3F, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_packet_draw, NULL, "packet_draw"},
            {0x004F32ECu, {0x53, 0x51, 0x52, 0x57, 0x89, 0xC3}, 6, -1,
             (const void *)ow_hook_buckets_draw, NULL, "buckets_draw"},
            {0x004D6884u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xE5}, 8, -1,
             (const void *)ow_hook_light_accumulate, NULL, "light_accumulate"},
            {0x004F7900u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_net_probe_providers, NULL, "net_probe_providers"},
            {0x00415E54u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x89, 0xE5}, 8, -1,
             (const void *)ow_hook_motion_read_bvh, NULL, "motion_read_bvh"},
            {0x004D4024u, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_textures_fit_memory, NULL, "textures_fit_memory"},
            {0x004D4EA4u, {0x56, 0x57, 0x55, 0x89, 0xE5, 0x83, 0xEC, 0x60}, 8, -1,
             (const void *)ow_hook_render_mesh, NULL, "render_mesh"},
            {0x004DDB1Cu, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xD0}, 8, -1,
             (const void *)ow_hook_render_hierarchy, NULL, "render_hierarchy"},
            {0x004E82E4u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x0C, 0x02, 0x00}, 8, -1,
             (const void *)ow_hook_hierarchy_collide, NULL, "hierarchy_collide"},
            {0x0047916Cu, {0x53, 0x51, 0x52, 0x56, 0x57, 0x55, 0x81, 0xEC}, 8, -1,
             (const void *)ow_hook_mission_run, NULL, "mission_run"},
            {0x004B6E9Cu, {0x53, 0x51, 0x52, 0x81, 0xEC, 0xF4, 0x01, 0x00}, 8, -1,
             (const void *)ow_hook_main_menu_event_handler, NULL, "main_menu_event_handler"},
            {0x0048BAF0u, {0x53, 0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0xD0}, 8, -1,
             (const void *)ow_hook_mission_loading_screen, NULL, "mission_loading_screen"},
            {0x004D03D4u, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_sound_activate, NULL, "sound_activate"},
            {0x004D0488u, {0x53, 0x51, 0x52, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_sound_deactivate, NULL, "sound_deactivate"},
            {0x00490A90u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC7}, 6, -1,
             (const void *)ow_hook_control_pictures_dtor, NULL, "control_pictures_dtor"},
            {0x004A31D8u, {0x53, 0x51, 0x56, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_textbox_dtor, NULL, "textbox_dtor"},
            {0x00453408u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_live_object_release, NULL, "live_object_release"},
            {0x004B59D0u, {0x53, 0x51, 0x52, 0xBA, 0xFE, 0xFF, 0xFF, 0xFF}, 8, -1,
             (const void *)ow_hook_music_stop, NULL, "music_stop"},
            {0x004F96A0u, {0x52, 0xBA, 0x05, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_cd_music_stop, NULL, "cd_music_stop"},
            {0x004F86C4u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_cd_audio_command, NULL, "cd_audio_command"},
            {0x004F84A8u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_cd_has_audio_tracks, NULL, "cd_has_audio_tracks"},
            {0x0044A708u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_listbox_scrollbar_setup, NULL, "listbox_scrollbar_setup"},
            {0x0044DF2Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_listview_scrollbar_setup, NULL, "listview_scrollbar_setup"},
            {0x004EED00u, {0xA1, 0xD8, 0x3B, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_display_mode_count, NULL, "display_mode_count"},
            {0x004ED7C0u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x0C}, 6, -1,
             (const void *)ow_hook_font_text_height, NULL, "font_text_height"},
            {0x004B629Cu, {0x52, 0x83, 0xEC, 0x04, 0xA1, 0x40, 0x63, 0x35, 0x01}, 9, -1,
             (const void *)ow_hook_cd_music_available, NULL, "cd_music_available"},
            {0x0046BE14u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_mission_menu_init, NULL, "mission_menu_init"},
            {0x004CE674u, {0x53, 0x51, 0x52, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_file_size, NULL, "file_size"},
            {0x004D363Cu, {0x53, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x2C, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_qmix_open_wave_search, NULL, "qmix_open_wave_search"},
            {0x0046E184u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_pickups_draw, NULL, "pickups_draw"},
            {0x004E71CCu, {0xC7, 0x40, 0x50, 0x00, 0x00, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_nuke_clear, NULL, "nuke_clear"},
            {0x00431F88u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_particles_step, NULL, "particles_step"},
            {0x00437238u, {0x53, 0x51, 0x52, 0x56, 0x83, 0xEC, 0x44}, 7, -1,
             (const void *)ow_hook_countdown_draw, NULL, "countdown_draw"},
            {0x004ECE34u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 6, -1,
             (const void *)ow_hook_text_draw, NULL, "text_draw"},
            {0x004ADFF4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 6, -1,
             (const void *)ow_hook_hud_view_project_offset, NULL, "hud_view_project_offset"},
            {0x004ADB58u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x10}, 7, -1,
             (const void *)ow_hook_hud_reticle, NULL, "hud_reticle"},
            {0x00474CC0u, {0x53, 0x51, 0x56, 0x55, 0x83, 0xEC, 0x48}, 7, -1,
             (const void *)ow_hook_player_camera_update, NULL, "player_camera_update"},
            {0x004E0610u, {0x52, 0x8B, 0x14, 0x85, 0xE0, 0x6C, 0x2D, 0x01}, 8, -1,
             (const void *)ow_hook_view_scale_x, NULL, "view_scale_x"},
            {0x004E0630u, {0x52, 0x8B, 0x14, 0x85, 0xE0, 0x6C, 0x2D, 0x01}, 8, -1,
             (const void *)ow_hook_view_scale_y, NULL, "view_scale_y"},
            {0x004E06D4u, {0x53, 0x51, 0x89, 0xC3, 0x89, 0xD1}, 6, -1,
             (const void *)ow_hook_view_dimensions, NULL, "view_dimensions"},
            {0x004E1C8Cu, {0x51, 0x56, 0x57, 0x89, 0xD7}, 5, -1,
             (const void *)ow_hook_view_center, NULL, "view_center"},
            {0x004740E4u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_player_hud_message_push, NULL, "player_hud_message_push"},
            {0x00441614u, {0x51, 0x89, 0xC1, 0x89, 0xD0}, 5, -1,
             (const void *)ow_hook_hud_msg_set, NULL, "hud_msg_set"},
            {0x00474354u, {0x53, 0x51, 0x56, 0x55, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_player_hud_message_tick, NULL, "player_hud_message_tick"},
            {0x0043DABCu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_panel_bg_draw, NULL, "hud_panel_bg_draw"},
            {0x00442644u, {0x53, 0x51, 0x52, 0x89, 0xC1}, 5, -1,
             (const void *)ow_hook_hud_overlay_draw, NULL, "hud_overlay_draw"},
            {0x004F36FCu, {0x25, 0xFF, 0x00, 0x00, 0x00}, 5, -1,
             (const void *)ow_hook_binding_key_code, NULL, "binding_key_code"},
            {0x0046E714u, {0x53, 0x51, 0x52, 0x57, 0x89, 0xC3}, 6, -1,
             (const void *)ow_hook_mission_hotkeys_poll, NULL, "mission_hotkeys_poll"},
            {0x004C576Cu, {0x83, 0xEC, 0x0C, 0x89, 0x44, 0x24, 0x08}, 7, -1,
             (const void *)ow_hook_view_scale_set_4c576c, NULL, "view_scale_set_4c576c"},
            {0x004C56B0u, {0x83, 0xEC, 0x0C, 0x89, 0x04, 0x24}, 6, -1,
             (const void *)ow_hook_view_center_set_4c56b0, NULL, "view_center_set_4c56b0"},
            {0x004E0D04u, {0x53, 0x51, 0x52, 0x57, 0x83, 0xEC, 0x18}, 7, -1,
             (const void *)ow_hook_view_frustum_init_4e0d04, NULL, "view_frustum_init_4e0d04"},
            {0x004E11B0u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_view_zoom_4e11b0, NULL, "view_zoom_4e11b0"},
            {0x004E1498u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_view_setup_4e1498, NULL, "view_setup_4e1498"},
            {0x004E1750u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_view_transform_4e1750, NULL, "view_transform_4e1750"},
            {0x004DD0DCu, {0x53, 0x52, 0x88, 0xC4, 0x8B, 0x15, 0x18, 0x24, 0x2B, 0x01}, 10, -1,
             (const void *)ow_hook_input_consume_key, NULL, "input_consume_key"},
            {0x0046CC74u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_mission_menu_draw, NULL, "mission_menu_draw"},
            {0x0046CFF4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_mission_menu_input, NULL, "mission_menu_input"},
            {0x0046C698u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_mission_menu_update, NULL, "mission_menu_update"},
            {0x004320C0u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_particles_draw, NULL, "particles_draw"},
            {0x004A9F34u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_fx_draw_dispatch, NULL, "fx_draw_dispatch"},
            {0x00448C10u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0xE4, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_fx_beams_draw, NULL, "fx_beams_draw"},
            {0x0041D750u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0xE4, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_fx_flares_draw, NULL, "fx_flares_draw"},
            {0x00490160u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_fx_stream_spawn, NULL, "fx_stream_spawn"},
            {0x00417028u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_fx_ribbons_draw, NULL, "fx_ribbons_draw"},
            {0x00438324u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x8C, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_fx_lightning_draw, NULL, "fx_lightning_draw"},
            {0x004879E4u, {0x53, 0x51, 0x52, 0x83, 0x3D, 0xB0, 0x39, 0xA0, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_fx_trigger_lightning_draw, NULL, "fx_trigger_lightning_draw"},
            {0x00437C10u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_fx_debris_sync, NULL, "fx_debris_sync"},
            {0x00438D54u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_health_bars_draw, NULL, "health_bars_draw"},
            {0x004391C4u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_clip_point_to_rect, NULL, "clip_point_to_rect"},
            {0x004392F8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_beacon_reticle_draw, NULL, "beacon_reticle_draw"},
            {0x004AD9E0u, {0x53, 0x51, 0x52, 0x56, 0x66, 0x8B, 0x1D, 0x34, 0x9C, 0xF8, 0x00}, 11, -1,
             (const void *)ow_hook_line_packet_draw_clipped, NULL, "line_packet_draw_clipped"},
            {0x004ADA44u, {0x56, 0x57, 0x89, 0xC6, 0x89, 0xD7}, 6, -1,
             (const void *)ow_hook_clip_rect_set, NULL, "clip_rect_set"},
            {0x004D85C0u, {0x53, 0x52, 0xA1, 0xB4, 0xD1, 0x52, 0x00}, 7, -1,
             (const void *)ow_hook_poly_backface_cull, NULL, "poly_backface_cull"},
            {0x004E427Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sky_geometry_draw, NULL, "sky_geometry_draw"},
            {0x004375ACu, {0x31, 0xC0, 0xE8, 0x69, 0xB1, 0x03, 0x00}, 7, -1,
             (const void *)ow_hook_hud_help_close, NULL, "hud_help_close"},
            {0x0043B270u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x4C}, 6, -1,
             (const void *)ow_hook_clip_line_2d, NULL, "clip_line_2d"},
            {0x0043B944u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_overlay_screen_draw, NULL, "hud_overlay_screen_draw"},
            {0x0043D874u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_bitmap_draw, NULL, "hud_bitmap_draw"},
            {0x0043D9D8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_label_draw, NULL, "hud_label_draw"},
            {0x0043DC14u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_centered_label_draw, NULL, "hud_centered_label_draw"},
            {0x0043DF34u, {0x51, 0x8A, 0x0A, 0x88, 0x48, 0x34}, 6, -1,
             (const void *)ow_hook_hud_icon_set_frames, NULL, "hud_icon_set_frames"},
            {0x0043DFE8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_weapon_icon_draw, NULL, "hud_weapon_icon_draw"},
            {0x0043E0ECu, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC3}, 6, -1,
             (const void *)ow_hook_hud_damage_level_set, NULL, "hud_damage_level_set"},
            {0x0043E1F4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_damage_icon_draw, NULL, "hud_damage_icon_draw"},
            {0x0043E30Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_bar_draw, NULL, "hud_bar_draw"},
            {0x0043E644u, {0x53, 0x51, 0x52, 0x56, 0x83, 0xEC, 0x08}, 7, -1,
             (const void *)ow_hook_hud_line_draw_clipped, NULL, "hud_line_draw_clipped"},
            {0x0043E6D0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x4C}, 6, -1,
             (const void *)ow_hook_hud_blip_shape_draw, NULL, "hud_blip_shape_draw"},
            {0x0043EE14u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_target_brackets_draw, NULL, "hud_target_brackets_draw"},
            {0x0043F438u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_unit_names_draw, NULL, "hud_unit_names_draw"},
            {0x0043F878u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_radar_draw, NULL, "hud_radar_draw"},
            {0x00441754u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_hud_stat_update, NULL, "hud_stat_update"},
            {0x00441E48u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_draw_inner, NULL, "hud_draw_inner"},
            {0x00442030u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_hud_prepare_inner, NULL, "hud_prepare_inner"},
            {0x004424E0u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_hud_finish_inner, NULL, "hud_finish_inner"},
            {0x0047AC64u, {0xA3, 0xD0, 0x99, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_hud_set_redraw_5299d0, NULL, "hud_set_redraw_5299d0"},
            {0x004C5230u, {0x52, 0x85, 0xC0, 0x7D, 0x12, 0xF7, 0xD8, 0xBA}, 8, -1,
             (const void *)ow_hook_cos_4c5230, NULL, "cos_4c5230"},
            {0x004CC524u, {0xA1, 0xCC, 0xCE, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_fps_get_4cc524, NULL, "fps_get_4cc524"},
            {0x004ECB40u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_text_style_ctor, NULL, "text_style_ctor"},
            {0x004ECBD8u, {0x53, 0x51, 0x89, 0xC3, 0x8B, 0x50, 0x40}, 7, -1,
             (const void *)ow_hook_text_style_dtor, NULL, "text_style_dtor"},
            {0x004ED820u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x18}, 6, -1,
             (const void *)ow_hook_text_measure_4ed820, NULL, "text_measure_4ed820"},
            {0x004ED8B4u, {0x89, 0x58, 0x04, 0x89, 0x48, 0x08}, 6, -1,
             (const void *)ow_hook_text_set_fg_rgb, NULL, "text_set_fg_rgb"},
            {0x004ED8C0u, {0x89, 0x58, 0x10, 0x89, 0x48, 0x14}, 6, -1,
             (const void *)ow_hook_text_set_bg_rgb, NULL, "text_set_bg_rgb"},
            {0x00426958u, {0x52, 0x89, 0xC2, 0xC1, 0xE0, 0x02}, 6, -1,
             (const void *)ow_hook_entity_slot_426958, NULL, "entity_slot_426958"},
            {0x004AF288u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_event_loop, NULL, "sound_event_loop"},
            {0x004B24D0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x38}, 6, -1,
             (const void *)ow_hook_sound_closest2_vec3, NULL, "sound_closest2_vec3"},
            {0x004B2740u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_sound_mission7_emitter, NULL, "sound_mission7_emitter"},
            {0x004B29F8u, {0x8B, 0x44, 0x24, 0x08, 0x88, 0x03}, 6, -1,
             (const void *)ow_hook_music_cue_set, NULL, "music_cue_set"},
            {0x004B380Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_music_track_switch, NULL, "music_track_switch"},
            {0x004B3BA0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_ambient_sound_tick, NULL, "ambient_sound_tick"},
            {0x004B4A24u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_music_state_transition, NULL, "music_state_transition"},
            {0x004B4DFCu, {0x53, 0x51, 0x52, 0x56, 0x8B, 0x15, 0xDC, 0xC1, 0xF8, 0x00}, 10, -1,
             (const void *)ow_hook_music_combat_check, NULL, "music_combat_check"},
            {0x004B5008u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_music_mission_tick, NULL, "music_mission_tick"},
            {0x004B5C9Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_cd_track_play_segment, NULL, "cd_track_play_segment"},
            {0x004CC564u, {0x53, 0x51, 0x52, 0x55, 0x89, 0xE5}, 6, -1,
             (const void *)ow_hook_time_mark_us, NULL, "time_mark_us"},
            {0x004D24E0u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x24, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_qmix_music_play, NULL, "qmix_music_play"},
            {0x004D2694u, {0x53, 0x51, 0x52, 0x56, 0x81, 0xEC, 0x08, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_qmix_music_get_pos, NULL, "qmix_music_get_pos"},
            {0x004D2770u, {0x53, 0x51, 0x56, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_qmix_music_set_vol, NULL, "qmix_music_set_vol"},
            {0x004D288Cu, {0x53, 0x51, 0x57, 0x81, 0xEC, 0x00, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_qmix_music_stop, NULL, "qmix_music_stop"},
            {0x004D2B3Cu, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x00, 0x02, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_qmix_ambient_play, NULL, "qmix_ambient_play"},
            {0x004D2CACu, {0x53, 0x51, 0x56, 0x81, 0xEC, 0x00, 0x01, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_qmix_ambient_set_vol, NULL, "qmix_ambient_set_vol"},
            {0x004D2D78u, {0x53, 0x51, 0x57, 0x81, 0xEC, 0x00, 0x02, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_qmix_ambient_stop, NULL, "qmix_ambient_stop"},
            {0x004F8478u, {0x83, 0x78, 0x24, 0x00, 0x75, 0x03}, 6, -1,
             (const void *)ow_hook_cd_set_play_range, NULL, "cd_set_play_range"},
            {0x004F84F8u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_cd_status_pos, NULL, "cd_status_pos"},
            {0x004F8654u, {0x53, 0x51, 0x56, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_cd_status_mode, NULL, "cd_status_mode"},
            {0x004F966Cu, {0xB8, 0x1C, 0x63, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_cd_music_play, NULL, "cd_music_play"},
            {0x004F968Cu, {0x52, 0xBA, 0x04, 0x00, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_cd_music_pause, NULL, "cd_music_pause"},
            {0x004F96B4u, {0xB8, 0x1C, 0x63, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_cd_music_pos, NULL, "cd_music_pos"},
            {0x004FF408u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_mixer_set_cd_volume, NULL, "mixer_set_cd_volume"},
            {0x004FF604u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_mixer_apply_preset, NULL, "mixer_apply_preset"},
            {0x004FFC50u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x74, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_mixer_set_line_volume, NULL, "mixer_set_line_volume"},
            {0x00513A7Cu, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_crt_strstr, NULL, "crt_strstr"},
            /* batch 177: 37 SP sub-ticks beneath 0x433F70 */
            {0x004235A0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_door_anim_tick, NULL, "door_anim_tick"},
            {0x00426C94u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_blow_tower_tick, NULL, "blow_tower_tick"},
            {0x004270C4u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_structure_collapse_reset, NULL, "structure_collapse_reset"},
            {0x00427324u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_structure_collapse_tick, NULL, "structure_collapse_tick"},
            {0x00427C28u, {0x56, 0x57, 0x89, 0xC6, 0x89, 0xD7}, 6, -1,
             (const void *)ow_hook_vec3_jitter_rand, NULL, "vec3_jitter_rand"},
            {0x00427D84u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_patrol_mover_tick, NULL, "patrol_mover_tick"},
            {0x00431E0Cu, {0x56, 0x89, 0xD6, 0x89, 0xDA}, 5, -1,
             (const void *)ow_hook_particle_spawn_vel, NULL, "particle_spawn_vel"},
            {0x00433E68u, {0x53, 0x52, 0x56, 0x57, 0x8B, 0x15, 0x2C, 0xAC, 0x64, 0x00}, 10, -1,
             (const void *)ow_hook_collapse_marker_trigger, NULL, "collapse_marker_trigger"},
            {0x00436740u, {0x3B, 0x05, 0xE8, 0xB5, 0x64, 0x00}, 6, -1,
             (const void *)ow_hook_unit_slot_436740, NULL, "unit_slot_436740"},
            {0x00438B88u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_target_overlay_tick, NULL, "target_overlay_tick"},
            {0x00466F28u, {0x53, 0x51, 0x8B, 0x1D, 0xF8, 0x05, 0x72, 0x00}, 8, -1,
             (const void *)ow_hook_net_queue_event4, NULL, "net_queue_event4"},
            {0x0046E01Cu, {0x53, 0x51, 0x52, 0x89, 0xC2}, 5, -1,
             (const void *)ow_hook_powerup_respawn_tick, NULL, "powerup_respawn_tick"},
            {0x00473B50u, {0x53, 0x52, 0x89, 0xC3, 0x8B, 0x50, 0x1E}, 7, -1,
             (const void *)ow_hook_player_health_pct, NULL, "player_health_pct"},
            {0x0049DE00u, {0x89, 0xDA, 0x66, 0x3D, 0x08, 0x0C}, 6, -1,
             (const void *)ow_hook_world_switch_set_state, NULL, "world_switch_set_state"},
            {0x0049DF20u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x18}, 7, -1,
             (const void *)ow_hook_vec3_look_angles, NULL, "vec3_look_angles"},
            {0x004A2AECu, {0x51, 0x52, 0x56, 0xE8, 0x48, 0x9A, 0x02, 0x00}, 8, -1,
             (const void *)ow_hook_mission_voice_timer_tick, NULL, "mission_voice_timer_tick"},
            {0x004A690Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_camera_tick, NULL, "camera_tick"},
            {0x004A8458u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_camera_wall_clip, NULL, "camera_wall_clip"},
            {0x004AE940u, {0xA1, 0x8C, 0x63, 0x35, 0x01}, 5, -1,
             (const void *)ow_hook_sound_stop_current, NULL, "sound_stop_current"},
            {0x004AF21Cu, {0x83, 0xFA, 0x1E, 0x7D, 0x12}, 5, -1,
             (const void *)ow_hook_sound_door_pos_get, NULL, "sound_door_pos_get"},
            {0x004AF264u, {0xB8, 0xF0, 0x9D, 0xF8, 0x00}, 5, -1,
             (const void *)ow_hook_sound_special_door_pos, NULL, "sound_special_door_pos"},
            {0x004B5F08u, {0x56, 0x57, 0xBF, 0xC4, 0xC2, 0xF8, 0x00}, 7, -1,
             (const void *)ow_hook_sound_set_player_pos, NULL, "sound_set_player_pos"},
            {0x004B5F18u, {0x89, 0x15, 0xEC, 0xC1, 0xF8, 0x00}, 6, -1,
             (const void *)ow_hook_sound_set_player_hp, NULL, "sound_set_player_hp"},
            {0x004B5F20u, {0x88, 0x15, 0xD1, 0xC2, 0xF8, 0x00}, 6, -1,
             (const void *)ow_hook_sound_set_underwater, NULL, "sound_set_underwater"},
            {0x004B5F28u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_sound_set_splash_state, NULL, "sound_set_splash_state"},
            {0x004B6A94u, {0x56, 0x57, 0x0F, 0xBE, 0xD2}, 5, -1,
             (const void *)ow_hook_sound_emitter_set_pos, NULL, "sound_emitter_set_pos"},
            {0x004C6404u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x08}, 7, -1,
             (const void *)ow_hook_angle_approach_i16, NULL, "angle_approach_i16"},
            {0x004C8F38u, {0x56, 0x57, 0x55, 0x89, 0xC6}, 5, -1,
             (const void *)ow_hook_world_raycast, NULL, "world_raycast"},
            {0x004CC52Cu, {0xD9, 0x05, 0xE8, 0xFF, 0xF8, 0x00}, 6, -1,
             (const void *)ow_hook_frame_dt_sec, NULL, "frame_dt_sec"},
            {0x004CC534u, {0xD9, 0x05, 0xEC, 0xFF, 0xF8, 0x00}, 6, -1,
             (const void *)ow_hook_frame_dt_scaled_sec, NULL, "frame_dt_scaled_sec"},
            {0x004DF1CCu, {0x53, 0x85, 0xC0, 0x74, 0x30}, 5, -1,
             (const void *)ow_hook_anim_node_set_frame, NULL, "anim_node_set_frame"},
            {0x004DF6CCu, {0x53, 0x51, 0x52, 0x57, 0x89, 0xC1}, 6, -1,
             (const void *)ow_hook_shatter_collect_tris, NULL, "shatter_collect_tris"},
            {0x004E1AF8u, {0x53, 0x51, 0x89, 0xC3, 0x83, 0xFA, 0x02}, 7, -1,
             (const void *)ow_hook_camera_set_look_target, NULL, "camera_set_look_target"},
            {0x004E1B78u, {0x53, 0x56, 0x57, 0x83, 0xFA, 0x02}, 6, -1,
             (const void *)ow_hook_view_set_angles, NULL, "view_set_angles"},
            {0x004E1BD0u, {0x53, 0x56, 0x57, 0x83, 0xFA, 0x02}, 6, -1,
             (const void *)ow_hook_view_set_pos, NULL, "view_set_pos"},
            {0x004E4B08u, {0x56, 0x57, 0x55, 0x89, 0xDF}, 5, -1,
             (const void *)ow_hook_shatter_spawn, NULL, "shatter_spawn"},
            {0x004E5960u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x08}, 6, -1,
             (const void *)ow_hook_shatter_record_parts, NULL, "shatter_record_parts"},
            /* batch 178: 0x411E78 Units/AI tick and 20 sub-routines */
            {0x004117E8u, {0xA1, 0x10, 0x00, 0x53, 0x00}, 5, -1,
             (const void *)ow_hook_unit_count_get, NULL, "unit_count_get"},
            {0x00411808u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_squad_waypoint_tick, NULL, "squad_waypoint_tick"},
            {0x004119C4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_squad_abstract_combat, NULL, "squad_abstract_combat"},
            {0x00411B7Cu, {0x53, 0x51, 0x56, 0x57, 0x83, 0xEC, 0x04}, 7, -1,
             (const void *)ow_hook_squad_unmaterialized_order_tick, NULL, "squad_unmaterialized_order_tick"},
            {0x00411E78u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_units_update_tick, NULL, "units_update_tick"},
            {0x0041230Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_squad_materialize, NULL, "squad_materialize"},
            {0x004124DCu, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 7, -1,
             (const void *)ow_hook_squad_abstract_move, NULL, "squad_abstract_move"},
            {0x00412760u, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x54, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_units_lod_materialize, NULL, "units_lod_materialize"},
            {0x00413FE0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_squad_acquire_target, NULL, "squad_acquire_target"},
            {0x004334B0u, {0x56, 0x89, 0xD6, 0x85, 0xD2}, 5, -1,
             (const void *)ow_hook_formation_offset_local, NULL, "formation_offset_local"},
            {0x004335E4u, {0x56, 0x83, 0xEC, 0x0C, 0x89, 0xCE}, 6, -1,
             (const void *)ow_hook_formation_offset_world, NULL, "formation_offset_world"},
            {0x00436738u, {0xA1, 0xE8, 0xB5, 0x64, 0x00}, 5, -1,
             (const void *)ow_hook_actor_list_count, NULL, "actor_list_count"},
            {0x00436754u, {0xB8, 0xDC, 0xB1, 0x64, 0x00}, 5, -1,
             (const void *)ow_hook_actor_list_base, NULL, "actor_list_base"},
            {0x00453464u, {0x53, 0x51, 0x89, 0xC1, 0x89, 0xD3}, 6, -1,
             (const void *)ow_hook_live_unit_attach_visual, NULL, "live_unit_attach_visual"},
            {0x00454A34u, {0x51, 0x56, 0x89, 0xD1, 0x89, 0xDE}, 6, -1,
             (const void *)ow_hook_live_unit_arrived, NULL, "live_unit_arrived"},
            {0x004824B0u, {0xC6, 0x40, 0x08, 0x01, 0x89, 0x50, 0x04}, 7, -1,
             (const void *)ow_hook_actor_bind_node, NULL, "actor_bind_node"},
            {0x004824F8u, {0x53, 0x8B, 0x1A, 0x89, 0x58, 0x24}, 6, -1,
             (const void *)ow_hook_actor_set_pos, NULL, "actor_set_pos"},
            {0x0048250Cu, {0x53, 0x66, 0x8B, 0x1A, 0x66, 0x89, 0x58, 0x30}, 8, -1,
             (const void *)ow_hook_actor_set_angles, NULL, "actor_set_angles"},
            {0x004843A8u, {0x52, 0x89, 0xC2, 0xC1, 0xE0, 0x02}, 6, -1,
             (const void *)ow_hook_nav_point_get, NULL, "nav_point_get"},
            {0x00485E2Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_trigger_event_fire, NULL, "trigger_event_fire"},
            {0x004860C4u, {0x53, 0x51, 0x89, 0xC3, 0xA1, 0xD0, 0x26, 0xA0, 0x00}, 9, -1,
             (const void *)ow_hook_mission_unit_find, NULL, "mission_unit_find"},
            /* batch 179: 0x4A9888 Projectile & Env Pool Tick (29 hooks) */
            {0x00416F0Cu, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 7, -1,
             (const void *)ow_hook_trail_ribbon_tick, NULL, "trail_ribbon_tick"},
            {0x0041E59Cu, {0x52, 0x83, 0xEC, 0x04, 0x8B, 0x10}, 6, -1,
             (const void *)ow_hook_proj_linear_step, NULL, "proj_linear_step"},
            {0x00426AFCu, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x10}, 6, -1,
             (const void *)ow_hook_destructible_splash_loop, NULL, "destructible_splash_loop"},
            {0x00431734u, {0x51, 0x56, 0x57, 0x89, 0xC1}, 5, -1,
             (const void *)ow_hook_collide_push_vec, NULL, "collide_push_vec"},
            {0x00431E54u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x04}, 6, -1,
             (const void *)ow_hook_explosion_particle_spawn, NULL, "explosion_particle_spawn"},
            {0x00433698u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_burn_slot_step, NULL, "burn_slot_step"},
            {0x00433874u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_burn_pool_tick, NULL, "burn_pool_tick"},
            {0x00437F04u, {0x51, 0x56, 0x83, 0xEC, 0x18}, 5, -1,
             (const void *)ow_hook_ballistic_ground_test, NULL, "ballistic_ground_test"},
            {0x00438070u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_ground_height_query, NULL, "ground_height_query"},
            {0x0045161Cu, {0x8B, 0x40, 0x28, 0xC6, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_ballistic_slot_free, NULL, "ballistic_slot_free"},
            {0x00451624u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xE5}, 6, -1,
             (const void *)ow_hook_ballistic_mover_tick, NULL, "ballistic_mover_tick"},
            {0x00451760u, {0x8B, 0x40, 0x28, 0xC6, 0x00, 0x00}, 6, -1,
             (const void *)ow_hook_homing_slot_free, NULL, "homing_slot_free"},
            {0x00451770u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_homing_steer_angles, NULL, "homing_steer_angles"},
            {0x00451A80u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x78}, 7, -1,
             (const void *)ow_hook_homing_mover_tick, NULL, "homing_mover_tick"},
            {0x00477AA0u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x3C}, 6, -1,
             (const void *)ow_hook_actor_segment_hit, NULL, "actor_segment_hit"},
            {0x0048FEE0u, {0x8B, 0x40, 0x28, 0xC6, 0x40, 0x1E, 0x00}, 7, -1,
             (const void *)ow_hook_swarm_slot_free, NULL, "swarm_slot_free"},
            {0x0048FF48u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_swarm_mover_tick, NULL, "swarm_mover_tick"},
            {0x004A8B58u, {0x53, 0x52, 0x89, 0xC3, 0x66, 0xC7, 0x40, 0x30, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_proj_free, NULL, "proj_free"},
            {0x004A8C4Cu, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 7, -1,
             (const void *)ow_hook_proj_world_ray_hit, NULL, "proj_world_ray_hit"},
            {0x004A8D28u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_proj_collide_step, NULL, "proj_collide_step"},
            {0x004A9888u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_proj_env_pool_tick, NULL, "proj_env_pool_tick"},
            {0x004AB374u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_proj_detonate, NULL, "proj_detonate"},
            {0x004B2920u, {0x83, 0xFA, 0x29, 0x0F, 0x87, 0xC8, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_proj_loop_sound_id, NULL, "proj_loop_sound_id"},
            {0x004C5140u, {0x53, 0x51, 0x56, 0x57, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_vec3_normalize_q12, NULL, "vec3_normalize_q12"},
            {0x004DFB18u, {0x51, 0x56, 0x57, 0x55, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_voxel_grid_cell_empty, NULL, "voxel_grid_cell_empty"},
            {0x004EAFF0u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x8C, 0x00, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_part_collide_world, NULL, "part_collide_world"},
            {0x004EB8ECu, {0x51, 0x56, 0x57, 0x55, 0x81, 0xEC, 0x84, 0x01, 0x00, 0x00}, 10, -1,
             (const void *)ow_hook_world_cell_ray, NULL, "world_cell_ray"},
            {0x004EBA08u, {0x56, 0x57, 0x55, 0x83, 0xEC, 0x24}, 6, -1,
             (const void *)ow_hook_world_ray_segment, NULL, "world_ray_segment"},
            {0x004EBFB4u, {0x53, 0x56, 0x57, 0x80, 0x78, 0x25, 0x00}, 7, -1,
             (const void *)ow_hook_terrain_height_at, NULL, "terrain_height_at"},
            {0x00416434u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_player_anim_posture_step, NULL, "player_anim_posture_step"},
            {0x0042B9D4u, {0x53, 0x51, 0x52, 0x55, 0x89, 0xE5}, 6, -1,
             (const void *)ow_hook_player_angles_integrate, NULL, "player_angles_integrate"},
            {0x0042BBCCu, {0x53, 0x51, 0x52, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_player_pos_integrate, NULL, "player_pos_integrate"},
            {0x0042C314u, {0x53, 0x51, 0x56, 0x89, 0xC1}, 5, -1,
             (const void *)ow_hook_kbd_turn_read, NULL, "kbd_turn_read"},
            {0x0042CAE4u, {0x53, 0x51, 0x89, 0xC1, 0x8B, 0x40, 0x44}, 7, -1,
             (const void *)ow_hook_kbd_walk_read, NULL, "kbd_walk_read"},
            {0x0042D094u, {0x53, 0x51, 0x56, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_kbd_pitch_read, NULL, "kbd_pitch_read"},
            {0x0042DD84u, {0x53, 0x51, 0x89, 0xC1, 0x8B, 0x40, 0x40}, 7, -1,
             (const void *)ow_hook_kbd_airborne_read, NULL, "kbd_airborne_read"},
            {0x0042F8E0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_player_physics_collide, NULL, "player_physics_collide"},
            {0x004315CCu, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x0C}, 7, -1,
             (const void *)ow_hook_player_slide_response, NULL, "player_slide_response"},
            {0x00433A14u, {0x53, 0x51, 0x52, 0x56, 0x89, 0xC6}, 6, -1,
             (const void *)ow_hook_burn_zone_check, NULL, "burn_zone_check"},
            {0x00436554u, {0x51, 0x56, 0x57, 0x55, 0x83, 0xEC, 0x3C}, 7, -1,
             (const void *)ow_hook_auto_target_scan, NULL, "auto_target_scan"},
            {0x004371ECu, {0xA2, 0xAC, 0x6D, 0x65, 0x00}, 5, -1,
             (const void *)ow_hook_hud_flag_set, NULL, "hud_flag_set"},
            {0x004371F4u, {0xA0, 0xAC, 0x6D, 0x65, 0x00}, 5, -1,
             (const void *)ow_hook_hud_flag_get, NULL, "hud_flag_get"},
            {0x004373B0u, {0x56, 0x57, 0xBF, 0x31, 0x71, 0x65, 0x00}, 7, -1,
             (const void *)ow_hook_target_box_update, NULL, "target_box_update"},
            {0x004373F4u, {0x30, 0xE4, 0x88, 0x25, 0x30, 0x71, 0x65, 0x00}, 8, -1,
             (const void *)ow_hook_target_box_clear, NULL, "target_box_clear"},
            {0x004392D0u, {0x52, 0xC7, 0x05, 0xE4, 0x75, 0x65, 0x00, 0x01, 0x00, 0x00, 0x00}, 11, -1,
             (const void *)ow_hook_player_aim_origin_set, NULL, "player_aim_origin_set"},
            {0x0043E598u, {0x53, 0x51, 0x52, 0x89, 0xC3}, 5, -1,
             (const void *)ow_hook_hud_marker_init, NULL, "hud_marker_init"},
            {0x0043EBE4u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_hud_compass_marker_push, NULL, "hud_compass_marker_push"},
            {0x004412D0u, {0x53, 0x51, 0x05, 0xAC, 0x33, 0x00, 0x00}, 7, -1,
             (const void *)ow_hook_player_hud_trail_push, NULL, "player_hud_trail_push"},
            {0x00441340u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_hud_marker_add, NULL, "hud_marker_add"},
            {0x00441520u, {0x56, 0x57, 0x83, 0xEC, 0x0C}, 5, -1,
             (const void *)ow_hook_hud_player_pos_update, NULL, "hud_player_pos_update"},
            {0x00441664u, {0x51, 0x56, 0x57, 0x83, 0xEC, 0x14}, 6, -1,
             (const void *)ow_hook_hud_ammo_format, NULL, "hud_ammo_format"},
            {0x0044F1E0u, {0xC6, 0x40, 0x08, 0x00, 0xC7, 0x40, 0x10, 0x00, 0x00, 0x00, 0x00}, 11, -1,
             (const void *)ow_hook_target_slot_clear, NULL, "target_slot_clear"},
            {0x0044F21Cu, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_target_validate, NULL, "target_validate"},
            {0x0046E2B0u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_pickup_find_near, NULL, "pickup_find_near"},
            {0x0046E4D0u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_player_hud_nav_markers, NULL, "player_hud_nav_markers"},
            {0x00470EA4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_player_world_bounds_check, NULL, "player_world_bounds_check"},
            {0x00475808u, {0x53, 0x51, 0x56, 0x57, 0x83, 0x38, 0x00}, 7, -1,
             (const void *)ow_hook_weapon_cooldown_tick, NULL, "weapon_cooldown_tick"},
            {0x00485EB8u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_trigger_player_area_tick, NULL, "trigger_player_area_tick"},
            {0x004ADD90u, {0x53, 0x88, 0xD3, 0xC1, 0xE0, 0x06}, 6, -1,
             (const void *)ow_hook_reticle_state_set, NULL, "reticle_state_set"},
            {0x004CDC6Cu, {0x52, 0xE8, 0x3E, 0x5F, 0x02, 0x00}, 6, -1,
             (const void *)ow_hook_input_any_move_pressed, NULL, "input_any_move_pressed"},
            {0x004CDCF8u, {0x51, 0x89, 0xC1, 0x30, 0xC0}, 5, -1,
             (const void *)ow_hook_input_action_read, NULL, "input_action_read"},
            {0x004DF86Cu, {0xA1, 0x18, 0xD2, 0x52, 0x00}, 5, -1,
             (const void *)ow_hook_world_query_scale_get, NULL, "world_query_scale_get"},
            {0x004E32A0u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_world_point_query, NULL, "world_point_query"},
            {0x00505A1Cu, {0x52, 0x89, 0xC2, 0x30, 0xC0}, 5, -1,
             (const void *)ow_hook_input_dev_any_pressed, NULL, "input_dev_any_pressed"},
            {0x0041EFD4u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_action_cheat_dispatch, NULL, "action_cheat_dispatch"},
            {0x00428980u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_player_body_control_tick, NULL, "player_body_control_tick"},
            {0x00433F70u, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_mission_sim_tick, NULL, "mission_sim_tick"},
            {0x00452244u, {0x53, 0x89, 0xD3, 0x81, 0xFA, 0x56, 0x04, 0x00, 0x00}, 9, -1,
             (const void *)ow_hook_unit_stats_init_by_type, NULL, "unit_stats_init_by_type"},
            {0x0046E974u, {0x53, 0x51, 0x56, 0x57, 0x55}, 5, -1,
             (const void *)ow_hook_player_local_actions_tick, NULL, "player_local_actions_tick"},
            {0x0047117Cu, {0x53, 0x51, 0x52, 0x56, 0x57}, 5, -1,
             (const void *)ow_hook_player_sim_tick, NULL, "player_sim_tick"},
        };
        size_t i;
        for (i = 0; i < sizeof ff_hooks / sizeof ff_hooks[0]; i++) {
            uint8_t *s = va(base, ff_hooks[i].va);
            char line[200];
            if (!bytes_are(s, ff_hooks[i].bytes, (size_t)ff_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s site does not match GOG 1.0, not hooking it",
                          ff_hooks[i].name);
                ow_log(line);
                continue;
            }
            if (shadow && ff_hooks[i].orig != NULL) {
                *ff_hooks[i].orig = ff_hooks[i].jcc_pre >= 0
                    ? make_trampoline_jcc8(s, ff_hooks[i].jcc_pre)
                    : make_trampoline_n(s, ff_hooks[i].stolen);
                if (*ff_hooks[i].orig == NULL) {
                    ow_log("owhook: trampoline allocation failed (ff)");
                    continue;
                }
            }
            if (apply_jmp_n(s, ff_hooks[i].hook, ff_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked%s", ff_hooks[i].name,
                          shadow && ff_hooks[i].orig != NULL ? " (shadow-checking)" : "");
                ow_log(line);
            }
        }
    }
}

static int is_gog_exe(ow_handle base)
{
    const uint8_t *b = (const uint8_t *)base;
    uint32_t pe_off;
    if (b[0] != 'M' || b[1] != 'Z')
        return 0;
    pe_off = *(const uint32_t *)(b + 0x3C);
    if (*(const uint32_t *)(b + pe_off) != 0x4550u) /* "PE\0\0" */
        return 0;
    return *(const uint32_t *)(b + pe_off + 8) == OW_EXE_TIMESTAMP;
}

ow_long OW_STD DirectInputCreateA(ow_handle instance, ow_dword version,
                                  void **out, void *outer)
{
    if (ow_p3_any_wanted())
        (void)ow_p3_ensure_loaded();
    if (real_direct_input_create_a == NULL)
        return -1; /* DIERR_GENERIC-ish; init already logged the failure */
    return real_direct_input_create_a(instance, version, out, outer);
}

ow_bool OW_STD DllMain(ow_handle instance, ow_dword reason, void *reserved)
{
    char sysdir[260];
    ow_handle real;

    (void)instance;
    if (reason == 0) { /* DLL_PROCESS_DETACH */
        ow_trace_shutdown();
        ow_p3_shutdown(reserved != NULL ? 1 : 0);
        return 1;
    }
    if (reason != 1) /* DLL_PROCESS_ATTACH */
        return 1;
    if (!GetSystemDirectoryA(sysdir, (uint32_t)sizeof sysdir))
        return 1;
    strcat(sysdir, "\\dinput.dll");
    real = LoadLibraryA(sysdir);
    if (real != NULL)
        real_direct_input_create_a =
            (ow_directinputcreatea_fn)GetProcAddress(real, "DirectInputCreateA");
    if (real_direct_input_create_a == NULL) {
        ow_log("owhook: could not resolve real DirectInputCreateA");
        return 1;
    }
    {
        ow_handle exe = GetModuleHandleA(NULL);
        if (exe != NULL && is_gog_exe(exe)) {
            char exe_dir[260];
            uint32_t n = GetModuleFileNameA(NULL, exe_dir, (uint32_t)sizeof exe_dir);
            if (n > 0u && n < (uint32_t)sizeof exe_dir) {
                while (n > 0u && exe_dir[n - 1u] != '\\' && exe_dir[n - 1u] != '/')
                    n--;
                if (n > 0u)
                    exe_dir[n - 1u] = '\0';
            } else {
                exe_dir[0] = '\0';
            }
            ow_log("owhook: GOG 1.0 exe recognised, installing hooks");
            ow_trace_probe_env(ow_log);
            install_hooks(exe);
            ow_p3_probe_env(ow_log, exe_dir);
        } else {
            ow_log("owhook: host process is not GOG 1.0 outwars.exe, forwarding only");
        }
    }
    return 1;
}
