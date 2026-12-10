/* dinput.dll proxy: the hook DLL's load slot.
 *
 * The GOG exe imports exactly one thing from DINPUT.dll
 * (DirectInputCreateA), and GOG's own wrappers occupy ddraw.dll and
 * _inmm.dll, so a proxy dinput.dll dropped beside the exe loads instead of
 * the system one (standard DLL search order), forwards the single import,
 * and installs function hooks on process attach.
 *
 * Hooks install only when the host process is verifiably GOG 1.0 (PE
 * timestamp 0x35081BC4 and the expected bytes at every patch site);
 * otherwise the DLL only forwards. Everything it does is appended to
 * owhook.log beside the exe, because parity evidence has to be readable
 * after the fact. Set OW_CD_FINDER=gog to keep GOG's stub behaviour for
 * the CD finder (always drive A:) instead of the restored original walk.
 *
 * Minimal own Win32 declarations instead of <windows.h>: the file stays
 * auditable and the Watcom build needs no SDK headers beyond its own. */
#include "owhook.h"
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
extern ow_bool OW_STD GetVolumeInformationA(const char *root, char *label, ow_dword label_len,
                                            ow_dword *serial, ow_dword *max_len,
                                            ow_dword *flags, char *fs_name, ow_dword fs_len);
extern int32_t OW_STD CompareStringA(ow_dword locale, ow_dword flags,
                                     const char *a, int32_t a_len,
                                     const char *b, int32_t b_len);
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
extern uint8_t *ow_hook_control_ctor(uint8_t *record);
extern uint8_t *ow_hook_label_ctor(uint8_t *record);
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
extern void ow_hook_motion_load_system(const char *filename);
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
extern void ow_hook_motion_apply(uint8_t *actor);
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
    int32_t other[3];
    int32_t *out = (int32_t *)out_v;
    (void)out_e;
    ow_vec3_normalize(in, out);
    if (ow_orig_normalize != NULL) {
        ow_orig_normalize(in, other, other);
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
    float fv[3];
    fv[0] = (float)((const int32_t *)in)[0];
    fv[1] = (float)((const int32_t *)in)[1];
    fv[2] = (float)((const int32_t *)in)[2];
    ow_vec3_xform_f(view, fv, out);
    if (ow_orig_xform_f != NULL) {
        ow_orig_xform_f(in, other);
        ow_shadow_note("vec3_xform_f", f3_diff(out, other));
    }
}

void __watcall ow_xform_f_off_win32(const void *in, float *out);
#pragma aux ow_xform_f_off_win32 "*"
void __watcall ow_xform_f_off_win32(const void *in, float *out)
{
    float other[3];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    float fv[3];
    fv[0] = (float)((const int32_t *)in)[0];
    fv[1] = (float)((const int32_t *)in)[1];
    fv[2] = (float)((const int32_t *)in)[2];
    ow_vec3_xform_f_off(view, fv, out);
    if (ow_orig_xform_f_off != NULL) {
        ow_orig_xform_f_off(in, other);
        ow_shadow_note("vec3_xform_f_off", f3_diff(out, other));
    }
}

void __watcall ow_xform_f16_win32(const void *in, float *out);
#pragma aux ow_xform_f16_win32 "*"
void __watcall ow_xform_f16_win32(const void *in, float *out)
{
    float other[3];
    const float *view = (const float *)va(ow_exe_base, OW_VIEW_VA);
    ow_vec3_xform_f16(view, (const int16_t *)in, out);
    if (ow_orig_xform_f16 != NULL) {
        ow_orig_xform_f16(in, other);
        ow_shadow_note("vec3_xform_f16", f3_diff(out, other));
    }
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
typedef void (__watcall *ow_blend_fn)(const int16_t *cur, const int16_t *target,
                                      int16_t *out, int32_t factor_bits);
typedef void (__watcall *ow_channel_fn)(int32_t *slot, const void *record,
                                        int32_t time, int32_t loop);
typedef void (__watcall *ow_root_fn)(const void *motion, int16_t *out,
                                     int32_t time, int32_t period);
static ow_blend_fn ow_orig_blend;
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
    *(int32_t *)&factor = factor_bits;
    for (i = 0; i < 3; i++)
        copy[i] = cur[i];
    ow_angles_blend_toward(cur, target, out, factor);
    if (ow_orig_blend != NULL) {
        ow_orig_blend(copy, target, copy, factor_bits);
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
    if (ow_ctor_calls == 1)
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
    if (ow_spt_calls == 1)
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
    if (ow_atoi_calls == 1)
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
typedef int32_t (__watcall *ow_fog_regs9_fn)(int32_t, int32_t, int32_t,
                                             int32_t, int32_t, int32_t,
                                             int32_t, int32_t, int32_t);
static int32_t game_fog_call_regs(uint32_t addr, ow_cb_args *a)
{
    return ((ow_fog_regs9_fn)va(ow_exe_base, addr))(
        a->eax, a->edx, a->ebx, a->ecx, a->stack[0], a->stack[1],
        a->stack[2], a->stack[3], a->stack[4]);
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

void __watcall ow_fog_set_enabled_win32(int32_t on);
#pragma aux ow_fog_set_enabled_win32 "*"
void __watcall ow_fog_set_enabled_win32(int32_t on)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_enabled(on, &g, &ow_game_fog_ops);
}

void __watcall ow_fog_set_colour_win32(int32_t r, int32_t gg, int32_t b);
#pragma aux ow_fog_set_colour_win32 "*"
void __watcall ow_fog_set_colour_win32(int32_t r, int32_t gg, int32_t b)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_colour(r, gg, b, &g, &ow_game_fog_ops);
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
}

void __watcall ow_fog_set_factors_win32(float x, float y, float z);
#pragma aux ow_fog_set_factors_win32 "*"
void __watcall ow_fog_set_factors_win32(float x, float y, float z)
{
    ow_fog_globals g;
    game_fog_globals(&g);
    ow_fog_set_factors(x, y, z, &g, &ow_game_fog_ops);
}

typedef int32_t (__watcall *ow_set_regs9_fn)(int32_t, int32_t, int32_t,
                                             int32_t, int32_t, int32_t,
                                             int32_t, int32_t, int32_t);
/* settings adapters. */
static uint8_t ow_reg_key_scratch[64];
static void game_reg_init_key(void *key)
{
    ((ow_set_regs9_fn)va(ow_exe_base, 0x004F7620u))(
        (int32_t)(uintptr_t)key, 0, 0, 0, 0, 0, 0, 0, 0);
}
static int32_t game_reg_open_hklm(void *key)
{
    return ((ow_set_regs9_fn)va(ow_exe_base, 0x004F76A0u))(
        (int32_t)(uintptr_t)key, (int32_t)0x80000002u, 0, 0, 0, 0, 0,
        0, 0);
}
static int32_t game_reg_read(void *key, const char *name, int32_t *out)
{
    return ((ow_set_regs9_fn)va(ow_exe_base, 0x004F7848u))(
        (int32_t)(uintptr_t)key, (int32_t)(uintptr_t)name,
        (int32_t)(uintptr_t)out, 0, 0, 0, 0, 0, 0);
}
static void game_reg_write_dword(void *key, const char *name,
                                 int32_t value)
{
    ((ow_set_regs9_fn)va(ow_exe_base, 0x004F78A0u))(
        (int32_t)(uintptr_t)key, (int32_t)(uintptr_t)name, value, 0,
        0, 0, 0, 0, 0);
}
static void game_reg_write_menu(void *key, const void *data,
                                int32_t size)
{
    ((ow_set_regs9_fn)va(ow_exe_base, 0x004F78E8u))(
        (int32_t)(uintptr_t)key,
        (int32_t)(uintptr_t)va(ow_exe_base, 0x0052856Cu),
        (int32_t)(uintptr_t)data, size, 0, 0, 0, 0, 0);
}
static void game_reg_close(void *key)
{
    ((ow_set_regs9_fn)va(ow_exe_base, 0x004F781Cu))(
        (int32_t)(uintptr_t)key, 0, 0, 0, 0, 0, 0, 0, 0);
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
static void game_vcall14(const uint8_t *live, int32_t parent_idx)
{
    const uint8_t *vt;
    memcpy(&vt, live + 0x3C, sizeof vt);
    ((ow_vcall14_fn)(void *)((const void *const *)vt)[0x14 / 4])(
        live, parent_idx, 0, live);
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

/* motion_load_system adapter. */
static const ow_motion_ops ow_game_motion_ops = {
    game_tu_call_regs
};
static const char *ow_motion_path;

void __watcall ow_motion_load_system_win32(const char *filename);
#pragma aux ow_motion_load_system_win32 "*"
void __watcall ow_motion_load_system_win32(const char *filename)
{
    ow_motion_globals g;
    ow_motion_path = filename;
    (void)ow_motion_path;
    g.path_src = (const char **)va(ow_exe_base, 0x005271F4u);
    ow_motion_load_system(filename, &g, &ow_game_motion_ops);
}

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

void __watcall ow_motion_apply_win32(uint8_t *actor);
#pragma aux ow_motion_apply_win32 "*"
void __watcall ow_motion_apply_win32(uint8_t *actor)
{
    ow_motion_apply(actor,
                    (const int32_t *)va(ow_exe_base,
                                        OW_SIN_TABLE_VA),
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
    if (ow_hf_calls == 1)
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
    if (ow_cell_calls == 1)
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

void __watcall ow_part_link_win32(void *part);
#pragma aux ow_part_link_win32 "*"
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
typedef int32_t (__watcall *ow_unit_create_fn)(int32_t, int32_t, int32_t,
                                               int32_t, int32_t, int32_t,
                                               int32_t, int32_t, int32_t);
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
    return ((ow_unit_create_fn)va(ow_exe_base, 0x00412CC0u))(
        a->eax, a->edx, a->ebx, a->ecx, a->stack[0], a->stack[1],
        a->stack[2], a->stack[3], a->stack[4]);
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
    game_mission_globals(&hg);
    game_entities_globals(&g);
    return ow_mission_load_entities(
        *(const uint8_t **)va(ow_exe_base, OW_MISSION_FILE_VA),
        &hg, &g, &ow_game_entities_ops);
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
static int32_t game_ms_load_text(void)
{
    return ((ow_ret_fn)va(ow_exe_base, 0x0047916Cu))();
}

static const ow_mission_start_ops ow_game_ms_ops = {
    game_ms_call0, game_ms_call_regs, game_net_active,
    game_ms_alloc_buffer, game_ms_read_file, game_ms_load_entities,
    game_ms_free_buffer, game_ms_fog_enabled, game_ms_fog_colour,
    game_ms_fog_range, game_ms_fog_factors, game_ms_load_assets,
    game_ms_units_load, game_ms_ramps, game_ms_load_text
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
static void game_hud_show_text(const char *text, int32_t edx)
{
    typedef void (__watcall *hud_fn)(const char *, int32_t);
    ((hud_fn)va(ow_exe_base, 0x00471C2Cu))(text, edx);
}

static const ow_action_ops ow_game_action_ops = {
    game_ms_call0, game_ms_call_regs, game_net_active, game_net_mode,
    game_net_local_player, game_load_string, game_hud_show_text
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
    return ow_trigger_match(trig, event);
}

void __watcall ow_trigger_fire_win32(int32_t trigger_index);
#pragma aux ow_trigger_fire_win32 "*"
void __watcall ow_trigger_fire_win32(int32_t trigger_index)
{
    ow_action_globals g;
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
typedef int32_t (__watcall *ow_regs9_fn)(int32_t, int32_t, int32_t,
                                         int32_t, int32_t, int32_t,
                                         int32_t, int32_t, int32_t);
static int32_t game_tu_call_regs(uint32_t addr, ow_cb_args *a)
{
    return ((ow_regs9_fn)va(ow_exe_base, addr))(
        a->eax, a->edx, a->ebx, a->ecx, a->stack[0], a->stack[1],
        a->stack[2], a->stack[3], a->stack[4]);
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
    game_ul_read_into, game_ul_tpc_load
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

    ow_exe_base = base;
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
    ow_orig_angles = (ow_angles_fn)make_trampoline(angles_site);
    if (ow_orig_angles == NULL) {
        ow_log("owhook: trampoline allocation failed, not hooking angles_to_matrix");
        return;
    }
    if (apply_jmp(angles_site, (const void *)ow_hook_angles))
        ow_log("owhook: angles_to_matrix hooked (shadow-checking the original)");
    else
        ow_log("owhook: VirtualProtect failed for angles_to_matrix");

    {
        /* the mat3 batch: each entry is checked against its prologue and
         * hooked only on an exact match, with its own trampoline */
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
            *mat3_hooks[i].orig = make_trampoline_n(s, mat3_hooks[i].stolen);
            if (*mat3_hooks[i].orig == NULL) {
                ow_log("owhook: trampoline allocation failed (mat3)");
                continue;
            }
            if (apply_jmp_n(s, mat3_hooks[i].hook, mat3_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked (shadow-checking)", mat3_hooks[i].name);
                ow_log(line);
            }
        }
    }

    {
        static const struct {
            uint32_t va;
            uint8_t bytes[10];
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
            {0x004C6324u, {0x52, 0x0F, 0xBF, 0x10, 0x81, 0xFA, 0xFF, 0x07, 0x00, 0x00}, 10,
             (const void *)ow_hook_wrap3_i16, (void **)&ow_orig_wrap3_i16, "angles_wrap_i16"},
            {0x004C63A4u, {0x53, 0x56, 0x57, 0x81, 0x38, 0xFF, 0x07, 0x00, 0x00}, 9,
             (const void *)ow_hook_wrap_i32, (void **)&ow_orig_wrap_i32, "angle_wrap_i32"},
            {0x004C63DCu, {0x52, 0x0F, 0xBF, 0x10, 0x81, 0xFA, 0xFF, 0x07, 0x00, 0x00}, 10,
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
            *vec_hooks[i].orig = make_trampoline_n(s, vec_hooks[i].stolen);
            if (*vec_hooks[i].orig == NULL) {
                ow_log("owhook: trampoline allocation failed (vec)");
                continue;
            }
            if (apply_jmp_n(s, vec_hooks[i].hook, vec_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked (shadow-checking)", vec_hooks[i].name);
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
            *motion_hooks[i].orig = make_trampoline_n(s, motion_hooks[i].stolen);
            if (*motion_hooks[i].orig == NULL) {
                ow_log("owhook: trampoline allocation failed (motion)");
                continue;
            }
            if (apply_jmp_n(s, motion_hooks[i].hook, motion_hooks[i].stolen)) {
                wsprintfA(line, "owhook: %s hooked (shadow-checking)", motion_hooks[i].name);
                ow_log(line);
            }
        }
    }

    {
        /* the ff batch; ff_close gets no trampoline (nothing to audit
         * against once the original has unmapped and freed) */
        static const struct {
            uint32_t va;
            uint8_t bytes[10];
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
            {0x00490B34u, {0x52, 0xC7, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}, 7, -1,
             (const void *)ow_hook_control_ctor, (void **)&ow_orig_control_ctor, "control_ctor"},
            {0x00491618u, {0x52, 0xE8, 0x16, 0xF5, 0xFF, 0xFF, 0x05, 0xF4}, 8, -1,
             (const void *)ow_hook_label_ctor, NULL, "label_ctor"},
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
            {0x00415E59u, {0x55, 0x89, 0xE5, 0x81, 0xEC, 0x54, 0x12, 0x00}, 8, -1,
             (const void *)ow_hook_motion_load_system, NULL, "motion_load_system"},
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
            {0x004C8FD0u, {0x56, 0x57, 0x55, 0x81, 0xEC, 0x40, 0x02, 0x00}, 8, -1,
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
            if (ff_hooks[i].orig != NULL) {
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
                          ff_hooks[i].orig != NULL ? " (shadow-checking)" : "");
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
    if (real_direct_input_create_a == NULL)
        return -1; /* DIERR_GENERIC-ish; init already logged the failure */
    return real_direct_input_create_a(instance, version, out, outer);
}

ow_bool OW_STD DllMain(ow_handle instance, ow_dword reason, void *reserved)
{
    char sysdir[260];
    ow_handle real;

    (void)instance;
    (void)reserved;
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
            ow_log("owhook: GOG 1.0 exe recognised, installing hooks");
            install_hooks(exe);
        } else {
            ow_log("owhook: host process is not GOG 1.0 outwars.exe, forwarding only");
        }
    }
    return 1;
}
